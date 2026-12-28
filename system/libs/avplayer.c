// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAvPlayer, the title's video player.
 *
 * Clean-room implementation (2026-12-08) written from research/libSceAvPlayer-spec/behaviour.md
 * alone; the section numbers below ("spec 6") point into that file. Init and SetTrickSpeed
 * (2026-12-26) are written from init-trickspeed.md beside it. Software decode with FFmpeg
 * (sdk/PROPOSAL-avplayer.md option A); only APIs present in both FFmpeg 6.1 and 8.1.
 *
 * Design (the spec leaves it to the implementer, spec 15):
 *   - One worker thread per player, made by Init or InitEx as a title-kind thread (scePthreadCreate), the
 *     only thread that demuxes, decodes, seeks and delivers events, so every title callback (file
 *     reads, events) runs on a title-kind thread. FFmpeg's own decoder threads run no title code.
 *   - Two locks per player: `api` serialises the control calls (AddSource, Start, Stop, Pause,
 *     Resume, JumpToTime, Close) and is held while they call the title's allocators and file callbacks; `lk` guards the
 *     state, the frame queues and the event queue, and is never held across a title callback. Lock
 *     order: api, then lk. The worker decodes with `in_decode` set and no lock; a control call that
 *     changes what the decoder works on first waits for `in_decode` to clear.
 *   - Events go through a queue; before calling the title the worker takes and drops `api`, so an
 *     event is delivered after the control call that raised it has returned (spec 8).
 *   - Video: the title's buffer count of NV12 buffers (at least 3) from allocate_texture, each in
 *     one of four states (free, ready, shown, plus being written while free and owned by the
 *     worker). The last two frames handed out stay shown, so never rewritten (spec 10).
 *   - Audio: 32 chunks of at most 1,024 samples per channel in one block from allocate; the chunk
 *     handed out is freed at the next GetAudioData call (spec 11).
 *   - Clock: wall time from the first frame decoded after a Start or a jump (video when enabled,
 *     else audio), held while paused. A video frame is due when its time is on the clock; a ready
 *     frame whose successor is also due is skipped. Audio is handed out at the title's pace; with
 *     video enabled, audio chunks 1 s behind the clock are dropped so a title that never takes its
 *     audio does not hold the end or the decoder.
 *   - Looping: each pass adds an offset to the internal presentation time so the clock keeps
 *     running while the timestamps the title sees restart (spec 9).
 */
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mathematics.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

#include "process.h"

/* Ariel's interfaces (system/libs/pthread_thread.c, kernel_file.c) */
int scePthreadCreate(void **out, void *attr, void *(*entry)(void *), void *arg, const char *name);
int scePthreadJoin(void *t, void **value);
int scePthreadDetach(void *t);
int ariel_app0_path(const char *path, char *out, size_t outsz);

/* codes and events (spec 4) */
#define AVP_OK            0
#define AVP_INVALID       ((int)0x806A0001)
#define AVP_FAILED        ((int)0x806A0002)
#define AVP_NO_MEMORY     ((int)0x806A0003)
#define AVP_NOT_SUPPORTED ((int)0x806A0004)
#define WARN_LOOPING_BACK  ((int32_t)0x806A00A1)
#define WARN_JUMP_COMPLETE ((int32_t)0x806A00A3)
#define EV_STOP    1
#define EV_READY   2
#define EV_PLAY    3
#define EV_PAUSE   4
#define EV_WARNING 0x20
#define TYPE_VIDEO 1
#define TYPE_AUDIO 2
#define SRC_UNKNOWN 0
#define SRC_MP4     1
#define SRC_WEBM    2
#define SRC_HLS     8

#define MAX_URI        65536
#define MAX_STREAMS    32
#define MIN_VBUFS      3        /* the shown frame, the one before it, one to decode into */
#if AVPLAYER_PLAY_MUTATION == 3
#define KEEP_SHOWN     1        /* control: only the last frame handed out kept */
#else
#define KEEP_SHOWN     2
#endif
#define AUDIO_CHUNKS   32
#define CHUNK_SAMPLES  1024
#define STALE_AUDIO_US 1000000
#define EVQ            32

typedef void *(*alloc_fn)(void *, uint32_t, uint32_t);
typedef void (*dealloc_fn)(void *, void *);
typedef int32_t (*fopen_fn)(void *, const char *);
typedef int32_t (*fclose_fn)(void *);
typedef int32_t (*fread_fn)(void *, uint8_t *, uint64_t, uint32_t);
typedef uint64_t (*fsize_fn)(void *);
typedef void (*event_fn)(void *, int32_t, int32_t, void *);

enum pstate { S_NOSRC, S_READY, S_PLAYING, S_PAUSED, S_STOPPED, S_ENDED, S_FAILED };
enum { VB_FREE, VB_READY, VB_SHOWN };

struct sinfo {
	int fmt_index;
	uint32_t type;
	uint32_t w, h;
	float sar;
	char lang[4];
	uint16_t ch;
	uint32_t rate;
	uint64_t dur_ms;
	double fps;
	int full;
	AVRational tb;
};

struct pnode { AVPacket *pkt; struct pnode *next; };
struct pktq { struct pnode *head, *tail; };

struct vbuf {
	uint8_t *mem;
	int st;
	uint64_t seq, shown;
	int64_t pt, dur, raw;   /* presentation time, duration, the stream's own time (us) */
	uint32_t pass;
	uint32_t fw, fh, cl, cr, ct, cb;
	int full;
	float sar;
};

struct achunk {
	int st;
	uint64_t seq;
	int64_t pt, dur, raw;
	uint32_t pass, samples;
};

/* what a Stop or Close takes away from the player, freed outside the state lock */
struct garbage {
	struct vbuf *vb;
	int nvb;
	uint8_t *abase;
	AVCodecContext *vdec, *adec;
	struct SwsContext *sws;
	SwrContext *swr;
	AVFrame *frm;
	struct pktq vq, aq;
	int16_t *stage;
};

struct player {
	pthread_mutex_t api, lk;
	pthread_cond_t cv;
	/* Init or InitEx */
	void *mobj;
	alloc_fn alloc, talloc;
	dealloc_fn dealloc, tdealloc;
	void *fobj;
	fopen_fn f_open;
	fclose_fn f_close;
	fread_fn f_read;
	fsize_fn f_size;
	int use_fcb;
	void *eobj;
	event_fn evcb;
	char deflang[4];
	int auto_start, want_bufs;
	uint32_t demux_hint;
	/* the worker */
	void *thread;
	long worker_tid;
	int quit, closing, self_free, in_decode;
	struct { int32_t id, code; } evq[EVQ];
	int ev_head, ev_n;
	/* state */
	enum pstate state;
	int looping, sync_none;
	int64_t start_pos_ms;   /* the JumpToTime given while ready, used by the next Start only */
	int starting;           /* Start is opening the decoders: the stream choice is fixed */
	/* the source */
	int has_source;
	AVFormatContext *fmt;
	AVIOContext *avio;
	int64_t file_start;     /* the file's own start time (us) */
	int file_open;
	uint64_t file_size;
	int64_t file_pos;
	struct sinfo s[MAX_STREAMS];
	int ns, en_v, en_a;
	/* playback (between Start and Stop) */
	AVCodecContext *vdec, *adec;
	struct SwsContext *sws;
	SwrContext *swr;
	int swr_fmt;
	AVFrame *frm;
	struct pktq vq, aq;
	int demux_eof, v_flushed, a_flushed, v_eof, a_eof, decode_done;
	int64_t seek_req;
	int seek_warn;
	int64_t discard_before;
	uint32_t pass;
	int64_t pass_offset, pass_min, pass_max_end, v_next, a_next;
	/* video buffers */
	struct vbuf *vb;
	int nvb;
	uint32_t pitch, h16;
	size_t vbsize;
	uint64_t seq, shown_count, frames_out;
	uint32_t last_out_pass;
	int shown_any;
	int64_t last_shown_end;
	/* audio chunks */
	struct achunk ac[AUDIO_CHUNKS];
	uint8_t *abase;
	size_t chunk_bytes;
	uint16_t ach;
	uint32_t arate;
	int aout;
	int16_t *stage;
	size_t stage_cap;
	int stage_n, stage_pos;
	int64_t stage_raw;
	/* clock */
	int anchored;
	int64_t anchor_pt, anchor_t, pause_t;
};

static void *g_log_cb, *g_log_user;

static int64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static long my_tid(void) { return (long)syscall(SYS_gettid); }
static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }
static void put16(uint8_t *b, size_t off, uint16_t v) { memcpy(b + off, &v, 2); }
static void put32(uint8_t *b, size_t off, uint32_t v) { memcpy(b + off, &v, 4); }
static void put64(uint8_t *b, size_t off, uint64_t v) { memcpy(b + off, &v, 8); }

/* ---- packet queues ---- */

static void pq_push(struct pktq *q, AVPacket *pk)
{
	struct pnode *n = malloc(sizeof *n);
	if (!n) {
		av_packet_free(&pk);
		return;
	}
	n->pkt = pk, n->next = NULL;
	if (q->tail)
		q->tail->next = n;
	else
		q->head = n;
	q->tail = n;
}

static void pq_drop_head(struct pktq *q)
{
	struct pnode *n = q->head;
	if (!n)
		return;
	q->head = n->next;
	if (!q->head)
		q->tail = NULL;
	av_packet_free(&n->pkt);
	free(n);
}

static void pq_clear(struct pktq *q)
{
	while (q->head)
		pq_drop_head(q);
}

/* ---- events and clock (lk held) ---- */

static void ev_push(struct player *p, int32_t id, int32_t code)
{
	if (p->ev_n == EVQ) {
		printf("[avplayer] player %p: event queue full, event %#x dropped\n", (void *)p, id);
		return;
	}
	int i = (p->ev_head + p->ev_n) % EVQ;
	p->evq[i].id = id, p->evq[i].code = code;
	p->ev_n++;
	pthread_cond_broadcast(&p->cv);
}

static int64_t clock_now(struct player *p)
{
	if (!p->anchored)
		return INT64_MIN;
	int64_t t = p->state == S_PAUSED ? p->pause_t : now_us();
	return p->anchor_pt + (t - p->anchor_t);
}

static void anchor(struct player *p, int64_t pt)
{
	if (p->anchored)
		return;
	p->anchored = 1;
	p->anchor_pt = pt;
	p->anchor_t = p->state == S_PAUSED ? p->pause_t : now_us();
}

static void wait_idle(struct player *p)
{
	while (p->in_decode)
		pthread_cond_wait(&p->cv, &p->lk);
}

static bool started(const struct player *p)
{
	return p->state == S_PLAYING || p->state == S_PAUSED || p->state == S_ENDED;
}

static int oldest_vb(struct player *p, uint64_t after)
{
	int best = -1;
	for (int i = 0; i < p->nvb; i++)
		if (p->vb[i].st == VB_READY && p->vb[i].seq > after && (best < 0 || p->vb[i].seq < p->vb[best].seq))
			best = i;
	return best;
}

static int oldest_chunk(struct player *p)
{
	int best = -1;
	for (int i = 0; i < AUDIO_CHUNKS; i++)
		if (p->ac[i].st == VB_READY && (best < 0 || p->ac[i].seq < p->ac[best].seq))
			best = i;
	return best;
}

/* drop ready frames whose successor is already due (the picture stays on time) */
static void drop_late_video(struct player *p)
{
	if (p->sync_none || !p->anchored || !p->vb)
		return;
	int64_t c = clock_now(p);
	int h = oldest_vb(p, 0);
	while (h >= 0) {
		int n = oldest_vb(p, p->vb[h].seq);
		if (n < 0 || p->vb[n].pt > c)
			break;
		p->vb[h].st = VB_FREE;
		h = n;
	}
}

/* the end of a pass with no loop: everything decoded handed out (spec 8) */
static void check_end(struct player *p)
{
	if (p->state != S_PLAYING || !p->decode_done || p->seek_req >= 0)
		return;
	if (p->vb && oldest_vb(p, 0) >= 0)
		return;
	if (p->abase && oldest_chunk(p) >= 0)
		return;
	if (p->en_v >= 0 && !p->sync_none && p->shown_any && clock_now(p) < p->last_shown_end)
		return;
	p->state = S_ENDED;
	ev_push(p, EV_STOP, 0);
	printf("[avplayer] player %p: end of the file, %llu video frames handed out\n", (void *)p,
	       (unsigned long long)p->frames_out);
}

/* the worker's upkeep: stale audio while the video leads, and the end */
static void upkeep(struct player *p)
{
	if (p->state == S_PLAYING && p->en_v >= 0 && p->anchored && p->abase) {
		int64_t c = clock_now(p);
		for (int i = 0; i < AUDIO_CHUNKS; i++)
			if (p->ac[i].st == VB_READY && p->ac[i].pt + p->ac[i].dur + STALE_AUDIO_US < c) {
				p->ac[i].st = VB_FREE;
				pthread_cond_broadcast(&p->cv);
			}
	}
	check_end(p);
}

/* ---- playback resources ---- */

static void take_playback(struct player *p, struct garbage *g)
{
	memset(g, 0, sizeof *g);
	g->vb = p->vb, g->nvb = p->nvb, g->abase = p->abase;
	g->vdec = p->vdec, g->adec = p->adec, g->sws = p->sws, g->swr = p->swr, g->frm = p->frm;
	g->vq = p->vq, g->aq = p->aq, g->stage = p->stage;
	p->vb = NULL, p->nvb = 0, p->abase = NULL;
	p->vdec = p->adec = NULL, p->sws = NULL, p->swr = NULL, p->frm = NULL;
	memset(&p->vq, 0, sizeof p->vq);
	memset(&p->aq, 0, sizeof p->aq);
	p->stage = NULL, p->stage_cap = 0, p->stage_n = p->stage_pos = 0;
	p->aout = -1;
	p->anchored = 0;
	p->seek_req = -1;
	p->decode_done = 0;
}

/* frees what take_playback took; title deallocators, so called with no lock but api */
static void free_garbage(struct player *p, struct garbage *g)
{
	for (int i = 0; i < g->nvb; i++)
		if (g->vb[i].mem)
			p->tdealloc(p->mobj, g->vb[i].mem);
	free(g->vb);
	if (g->abase)
		p->dealloc(p->mobj, g->abase);
	avcodec_free_context(&g->vdec);
	avcodec_free_context(&g->adec);
	sws_freeContext(g->sws);
	swr_free(&g->swr);
	av_frame_free(&g->frm);
	pq_clear(&g->vq);
	pq_clear(&g->aq);
	av_free(g->stage);
}

/* the player stopped (lk held, the worker idle): Stop event when asked */
static void stop_locked(struct player *p, struct garbage *g, int event)
{
	wait_idle(p);
	take_playback(p, g);
	p->state = S_STOPPED;
	if (event)
		ev_push(p, EV_STOP, 0);
}

static void close_source(struct player *p)
{
	if (p->fmt)
		avformat_close_input(&p->fmt);
	if (p->avio) {
		av_freep(&p->avio->buffer);
		avio_context_free(&p->avio);
	}
	if (p->file_open) {
		p->f_close(p->fobj);
		p->file_open = 0;
	}
}

/* ---- the worker's decode (in_decode set, no lock) ---- */

static int64_t frame_time(const AVFrame *f, AVRational tb, int64_t next)
{
	int64_t ts = f->best_effort_timestamp;
	if (ts == AV_NOPTS_VALUE)
		ts = f->pts;
	if (ts == AV_NOPTS_VALUE)
		ts = f->pkt_dts;
	if (ts == AV_NOPTS_VALUE)
		return next;
	return av_rescale_q(ts, tb, (AVRational){ 1, 1000000 });
}

/* the pass's end: every decoded frame counts, also one skipped before a jump's target */
static void pass_track(struct player *p, int64_t raw, int64_t dur)
{
	if (raw + dur > p->pass_max_end)
		p->pass_max_end = raw + dur;
}

static void do_seek(struct player *p, int64_t ms)
{
	int64_t ts = ms * 1000;
	int r = av_seek_frame(p->fmt, -1, ts, AVSEEK_FLAG_BACKWARD);
	if (r < 0)
		r = avformat_seek_file(p->fmt, -1, INT64_MIN, ts, INT64_MAX, 0);
	if (r < 0)
		printf("[avplayer] player %p: seek to %lld ms failed (%d)\n", (void *)p, (long long)ms, r);
	if (p->vdec)
		avcodec_flush_buffers(p->vdec);
	if (p->adec)
		avcodec_flush_buffers(p->adec);
	pq_clear(&p->vq);
	pq_clear(&p->aq);
	p->demux_eof = p->v_flushed = p->a_flushed = p->v_eof = p->a_eof = 0;
	p->stage_n = p->stage_pos = 0;
	p->v_next = p->a_next = ts;
}

/* one packet from the file to its stream's queue: 1 progress, -1 failure */
static int demux_one(struct player *p)
{
	AVPacket *pk = av_packet_alloc();
	if (!pk)
		return -1;
	int r = av_read_frame(p->fmt, pk);
	if (r < 0) {
		av_packet_free(&pk);
		if (r != AVERROR_EOF)
			printf("[avplayer] player %p: read stopped (%d), taken as the end of the file\n", (void *)p, r);
		p->demux_eof = 1;
		return 1;
	}
	if (p->en_v >= 0 && pk->stream_index == p->s[p->en_v].fmt_index)
		pq_push(&p->vq, pk);
	else if (p->en_a >= 0 && pk->stream_index == p->s[p->en_a].fmt_index)
		pq_push(&p->aq, pk);
	else
		av_packet_free(&pk);
	return 1;
}

/* feed a decoder that asked for input: 1 progress, 0 nothing, -1 failure */
static int feed(struct player *p, AVCodecContext *dec, struct pktq *q, int *flushed)
{
	if (!q->head) {
		if (!p->demux_eof)
			return demux_one(p);
		if (*flushed)
			return 0;
		*flushed = 1;
		int r = avcodec_send_packet(dec, NULL);
		return r < 0 && r != AVERROR_EOF ? -1 : 1;
	}
	int r = avcodec_send_packet(dec, q->head->pkt);
	pq_drop_head(q);
	if (r < 0) {
		printf("[avplayer] player %p: the decoder rejected a packet (%d)\n", (void *)p, r);
		return -1;
	}
	return 1;
}

/* the decoded picture as NV12 at the buffer's pitch, rows below the picture repeating its last */
static int to_nv12(struct player *p, const AVFrame *f, uint8_t *mem, uint32_t h16f)
{
	enum AVPixelFormat src = f->format;
	switch (src) {   /* the full-range aliases: the same samples, no range conversion (spec 10) */
	case AV_PIX_FMT_YUVJ420P: src = AV_PIX_FMT_YUV420P; break;
	case AV_PIX_FMT_YUVJ422P: src = AV_PIX_FMT_YUV422P; break;
	case AV_PIX_FMT_YUVJ444P: src = AV_PIX_FMT_YUV444P; break;
	default: break;
	}
	p->sws = sws_getCachedContext(p->sws, f->width, f->height, src, f->width, f->height, AV_PIX_FMT_NV12,
				      SWS_BILINEAR, NULL, NULL, NULL);
	if (!p->sws)
		return -1;
	uint8_t *uv = mem + (size_t)p->pitch * h16f;
	uint8_t *dst[4] = { mem, uv, NULL, NULL };
	int dstride[4] = { (int)p->pitch, (int)p->pitch, 0, 0 };
	if (sws_scale(p->sws, (const uint8_t *const *)f->data, f->linesize, 0, f->height, dst, dstride) <= 0)
		return -1;
	uint32_t h = (uint32_t)f->height, ch = (h + 1) / 2;
	for (uint32_t y = h; y < h16f; y++)
		memcpy(mem + (size_t)y * p->pitch, mem + (size_t)(h - 1) * p->pitch, p->pitch);
	for (uint32_t y = ch; y < h16f / 2; y++)
		memcpy(uv + (size_t)y * p->pitch, uv + (size_t)(ch - 1) * p->pitch, p->pitch);
	return 0;
}

static int free_vb(struct player *p)
{
	for (int i = 0; i < p->nvb; i++)
		if (p->vb[i].st == VB_FREE)
			return i;
	return -1;
}

static int video_step(struct player *p)
{
	if (p->v_eof)
		return 0;
	pthread_mutex_lock(&p->lk);
	int slot = free_vb(p);
	if (slot < 0) {
		drop_late_video(p);
		slot = free_vb(p);
	}
	pthread_mutex_unlock(&p->lk);
	if (slot < 0)
		return 0;
	AVFrame *f = p->frm;
	int r = avcodec_receive_frame(p->vdec, f);
	if (r == AVERROR_EOF) {
		p->v_eof = 1;
		return 1;
	}
	if (r == AVERROR(EAGAIN))
		return feed(p, p->vdec, &p->vq, &p->v_flushed);
	if (r < 0)
		return -1;
	const struct sinfo *si = &p->s[p->en_v];
	int64_t raw = frame_time(f, si->tb, p->v_next);
	int64_t dur = f->duration > 0 ? av_rescale_q(f->duration, si->tb, (AVRational){ 1, 1000000 })
				      : (si->fps > 0 ? (int64_t)(1000000 / si->fps) : 33333);
	p->v_next = raw + dur;
	pass_track(p, raw, dur);
	if (raw < p->discard_before) {
		av_frame_unref(f);
		return 1;
	}
	if (raw < p->pass_min)   /* the first frame the pass plays (only control 1 uses it) */
		p->pass_min = raw;
	uint32_t h16f = align_up((uint32_t)f->height, 16);
	if (f->width <= 0 || f->height <= 0 || (uint32_t)f->width > p->pitch ||
	    (size_t)p->pitch * h16f * 3 / 2 > p->vbsize) {
		printf("[avplayer] player %p: a %dx%d frame does not fit the %ux%u buffers\n", (void *)p, f->width,
		       f->height, p->pitch, p->h16);
		av_frame_unref(f);
		return -1;
	}
	struct vbuf *b = &p->vb[slot];
	if (to_nv12(p, f, b->mem, h16f)) {
		printf("[avplayer] player %p: the conversion to NV12 failed\n", (void *)p);
		av_frame_unref(f);
		return -1;
	}
	pthread_mutex_lock(&p->lk);
	b->raw = raw, b->dur = dur, b->pt = raw + p->pass_offset, b->pass = p->pass;
	b->fw = (uint32_t)f->width, b->fh = (uint32_t)f->height;
	b->cl = (uint32_t)f->crop_left, b->cr = (uint32_t)f->crop_right;
	b->ct = (uint32_t)f->crop_top, b->cb = (uint32_t)f->crop_bottom;
	b->full = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P;
	b->sar = f->sample_aspect_ratio.num ? (float)av_q2d(f->sample_aspect_ratio) : si->sar;
	b->seq = ++p->seq;
	b->st = VB_READY;
	anchor(p, b->pt);
	pthread_cond_broadcast(&p->cv);
	pthread_mutex_unlock(&p->lk);
	av_frame_unref(f);
	return 1;
}

/* the staged PCM into free chunks: 1 when any was placed or skipped */
static int push_chunks(struct player *p)
{
	int moved = 0;
	pthread_mutex_lock(&p->lk);
	while (p->stage_pos < p->stage_n) {
		int n = p->stage_n - p->stage_pos;
		if (n > CHUNK_SAMPLES)
			n = CHUNK_SAMPLES;
		int64_t raw = p->stage_raw + (int64_t)p->stage_pos * 1000000 / p->arate;
		int64_t dur = (int64_t)n * 1000000 / p->arate;
		if (raw + dur <= p->discard_before) {
			p->stage_pos += n;
			moved = 1;
			continue;
		}
		int c = -1;
		for (int i = 0; i < AUDIO_CHUNKS; i++)
			if (p->ac[i].st == VB_FREE) {
				c = i;
				break;
			}
		if (c < 0)
			break;
		memcpy(p->abase + (size_t)c * p->chunk_bytes, p->stage + (size_t)p->stage_pos * p->ach,
		       (size_t)n * p->ach * 2);
		struct achunk *a = &p->ac[c];
		a->raw = raw, a->dur = dur, a->pt = raw + p->pass_offset, a->pass = p->pass;
		a->samples = (uint32_t)n;
		a->seq = ++p->seq;
		a->st = VB_READY;
		if (p->en_v < 0)
			anchor(p, a->pt);
		p->stage_pos += n;
		moved = 1;
	}
	if (moved)
		pthread_cond_broadcast(&p->cv);
	pthread_mutex_unlock(&p->lk);
	return moved;
}

static int audio_step(struct player *p)
{
	if (p->stage_pos < p->stage_n)
		return push_chunks(p);
	if (p->a_eof)
		return 0;
	AVFrame *f = p->frm;
	int r = avcodec_receive_frame(p->adec, f);
	if (r == AVERROR_EOF) {
		p->a_eof = 1;
		return 1;
	}
	if (r == AVERROR(EAGAIN))
		return feed(p, p->adec, &p->aq, &p->a_flushed);
	if (r < 0)
		return -1;
	if (f->ch_layout.nb_channels != p->ach || (uint32_t)f->sample_rate != p->arate) {
		printf("[avplayer] player %p: the audio format changed during playback\n", (void *)p);
		av_frame_unref(f);
		return -1;
	}
	if (f->format != p->swr_fmt) {
		swr_free(&p->swr);
		if (swr_alloc_set_opts2(&p->swr, &f->ch_layout, AV_SAMPLE_FMT_S16, f->sample_rate, &f->ch_layout,
					f->format, f->sample_rate, 0, NULL) < 0 || swr_init(p->swr) < 0) {
			av_frame_unref(f);
			return -1;
		}
		p->swr_fmt = f->format;
	}
	size_t need = (size_t)f->nb_samples * p->ach;
	if (need > p->stage_cap) {
		int16_t *n = av_realloc(p->stage, need * 2);
		if (!n) {
			av_frame_unref(f);
			return -1;
		}
		p->stage = n, p->stage_cap = need;
	}
	const struct sinfo *si = &p->s[p->en_a];
	int64_t raw = frame_time(f, si->tb, p->a_next);
	uint8_t *out[1] = { (uint8_t *)p->stage };
	int got = swr_convert(p->swr, out, f->nb_samples, (const uint8_t **)f->extended_data, f->nb_samples);
	av_frame_unref(f);
	if (got < 0)
		return -1;
	int64_t dur = (int64_t)got * 1000000 / p->arate;
	p->a_next = raw + dur;
	pass_track(p, raw, dur);
	p->stage_raw = raw, p->stage_n = got, p->stage_pos = 0;
	push_chunks(p);
	return 1;
}

/* one round of work: 1 progress, 0 nothing to do now, -1 playback failure */
static int decode_step(struct player *p)
{
	pthread_mutex_lock(&p->lk);
	int64_t sk = p->seek_req;
	int warn = p->seek_warn;
	p->seek_req = -1;
	pthread_mutex_unlock(&p->lk);
	if (sk >= 0) {
		do_seek(p, sk);
		pthread_mutex_lock(&p->lk);
		p->discard_before = sk > 0 ? sk * 1000 : INT64_MIN;
		p->decode_done = 0;
		if (warn)
			ev_push(p, EV_WARNING, WARN_JUMP_COMPLETE);
		pthread_mutex_unlock(&p->lk);
		return 1;
	}
	int prog = 0, r;
	if (p->en_v >= 0) {
		if ((r = video_step(p)) < 0)
			return -1;
		prog |= r;
	}
	if (p->en_a >= 0) {
		if ((r = audio_step(p)) < 0)
			return -1;
		prog |= r;
	}
	bool vdone = p->en_v < 0 || p->v_eof;
	bool adone = p->en_a < 0 || (p->a_eof && p->stage_pos >= p->stage_n);
	if (vdone && adone && !p->decode_done) {
		pthread_mutex_lock(&p->lk);
		/* the next pass starts where this one's last frame ends; the length is the file's,
		 * from its own start, wherever this pass began (a JumpToTime) */
		int64_t end = p->pass_max_end != INT64_MIN ? p->pass_max_end
			      : (p->fmt->duration != AV_NOPTS_VALUE ? p->file_start + p->fmt->duration : INT64_MIN);
#if AVPLAYER_PLAY_MUTATION == 1   /* control: the length counted from where the pass began */
		int64_t len = end != INT64_MIN && p->pass_min != INT64_MAX ? end - p->pass_min : 0;
#else
		int64_t len = end != INT64_MIN ? end - p->file_start : 0;
#endif
		if (p->looping && len > 0) {
			p->pass_offset += len;
			p->pass++;
			p->pass_min = INT64_MAX, p->pass_max_end = INT64_MIN;
			p->discard_before = INT64_MIN;
			pthread_mutex_unlock(&p->lk);
			do_seek(p, 0);
		} else {
			p->decode_done = 1;
			pthread_mutex_unlock(&p->lk);
		}
		prog = 1;
	}
	return prog;
}

static void destroy(struct player *p)
{
	pthread_cond_destroy(&p->cv);
	pthread_mutex_destroy(&p->lk);
	pthread_mutex_destroy(&p->api);
	free(p);
}

static void *worker_main(void *arg)
{
	struct player *p = arg;
	pthread_mutex_lock(&p->lk);
	p->worker_tid = my_tid();
	pthread_cond_broadcast(&p->cv);
	for (;;) {
		if (p->quit || p->self_free)
			break;
		if (!p->closing && p->ev_n) {
			int32_t id = p->evq[p->ev_head].id, code = p->evq[p->ev_head].code;
			p->ev_head = (p->ev_head + 1) % EVQ;
			p->ev_n--;
			pthread_mutex_unlock(&p->lk);
			/* after the control call that raised it has returned */
			pthread_mutex_lock(&p->api);
			pthread_mutex_unlock(&p->api);
			pthread_mutex_lock(&p->lk);
			if (p->closing || !p->evcb)
				continue;
			event_fn cb = p->evcb;
			void *obj = p->eobj;
			pthread_mutex_unlock(&p->lk);
			int32_t warning = code;
			cb(obj, id, 0, id == EV_WARNING ? (void *)&warning : NULL);
			pthread_mutex_lock(&p->lk);
			continue;
		}
		if (!p->closing) {
			upkeep(p);
			if (p->ev_n)
				continue;
			bool want = (p->state == S_PLAYING || p->state == S_PAUSED) &&
				    (p->seek_req >= 0 || !p->decode_done);
			if (want) {
				p->in_decode = 1;
				pthread_mutex_unlock(&p->lk);
				int r = decode_step(p);
				pthread_mutex_lock(&p->lk);
				p->in_decode = 0;
				pthread_cond_broadcast(&p->cv);
				if (r < 0 && (p->state == S_PLAYING || p->state == S_PAUSED)) {
					p->state = S_ENDED;   /* a decode failure ends playback, no event (spec 8) */
					p->decode_done = 1;
					printf("[avplayer] player %p: playback ended by a decode failure\n", (void *)p);
				}
				if (r != 0)
					continue;
			}
		}
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		long wait_ns = (p->state == S_PLAYING || p->state == S_PAUSED) ? 2000000L : 50000000L;
		ts.tv_nsec += wait_ns;
		if (ts.tv_nsec >= 1000000000L)
			ts.tv_sec++, ts.tv_nsec -= 1000000000L;
		pthread_cond_timedwait(&p->cv, &p->lk, &ts);
	}
	int self = p->self_free;
	pthread_mutex_unlock(&p->lk);
	if (self) {
		scePthreadDetach(p->thread);
		destroy(p);
	}
	return NULL;
}

/* ---- the calls ---- */

int sceAvPlayerSetLogCallback(void *callback, void *user_data)
{
	ARIEL_CALL("%p, %p", callback, user_data);
	g_log_cb = callback, g_log_user = user_data;   /* kept; Ariel's own log is the record */
	return AVP_OK;
}

/* what the two init blocks give the player */
struct init_args {
	void *mem[5], *files[5], *ev[2];
	const char *lang;
	int32_t bufs;
	int auto_start;
};

/* a player from either init call's block: 0 and *out, or the code InitEx answers */
static int make_player(const char *call, const struct init_args *a, struct player **out)
{
	if (!a->mem[1] || !a->mem[2] || !a->mem[3] || !a->mem[4]) {
		char why[256];
		snprintf(why, sizeof why, "libSceAvPlayer: %s without the title's four memory functions (allocate, "
			 "deallocate, allocate_texture, deallocate_texture); Ariel has no heap of its own for the player\n", call);
		ariel_stop(why);
		return AVP_INVALID;
	}
	struct player *p = calloc(1, sizeof *p);
	if (!p)
		return AVP_NO_MEMORY;
	p->mobj = a->mem[0];
	p->alloc = (alloc_fn)a->mem[1], p->dealloc = (dealloc_fn)a->mem[2];
	p->talloc = (alloc_fn)a->mem[3], p->tdealloc = (dealloc_fn)a->mem[4];
	p->fobj = a->files[0];
	p->f_open = (fopen_fn)a->files[1], p->f_close = (fclose_fn)a->files[2];
	p->f_read = (fread_fn)a->files[3], p->f_size = (fsize_fn)a->files[4];
	p->use_fcb = p->f_open && p->f_close && p->f_read && p->f_size;
	p->eobj = a->ev[0], p->evcb = (event_fn)a->ev[1];
	if (a->lang)
		memcpy(p->deflang, a->lang, strnlen(a->lang, 3));
	p->auto_start = a->auto_start || !p->evcb;
	p->want_bufs = a->bufs;
	p->state = S_NOSRC;
	p->en_v = p->en_a = -1;
	p->seek_req = -1;
	p->aout = -1;
	p->worker_tid = -1;
	pthread_mutex_init(&p->api, NULL);
	pthread_mutex_init(&p->lk, NULL);
	pthread_cond_init(&p->cv, NULL);
	if (scePthreadCreate(&p->thread, NULL, worker_main, p, "AvPlayer")) {
		destroy(p);
		return AVP_FAILED;
	}
	*out = p;
	printf("[avplayer] player %p: %s, %d buffers asked, auto start %d, file callbacks %s, event callback %s\n",
	       (void *)p, call, p->want_bufs, p->auto_start, p->use_fcb ? "yes" : "no", p->evcb ? "yes" : "no");
	return AVP_OK;
}

/* The older init call: a block of 0x78 bytes with no size field, and the handle returned, NULL on a
 * failure (research/libSceAvPlayer-spec/init-trickspeed.md). The offsets are vita-headers'
 * SceAvPlayerInitData with 8-byte pointers and a one-byte auto start. */
struct player *sceAvPlayerInit(const void *init)
{
	ARIEL_CALL("%p", init);
	if (!init)
		return NULL;
	const uint8_t *b = init;
	struct init_args a;
	int32_t debug;
	uint32_t prio;
	memcpy(a.mem, b + 0x00, sizeof a.mem);
	memcpy(a.files, b + 0x28, sizeof a.files);
	memcpy(a.ev, b + 0x50, sizeof a.ev);
	memcpy(&debug, b + 0x60, 4);
	memcpy(&prio, b + 0x64, 4);
	memcpy(&a.bufs, b + 0x68, 4);
	a.auto_start = b[0x6C] != 0;
#if AVPLAYER_INIT_MUTATION == 1   /* control: a four-byte auto start, which moves the language to +0x78 */
	memcpy(&a.lang, b + 0x78, sizeof a.lang);
#else
	memcpy(&a.lang, b + 0x70, sizeof a.lang);
#endif
	struct player *p = NULL;
	int r = make_player("Init", &a, &p);
	if (r) {
		printf("[avplayer] Init failed (%#x), NULL returned\n", (unsigned)r);
		return NULL;
	}
	printf("[avplayer] player %p: debug level %d and base priority %u have no effect here\n", (void *)p, debug, prio);
	return p;
}

int sceAvPlayerInitEx(const void *init, struct player **out)
{
	ARIEL_CALL("%p, %p", init, (void *)out);
	if (!init || !out)
		return AVP_INVALID;
	const uint8_t *b = init;
	uint64_t this_size;
	struct init_args a;
	memcpy(&this_size, b, 8);
	memcpy(a.mem, b + 0x08, sizeof a.mem);
	memcpy(a.files, b + 0x30, sizeof a.files);
	memcpy(a.ev, b + 0x58, sizeof a.ev);
	memcpy(&a.lang, b + 0x68, sizeof a.lang);
	a.bufs = 0, a.auto_start = 0;
	if (this_size >= 0x230) {
		a.auto_start = b[0x74] != 0;
		memcpy(&a.bufs, b + 0x228, 4);
	} else {   /* the PS4-era form */
		if (this_size >= 0xA8)
			memcpy(&a.bufs, b + 0xA4, 4);
		if (this_size > 0xA8)
			a.auto_start = b[0xA8] != 0;
	}
	char call[48];
	snprintf(call, sizeof call, "InitEx, this_size %#llx", (unsigned long long)this_size);
	return make_player(call, &a, out);
}

int sceAvPlayerPostInit(struct player *p, const void *data)
{
	ARIEL_CALL("%p, %p", (void *)p, data);
	if (!p || !data)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	memcpy(&p->demux_hint, data, 4);   /* kept as a hint; the software demuxer needs none */
	pthread_mutex_unlock(&p->lk);
	return AVP_OK;
}

/* the source type from the name (spec 7) */
static uint32_t type_from_name(const char *name)
{
	size_t len = strlen(name);
#if AVPLAYER_SOURCE_MUTATION != 2
	if (strstr(name, "://"))
		len = strcspn(name, "?#");
#endif
	const char *dot = NULL;
	for (size_t i = 0; i < len; i++)
		if (name[i] == '.')
			dot = name + i;
		else if (name[i] == '/')
			dot = NULL;
	if (!dot)
		return SRC_UNKNOWN;
	size_t elen = (size_t)(name + len - dot);
	static const struct { const char *ext; uint32_t type; } map[] = {
		{ ".mp4", SRC_MP4 }, { ".m4v", SRC_MP4 }, { ".m3d", SRC_MP4 }, { ".m4a", SRC_MP4 },
		{ ".mov", SRC_MP4 }, { ".webm", SRC_WEBM }, { ".m3u8", SRC_HLS },
	};
	for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) {
		if (strlen(map[i].ext) != elen)
			continue;
#if AVPLAYER_SOURCE_MUTATION == 1
		if (!strncmp(dot, map[i].ext, elen))
#else
		if (!strncasecmp(dot, map[i].ext, elen))
#endif
			return map[i].type;
	}
	return SRC_UNKNOWN;
}

static int io_read(void *opaque, uint8_t *buf, int size)
{
	struct player *p = opaque;
	if (p->file_pos >= (int64_t)p->file_size)
		return AVERROR_EOF;
	int32_t r = p->f_read(p->fobj, buf, (uint64_t)p->file_pos, (uint32_t)size);
	if (r < 0)
		return AVERROR(EIO);
	if (r == 0)
		return AVERROR_EOF;
	p->file_pos += r;
	return r;
}

static int64_t io_seek(void *opaque, int64_t off, int whence)
{
	struct player *p = opaque;
	whence &= ~AVSEEK_FORCE;
	int64_t pos;
	switch (whence) {
	case AVSEEK_SIZE: return (int64_t)p->file_size;
	case SEEK_SET: pos = off; break;
	case SEEK_CUR: pos = p->file_pos + off; break;
	case SEEK_END: pos = (int64_t)p->file_size + off; break;
	default: return AVERROR(EINVAL);
	}
	if (pos < 0)
		return AVERROR(EINVAL);
	p->file_pos = pos;
	return pos;
}

static bool supported_codec(enum AVMediaType t, enum AVCodecID id)
{
	if (t == AVMEDIA_TYPE_VIDEO)
		return id == AV_CODEC_ID_H264 || id == AV_CODEC_ID_HEVC || id == AV_CODEC_ID_VP9;
	if (t == AVMEDIA_TYPE_AUDIO)
		return id == AV_CODEC_ID_AAC || id == AV_CODEC_ID_OPUS;
	return false;
}

/* opens the file (api held, lk not): 0, or a failure the caller answers OPERATION_FAILED */
static int open_file(struct player *p, const char *name)
{
	AVFormatContext *fmt = NULL;
	if (p->use_fcb) {
		if (p->f_open(p->fobj, name) < 0) {
			printf("[avplayer] player %p: the title's open refused the source\n", (void *)p);
			return -1;
		}
		p->file_open = 1;
		p->file_size = p->f_size(p->fobj);
		p->file_pos = 0;
		uint8_t *iobuf = av_malloc(65536);
		p->avio = iobuf ? avio_alloc_context(iobuf, 65536, 0, p, io_read, NULL, io_seek) : NULL;
		fmt = avformat_alloc_context();
		if (!p->avio || !fmt) {
			if (!p->avio)
				av_free(iobuf);
			avformat_free_context(fmt);
			close_source(p);
			return -1;
		}
		fmt->pb = p->avio;
		fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
		int r = avformat_open_input(&fmt, name, NULL, NULL);
		if (r < 0) {
			printf("[avplayer] player %p: not a media file the demuxer reads (%d)\n", (void *)p, r);
			close_source(p);
			return -1;
		}
	} else {
		char *host = malloc(4096);
		if (!host || ariel_app0_path(name, host, 4096)) {
			printf("[avplayer] player %p: the source is not found under /app0\n", (void *)p);
			free(host);
			return -1;
		}
		AVDictionary *opt = NULL;
		av_dict_set(&opt, "protocol_whitelist", "file", 0);
		int r = avformat_open_input(&fmt, host, NULL, &opt);
		av_dict_free(&opt);
		if (r < 0) {
			printf("[avplayer] player %p: %s: not a media file the demuxer reads (%d)\n", (void *)p, host, r);
			free(host);
			return -1;
		}
		free(host);
	}
	p->fmt = fmt;
	int r = avformat_find_stream_info(fmt, NULL);
	if (r < 0) {
		printf("[avplayer] player %p: no stream information (%d)\n", (void *)p, r);
		close_source(p);
		return -1;
	}
	return 0;
}

/* the supported streams, in the container's order (spec 7) */
static int list_streams(struct player *p, struct sinfo *out)
{
	int n = 0;
	for (unsigned i = 0; i < p->fmt->nb_streams && n < MAX_STREAMS; i++) {
		AVStream *st = p->fmt->streams[i];
		AVCodecParameters *cp = st->codecpar;
		if (!supported_codec(cp->codec_type, cp->codec_id))
			continue;
		struct sinfo *s = &out[n++];
		memset(s, 0, sizeof *s);
		s->fmt_index = (int)i;
		s->tb = st->time_base;
		s->type = cp->codec_type == AVMEDIA_TYPE_VIDEO ? TYPE_VIDEO : TYPE_AUDIO;
		if (st->duration != AV_NOPTS_VALUE && st->duration > 0)
			s->dur_ms = (uint64_t)av_rescale_q(st->duration, st->time_base, (AVRational){ 1, 1000 });
		else if (p->fmt->duration != AV_NOPTS_VALUE && p->fmt->duration > 0)
			s->dur_ms = (uint64_t)(p->fmt->duration / 1000);
		AVDictionaryEntry *e = av_dict_get(st->metadata, "language", NULL, 0);
		if (e && e->value)
			memcpy(s->lang, e->value, strnlen(e->value, 3));
		if (s->type == TYPE_VIDEO) {
			s->w = (uint32_t)cp->width, s->h = (uint32_t)cp->height;
			s->sar = cp->sample_aspect_ratio.num ? (float)av_q2d(cp->sample_aspect_ratio) : 0.0f;
			AVRational fr = st->avg_frame_rate.num && st->avg_frame_rate.den ? st->avg_frame_rate : st->r_frame_rate;
			s->fps = fr.num && fr.den ? av_q2d(fr) : 0.0;
			s->full = cp->color_range == AVCOL_RANGE_JPEG;
		} else {
			s->ch = (uint16_t)cp->ch_layout.nb_channels;
			s->rate = (uint32_t)cp->sample_rate;
		}
	}
	return n;
}

static int start_play(struct player *p);

static int add_source(struct player *p, const char *uri, size_t len, uint32_t type)
{
	if (!len)
		return AVP_FAILED;
	char *name = malloc(len + 1);
	if (!name)
		return AVP_NO_MEMORY;
	memcpy(name, uri, len);
	name[len] = 0;
	if (!type)
		type = type_from_name(name);
	char why[512];
	if (type == SRC_HLS) {
		snprintf(why, sizeof why, "libSceAvPlayer: an HLS source (.m3u8 or source type 8) is not supported: %.200s\n",
			 name);
		free(name);
		ariel_stop(why);
		return AVP_NOT_SUPPORTED;
	}
	pthread_mutex_lock(&p->api);
	pthread_mutex_lock(&p->lk);
	int busy = p->has_source || p->closing;
	pthread_mutex_unlock(&p->lk);
	if (busy) {
		pthread_mutex_unlock(&p->api);
		free(name);
		return AVP_FAILED;
	}
	if (!p->use_fcb && strstr(name, "://")) {
		snprintf(why, sizeof why, "libSceAvPlayer: a network source is not supported: %.200s\n", name);
		pthread_mutex_unlock(&p->api);
		free(name);
		ariel_stop(why);
		return AVP_NOT_SUPPORTED;
	}
	if (open_file(p, name)) {
		pthread_mutex_unlock(&p->api);
		free(name);
		return AVP_FAILED;
	}
	struct sinfo *s = calloc(MAX_STREAMS, sizeof *s);
	if (!s) {
		close_source(p);
		pthread_mutex_unlock(&p->api);
		free(name);
		return AVP_NO_MEMORY;
	}
	int ns = list_streams(p, s);
	p->file_start = p->fmt->start_time != AV_NOPTS_VALUE ? p->fmt->start_time : 0;
	printf("[avplayer] player %p: source %.200s (type %u), %d streams of %u, duration %lld ms\n", (void *)p, name,
	       type, ns, p->fmt->nb_streams,
	       p->fmt->duration != AV_NOPTS_VALUE ? (long long)(p->fmt->duration / 1000) : -1LL);
	for (int i = 0; i < ns; i++) {
		if (s[i].type == TYPE_VIDEO)
			printf("[avplayer]   stream %d: video %ux%u, pitch %u, %.3f fps, %llu ms\n", i, s[i].w, s[i].h,
			       align_up(s[i].w, 256), s[i].fps, (unsigned long long)s[i].dur_ms);
		else
			printf("[avplayer]   stream %d: audio %u channels, %u Hz, %llu ms\n", i, s[i].ch, s[i].rate,
			       (unsigned long long)s[i].dur_ms);
	}
	free(name);
	int autostart = 0;
	pthread_mutex_lock(&p->lk);
	memcpy(p->s, s, sizeof p->s);
	free(s);
	p->ns = ns;
	p->has_source = 1;
	p->en_v = p->en_a = -1;
	if (!ns) {
		p->state = S_FAILED;
		ev_push(p, EV_WARNING, AVP_NOT_SUPPORTED);
	} else {
		p->state = S_READY;
		if (p->auto_start) {
			for (int pass = 0; pass < 2; pass++)   /* the default language first, then the first stream */
				for (int i = 0; i < ns; i++) {
					if (pass == 0 && (!p->deflang[0] || strncmp(p->s[i].lang, p->deflang, 3)))
						continue;
					if (p->s[i].type == TYPE_VIDEO && p->en_v < 0)
						p->en_v = i;
					if (p->s[i].type == TYPE_AUDIO && p->en_a < 0)
						p->en_a = i;
				}
			autostart = 1;
		} else {
			ev_push(p, EV_READY, 0);
		}
	}
	pthread_mutex_unlock(&p->lk);
	pthread_mutex_unlock(&p->api);
	if (autostart) {
		int r = start_play(p);
		if (r)
			printf("[avplayer] player %p: auto start failed (%#x)\n", (void *)p, (unsigned)r);
	}
	return AVP_OK;
}

int sceAvPlayerAddSource(struct player *p, const char *filename)
{
	ARIEL_CALL("%p, \"%.200s\"", (void *)p, filename ? filename : "(null)");
	if (!p || !filename)
		return AVP_INVALID;
	return add_source(p, filename, strlen(filename), SRC_UNKNOWN);
}

int sceAvPlayerAddSourceEx(struct player *p, uint32_t uri_type, const void *details)
{
	ARIEL_CALL("%p, %u, %p", (void *)p, uri_type, details);
	if (!p || uri_type || !details)
		return AVP_INVALID;
	const uint8_t *d = details;
	const char *name;
	uint32_t len, type;
	memcpy(&name, d, 8);
	memcpy(&len, d + 0x08, 4);
	memcpy(&type, d + 0x50, 4);
	if (!name || len > MAX_URI)
		return AVP_INVALID;
	return add_source(p, name, strnlen(name, len), type);
}

int sceAvPlayerStreamCount(struct player *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	int r = p->has_source && !p->closing ? p->ns : AVP_FAILED;
	pthread_mutex_unlock(&p->lk);
	return r;
}

/* the stream's record, Ex form at +16 (video DetailsEx) or the plain Details (spec 5, 7) */
static void stream_details(const struct sinfo *s, uint8_t *d, bool ex)
{
	if (s->type == TYPE_VIDEO) {
		uint32_t w16 = align_up(s->w, 16), h16 = align_up(s->h, 16), pitch = align_up(s->w, 256);
		put32(d, 0, w16);
		put32(d, 4, h16);
		memcpy(d + 8, &s->sar, 4);
		memcpy(d + 12, s->lang, 4);
		if (!ex)
			return;
		put32(d, 16, 0);
		put32(d, 20, 0);
		put32(d, 24, pitch - s->w);
		put32(d, 28, 0);
		put32(d, 32, h16 - s->h);
		put32(d, 36, pitch);
		d[40] = 8, d[41] = 8, d[42] = (uint8_t)s->full;
		memcpy(d + 48, &s->fps, 8);
	} else {
		put16(d, 0, s->ch);
		put32(d, 4, s->rate);
		put32(d, 8, 0);
		memcpy(d + 12, s->lang, 4);
	}
}

int sceAvPlayerGetStreamInfo(struct player *p, uint32_t index, void *info)
{
	ARIEL_CALL("%p, %u, %p", (void *)p, index, info);
	if (!p || !info)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	if (!p->has_source || p->closing || index >= (uint32_t)p->ns) {
		pthread_mutex_unlock(&p->lk);
		return AVP_FAILED;
	}
	struct sinfo s = p->s[index];
	pthread_mutex_unlock(&p->lk);
	uint8_t rec[40] = { 0 };
	put32(rec, 0, s.type);
	stream_details(&s, rec + 8, false);
	put64(rec, 24, s.dur_ms);
#if AVPLAYER_STREAM_MUTATION == 1
	memcpy(info, rec, 40);   /* control: the PS4's 40-byte record */
#else
	memcpy(info, rec, 32);   /* exactly 32 bytes: title F's stack guard follows (spec 5) */
#endif
	return AVP_OK;
}

int sceAvPlayerGetStreamInfoEx(struct player *p, uint32_t index, void *info)
{
	ARIEL_CALL("%p, %u, %p", (void *)p, index, info);
	if (!p || !info)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	if (!p->has_source || p->closing || index >= (uint32_t)p->ns) {
		pthread_mutex_unlock(&p->lk);
		return AVP_FAILED;
	}
	struct sinfo s = p->s[index];
	pthread_mutex_unlock(&p->lk);
	uint8_t rec[104] = { 0 };
	put32(rec, 8, s.type);
	stream_details(&s, rec + 16, true);
	put64(rec, 96, s.dur_ms);
	memcpy((uint8_t *)info + 8, rec + 8, 96);   /* this_size left as the caller set it */
	return AVP_OK;
}

int sceAvPlayerEnableStream(struct player *p, uint32_t index)
{
	ARIEL_CALL("%p, %u", (void *)p, index);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	int r = AVP_FAILED;
	if (p->has_source && !p->closing && index < (uint32_t)p->ns && !started(p) &&
	    !p->starting) {
		if (p->s[index].type == TYPE_VIDEO)
			p->en_v = (int)index;
		else
			p->en_a = (int)index;
		r = AVP_OK;
	}
	pthread_mutex_unlock(&p->lk);
	return r;
}

int sceAvPlayerDisableStream(struct player *p, uint32_t index)
{
	ARIEL_CALL("%p, %u", (void *)p, index);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	int r = AVP_FAILED;
	if (p->has_source && !p->closing && index < (uint32_t)p->ns && !started(p) &&
	    !p->starting) {
#if AVPLAYER_STREAM_MUTATION != 2   /* control 2: OK with nothing disabled */
		if (p->en_v == (int)index)
			p->en_v = -1;
		if (p->en_a == (int)index)
			p->en_a = -1;
#endif
		r = AVP_OK;
	}
	pthread_mutex_unlock(&p->lk);
	return r;
}

int sceAvPlayerChangeStream(struct player *p, uint32_t from, uint32_t to)
{
	ARIEL_CALL("%p, %u, %u", (void *)p, from, to);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	int r = AVP_FAILED, stop = 0;
	if (p->has_source && !p->closing && p->state != S_FAILED && from < (uint32_t)p->ns && to < (uint32_t)p->ns &&
	    p->s[from].type == p->s[to].type) {
		int *en = p->s[from].type == TYPE_VIDEO ? &p->en_v : &p->en_a;
		if (*en == (int)from) {
			if (from == to)
				r = AVP_OK;
			else if (p->starting)
				r = AVP_FAILED;
			else if (!started(p))
				*en = (int)to, r = AVP_OK;
			else
				stop = 1;
		}
	}
	pthread_mutex_unlock(&p->lk);
	if (stop) {
		ariel_stop("libSceAvPlayer: ChangeStream while playing (switching decoders during playback is not "
			   "done yet)\n");
		return AVP_NOT_SUPPORTED;
	}
	return r;
}

/* opens the decoders and asks the title for the buffers (api held, lk not, the worker idle) */
static int open_playback(struct player *p, int en_v, int en_a)
{
	int r = AVP_NOT_SUPPORTED;
	if (en_v >= 0) {
		AVStream *st = p->fmt->streams[p->s[en_v].fmt_index];
		const AVCodec *c = avcodec_find_decoder(st->codecpar->codec_id);
		if (!c) {
			printf("[avplayer] player %p: no decoder for the video codec %s\n", (void *)p,
			       avcodec_get_name(st->codecpar->codec_id));
			return AVP_NOT_SUPPORTED;
		}
		p->vdec = avcodec_alloc_context3(c);
		if (!p->vdec || avcodec_parameters_to_context(p->vdec, st->codecpar) < 0)
			return AVP_NOT_SUPPORTED;
		p->vdec->pkt_timebase = st->time_base;
		p->vdec->thread_count = 0;
		if (avcodec_open2(p->vdec, c, NULL) < 0)
			return AVP_NOT_SUPPORTED;
		if (!p->s[en_v].w || !p->s[en_v].h)
			return AVP_NOT_SUPPORTED;
		p->pitch = align_up(p->s[en_v].w, 256);
		p->h16 = align_up(p->s[en_v].h, 16);
		p->vbsize = (size_t)p->pitch * p->h16 * 3 / 2;
	}
	if (en_a >= 0) {
		AVStream *st = p->fmt->streams[p->s[en_a].fmt_index];
		const AVCodec *c = avcodec_find_decoder(st->codecpar->codec_id);
		if (!c) {
			printf("[avplayer] player %p: no decoder for the audio codec %s\n", (void *)p,
			       avcodec_get_name(st->codecpar->codec_id));
			return AVP_NOT_SUPPORTED;
		}
		p->adec = avcodec_alloc_context3(c);
		if (!p->adec || avcodec_parameters_to_context(p->adec, st->codecpar) < 0)
			return AVP_NOT_SUPPORTED;
		p->adec->pkt_timebase = st->time_base;
		if (avcodec_open2(p->adec, c, NULL) < 0)
			return AVP_NOT_SUPPORTED;
		int ch = p->adec->ch_layout.nb_channels;
		if (ch <= 0 || ch > 0xffff || p->adec->sample_rate <= 0)
			return AVP_NOT_SUPPORTED;
		if (swr_alloc_set_opts2(&p->swr, &p->adec->ch_layout, AV_SAMPLE_FMT_S16, p->adec->sample_rate,
					&p->adec->ch_layout, p->adec->sample_fmt, p->adec->sample_rate, 0, NULL) < 0 ||
		    swr_init(p->swr) < 0) {
			printf("[avplayer] player %p: the audio's channel layout cannot be delivered\n", (void *)p);
			return AVP_NOT_SUPPORTED;
		}
		p->swr_fmt = p->adec->sample_fmt;
		p->ach = (uint16_t)ch;
		p->arate = (uint32_t)p->adec->sample_rate;
		p->chunk_bytes = (size_t)CHUNK_SAMPLES * ch * 2;
	}
	p->frm = av_frame_alloc();
	if (!p->frm)
		return AVP_NO_MEMORY;
	r = AVP_NO_MEMORY;
	if (en_v >= 0) {
		int n = p->want_bufs > 0 ? p->want_bufs : 4;
		if (n < MIN_VBUFS)
			n = MIN_VBUFS;
		p->vb = calloc((size_t)n, sizeof *p->vb);
		if (!p->vb)
			return r;
		p->nvb = n;
		for (int i = 0; i < n; i++)
			if (!(p->vb[i].mem = p->talloc(p->mobj, 256, (uint32_t)p->vbsize))) {
				printf("[avplayer] player %p: allocate_texture refused %zu bytes\n", (void *)p, p->vbsize);
				return r;
			}
	}
	if (en_a >= 0) {
		p->abase = p->alloc(p->mobj, 64, (uint32_t)(p->chunk_bytes * AUDIO_CHUNKS));
		if (!p->abase) {
			printf("[avplayer] player %p: allocate refused the audio chunks\n", (void *)p);
			return r;
		}
	}
	return AVP_OK;
}

static int start_play(struct player *p)
{
	struct garbage g;
	memset(&g, 0, sizeof g);
	pthread_mutex_lock(&p->api);
	pthread_mutex_lock(&p->lk);
	if (!p->has_source || p->closing) {
		pthread_mutex_unlock(&p->lk);
		pthread_mutex_unlock(&p->api);
		return AVP_FAILED;
	}
	if (started(p))
		stop_locked(p, &g, 1);
	wait_idle(p);
	int en_v = p->en_v, en_a = p->en_a;
	if (en_v < 0 && en_a < 0) {
		p->state = S_FAILED;
		pthread_mutex_unlock(&p->lk);
		free_garbage(p, &g);
		pthread_mutex_unlock(&p->api);
		return AVP_FAILED;
	}
	if (p->state == S_FAILED || p->state == S_READY)
		p->state = S_STOPPED;   /* not decoding while the playback is set up */
	p->starting = 1;        /* Enable / Disable / ChangeStream refused until the setup ends */
	pthread_mutex_unlock(&p->lk);
	free_garbage(p, &g);
	int r = open_playback(p, en_v, en_a);
	pthread_mutex_lock(&p->lk);
	p->starting = 0;
	if (r) {
		take_playback(p, &g);
		p->state = S_FAILED;
		pthread_mutex_unlock(&p->lk);
		free_garbage(p, &g);
		pthread_mutex_unlock(&p->api);
		printf("[avplayer] player %p: Start failed (%#x)\n", (void *)p, (unsigned)r);
		return r;
	}
	for (int i = 0; i < AUDIO_CHUNKS; i++)
		p->ac[i].st = VB_FREE;
	p->aout = -1;
	p->seq = p->shown_count = p->frames_out = 0;
	p->pass = p->last_out_pass = 0;
	p->pass_offset = 0, p->pass_min = INT64_MAX, p->pass_max_end = INT64_MIN;
	p->shown_any = 0, p->last_shown_end = 0;
	p->anchored = 0;
	p->decode_done = 0;
	p->discard_before = INT64_MIN;
	int64_t from = p->start_pos_ms;
	p->seek_req = from;
#if AVPLAYER_PLAY_MUTATION != 2   /* control 2: the start position kept for every later Start */
	p->start_pos_ms = 0;            /* spec 6: 0, or the JumpToTime given before this Start */
#endif
	p->seek_warn = 0;
	p->state = S_PLAYING;
	ev_push(p, EV_PLAY, 0);
	pthread_mutex_unlock(&p->lk);
	pthread_mutex_unlock(&p->api);
	printf("[avplayer] player %p: playing from %lld ms, video stream %d (%d buffers of %zu bytes), audio stream "
	       "%d\n", (void *)p, (long long)from, en_v, p->nvb, p->vbsize, en_a);
	return AVP_OK;
}

int sceAvPlayerStart(struct player *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AVP_INVALID;
	return start_play(p);
}

int sceAvPlayerStop(struct player *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AVP_INVALID;
	struct garbage g;
	pthread_mutex_lock(&p->api);
	pthread_mutex_lock(&p->lk);
	int ok = p->has_source && !p->closing &&
		 (started(p) || p->state == S_FAILED);
	if (ok)
		stop_locked(p, &g, 1);
	pthread_mutex_unlock(&p->lk);
	if (ok)
		free_garbage(p, &g);
	pthread_mutex_unlock(&p->api);
	return ok ? AVP_OK : AVP_FAILED;
}

int sceAvPlayerPause(struct player *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->api);   /* its event after this call returns (spec 8) */
	pthread_mutex_lock(&p->lk);
	int r = AVP_FAILED;
	if (p->state == S_ENDED) {
		r = AVP_OK;
	} else if (p->state == S_PLAYING && !p->closing) {
		p->pause_t = now_us();
		p->state = S_PAUSED;
		ev_push(p, EV_PAUSE, 0);
		r = AVP_OK;
	}
	pthread_mutex_unlock(&p->lk);
	pthread_mutex_unlock(&p->api);
	return r;
}

int sceAvPlayerResume(struct player *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->api);   /* its event after this call returns (spec 8) */
	pthread_mutex_lock(&p->lk);
	int r = AVP_FAILED;
	if (p->state == S_PAUSED && !p->closing) {
		if (p->anchored)
			p->anchor_t += now_us() - p->pause_t;
		p->state = S_PLAYING;
		ev_push(p, EV_PLAY, 0);
		r = AVP_OK;
	}
	pthread_mutex_unlock(&p->lk);
	pthread_mutex_unlock(&p->api);
	return r;
}

int sceAvPlayerJumpToTime(struct player *p, uint64_t ms)
{
	ARIEL_CALL("%p, %llu", (void *)p, (unsigned long long)ms);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->api);
	pthread_mutex_lock(&p->lk);
	int r = AVP_FAILED;
	if (ms > INT64_MAX / 1000)
		ms = INT64_MAX / 1000;
	if (p->closing) {
	} else if (p->state == S_READY) {
		p->start_pos_ms = (int64_t)ms;
		r = AVP_OK;
	} else if (p->state == S_PLAYING || p->state == S_PAUSED) {
		wait_idle(p);
		for (int i = 0; i < p->nvb; i++)
			if (p->vb[i].st == VB_READY)
				p->vb[i].st = VB_FREE;
		for (int i = 0; i < AUDIO_CHUNKS; i++)
			if (p->ac[i].st == VB_READY)
				p->ac[i].st = VB_FREE;
		p->seek_req = (int64_t)ms;
		p->seek_warn = 1;
		p->anchored = 0;
		p->decode_done = 0;
		p->pass_offset = 0, p->pass_min = INT64_MAX, p->pass_max_end = INT64_MIN;
		pthread_cond_broadcast(&p->cv);
		r = AVP_OK;
	}
	pthread_mutex_unlock(&p->lk);
	pthread_mutex_unlock(&p->api);
	return r;
}

int sceAvPlayerSetLooping(struct player *p, bool loop)
{
	ARIEL_CALL("%p, %d", (void *)p, (int)loop);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	p->looping = loop;
	pthread_mutex_unlock(&p->lk);
	return AVP_OK;
}

/* The speed is in percent, 100 the normal one (vita-headers' SceAvPlayerTrickSpeeds). The player never
 * leaves the normal speed, so asking for it changes nothing; any other stops the run by name. */
int sceAvPlayerSetTrickSpeed(struct player *p, int32_t speed)
{
	ARIEL_CALL("%p, %d", (void *)p, speed);
	if (!p)
		return AVP_INVALID;
#if AVPLAYER_SPEED_MUTATION != 1   /* control: every speed answered OK with nothing done */
	if (speed != 100) {
		char why[128];
		snprintf(why, sizeof why, "libSceAvPlayer: SetTrickSpeed %d (only 100, the normal speed, is done; no fast "
			 "forward or rewind yet)\n", speed);
		ariel_stop(why);
		return AVP_NOT_SUPPORTED;
	}
#endif
	return AVP_OK;
}

int sceAvPlayerSetAvSyncMode(struct player *p, uint32_t mode)
{
	ARIEL_CALL("%p, %u", (void *)p, mode);
	if (!p || mode > 1)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	p->sync_none = mode == 1;
	pthread_mutex_unlock(&p->lk);
	return AVP_OK;
}

int sceAvPlayerSetAvailableBandwidth(struct player *p, uint32_t start, uint32_t min, uint32_t max)
{
	ARIEL_CALL("%p, %u, %u, %u", (void *)p, start, min, max);
	if (!p)
		return AVP_INVALID;
	pthread_mutex_lock(&p->lk);
	int r = p->has_source ? AVP_FAILED : AVP_OK;
	pthread_mutex_unlock(&p->lk);
	return r;
}

int sceAvPlayerIsActive(struct player *p)
{
	ARIEL_CALL_HOT("%p", (void *)p);
	if (!p)
		return 0;
	pthread_mutex_lock(&p->lk);
	check_end(p);
	int r = p->has_source && !p->closing &&
		(p->state == S_READY || p->state == S_PLAYING || p->state == S_PAUSED);
	pthread_mutex_unlock(&p->lk);
	return r;
}

int sceAvPlayerGetVideoDataEx(struct player *p, void *info)
{
	ARIEL_CALL_HOT("%p, %p", (void *)p, info);
	if (!p || !info)
		return 0;
	pthread_mutex_lock(&p->lk);
	if (p->closing || p->state != S_PLAYING || p->en_v < 0 || !p->vb) {
		pthread_mutex_unlock(&p->lk);
		return 0;
	}
	int h = oldest_vb(p, 0);
	if (h >= 0 && !p->sync_none) {
		int64_t c = clock_now(p);
		if (p->vb[h].pt > c)
			h = -1;
		else
			drop_late_video(p), h = oldest_vb(p, 0);
	}
	if (h < 0) {
		check_end(p);
		pthread_mutex_unlock(&p->lk);
		return 0;
	}
	struct vbuf *b = &p->vb[h];
	b->st = VB_SHOWN;
	b->shown = ++p->shown_count;
	int nshown = 0;
	for (int i = 0; i < p->nvb; i++)
		nshown += p->vb[i].st == VB_SHOWN;
	while (nshown > KEEP_SHOWN) {   /* the oldest shown frame goes back to the decoder */
		int o = -1;
		for (int i = 0; i < p->nvb; i++)
			if (p->vb[i].st == VB_SHOWN && (o < 0 || p->vb[i].shown < p->vb[o].shown))
				o = i;
		p->vb[o].st = VB_FREE;
		nshown--;
	}
	p->shown_any = 1;
	p->last_shown_end = b->pt + b->dur;
	p->frames_out++;
	if (b->pass > p->last_out_pass) {
		p->last_out_pass = b->pass;
		ev_push(p, EV_WARNING, WARN_LOOPING_BACK);
	}
	const struct sinfo *s = &p->s[p->en_v];
	uint32_t h16f = align_up(b->fh, 16);
	uint8_t rec[104] = { 0 };
	uint8_t *d = rec + 24;
	memcpy(rec, &b->mem, 8);
	put64(rec, 16, (uint64_t)(b->raw > 0 ? b->raw / 1000 : 0));
	put32(d, 0, align_up(b->fw, 16));
	put32(d, 4, h16f);
	memcpy(d + 8, &b->sar, 4);
	memcpy(d + 12, s->lang, 4);
	put32(d, 20, b->cl);
	put32(d, 24, b->cr + p->pitch - b->fw);
	put32(d, 28, b->ct);
	put32(d, 32, b->cb + h16f - b->fh);
	put32(d, 36, p->pitch);
	d[40] = 8, d[41] = 8, d[42] = (uint8_t)b->full;
	memcpy(d + 48, &s->fps, 8);
	pthread_cond_broadcast(&p->cv);
	pthread_mutex_unlock(&p->lk);
	memcpy(info, rec, sizeof rec);
	return 1;
}

int sceAvPlayerGetAudioData(struct player *p, void *info)
{
	ARIEL_CALL_HOT("%p, %p", (void *)p, info);
	if (!p || !info)
		return 0;
	pthread_mutex_lock(&p->lk);
	if (p->aout >= 0 && p->abase) {   /* the chunk handed out last time is free again */
		p->ac[p->aout].st = VB_FREE;
		p->aout = -1;
		pthread_cond_broadcast(&p->cv);
	}
	if (p->closing || p->state != S_PLAYING || p->en_a < 0 || !p->abase) {
		pthread_mutex_unlock(&p->lk);
		return 0;
	}
	int c = oldest_chunk(p);
	if (c < 0) {
		check_end(p);
		pthread_mutex_unlock(&p->lk);
		return 0;
	}
	struct achunk *a = &p->ac[c];
	a->st = VB_SHOWN;
	p->aout = c;
	if (p->en_v < 0 && a->pass > p->last_out_pass) {
		p->last_out_pass = a->pass;
		ev_push(p, EV_WARNING, WARN_LOOPING_BACK);
	}
	uint8_t rec[40] = { 0 };
	uint8_t *data = p->abase + (size_t)c * p->chunk_bytes;
	memcpy(rec, &data, 8);
	put64(rec, 16, (uint64_t)(a->raw > 0 ? a->raw / 1000 : 0));
	put16(rec, 24, p->ach);
	put32(rec, 28, p->arate);
	put32(rec, 32, a->samples * p->ach * 2);
	memcpy(rec + 36, p->s[p->en_a].lang, 4);
	pthread_mutex_unlock(&p->lk);
	memcpy(info, rec, sizeof rec);
	return 1;
}

int sceAvPlayerClose(struct player *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AVP_INVALID;
	struct garbage g;
	pthread_mutex_lock(&p->api);
	pthread_mutex_lock(&p->lk);
	if (p->closing) {
		pthread_mutex_unlock(&p->lk);
		pthread_mutex_unlock(&p->api);
		return AVP_FAILED;
	}
	p->closing = 1;
	wait_idle(p);
	take_playback(p, &g);
	p->state = S_NOSRC;
	p->ev_n = 0;
	uint64_t frames = p->frames_out;
	pthread_mutex_unlock(&p->lk);
	free_garbage(p, &g);
	close_source(p);
	p->has_source = 0;
	pthread_mutex_unlock(&p->api);
	printf("[avplayer] player %p closed: %llu video frames handed out\n", (void *)p, (unsigned long long)frames);
	pthread_mutex_lock(&p->lk);
	if (p->worker_tid == my_tid()) {   /* from inside the event callback: the worker frees the player */
		p->self_free = 1;
		pthread_mutex_unlock(&p->lk);
		return AVP_OK;
	}
	p->quit = 1;
	pthread_cond_broadcast(&p->cv);
	pthread_mutex_unlock(&p->lk);
	scePthreadJoin(p->thread, NULL);
	destroy(p);
	return AVP_OK;
}
