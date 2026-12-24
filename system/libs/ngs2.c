// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNgs2, the PS5's software sound mixer (research/libSceNgs2-spec.md,
 * sdk/PROPOSAL-ngs2.md, option A): the system, its racks and voices, every parameter and command
 * decoded, the voice state machine and its events, the sampler voices consuming their waveform
 * blocks at the rate the console would (position by sample rate and pitch, block ends, repeats,
 * callbacks, the voice ending when its data runs out). SystemRender mixes one grain of every voice
 * through its ports, the submixers, the reverberator and the mastering voices into the title's
 * buffers, in the buffer's sample type; a buffer no mastering voice adds into receives silence.
 *
 * The rule (approved with option A, "no instruction swallowed"): every VoiceControl parameter and
 * every VoiceRunCommands command falls in one of three classes, listed per id in the spec:
 * applied; declared (known, not modelled yet: filter, peak meter, port delay, the Geom
 * attributes; kept, logged once per id with the rack and the caller); stop (an unknown id, a wrong
 * size, a custom module Ariel does not model: ariel_stop naming the id, the size and the caller).
 * A value whose console answer no source gives stops the run too. Custom racks (amended 2026-11-09,
 * title B builds one): the base rack plus its module list; the filter module is modelled with its
 * parameters declared, every other module stops the run.
 *
 * The model: Ngs2 is a library inside the title's process. The title gives each system and rack
 * its memory (the *QueryBufferSize sizes); Ariel keeps the system, the rack and its voices in that
 * memory, as Kyty does (Audio.cpp:1618, rack + voices in the title's buffer) and as the console's
 * library lives in the title's address space. The title renders on its own threads and sends the
 * buffers to an audio port itself.
 *
 * Sources (no code copied): the system and rack option rules, the sampler's block consumption,
 * VoiceControl and its parameters, RunCommands, GetState, SystemRender with the default channel map
 * and the mastering stage, and the two Geom calls follow the clean-room specification
 * research/clean-room/av-audio.md (2026-12-21: each fact with its source and evidence rank, the
 * decisions of that day; the channel map's levels from ITU-R BS.775-3 and ATSC A/52). The
 * structures, ids and error codes kept from the earlier step cite AnyPS5 6c1efc7
 * core/libs/prx/libSceNgs2.native (include/Ngs2Types.hpp) and Kyty 4733b7e
 * source/emulator/src/Audio.cpp:1809-1893 for the state machine. Neither is the console; the
 * console's code is not read.
 *
 * NGS2_MUTATION (test builds only, system/Makefile): 0 in every real build. Each value breaks one
 * rule, and test_ngs2 must see it: 1 the back pair of 7.1 dropped into 5.1; 2 the mastering LFE gain
 * ignored; 3 a volume past the ports before other commands answered instead of a stop; 4 a patch
 * cycle not stopped; 5 the exit loop does nothing; 6 the VAG history reset at every block; 7 every
 * 0x4001xxxx id taken as the sampler's; 8 a voice patched to itself skipped; 9 a playing mixer
 * counted as sounding with no source; 10 a refused volume batch applied in part; 11 a batch goes on
 * after a non-zero answer; 12 a custom rack with fewer buffers than inputs taken; 13 a gain change
 * not finished by a silent grain; 14 a volume past the ports in the skipped rest of a batch let by;
 * 15 a command count no memory can hold not stopped.
 */
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_trace.h"
#include "process.h"

#ifndef NGS2_MUTATION
#define NGS2_MUTATION 0
#endif

/* error codes, Ngs2Types.hpp:9-58 */
#define NGS2_OK                          0
#define NGS2_ERR_INVALID_OUT_ADDRESS     ((int)0x804A8010)
#define NGS2_ERR_INVALID_OUT_SIZE        ((int)0x804A8011)
#define NGS2_ERR_INVALID_OPTION_SIZE     ((int)0x804A8013)
#define NGS2_ERR_INVALID_BUFFER_INFO     ((int)0x804A8020)
#define NGS2_ERR_INVALID_WAVEFORM_TYPE   ((int)0x804A8050)
#define NGS2_ERR_INVALID_SAMPLE_RATE     ((int)0x804A8051)
#define NGS2_ERR_INVALID_NUM_CHANNELS    ((int)0x804A8052)
#define NGS2_ERR_INVALID_NUM_BLOCKS      ((int)0x804A8053)
#define NGS2_ERR_FULL_WAVEFORM_BLOCKS    ((int)0x804A8054)
#define NGS2_ERR_INVALID_PEAK_BLOCKS     ((int)0x804A8092)
#define NGS2_ERR_INVALID_SYSTEM_HANDLE   ((int)0x804A8201)
#define NGS2_ERR_INVALID_RACK_HANDLE     ((int)0x804A8202)
#define NGS2_ERR_INVALID_VOICE_HANDLE    ((int)0x804A8203)
#define NGS2_ERR_INVALID_RENDER_BUFFER   ((int)0x804A8251)
#define NGS2_ERR_INVALID_VOICE_INDEX     ((int)0x804A8305)
#define NGS2_ERR_INVALID_NUM_RENDER_BUF  ((int)0x804A830B)
#define NGS2_ERR_INVALID_NUM_GRAIN       ((int)0x804A8310)
#define NGS2_ERR_INVALID_MAX_GRAIN       ((int)0x804A8311)
#define NGS2_ERR_INVALID_VOICE_ACCESS    ((int)0x804A8351)
#define NGS2_ERR_INVALID_OUTPUT_INDEX    ((int)0x804A8357)
#define NGS2_ERR_NULL_PARAM_LIST         ((int)0x804A8360)
#define NGS2_ERR_INVALID_GEOM_LISTENER   ((int)0x804A8461)
#define NGS2_ERR_INVALID_GEOM_FLAG       ((int)0x804A8463)

/* racks, Ngs2Types.hpp:60-66 */
#define RACK_SAMPLER    0x1000u
#define RACK_SUBMIXER   0x2000u
#define RACK_REVERB     0x2001u
#define RACK_MASTERING  0x3000u
#define RACK_CSAMPLER   0x4001u
#define RACK_CSUBMIXER  0x4002u
#define RACK_CMASTERING 0x4003u
#define IS_CUSTOM(id)   ((id) >= RACK_CSAMPLER && (id) <= RACK_CMASTERING)

/* custom rack modules (Ngs2Types.hpp:129-144) and their parameter ids, 0x40000000 | module << 8 |
 * slot (Ngs2Types.hpp:121-127, Voice.cpp:1105-1109) */
#define CUSTOM_MAX_MODULES  24u
#define CUSTOM_MAX_PORTS    16u
#define CUSTOM_MAX_BUFFERS  4u
#define MOD_FILTER          0x13u
#define CP_MODULE_BASE      0x40000000u
#define P_CS_SETUP          0x40010000u
#define P_CS_BLOCKS         0x40010001u
#define P_CS_EXIT_LOOP      0x40010004u
#define P_CS_PITCH          0x40010005u
#define P_CSM_SETUP         0x40020000u
#define P_CM_SETUP          0x40030000u
#define P_CM_GAIN           0x40030004u
#define P_CM_OUTPUT         0x40030005u
#define NGS2_ERR_INVALID_PARAM_ID      ((int)0x804A835A)
#define NGS2_ERR_INVALID_BUFFER_INDEX  ((int)0x804A8306)
#define NGS2_ERR_INVALID_NUM_BUFFERS   ((int)0x804A830B)

/* waveform types, Ngs2Types.hpp:68-77 */
#define WAVE_PCM_U8     0x11u
#define WAVE_PCM_I16L   0x12u
#define WAVE_PCM_I16B   0x13u
#define WAVE_PCM_I24L   0x14u
#define WAVE_PCM_I32L   0x16u
#define WAVE_PCM_F32L   0x18u
#define WAVE_PCM_F32B   0x19u
#define WAVE_PCM_F64L   0x1au
#define WAVE_VAG        0x1cu
#define WAVE_ATRAC9     0x40u

/* events and state flags, Ngs2Types.hpp:79-90 */
#define EV_PLAY      1u
#define EV_STOP      2u
#define EV_STOP_IMM  4u
#define EV_KILL      8u
#define EV_PAUSE     16u
#define EV_RESUME    32u
#define SF_INUSE     1u
#define SF_PLAYING   2u
#define SF_PAUSED    4u
#define SF_STOPPED   8u
#define SF_EMPTY     0x20u
/* the play states, as the state flags each one publishes (Ngs2Internal.hpp:27-32) */
#define ST_EMPTY     0u
#define ST_PLAYING   (SF_INUSE | SF_PLAYING)
#define ST_PAUSED    (SF_INUSE | SF_PAUSED)
#define ST_STOPPED   (SF_INUSE | SF_PLAYING | SF_STOPPED)

/* parameter ids, Ngs2Types.hpp:92-112 */
#define P_MATRIX_LEVELS   0x0001u
#define P_PORT_VOLUME     0x0002u
#define P_PORT_MATRIX     0x0003u
#define P_PORT_DELAY      0x0004u
#define P_PATCH           0x0005u
#define P_EVENT           0x0006u
#define P_CALLBACK        0x0007u
#define P_S_SETUP         0x10000000u
#define P_S_BLOCKS        0x10000001u
#define P_S_EXIT_LOOP     0x10000004u
#define P_S_PITCH         0x10000005u
#define P_S_PEAK_METER    0x10000009u
#define P_S_FILTER        0x1000000au
#define P_SM_SETUP        0x20000000u
#define P_SM_USER_FX      0x20000004u
#define P_SM_PEAK_METER   0x20000005u
#define P_RV_SETUP        0x20010000u
#define P_RV_I3DL2        0x20010001u
#define P_M_SETUP         0x30000000u
#define P_M_GAIN          0x30000004u
#define P_M_OUTPUT        0x30000005u

/* waveform block flags and callback flags, Ngs2Types.hpp:146-152 */
#define BF_CONTINUE  1u
#define BF_APPEND    2u
#define BF_RESET     4u
#define BF_SILENCE   0x10u
#define CB_BLOCK_END     1u
#define CB_BLOCK_REPEAT  2u

/* command ids and value types, AnyPS5 Voice.cpp:15-28 (the command id's top byte is the index) */
#define C_EVENT          2u
#define C_MATRIX_LEVELS  5u
#define C_PORT_VOLUME    6u
#define C_PORT_MATRIX    7u
#define CT_FLOAT         1u
#define CT_INT           3u
#define CT_FLOAT_ARRAY   0x11u

/* the module's accept / refuse limits: research/clean-room/av-audio.md 3.1 to 3.4, their ranks in its
 * table of values (the matrix level's rank 4e, from a PS4; the pitch's 6) */
#define NGS2_MAX_CHANNELS   8u
#define MIN_GRAIN           64u
#define MAX_GRAIN           2048u
#define MAX_VOICE_CHANNELS  37u
#define MAX_BLOCKS          32u
#define MAX_PORT_VOLUME     32.0f
#define MAX_MATRIX_LEVEL    4.0f
#define MAX_MASTER_GAIN     32.0f
#define MAX_PITCH           4.0f
#define VAG_FRAME_SAMPLES   28u     /* the public VAG format: av-audio.md 3.6 */
#define VAG_FRAME_BYTES     16u

/* Ariel's own bounds (what it keeps per rack and process), not the console's */
#define NGS2_SYSTEMS        8
#define NGS2_RACKS          128
#define NGS2_MAX_PORTS      32u
#define NGS2_MAX_MATRICES   32u
#define NGS2_MATRIX_LEVELS  (NGS2_MAX_CHANNELS * NGS2_MAX_CHANNELS)
#define NGS2_MAX_VOICES     4096u
#define NGS2_LOG_RENDERS    1024u   /* the line with the counts, about every 5 s at 48 kHz / 256 */
#define NGS2_LOG_SETUPS     64u     /* sampler setups logged one by one, then counted */
#define NGS2_CALLBACKS      2048u   /* block callbacks queued in one render */

#define MAGIC_SYSTEM  0x5359534eu   /* "NSYS" */
#define MAGIC_RACK    0x4b43524eu   /* "NRCK" */

/* ---- the title's structures (Ngs2Types.hpp:156-779; sizes asserted there) ---- */
struct ngs2_buffer_info {
	void *host_buffer;
	size_t host_buffer_size;
	uintptr_t reserved[5];
	uintptr_t user_data;
};
struct ngs2_system_option {
	size_t size;
	char name[64];
	uintptr_t job_scheduler_options[4];
	uint32_t flags, max_grain_samples, num_grain_samples, sample_rate, max_voice_channels;
	uint32_t reserved[5];
};
struct ngs2_rack_option {
	size_t size;
	char name[64];
	uint32_t flags, max_grain_samples, max_voices, max_input_delay_blocks, max_matrices, max_ports;
	uint32_t max_voice_channels, max_output_channels;
	uint32_t reserved[18];
};
struct ngs2_sampler_rack_option {
	struct ngs2_rack_option rack;
	uint32_t max_channel_works, max_codec_caches, max_waveform_blocks, max_envelope_points;
	uint32_t max_filters, max_atrac9_decoders, max_atrac9_channel_works, max_ajm_atrac9_decoders;
	uint32_t num_peak_meter_blocks;
};
struct ngs2_submixer_rack_option {
	struct ngs2_rack_option rack;
	uint32_t max_channels, max_envelope_points, max_filters, max_inputs, num_peak_meter_blocks;
};
struct ngs2_mastering_rack_option {
	struct ngs2_rack_option rack;
	uint32_t max_channels, num_peak_meter_blocks;
};
struct ngs2_reverb_rack_option {
	struct ngs2_rack_option rack;
	uint32_t max_channels, reverb_size;
};
_Static_assert(sizeof(struct ngs2_buffer_info) == 64, "Ngs2ContextBufferInfo");
_Static_assert(sizeof(struct ngs2_system_option) == 144, "Ngs2SystemOption");
_Static_assert(sizeof(struct ngs2_rack_option) == 176, "Ngs2RackOption");

struct ngs2_param {              /* Ngs2VoiceParamHeader: next is a byte offset, 0 ends the list */
	uint16_t size;
	int16_t next;
	uint32_t id;
};
struct p_matrix_levels { struct ngs2_param h; uint32_t matrix_id, num_levels; const float *levels; };
struct p_port_volume   { struct ngs2_param h; uint32_t port; float level; };
struct p_port_matrix   { struct ngs2_param h; uint32_t port; int32_t matrix_id; };
struct p_port_delay    { struct ngs2_param h; uint32_t port, num_samples; };
struct p_patch         { struct ngs2_param h; uint32_t port, dest_input_id; uintptr_t dest_handle; };
struct p_event         { struct ngs2_param h; uint32_t event_id; };
struct ngs2_callback_info {
	uintptr_t callback_data;
	uintptr_t voice_handle;
	uint32_t flag, reserved;
	uintptr_t user_data;
	const void *block_data;
	uint32_t block_size, num_repeated, attributes, reserved2;
};
_Static_assert(sizeof(struct ngs2_callback_info) == 56, "Ngs2VoiceCallbackInfo");
typedef void (*ngs2_callback_fn)(const struct ngs2_callback_info *);
struct p_callback      { struct ngs2_param h; ngs2_callback_fn callback; uintptr_t callback_data; uint32_t flags, reserved; };
struct ngs2_waveform_format {
	uint32_t waveform_type, num_channels, sample_rate, config_data, frame_offset, frame_margin;
};
struct ngs2_waveform_block {
	uint64_t data_offset, data_size;
	uint32_t num_repeats, num_skip_samples, num_samples, reserved;
	uintptr_t user_data;
};
_Static_assert(sizeof(struct ngs2_waveform_block) == 40, "Ngs2WaveformBlock");
struct p_sampler_setup { struct ngs2_param h; struct ngs2_waveform_format format; uint32_t channel_mask, reserved; };
_Static_assert(sizeof(struct p_sampler_setup) == 40, "Ngs2SamplerVoiceSetupParam");
struct p_blocks        { struct ngs2_param h; const void *data; uint32_t flags, num_blocks; const struct ngs2_waveform_block *blocks; };
struct p_pitch         { struct ngs2_param h; float ratio; uint32_t reserved; };
struct p_filter        { struct ngs2_param h; uint32_t index, location; uint64_t channel_mask; uint32_t type; float frequency, q, level; uint32_t reserved[3]; };
_Static_assert(sizeof(struct p_filter) == 56, "Ngs2SamplerVoiceFilterParam");
struct p_peak_meter    { struct ngs2_param h; uint32_t detect_type, reserved; };
struct p_mixer_setup   { struct ngs2_param h; uint32_t num_io_channels, flags; };   /* submixer and mastering */
struct p_user_fx       { struct ngs2_param h; void *handler; uintptr_t user_data0, user_data1, user_data2; };
_Static_assert(sizeof(struct p_user_fx) == 40, "Ngs2SubmixerVoiceUserFxParam");
struct p_reverb_setup  { struct ngs2_param h; uint32_t num_input_channels, num_output_channels, flags, reserved; };
_Static_assert(sizeof(struct p_reverb_setup) == 24, "Ngs2ReverbVoiceSetupParam");
struct p_reverb_i3dl2  { struct ngs2_param h; uint8_t i3dl2[88]; };
_Static_assert(sizeof(struct p_reverb_i3dl2) == 96, "Ngs2ReverbVoiceI3DL2Param");
/* the I3DL2 block inside it (Ngs2Types.hpp:613-630): the public I3DL2 set
 * (XAUDIO2FX_REVERB_I3DL2_PARAMETERS) with wet and dry as two gains and a reflection pattern */
struct i3dl2 {
	float wet, dry;
	int32_t room, room_hf;
	uint32_t reflection_pattern;
	float decay_time, decay_hf_ratio;
	int32_t reflections;
	float reflections_delay;
	int32_t reverb;
	float reverb_delay, diffusion, density, hf_reference;
	uint32_t reserved[8];
};
_Static_assert(sizeof(struct i3dl2) == 88, "Ngs2ReverbI3DL2Param");

/* a reverb voice's state, in the title's rack buffer (sdk/PROPOSAL-ngs2-reverb.md, option A: Ariel's
 * own I3DL2 reverberator; the sizes are for 48 kHz, the only system rate a reverb rack takes) */
#define RV_RING      14400u     /* 300 ms of mono input at 48 kHz (the console's reverb size 1) */
#define RV_TAPS      4u
#define RV_COMBS     8u
#define RV_COMB_MAX  2400u      /* the longest comb, 49.9 ms at density 100 */
#define RV_APS       4u
#define RV_AP_MAX    300u       /* the longest all-pass, 4.7 ms x 1.301 (channel 7) */
struct ngs2_reverb {
	struct i3dl2 p;              /* the values in force, clamped */
	bool dirty;                  /* new values: the coefficients are made at the next grain */
	float wet, dry, early_gain, late_gain, room_b, room_s, ap_gain;
	uint32_t tap_d[RV_TAPS], late_d, ring_pos;
	float tap_g[RV_TAPS];
	uint32_t comb_len[RV_COMBS], comb_pos[RV_COMBS];
	float comb_g[RV_COMBS], comb_b[RV_COMBS], comb_s[RV_COMBS], comb_norm[RV_COMBS];
	float density;               /* the density the comb lengths were made for, -1 none */
	uint32_t ap_len[NGS2_MAX_CHANNELS][RV_APS], ap_pos[NGS2_MAX_CHANNELS][RV_APS];
	float ring[RV_RING];
	float comb[RV_COMBS][RV_COMB_MAX];
	float ap[NGS2_MAX_CHANNELS][RV_APS][RV_AP_MAX];
};
struct p_master_gain   { struct ngs2_param h; float fbw_level, lfe_level; };
struct p_master_output { struct ngs2_param h; uint32_t output_id, reserved; };

struct ngs2_command {            /* Ngs2VoiceCommand */
	uint32_t id;
	uint8_t flags, type;
	uint16_t count;
	union { uint32_t u; int32_t i; float f; const float *levels; } value;
};
_Static_assert(sizeof(struct ngs2_command) == 16, "Ngs2VoiceCommand");

struct ngs2_render_buffer {      /* Ngs2RenderBufferInfo */
	void *buffer;
	size_t buffer_size;
	uint32_t waveform_type, num_channels;
};

struct ngs2_voice_state { uint32_t state_flags; int32_t error_code; };
struct ngs2_sampler_state {
	struct ngs2_voice_state voice;
	float envelope_height, peak_height;
	uint32_t reserved;
	uint64_t num_decoded_samples, decoded_data_size;
	uintptr_t user_data;
	const void *waveform_data;
};
_Static_assert(sizeof(struct ngs2_sampler_state) == 56, "Ngs2SamplerVoiceState");
struct ngs2_submixer_state { struct ngs2_voice_state voice; float envelope_height, peak_height, compressor_height; };
_Static_assert(sizeof(struct ngs2_submixer_state) == 20, "Ngs2SubmixerVoiceState");

/* ---- Ariel's state, kept in the title's buffers ---- */
struct ngs2_system {
	uint32_t magic, uid;
	char name[64];
	uint32_t flags, max_grain, grain, rate, max_voice_channels;
	uint32_t next_rack_uid;
	uint64_t renders, blocks_ended;
	struct ngs2_buffer_info buf;
	struct audio_trace trace[31];   /* ARIEL_AUDIO_TRACE, one per render buffer (audio_trace.h) */
};

struct ngs2_block {              /* one queued waveform block */
	const uint8_t *data;         /* NULL: a silence block */
	struct ngs2_waveform_block info;
	uint32_t submitted_repeats;  /* num_repeats as given, for a replay */
	uint32_t repeated;
	uint64_t cursor;             /* bytes consumed of data */
	uint32_t remaining;          /* frames left, skip included (bound at its start) */
	uint32_t pos;                /* frames read since its start, skip included */
	bool started;
};

struct ngs2_port {
	struct ngs2_voice *dest;
	uint32_t dest_input;
	float volume;
	int32_t matrix;
	uint32_t delay;              /* declared: kept, not applied */
};

struct ngs2_rack;
struct ngs2_voice {
	struct ngs2_rack *rack;
	uint32_t index;
	uint32_t state;              /* ST_* */
	uint32_t flags;              /* published state flags (at each render) */
	uint32_t channels, in_channels, rate, type;
	float pitch;
	uint64_t frac;               /* position between frames, 32-bit fraction */
	struct ngs2_block *queue;    /* rack->max_blocks entries */
	uint32_t nqueue;
	struct ngs2_block *saved;    /* the blocks given since the setup, replayed by a new PLAY */
	uint32_t nsaved;
	bool accepts;                /* the last block list carried CONTINUE */
	bool starved;
	uint64_t decoded_samples, decoded_bytes;
	const void *wave_data;
	uintptr_t wave_user;
	struct ngs2_port *ports;
	float *matrix;               /* max_matrices x NGS2_MATRIX_LEVELS */
	uint32_t *matrix_n;          /* levels set per matrix, 0 = the default map */
	float fbw, lfe;
	float fbw_now, lfe_now;      /* the mastering gains last applied: a change ramps from them */
	bool gain_given;             /* a gain parameter came since the setup (the first is not ramped) */
	uint32_t output_id;
	ngs2_callback_fn callback;
	uintptr_t callback_data;
	uint32_t callback_flags;
	uint32_t peak_mode;          /* declared */
	uint32_t filters_set;        /* declared: filter indexes given */
	/* step 2: the sampler's last two frames read (the linear interpolation runs between them) */
	float prev[NGS2_MAX_CHANNELS], last[NGS2_MAX_CHANNELS];
	/* VAG: each channel's two history samples, the decoded frame cached, where the last block ended */
	int32_t vag_h[NGS2_MAX_CHANNELS][2];
	int16_t vag_pcm[NGS2_MAX_CHANNELS][28];
	uint32_t vag_frame;          /* the frame index cached, UINT32_MAX none */
	const uint8_t *vag_next;
	/* one render's work */
	float *out;                  /* in_channels (or channels) x grain, planar */
	bool rendered, rendering, has;
	struct ngs2_reverb *rv;      /* a reverb voice's state, in the rack buffer */
};

struct ngs2_rack {
	uint32_t magic, rack_id, uid;
	struct ngs2_system *sys;
	char name[64];
	uint32_t max_voices, max_ports, max_matrices, max_blocks, max_channels, max_inputs, max_filters;
	uint32_t max_grain, peak_blocks;
	uint32_t num_buffers, num_modules, state_size;      /* custom racks */
	uint32_t module_id[CUSTOM_MAX_MODULES];
	uint64_t renders;
	struct ngs2_buffer_info buf;
	struct ngs2_voice *voices;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct ngs2_system *g_systems[NGS2_SYSTEMS];
static struct ngs2_rack *g_racks[NGS2_RACKS];
static uint32_t g_next_system_uid = 1;
static unsigned g_setups_logged;

static void lock(void) { pthread_mutex_lock(&g_lock); }
static void unlock(void) { pthread_mutex_unlock(&g_lock); }

/* the caller, as an offset in the executable when it is one */
static void where(const void *ra, char *out, size_t n)
{
	uintptr_t a = (uintptr_t)ra, base = (uintptr_t)g_ariel.exe_base;
	if (base && a >= base && a - base < (1ull << 32))
		snprintf(out, n, "eboot.bin+0x%lx", (unsigned long)(a - base));
	else
		snprintf(out, n, "%p", ra);
}

#define STOPF(ra, ...) \
	do { \
		char w_[48], m_[320]; \
		where((ra), w_, sizeof(w_)); \
		int n_ = snprintf(m_, sizeof(m_), __VA_ARGS__); \
		snprintf(m_ + n_, sizeof(m_) - (size_t)n_, " (caller %s)\n", w_); \
		ariel_stop(m_); \
	} while (0)

static const char *rack_name(uint32_t id)
{
	switch (id) {
	case RACK_SAMPLER: return "sampler";
	case RACK_SUBMIXER: return "submixer";
	case RACK_REVERB: return "reverb";
	case RACK_MASTERING: return "mastering";
	case 0x4001: return "custom sampler";
	case 0x4002: return "custom submixer";
	case 0x4003: return "custom mastering";
	default: return "unknown";
	}
}

/* declared ids: logged once per (rack, id) */
static uint64_t g_declared[64];
static void declare(const struct ngs2_voice *v, uint32_t id, const char *what, const void *ra)
{
	uint64_t key = (uint64_t)v->rack->rack_id << 32 | id;
	for (unsigned i = 0; i < 64; i++) {
		if (g_declared[i] == key)
			return;
		if (!g_declared[i]) {
			g_declared[i] = key;
			char w[48];
			where(ra, w, sizeof(w));
			printf("[ngs2] declared: param 0x%x (%s) on a %s rack voice %u from %s: kept, not "
			       "modelled yet (research/libSceNgs2-spec.md)\n", id, what,
			       rack_name(v->rack->rack_id), v->index, w);
			return;
		}
	}
}

/* ---- handles ---- */
static struct ngs2_system *find_system(uintptr_t h)
{
	for (int i = 0; i < NGS2_SYSTEMS; i++)
		if (g_systems[i] && (uintptr_t)g_systems[i] == h)
			return g_systems[i];
	return NULL;
}
static struct ngs2_rack *find_rack(uintptr_t h)
{
	for (int i = 0; i < NGS2_RACKS; i++)
		if (g_racks[i] && (uintptr_t)g_racks[i] == h)
			return g_racks[i];
	return NULL;
}
static struct ngs2_voice *find_voice(uintptr_t h)
{
	for (int i = 0; i < NGS2_RACKS; i++) {
		struct ngs2_rack *r = g_racks[i];
		if (!r)
			continue;
		uintptr_t a = (uintptr_t)r->voices, e = a + (uintptr_t)r->max_voices * sizeof(struct ngs2_voice);
		if (h >= a && h < e && (h - a) % sizeof(struct ngs2_voice) == 0)
			return (struct ngs2_voice *)h;
	}
	return NULL;
}

static bool is_sampler_rack(uint32_t id) { return id == RACK_SAMPLER || id == RACK_CSAMPLER; }
static bool is_mastering_rack(uint32_t id) { return id == RACK_MASTERING || id == RACK_CMASTERING; }
static bool is_sampler(const struct ngs2_voice *v) { return is_sampler_rack(v->rack->rack_id); }

/* bytes per sample of a PCM type (AnyPS5 Pcm.cpp:7-16, with the big-endian types of the same
 * width); 0 for a type that is not PCM */
static uint32_t pcm_bytes(uint32_t type)
{
	switch (type) {
	case WAVE_PCM_U8: return 1;
	case WAVE_PCM_I16L: case WAVE_PCM_I16B: return 2;
	case WAVE_PCM_I24L: return 3;
	case WAVE_PCM_I32L: case WAVE_PCM_F32L: case WAVE_PCM_F32B: return 4;
	case WAVE_PCM_F64L: return 8;
	default: return 0;
	}
}

/* bytes of data a block's frames take: PCM frames, or VAG frames of 28 samples per channel */
static uint64_t block_bytes(const struct ngs2_voice *v, uint64_t frames)
{
	if (v->type == WAVE_VAG)
		return (frames + VAG_FRAME_SAMPLES - 1) / VAG_FRAME_SAMPLES * VAG_FRAME_BYTES * v->channels;
	return frames * v->channels * pcm_bytes(v->type);
}

/* ---- System (research/clean-room/av-audio.md 3.1) ---- */

/* the system rates the module takes (the same ten in two sources) */
static const uint32_t k_system_rates[] = { 11025, 12000, 22050, 24000, 44100, 48000, 88200, 96000, 176400, 192000 };
#define SYS_DEFAULT_MAX_GRAIN    512u
#define SYS_DEFAULT_GRAIN        256u
#define SYS_DEFAULT_RATE         48000u
#define SYS_DEFAULT_VOICE_CH     8u
#define SYS_FLAGS_TAKEN          0x2u      /* the bit a title passes; the module does not check them */

/* a grain size: a whole number of 64-frame units between 64 and max */
static bool grain_in(uint32_t n, uint32_t max) { return n >= MIN_GRAIN && n <= max && n % MIN_GRAIN == 0; }

/* the system option (null = the defaults) into *o, or the module's code for the first field it
 * refuses (size, max grain, grain, rate, voice channels, in that order). What the module takes and
 * Ariel does not model stops: flags other than 0 or 0x2, any job scheduler option. */
static int check_system_option(const struct ngs2_system_option *in, struct ngs2_system_option *o, const void *ra)
{
	if (!in) {
		memset(o, 0, sizeof(*o));
		o->size = sizeof(*o);
		o->max_grain_samples = SYS_DEFAULT_MAX_GRAIN;
		o->num_grain_samples = SYS_DEFAULT_GRAIN;
		o->sample_rate = SYS_DEFAULT_RATE;
		o->max_voice_channels = SYS_DEFAULT_VOICE_CH;
		return NGS2_OK;
	}
	if (in->size != sizeof(struct ngs2_system_option))
		return NGS2_ERR_INVALID_OPTION_SIZE;
	if (!grain_in(in->max_grain_samples, MAX_GRAIN))
		return NGS2_ERR_INVALID_MAX_GRAIN;
	if (!grain_in(in->num_grain_samples, in->max_grain_samples))
		return NGS2_ERR_INVALID_NUM_GRAIN;
	bool rate_known = false;
	for (size_t i = 0; i < sizeof(k_system_rates) / sizeof(k_system_rates[0]); i++)
		rate_known |= in->sample_rate == k_system_rates[i];
	if (!rate_known)
		return NGS2_ERR_INVALID_SAMPLE_RATE;
	if (in->max_voice_channels < 1 || in->max_voice_channels > MAX_VOICE_CHANNELS)
		return NGS2_ERR_INVALID_NUM_CHANNELS;
	if (in->flags & ~SYS_FLAGS_TAKEN)
		STOPF(ra, "libSceNgs2: system option flags 0x%x (only 0x2 is known from a title)", in->flags);
	for (int j = 0; j < 4; j++)
		if (in->job_scheduler_options[j])
			STOPF(ra, "libSceNgs2: a system option with job scheduler options (the title's render jobs are "
			      "not modelled)");
	*o = *in;
	return NGS2_OK;
}

int sceNgs2SystemQueryBufferSize(const struct ngs2_system_option *option, struct ngs2_buffer_info *info)
{
	ARIEL_CALL("%p, %p", (const void *)option, (void *)info);
	const void *ra = __builtin_return_address(0);
	if (!info)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	memset(info, 0, offsetof(struct ngs2_buffer_info, user_data));
	struct ngs2_system_option o;
	int r = check_system_option(option, &o, ra);
	if (r)
		return r;
	info->host_buffer_size = sizeof(struct ngs2_system);
	return NGS2_OK;
}

int sceNgs2SystemCreate(const struct ngs2_system_option *option, const struct ngs2_buffer_info *info,
			uintptr_t *handle)
{
	ARIEL_CALL("%p, %p, %p", (const void *)option, (const void *)info, (void *)handle);
	const void *ra = __builtin_return_address(0);
	if (!info || !info->host_buffer)
		return NGS2_ERR_INVALID_BUFFER_INFO;
	if (!handle)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	struct ngs2_system_option o;
	int r = check_system_option(option, &o, ra);
	if (r)
		return r;
	if (info->host_buffer_size < sizeof(struct ngs2_system) || (uintptr_t)info->host_buffer % 8)
		STOPF(ra, "libSceNgs2: system buffer %p of %zu bytes (Ariel needs %zu, 8-aligned)",
		      info->host_buffer, info->host_buffer_size, sizeof(struct ngs2_system));
	lock();
	int slot = -1;
	for (int i = 0; i < NGS2_SYSTEMS; i++)
		if (!g_systems[i]) {
			slot = i;
			break;
		}
	if (slot < 0) {
		unlock();
		STOPF(ra, "libSceNgs2: more than %d systems", NGS2_SYSTEMS);
	}
	struct ngs2_system *s = info->host_buffer;
	memset(s, 0, sizeof(*s));
	s->magic = MAGIC_SYSTEM;
	s->uid = g_next_system_uid++;
	memcpy(s->name, o.name, sizeof(s->name));
	s->name[63] = 0;
	s->flags = o.flags;
	s->max_grain = o.max_grain_samples;
	s->grain = o.num_grain_samples;
	s->rate = o.sample_rate;
	s->max_voice_channels = o.max_voice_channels;
	s->next_rack_uid = 1;
	s->buf = *info;
	g_systems[slot] = s;
	*handle = (uintptr_t)s;
	unlock();
	printf("[ngs2] system %u \"%s\": grain %u (max %u), %u Hz, flags 0x%x, buffer %zu bytes\n",
	       s->uid, s->name, s->grain, s->max_grain, s->rate, s->flags, info->host_buffer_size);
	return NGS2_OK;
}

/* ---- Rack ---- */
struct rack_shape {
	uint32_t max_voices, max_ports, max_matrices, max_blocks, max_channels, max_inputs, max_filters;
	uint32_t max_grain, peak_blocks;
	uint32_t num_buffers, num_modules, state_size;
	uint32_t module_id[CUSTOM_MAX_MODULES];
	char name[64];
	uint32_t rack_id;
};

/* a custom rack's option (Ngs2Types.hpp:355-412: the common option, state size, buffers, modules,
 * 24 module slots of 40 bytes, 16 port slots of 8, then the rack's own words) */
struct custom_module { const uint32_t *option; uint32_t module_id, source, extra, dest, state_offset, state_size, r0, r1; };
_Static_assert(sizeof(struct custom_module) == 40, "Ngs2CustomRackModuleInfo");
struct custom_rack_option {
	struct ngs2_rack_option rack;
	uint32_t state_size, num_buffers, num_modules, reserved;
	struct custom_module module[CUSTOM_MAX_MODULES];
	struct { uint32_t source, reserved; } port[CUSTOM_MAX_PORTS];
};
_Static_assert(sizeof(struct custom_rack_option) == 1280, "Ngs2CustomRackOption");
struct custom_sampler_option {
	struct custom_rack_option custom;
	uint32_t max_channel_works, max_waveform_blocks, max_atrac9_decoders, max_atrac9_channel_works;
	uint32_t max_ajm_atrac9_decoders, max_codec_caches;
};
_Static_assert(sizeof(struct custom_sampler_option) == 1304, "Ngs2CustomSamplerRackOption");
struct custom_mixer_option {            /* custom submixer and custom mastering */
	struct custom_rack_option custom;
	uint32_t max_channels, max_inputs;
};
_Static_assert(sizeof(struct custom_mixer_option) == 1288, "Ngs2CustomSubmixerRackOption");

static size_t rack_option_size(uint32_t id)
{
	switch (id) {
	case RACK_SAMPLER: return sizeof(struct ngs2_sampler_rack_option);
	case RACK_SUBMIXER: return sizeof(struct ngs2_submixer_rack_option);
	case RACK_MASTERING: return sizeof(struct ngs2_mastering_rack_option);
	case RACK_REVERB: return sizeof(struct ngs2_reverb_rack_option);
	case RACK_CSAMPLER: return sizeof(struct custom_sampler_option);
	case RACK_CSUBMIXER: case RACK_CMASTERING: return sizeof(struct custom_mixer_option);
	default: return 0;
	}
}

static const char *module_name(uint32_t m)
{
	switch (m) {
	case 0x13: return "filter";
	case 0x15: return "gain";
	case 0x19: return "user effect";
	case 0x1b: return "reverb";
	case 0x1d: return "delay";
	case 0x1f: return "user effect 2";
	case 0x20: return "pitch shift";
	case 0x23: return "convolution";
	default: return "unknown";
	}
}

/* ---- the custom part of a rack option (research/clean-room/av-audio.md 3.2) ---- */

static bool module_in_buffers(const struct custom_module *m, uint32_t buffers)
{
	return m->source < buffers && m->extra < buffers && m->dest < buffers;
}

/* what a well-formed custom part asks for that Ariel does not model, in words; false = nothing. A
 * module's state is its size: an offset with no size holds none */
static bool custom_unmodelled(const struct custom_rack_option *o, char *what, size_t n)
{
	for (uint32_t i = 0; i < o->num_modules; i++) {
		const struct custom_module *m = &o->module[i];
		if (m->module_id == MOD_FILTER && !m->option && !m->state_size)
			continue;
		snprintf(what, n, "module %u, a %s (0x%x) with option %p and %u bytes of state (only a filter with "
			 "neither is modelled)", i, module_name(m->module_id), m->module_id, (const void *)m->option,
			 m->state_size);
		return true;
	}
	if (o->num_buffers != 1) {
		snprintf(what, n, "%u buffers (1 is modelled)", o->num_buffers);
		return true;
	}
	for (uint32_t i = 0; i < o->rack.max_ports; i++)
		if (o->port[i].source >= o->num_buffers) {
			snprintf(what, n, "port %u fed by buffer %u of %u", i, o->port[i].source, o->num_buffers);
			return true;
		}
	return false;
}

/* The custom part judged against the rack's inputs: the module's code for a buffer count or a
 * module's buffer it refuses, a stop for what Ariel does not model; then the module ids stay with
 * the shape for the module parameters. A custom mastering rack has no module slots here. */
static int custom_part(const struct custom_rack_option *o, struct rack_shape *s, const void *ra)
{
	uint32_t inputs = NGS2_MUTATION == 12 ? 0 : s->max_inputs;
	uint32_t slots = s->rack_id == RACK_CMASTERING ? 0 : CUSTOM_MAX_MODULES;
	if (o->num_buffers == 0 || o->num_buffers > CUSTOM_MAX_BUFFERS || o->num_buffers < inputs)
		return NGS2_ERR_INVALID_NUM_BUFFERS;
	if (o->num_modules > slots || o->rack.max_ports > CUSTOM_MAX_PORTS)
		STOPF(ra, "libSceNgs2: a %s rack of %u modules and %u ports (at most %u and %u)", rack_name(s->rack_id),
		      o->num_modules, o->rack.max_ports, slots, CUSTOM_MAX_PORTS);
	for (const struct custom_module *m = o->module; m < o->module + o->num_modules; m++)
		if (!module_in_buffers(m, o->num_buffers))
			return NGS2_ERR_INVALID_BUFFER_INDEX;
	char what[160];
	if (custom_unmodelled(o, what, sizeof(what)))
		STOPF(ra, "libSceNgs2: a %s rack with %s", rack_name(s->rack_id), what);
	s->num_buffers = o->num_buffers;
	s->state_size = o->state_size;
	while (s->num_modules < o->num_modules) {
		s->module_id[s->num_modules] = o->module[s->num_modules].module_id;
		s->num_modules++;
	}
	return NGS2_OK;
}

static void log_custom(uint32_t id, const struct rack_shape *s)
{
	printf("[ngs2]   %u module(s):", s->num_modules);
	for (uint32_t m = 0; m < s->num_modules; m++)
		printf(" %u=%s", m, module_name(s->module_id[m]));
	printf("; %u buffer(s), voice state %u bytes\n", s->num_buffers, s->state_size);
}

/* rack option flags: no source names a bit and AnyPS5 does not read them; logged once per value */
static void rack_flags(uint32_t id, uint32_t flags, const void *ra)
{
	static uint64_t seen[8];
	uint64_t key = (uint64_t)id << 32 | flags;
	for (unsigned i = 0; i < 8; i++) {
		if (seen[i] == key)
			return;
		if (!seen[i]) {
			seen[i] = key;
			char w[48];
			where(ra, w, sizeof(w));
			printf("[ngs2] declared: %s rack option flags 0x%x (from %s): no source names the bits; kept, "
			       "nothing changes\n", rack_name(id), flags, w);
			return;
		}
	}
}

/* defaults of a null rack option (research/clean-room/av-audio.md 3.2) */
#define RACK_DEFAULT_MAX_GRAIN  512u
#define RACK_DEFAULT_MATRICES   1u
#define RACK_DEFAULT_PORTS      8u
#define RACK_DEFAULT_CHANNELS   8u
#define RACK_DEFAULT_PEAKS      8u
#define RACK_DEFAULT_SAMPLER_VOICES 256u
#define RACK_DEFAULT_BLOCKS     4u
#define RACK_DEFAULT_FILTERS    8u
#define MAX_PEAK_BLOCKS         256u
#define MAX_CUSTOM_INPUTS       2u

/* a rack's shape from its id and option (null = the defaults), or the module's code
 * (research/clean-room/av-audio.md 3.2) */
static int rack_shape(uint32_t id, const struct ngs2_rack_option *opt, struct rack_shape *s, const void *ra)
{
	size_t want = rack_option_size(id);
	if (!want)
		STOPF(ra, "libSceNgs2: rack id 0x%x (no source names it)", id);
	memset(s, 0, sizeof(*s));
	s->rack_id = id;
	if (!opt) {
		if (IS_CUSTOM(id))
			STOPF(ra, "libSceNgs2: a %s rack without an option (its modules are in the option)", rack_name(id));
		s->max_grain = RACK_DEFAULT_MAX_GRAIN;
		s->max_matrices = RACK_DEFAULT_MATRICES;
		s->max_ports = RACK_DEFAULT_PORTS;
		s->max_channels = RACK_DEFAULT_CHANNELS;
		s->peak_blocks = RACK_DEFAULT_PEAKS;
		s->max_voices = 1;
		s->max_inputs = 1;
		switch (id) {
		case RACK_SAMPLER:
			s->max_voices = RACK_DEFAULT_SAMPLER_VOICES;
			s->max_blocks = RACK_DEFAULT_BLOCKS;
			s->max_filters = RACK_DEFAULT_FILTERS;
			s->max_inputs = 0;
			break;
		case RACK_SUBMIXER:
			s->max_filters = RACK_DEFAULT_FILTERS;
			break;
		case RACK_MASTERING:
			s->max_matrices = 0;
			s->max_ports = 0;
			break;
		default:        /* the reverb */
			break;
		}
	} else {
		if (opt->size != want)
			STOPF(ra, "libSceNgs2: %s rack option of %zu bytes (its structure has %zu)", rack_name(id), opt->size,
			      want);
		rack_flags(id, opt->flags, ra);
		memcpy(s->name, opt->name, sizeof(s->name));
		s->name[sizeof(s->name) - 1] = 0;
		s->max_grain = opt->max_grain_samples;
		s->max_voices = opt->max_voices;
		s->max_matrices = opt->max_matrices;
		s->max_ports = opt->max_ports;
		s->max_channels = RACK_DEFAULT_CHANNELS;
		switch (id) {
		case RACK_SAMPLER: {
			const struct ngs2_sampler_rack_option *o = (const void *)opt;
			if (o->max_waveform_blocks == 0 || o->max_waveform_blocks > MAX_BLOCKS)
				return NGS2_ERR_INVALID_NUM_BLOCKS;
			if (o->num_peak_meter_blocks < 1 || o->num_peak_meter_blocks > MAX_PEAK_BLOCKS)
				return NGS2_ERR_INVALID_PEAK_BLOCKS;
			s->max_blocks = o->max_waveform_blocks;
			s->max_filters = o->max_filters;
			s->peak_blocks = o->num_peak_meter_blocks;
			break;
		}
		case RACK_CSAMPLER: {
			const struct custom_sampler_option *o = (const void *)opt;
			if (o->max_waveform_blocks == 0 || o->max_waveform_blocks > MAX_BLOCKS)
				return NGS2_ERR_INVALID_NUM_BLOCKS;
			s->max_blocks = o->max_waveform_blocks;
			break;
		}
		case RACK_SUBMIXER: {
			const struct ngs2_submixer_rack_option *o = (const void *)opt;
			if (o->num_peak_meter_blocks < 1 || o->num_peak_meter_blocks > MAX_PEAK_BLOCKS)
				return NGS2_ERR_INVALID_PEAK_BLOCKS;
			s->max_channels = o->max_channels;
			s->max_inputs = o->max_inputs;
			s->max_filters = o->max_filters;
			s->peak_blocks = o->num_peak_meter_blocks;
			break;
		}
		case RACK_MASTERING: {
			const struct ngs2_mastering_rack_option *o = (const void *)opt;
			s->max_channels = o->max_channels;
			s->max_inputs = 1;
			s->peak_blocks = o->num_peak_meter_blocks;
			break;
		}
		case RACK_REVERB: {
			const struct ngs2_reverb_rack_option *o = (const void *)opt;
			if (o->reverb_size != 1)
				STOPF(ra, "libSceNgs2: reverb size %u (only 1, 300 ms, is modelled)", o->reverb_size);
			s->max_channels = o->max_channels;
			s->max_inputs = 1;
			break;
		}
		default: {      /* custom submixer, custom mastering */
			const struct custom_mixer_option *o = (const void *)opt;
			if (o->max_channels > MAX_VOICE_CHANNELS)
				return NGS2_ERR_INVALID_NUM_CHANNELS;
			if (o->max_inputs == 0 || o->max_inputs > MAX_CUSTOM_INPUTS)
				STOPF(ra, "libSceNgs2: %s rack of %u inputs (1 or 2 are known)", rack_name(id), o->max_inputs);
			s->max_channels = o->max_channels;
			s->max_inputs = o->max_inputs;
			break;
		}
		}
		if (IS_CUSTOM(id)) {            /* both custom structures start with the custom part */
			int r = custom_part((const void *)opt, s, ra);
			if (r)
				return r;
		}
	}
	if (s->max_voices == 0 || s->max_channels == 0 || s->max_channels > NGS2_MAX_CHANNELS)
		STOPF(ra, "libSceNgs2: %s rack of %u voices and %u channels (Ariel takes 1..8 channels)", rack_name(id),
		      s->max_voices, s->max_channels);
	if (s->max_voices > NGS2_MAX_VOICES || s->max_ports > NGS2_MAX_PORTS || s->max_matrices > NGS2_MAX_MATRICES)
		STOPF(ra, "libSceNgs2: %s rack of %u voices, %u ports, %u matrices (past Ariel's bounds %u, %u, %u)",
		      rack_name(id), s->max_voices, s->max_ports, s->max_matrices, NGS2_MAX_VOICES, NGS2_MAX_PORTS,
		      NGS2_MAX_MATRICES);
	return NGS2_OK;
}

/* the rack's memory: the rack, its voices, then per voice its ports, matrices and block lists */
#define RV_BYTES ((sizeof(struct ngs2_reverb) + 7) & ~(size_t)7)
static size_t voice_extra(const struct rack_shape *s)
{
	return (s->rack_id == RACK_REVERB ? RV_BYTES : 0) + (size_t)s->max_ports * sizeof(struct ngs2_port) +
	       (size_t)s->max_matrices * (NGS2_MATRIX_LEVELS * sizeof(float) + sizeof(uint32_t)) +
	       (size_t)s->max_blocks * 2 * sizeof(struct ngs2_block);
}
static size_t rack_bytes(const struct rack_shape *s)
{
	size_t extra = (voice_extra(s) + 7) & ~(size_t)7;
	return sizeof(struct ngs2_rack) + (size_t)s->max_voices * (sizeof(struct ngs2_voice) + extra);
}

static void voice_reset_setup(struct ngs2_voice *v);

int sceNgs2RackQueryBufferSize(uint32_t rack_id, const struct ngs2_rack_option *option, struct ngs2_buffer_info *info)
{
	ARIEL_CALL("0x%x, %p, %p", rack_id, (const void *)option, (void *)info);
	const void *ra = __builtin_return_address(0);
	if (!info)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	struct rack_shape s;
	int r = rack_shape(rack_id, option, &s, ra);
	if (r)
		return r;
	memset(info, 0, sizeof(*info));
	info->host_buffer_size = rack_bytes(&s);
	return NGS2_OK;
}

int sceNgs2RackCreate(uintptr_t system, uint32_t rack_id, const struct ngs2_rack_option *option,
		      const struct ngs2_buffer_info *info, uintptr_t *handle)
{
	ARIEL_CALL("%#lx, 0x%x, %p, %p, %p", (unsigned long)system, rack_id, (const void *)option,
		   (const void *)info, (void *)handle);
	const void *ra = __builtin_return_address(0);
	if (!handle)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	if (!info)
		STOPF(ra, "libSceNgs2: RackCreate without a buffer (the console's answer is not known)");
	struct rack_shape s;
	int r = rack_shape(rack_id, option, &s, ra);
	if (r)
		return r;
	lock();
	struct ngs2_system *sys = find_system(system);
	if (!sys) {
		unlock();
		return NGS2_ERR_INVALID_SYSTEM_HANDLE;
	}
	if (rack_id == RACK_REVERB && sys->rate != 48000) {
		unlock();
		STOPF(ra, "libSceNgs2: a reverb rack on a system of %u Hz (Ariel's reverberator is sized for 48000; "
		      "sdk/PROPOSAL-ngs2-reverb.md)", sys->rate);
	}
	size_t need = rack_bytes(&s);
	if (!info->host_buffer || info->host_buffer_size < need || (uintptr_t)info->host_buffer % 8) {
		unlock();
		STOPF(ra, "libSceNgs2: %s rack buffer %p of %zu bytes (the query said %zu, 8-aligned)",
		      rack_name(rack_id), info->host_buffer, info->host_buffer_size, need);
	}
	int slot = -1;
	for (int i = 0; i < NGS2_RACKS; i++)
		if (!g_racks[i]) {
			slot = i;
			break;
		}
	if (slot < 0) {
		unlock();
		STOPF(ra, "libSceNgs2: more than %d racks", NGS2_RACKS);
	}
	memset(info->host_buffer, 0, need);
	struct ngs2_rack *k = info->host_buffer;
	k->magic = MAGIC_RACK;
	k->rack_id = rack_id;
	k->uid = sys->next_rack_uid++;
	k->sys = sys;
	memcpy(k->name, s.name, sizeof(k->name));
	k->max_voices = s.max_voices;
	k->max_ports = s.max_ports;
	k->max_matrices = s.max_matrices;
	k->max_blocks = s.max_blocks;
	k->max_channels = s.max_channels;
	k->max_inputs = s.max_inputs;
	k->max_filters = s.max_filters;
	k->max_grain = s.max_grain;
	k->peak_blocks = s.peak_blocks;
	k->num_buffers = s.num_buffers;
	k->num_modules = s.num_modules;
	k->state_size = s.state_size;
	memcpy(k->module_id, s.module_id, sizeof(k->module_id));
	k->buf = *info;
	k->voices = (struct ngs2_voice *)(k + 1);
	size_t extra = (voice_extra(&s) + 7) & ~(size_t)7;
	uint8_t *p = (uint8_t *)(k->voices + s.max_voices);
	for (uint32_t i = 0; i < s.max_voices; i++, p += extra) {
		struct ngs2_voice *v = &k->voices[i];
		v->rack = k;
		v->index = i;
		uint8_t *q = p;
		if (rack_id == RACK_REVERB) {
			v->rv = (struct ngs2_reverb *)q;
			q += RV_BYTES;
		}
		v->ports = (struct ngs2_port *)q;
		q += (size_t)s.max_ports * sizeof(struct ngs2_port);
		v->queue = (struct ngs2_block *)q;
		q += (size_t)s.max_blocks * sizeof(struct ngs2_block);
		v->saved = (struct ngs2_block *)q;
		q += (size_t)s.max_blocks * sizeof(struct ngs2_block);
		v->matrix = (float *)q;
		q += (size_t)s.max_matrices * NGS2_MATRIX_LEVELS * sizeof(float);
		v->matrix_n = (uint32_t *)q;
		voice_reset_setup(v);
		v->flags = 0;
	}
	g_racks[slot] = k;
	*handle = (uintptr_t)k;
	unlock();
	printf("[ngs2] rack %u (%s, 0x%x) \"%s\" of system %u: %u voices, %u ports, %u matrices, %u blocks, "
	       "%u channels, %zu bytes\n", k->uid, rack_name(rack_id), rack_id, k->name, sys->uid, k->max_voices,
	       k->max_ports, k->max_matrices, k->max_blocks, k->max_channels, need);
	if (IS_CUSTOM(rack_id))
		log_custom(rack_id, &s);
	return NGS2_OK;
}

int sceNgs2RackDestroy(uintptr_t rack, struct ngs2_buffer_info *info)
{
	ARIEL_CALL("%#lx, %p", (unsigned long)rack, (void *)info);
	lock();
	if (info)
		memset(info, 0, sizeof(*info));
	struct ngs2_rack *k = find_rack(rack);
	if (!k) {
		unlock();
		return NGS2_ERR_INVALID_RACK_HANDLE;
	}
	/* ports of other racks' voices patched into this rack are cut (Rack.cpp:229-236) */
	for (int i = 0; i < NGS2_RACKS; i++) {
		struct ngs2_rack *o = g_racks[i];
		if (!o || o == k)
			continue;
		for (uint32_t v = 0; v < o->max_voices; v++)
			for (uint32_t p = 0; p < o->max_ports; p++) {
				struct ngs2_port *port = &o->voices[v].ports[p];
				if (port->dest && port->dest->rack == k)
					port->dest = NULL;
			}
	}
	for (int i = 0; i < NGS2_RACKS; i++)
		if (g_racks[i] == k)
			g_racks[i] = NULL;
	/* the buffer goes back to the title (Ngs2ReleaseBuffer, no allocator) */
	if (info)
		*info = k->buf;
	k->magic = 0;
	unlock();
	return NGS2_OK;
}

int sceNgs2RackGetVoiceHandle(uintptr_t rack, uint32_t voice_id, uintptr_t *handle)
{
	ARIEL_CALL("%#lx, %u, %p", (unsigned long)rack, voice_id, (void *)handle);
	lock();
	struct ngs2_rack *k = find_rack(rack);
	int r = NGS2_OK;
	if (!k)
		r = NGS2_ERR_INVALID_RACK_HANDLE;
	else if (!handle)
		r = NGS2_ERR_INVALID_OUT_ADDRESS;
	else if (voice_id >= k->max_voices)
		r = NGS2_ERR_INVALID_VOICE_INDEX;
	else
		*handle = (uintptr_t)&k->voices[voice_id];
	unlock();
	return r;
}

/* ---- Voice: setup and events ---- */
static void voice_reset_setup(struct ngs2_voice *v)
{
	v->state = ST_EMPTY;
	v->channels = v->in_channels = v->rate = v->type = 0;
	v->pitch = 1.0f;
	v->frac = 0;
	v->nqueue = v->nsaved = 0;
	v->accepts = true;
	v->starved = false;
	v->decoded_samples = v->decoded_bytes = 0;
	v->wave_data = NULL;
	v->wave_user = 0;
	for (uint32_t p = 0; p < v->rack->max_ports; p++)
		v->ports[p] = (struct ngs2_port){ .dest = NULL, .volume = 1.0f, .matrix = -1 };
	for (uint32_t m = 0; m < v->rack->max_matrices; m++)
		v->matrix_n[m] = 0;
	v->fbw = v->lfe = 1.0f;
	v->fbw_now = v->lfe_now = 1.0f;
	v->gain_given = false;
	v->output_id = 0;
	v->callback = NULL;
	v->callback_data = 0;
	v->callback_flags = 0;
	v->peak_mode = 0;
	v->filters_set = 0;
	memset(v->prev, 0, sizeof(v->prev));
	memset(v->last, 0, sizeof(v->last));
	memset(v->vag_h, 0, sizeof(v->vag_h));
	v->vag_frame = UINT32_MAX;
	v->vag_next = NULL;
}

/* PLAY on an empty or stopped sampler (research/clean-room/av-audio.md 3.6, "Replay"): the blocks
 * given since the last setup are queued again, each with its repeat count as given, from its start;
 * the counters, the waveform pointer and the user data go to 0; the resampler's position and its
 * two frames, the VAG history and its cached frame are reset */
static void sampler_replay(struct ngs2_voice *v)
{
	for (uint32_t i = 0; i < v->nsaved; i++) {
		struct ngs2_block b = v->saved[i];
		b.info.num_repeats = b.submitted_repeats;
		b.repeated = 0;
		b.cursor = 0;
		b.remaining = 0;
		b.pos = 0;
		b.started = false;
		v->queue[i] = b;
	}
	v->nqueue = v->nsaved;
	v->decoded_samples = v->decoded_bytes = 0;
	v->wave_data = NULL;
	v->wave_user = 0;
	v->frac = 0;
	v->starved = false;
	memset(v->prev, 0, sizeof(v->prev));
	memset(v->last, 0, sizeof(v->last));
	memset(v->vag_h, 0, sizeof(v->vag_h));
	v->vag_frame = UINT32_MAX;
	v->vag_next = NULL;
}

/* the events (Voice.cpp:129-191, Kyty Audio.cpp:1823-1856); 0 or the library's code */
static int voice_event(struct ngs2_voice *v, uint32_t ev, const void *ra)
{
	switch (ev) {
	case EV_PLAY:
		if (v->channels == 0)
			return NGS2_ERR_INVALID_VOICE_ACCESS;
		if (v->state == ST_EMPTY || v->state == ST_STOPPED) {
			if (is_sampler(v))
				sampler_replay(v);
			v->state = ST_PLAYING;
			v->flags |= SF_INUSE;
		}
		return NGS2_OK;
	case EV_STOP:
		if (v->state == ST_PLAYING || v->state == ST_PAUSED)
			v->state = ST_STOPPED;
		return NGS2_OK;
	case EV_STOP_IMM:
	case EV_KILL:
		v->state = ST_EMPTY;
		return NGS2_OK;
	case EV_PAUSE:
		if (v->state == ST_PLAYING)
			v->state = ST_PAUSED;
		return NGS2_OK;
	case EV_RESUME:
		if (v->state == ST_PAUSED)
			v->state = ST_PLAYING;
		return NGS2_OK;
	default:
		STOPF(ra, "libSceNgs2: voice event 0x%x on a %s rack voice %u (no source names it)", ev,
		      rack_name(v->rack->rack_id), v->index);
	}
	return NGS2_OK;
}

static void sampler_setup(struct ngs2_voice *v, const struct ngs2_waveform_format *f, const void *ra)
{
	if (f->waveform_type == 0 && f->num_channels == 0 && f->sample_rate == 0) {
		if (v->channels == 0)               /* an empty format resets an empty voice only */
			voice_reset_setup(v);
		return;
	}
	uint32_t t = f->waveform_type;
	if (t == WAVE_ATRAC9)
		STOPF(ra, "libSceNgs2: ATRAC9 sampler setup on voice %u (%u ch, %u Hz): waits for the Ajm "
		      "decoder proposal", v->index, f->num_channels, f->sample_rate);
	if (t != WAVE_VAG && !pcm_bytes(t))
		STOPF(ra, "libSceNgs2: sampler waveform type 0x%x on voice %u (no source names it)", t, v->index);
	if (f->config_data && t != WAVE_PCM_I16L)
		STOPF(ra, "libSceNgs2: sampler type 0x%x with config data 0x%x on voice %u (not modelled)", t,
		      f->config_data, v->index);
	if (f->frame_offset || f->frame_margin)
		STOPF(ra, "libSceNgs2: sampler frame offset %u / margin %u on voice %u (not modelled)",
		      f->frame_offset, f->frame_margin, v->index);
	if (f->num_channels == 0 || f->num_channels > NGS2_MAX_CHANNELS || f->sample_rate == 0)
		STOPF(ra, "libSceNgs2: sampler setup of %u channels at %u Hz on voice %u (the console's answer "
		      "is not known)", f->num_channels, f->sample_rate, v->index);
	voice_reset_setup(v);
	v->channels = f->num_channels;
	v->rate = f->sample_rate;
	v->type = t;
	if (g_setups_logged < NGS2_LOG_SETUPS) {
		char w[48];
		where(ra, w, sizeof(w));
		printf("[ngs2] sampler voice %u of rack %u: type 0x%x, %u channel(s), %u Hz, config 0x%x (%s)%s\n",
		       v->index, v->rack->uid, t, f->num_channels, f->sample_rate, f->config_data, w,
		       ++g_setups_logged == NGS2_LOG_SETUPS ? "; further setups not logged" : "");
	}
}

/* ---- the reverb voice's values (sdk/PROPOSAL-ngs2-reverb.md, option A) ----
 * The clamps are the public I3DL2 ranges (XAUDIO2FX_REVERB_I3DL2_PARAMETERS), except where the
 * console is known to differ (AnyPS5, level 3): wet and dry are gains held to 0..32, the decay HF
 * ratio is held to 0.01..2.0, a reflection pattern of 16 or more is 0 */
static float clampf_rv(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static int32_t clampi_rv(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }

static void reverb_set(struct ngs2_reverb *rv, const struct i3dl2 *r)
{
	struct i3dl2 *p = &rv->p;
	*p = *r;
	p->wet = clampf_rv(r->wet, 0.0f, 32.0f);
	p->dry = clampf_rv(r->dry, 0.0f, 32.0f);
	p->room = clampi_rv(r->room, -10000, 0);
	p->room_hf = clampi_rv(r->room_hf, -10000, 0);
	p->reflection_pattern = r->reflection_pattern < 16 ? r->reflection_pattern : 0;
	p->decay_time = clampf_rv(r->decay_time, 0.1f, 20.0f);
	p->decay_hf_ratio = clampf_rv(r->decay_hf_ratio, 0.01f, 2.0f);
	p->reflections = clampi_rv(r->reflections, -10000, 1000);
	p->reflections_delay = clampf_rv(r->reflections_delay, 0.0f, 0.3f);
	p->reverb = clampi_rv(r->reverb, -10000, 2000);
	p->reverb_delay = clampf_rv(r->reverb_delay, 0.0f, 0.1f);
	p->diffusion = clampf_rv(r->diffusion, 0.0f, 100.0f);
	p->density = clampf_rv(r->density, 0.0f, 100.0f);
	p->hf_reference = clampf_rv(r->hf_reference, 20.0f, 20000.0f);
	rv->dirty = true;
}

/* a setup empties the reverb; its values until the title gives its own: silent (room -10000 mB,
 * dry 0, the console's setup per AnyPS5), the rest the public I3DL2 defaults */
static void reverb_reset(struct ngs2_reverb *rv)
{
	memset(rv, 0, sizeof(*rv));
	rv->density = -1.0f;
	const struct i3dl2 setup = {
		.wet = 1.0f, .dry = 0.0f, .room = -10000, .room_hf = -100, .reflection_pattern = 0,
		.decay_time = 1.49f, .decay_hf_ratio = 0.83f, .reflections = -2602, .reflections_delay = 0.007f,
		.reverb = 200, .reverb_delay = 0.011f, .diffusion = 100.0f, .density = 100.0f, .hf_reference = 5000.0f,
	};
	reverb_set(rv, &setup);
}

static void mixer_setup(struct ngs2_voice *v, uint32_t channels, uint32_t in_channels, const void *ra)
{
	if (channels == 0 || channels > v->rack->max_channels)
		STOPF(ra, "libSceNgs2: %s voice %u setup of %u channels (rack max %u; the console's answer is "
		      "not known)", rack_name(v->rack->rack_id), v->index, channels, v->rack->max_channels);
	voice_reset_setup(v);
	v->channels = channels;
	v->in_channels = in_channels;
}

/* ---- Voice: waveform blocks (Voice.cpp:325-440, 872-938) ---- */
static void queue_push(struct ngs2_voice *v, const struct ngs2_block *b)
{
	v->queue[v->nqueue++] = *b;
	if (v->nsaved == v->rack->max_blocks) {
		memmove(v->saved, v->saved + 1, (v->nsaved - 1) * sizeof(*v->saved));
		v->nsaved--;
	}
	v->saved[v->nsaved++] = *b;
}

static int add_blocks(struct ngs2_voice *v, const struct p_blocks *p, const void *ra)
{
	const uint32_t known = BF_CONTINUE | BF_APPEND | BF_RESET | BF_SILENCE;
	if (p->flags & ~known)
		STOPF(ra, "libSceNgs2: waveform block flags 0x%x on voice %u (known: 0x%x)", p->flags, v->index, known);
	bool reset = p->flags & BF_RESET, append = p->flags & BF_APPEND, silence = p->flags & BF_SILENCE;
	if (!v->accepts && !reset)
		return NGS2_ERR_FULL_WAVEFORM_BLOCKS;
	if (p->num_blocks && (v->channels == 0 || !p->blocks || !p->data))
		STOPF(ra, "libSceNgs2: %u waveform blocks on voice %u with %u channels, blocks %p, data %p (the "
		      "console's answer is not known)", p->num_blocks, v->index, v->channels,
		      (const void *)p->blocks, p->data);
	uint32_t fb = v->type == WAVE_VAG ? 0 : v->channels * pcm_bytes(v->type);
	/* count what the queue would hold first: a full queue changes nothing */
	uint32_t n = reset ? 0 : v->nqueue;
	const uint8_t *end = n ? v->queue[n - 1].data + v->queue[n - 1].info.data_size : NULL;
	uintptr_t last_user = n ? v->queue[n - 1].info.user_data : 0;
	for (uint32_t i = 0; i < p->num_blocks; i++) {
		const struct ngs2_waveform_block *b = &p->blocks[i];
		if (b->data_size == 0 && b->num_samples == 0)
			continue;
		const uint8_t *d = (const uint8_t *)p->data + b->data_offset;
		if (!append || d != end || b->user_data != last_user)
			n++;
		end = d + b->data_size;
		last_user = b->user_data;
		if (append) {
			if (v->type == WAVE_VAG)
				STOPF(ra, "libSceNgs2: appending VAG data on voice %u (not modelled)", v->index);
			if (b->data_size % fb)
				STOPF(ra, "libSceNgs2: appending %llu bytes, not whole frames of %u, on voice %u",
				      (unsigned long long)b->data_size, fb, v->index);
			continue;
		}
		if (silence && b->data_size == 0) {
			if (v->type != WAVE_PCM_I16L)
				STOPF(ra, "libSceNgs2: a silence block of type 0x%x on voice %u (not modelled)", v->type,
				      v->index);
			continue;
		}
		uint64_t need = block_bytes(v, (uint64_t)b->num_skip_samples + b->num_samples);
		bool streaming = b->num_samples && need > b->data_size && v->type == WAVE_PCM_I16L &&
				 b->num_skip_samples == 0 && b->num_repeats == 0 && b->data_size >= fb &&
				 b->data_size % fb == 0;
		if (b->num_samples == 0 || (need > b->data_size && !streaming))
			STOPF(ra, "libSceNgs2: waveform block %u on voice %u: %u + %u samples need %llu bytes, has "
			      "%llu (the console's answer is not known)", i, v->index, b->num_skip_samples,
			      b->num_samples, (unsigned long long)need, (unsigned long long)b->data_size);
	}
	if (n > (v->rack->max_blocks ? v->rack->max_blocks : 1))
		return NGS2_ERR_FULL_WAVEFORM_BLOCKS;
	if (reset) {
		v->nqueue = v->nsaved = 0;
	}
	v->accepts = p->flags & BF_CONTINUE;
	for (uint32_t i = 0; i < p->num_blocks; i++) {
		const struct ngs2_waveform_block *b = &p->blocks[i];
		if (b->data_size == 0 && b->num_samples == 0)
			continue;
		const uint8_t *d = (const uint8_t *)p->data + b->data_offset;
		if (append && v->nqueue) {
			struct ngs2_block *t = &v->queue[v->nqueue - 1];
			if (t->data + t->info.data_size == d && t->info.user_data == b->user_data) {
				t->info.data_size += b->data_size;
				if (v->nsaved)
					v->saved[v->nsaved - 1].info.data_size += b->data_size;
				continue;
			}
		}
		struct ngs2_block nb = { .data = (silence && b->data_size == 0) ? NULL : d, .info = *b };
		if (append) {               /* appended data plays by its bytes (Voice.cpp:885-888) */
			nb.info.num_repeats = nb.info.num_skip_samples = nb.info.num_samples = 0;
		}
		nb.submitted_repeats = nb.info.num_repeats;
		queue_push(v, &nb);
	}
	return NGS2_OK;
}

/* ---- the sampler's blocks: ends, repeats, callbacks ---- */
struct cb_entry { struct ngs2_voice *v; struct ngs2_callback_info info; };
static struct cb_entry g_cbs[NGS2_CALLBACKS];
static unsigned g_ncbs;

static void queue_callback(struct ngs2_voice *v, const struct ngs2_block *b, uint32_t flag)
{
	if (g_ncbs == NGS2_CALLBACKS)
		ariel_stop("libSceNgs2: more block callbacks in one render than Ariel queues\n");
	struct cb_entry *e = &g_cbs[g_ncbs++];
	e->v = v;
	memset(&e->info, 0, sizeof(e->info));
	e->info.voice_handle = (uintptr_t)v;
	e->info.flag = flag;
	e->info.user_data = b->info.user_data;
	e->info.block_data = b->data;
	e->info.block_size = (uint32_t)b->info.data_size;
}

#define REPEAT_FOREVER 0xFFFFFFFFu

/* where a block's start sets the reader: its frames counted from 0, the bytes from its data's
 * start; the user data is the voice's from now; the VAG history goes on only when the block's data
 * starts where the previous block's played data ended */
static void block_start(struct ngs2_voice *v, struct ngs2_block *b)
{
	b->started = true;
	b->pos = 0;
	b->cursor = 0;
	b->remaining = b->info.num_samples ? b->info.num_skip_samples + b->info.num_samples : 0;
	v->wave_user = b->info.user_data;
	v->wave_data = b->data;
	if (v->type == WAVE_VAG) {
		if (NGS2_MUTATION == 6 || !b->data || b->data != v->vag_next)
			memset(v->vag_h, 0, sizeof(v->vag_h));
		v->vag_frame = UINT32_MAX;
	}
}

/* the head block's end (research/clean-room/av-audio.md 3.6): a repeat count above 1 plays it
 * again from its start (one less, for ever at 0xFFFFFFFF) with a block-repeat callback; otherwise
 * it leaves the queue with a block-end callback, the rest of its data counted as consumed */
static void finish_block(struct ngs2_voice *v)
{
	struct ngs2_block *b = &v->queue[0];
	if (b->data && v->type == WAVE_VAG)
		v->vag_next = b->data + block_bytes(v, b->pos);
	else if (b->data)
		v->vag_next = b->data + b->cursor;
	if (b->info.num_repeats > 1) {
		if (b->info.num_repeats != REPEAT_FOREVER)
			b->info.num_repeats--;
		b->repeated++;
		queue_callback(v, b, CB_BLOCK_REPEAT);
		block_start(v, b);
		return;
	}
	if (b->data && b->info.data_size > b->cursor)
		v->decoded_bytes += b->info.data_size - b->cursor;
	queue_callback(v, b, CB_BLOCK_END);
	v->rack->sys->blocks_ended++;
	memmove(v->queue, v->queue + 1, (size_t)(v->nqueue - 1) * sizeof(*v->queue));
	v->nqueue--;
	v->wave_data = v->nqueue ? v->queue[0].data : NULL;
}

/* ---- step 2: reading the waveform ---- */

/* one PCM frame to floats (AnyPS5 Pcm.cpp:30-57: U8 (v - 128) / 128, signed integers over 2^(n-1),
 * floats as they are; the big-endian types byte-swapped) */
static void pcm_frame(uint32_t type, uint32_t ch, const uint8_t *p, float *f)
{
	for (uint32_t c = 0; c < ch; c++) {
		switch (type) {
		case WAVE_PCM_U8: f[c] = ((int)p[c] - 128) / 128.0f; break;
		case WAVE_PCM_I16L: f[c] = (int16_t)(p[2 * c] | p[2 * c + 1] << 8) / 32768.0f; break;
		case WAVE_PCM_I16B: f[c] = (int16_t)(p[2 * c] << 8 | p[2 * c + 1]) / 32768.0f; break;
		case WAVE_PCM_I24L: {
			const uint8_t *q = p + 3 * c;
			int32_t x = (int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) >> 8;
			f[c] = x / 8388608.0f;
			break;
		}
		case WAVE_PCM_I32L: {
			int32_t x;
			memcpy(&x, p + 4 * c, 4);
			f[c] = (float)(x / 2147483648.0);
			break;
		}
		case WAVE_PCM_F32L: memcpy(&f[c], p + 4 * c, 4); break;
		case WAVE_PCM_F32B: {
			uint32_t x;
			memcpy(&x, p + 4 * c, 4);
			x = __builtin_bswap32(x);
			memcpy(&f[c], &x, 4);
			break;
		}
		case WAVE_PCM_F64L: {
			double d;
			memcpy(&d, p + 8 * c, 8);
			f[c] = (float)d;
			break;
		}
		}
	}
}

/* VAG (PS-ADPCM): 16-byte frames of 28 samples per channel, frame-major with the channels
 * interleaved (AnyPS5 Vag.cpp:72-74). Byte 0: predictor (high nibble) and shift (low); byte 1:
 * flags, its high nibble extends the predictor (Vag.cpp:45); bytes 2-15: 28 nibbles, low first.
 * sample = (nibble << 12, signed) >> shift, + (h1 x f0 + h2 x f1 + 32) >> 6 with the classic five
 * filters f0 {0, 60, 115, 98, 122}, f1 {0, 0, -52, -55, -60} (psx-spx, "SPU ADPCM Samples").
 * Predictors 5-127 are the HEVAG extension, whose table is not in Ariel's sources: the run stops. */
static const int vag_f0[5] = { 0, 60, 115, 98, 122 };
static const int vag_f1[5] = { 0, 0, -52, -55, -60 };

static void vag_decode(struct ngs2_voice *v, const struct ngs2_block *b, uint32_t fi)
{
	for (uint32_t c = 0; c < v->channels; c++) {
		const uint8_t *u = b->data + ((uint64_t)fi * v->channels + c) * VAG_FRAME_BYTES;
		uint32_t pred = (u[1] & 0xf0u) | (u[0] >> 4), shift = u[0] & 0xfu;
		if (pred > 4 || shift > 12)
			STOPF(__builtin_return_address(0), "libSceNgs2: VAG frame %u of voice %u with predictor %u, "
			      "shift %u (HEVAG predictors are not in Ariel's sources)", fi, v->index, pred, shift);
		int32_t h1 = v->vag_h[c][0], h2 = v->vag_h[c][1];
		for (uint32_t i = 0; i < VAG_FRAME_SAMPLES; i++) {
			uint32_t nib = (u[2 + i / 2] >> ((i & 1) * 4)) & 0xfu;
			int32_t s = (int16_t)(nib << 12) >> shift;
			s += (h1 * vag_f0[pred] + h2 * vag_f1[pred] + 32) >> 6;
			s = s < -32768 ? -32768 : s > 32767 ? 32767 : s;
			v->vag_pcm[c][i] = (int16_t)s;
			h2 = h1;
			h1 = s;
		}
		v->vag_h[c][0] = h1;
		v->vag_h[c][1] = h2;
	}
	v->vag_frame = fi;
}

/* whether the head block holds the frame at its position: a silence block has its counted frames,
 * a PCM block one frame's bytes, a VAG block the whole 16-byte frame (per channel) around it */
static bool frame_there(const struct ngs2_voice *v, const struct ngs2_block *b)
{
	if (!b->data)
		return b->info.num_samples != 0;
	uint64_t end;
	if (v->type == WAVE_VAG)
		end = ((uint64_t)b->pos / VAG_FRAME_SAMPLES + 1) * VAG_FRAME_BYTES * v->channels;
	else
		end = ((uint64_t)b->pos + 1) * v->channels * pcm_bytes(v->type);
	return end <= b->info.data_size;
}

/* the stream case: the voice's only block, its last list carried CONTINUE: it waits for data */
static bool stream_waits(const struct ngs2_voice *v) { return v->nqueue == 1 && v->accepts; }

/* the voice's next frame into frame[] (all its channels), false when none can be read now
 * (research/clean-room/av-audio.md 3.6). A counted block's skipped frames are read (and counted as
 * consumed bytes) but not given out; a block ends as soon as its last frame is read, or when less
 * than one frame of its data is left, except in the stream case. */
static bool read_frame(struct ngs2_voice *v, float *frame)
{
	for (;;) {
		if (!v->nqueue)
			return false;
		struct ngs2_block *b = &v->queue[0];
		if (!b->started)
			block_start(v, b);
		bool counted = b->info.num_samples != 0;
		if ((counted && b->remaining == 0) || !frame_there(v, b)) {
			if (stream_waits(v) && (!counted || b->remaining))
				return false;
			finish_block(v);
			continue;
		}
		if (!b->data) {
			memset(frame, 0, v->channels * sizeof(float));
		} else if (v->type == WAVE_VAG) {
			uint32_t fi = b->pos / VAG_FRAME_SAMPLES;
			if (v->vag_frame != fi)
				vag_decode(v, b, fi);
			for (uint32_t c = 0; c < v->channels; c++)
				frame[c] = v->vag_pcm[c][b->pos % VAG_FRAME_SAMPLES] / 32768.0f;
		} else {
			pcm_frame(v->type, v->channels, b->data + (uint64_t)b->pos * v->channels * pcm_bytes(v->type), frame);
		}
		bool skipped = counted && b->pos < b->info.num_skip_samples;
		b->pos++;
		if (counted)
			b->remaining--;
		if (b->data) {
			uint64_t cur = v->type == WAVE_VAG
				       ? (uint64_t)(b->pos / VAG_FRAME_SAMPLES) * VAG_FRAME_BYTES * v->channels
				       : (uint64_t)b->pos * v->channels * pcm_bytes(v->type);
			v->decoded_bytes += cur - b->cursor;
			b->cursor = cur;
			v->wave_data = b->data + cur;
		}
		if (!skipped)
			v->decoded_samples++;
		if ((counted && b->remaining == 0) || (!frame_there(v, b) && !stream_waits(v)))
			finish_block(v);
		if (skipped)
			continue;
		return true;
	}
}

/* one grain of a sampler voice into out (channels x grain, planar). The position advances by
 * rate x pitch / system rate per output sample (32-bit fixed point, the ratio held to 4,
 * Sampler.cpp:79-80); each output is the linear interpolation between the last two frames read
 * (the proposal's "pitch by linear resampling"; AnyPS5 uses a 4-tap windowed sinc): at ratio 1 the
 * output is the input one sample late, exactly */
static void sampler_render(struct ngs2_voice *v, uint32_t grain, uint32_t sys_rate, float *out)
{
	double ratio = (double)v->rate * v->pitch / sys_rate;
	if (ratio > MAX_PITCH)
		ratio = MAX_PITCH;
	uint64_t step = (uint64_t)(ratio * 4294967296.0);
	bool starved = false;
	for (uint32_t i = 0; i < grain; i++) {
		v->frac += step;
		while (v->frac >= (1ull << 32)) {
			v->frac -= 1ull << 32;
			memcpy(v->prev, v->last, sizeof(v->prev));
			if (!read_frame(v, v->last)) {
				starved = true;
				memset(v->last, 0, sizeof(v->last));
			}
		}
		float t = (float)((double)v->frac / 4294967296.0);
		for (uint32_t c = 0; c < v->channels; c++)
			out[(size_t)c * grain + i] = v->prev[c] + (v->last[c] - v->prev[c]) * t;
	}
	v->starved = starved || v->nqueue == 0;
	if (v->nqueue == 0 && !v->accepts)
		v->state = ST_EMPTY;        /* the data ran out and no more comes (Render.cpp:143-145) */
}

/* ---- step 2: the mix ---- */

/* The default channel map (research/clean-room/av-audio.md 3.8, Ariel's own from public standards,
 * the cells the standards leave open decided 2026-12-21). Each channel of a layout has a speaker
 * role; the console order is 1 = C; 2 = L R; 6 = L R C LFE Ls Rs; 8 = L R C LFE Ls Rs Lb Rb.
 * - Into the same count: each channel to itself.
 * - Into mono: ITU-R BS.775-3 Annex 4, Table 2, the 3/2 to 1/0 row: C' = 0.7071 L + 0.7071 R +
 *   1.0 C + 0.5 Ls + 0.5 Rs; the LFE left out (BS.775-3 Annex 7 Appendix 1 section 5:
 *   "Typically, the LFE channel is not included in the down-mix."); the 7.1 back pair at
 *   0.5 too (decided: BS.775's surround coefficient on both pairs).
 * - Into stereo: BS.775-3 Annex 4, Table 2, the 3/2 to 2/0 rows: L' = 1.0 L + 0.7071 C + 0.7071 Ls,
 *   R' = 1.0 R + 0.7071 C + 0.7071 Rs (ATSC A/52 (1995) 7.8.2, the LoRo downmix, has the same form
 *   with clev and slev 0.707 at code 00, Tables 5.4 and 5.5); a mono source is the centre (0.7071
 *   into each side, the same C coefficient); the 7.1 back pair at 0.7071 into its side (Ariel's
 *   own choice: the surround coefficient on each surround pair); the LFE left out.
 * - Into 5.1 and 7.1 from fewer channels: each role into the same role (mono into C, stereo into
 *   L R, 5.1 into the first six of 7.1); no upmix into channels the source lacks.
 * - 7.1 into 5.1: L R C LFE as they are, the back pair into the surround pair at 1.0 (decided: a
 *   back channel keeps its level when only one pair sounds).
 * Other counts stop the run (the module renders 3, 4, 5 and 7 too; no title is seen using them). */
#define MINUS_3DB   0.70710678f
#define MINUS_6DB   0.5f
enum speaker { SPK_L, SPK_R, SPK_C, SPK_LFE, SPK_LS, SPK_RS, SPK_LB, SPK_RB };

static bool layout_known(uint32_t count) { return count == 1 || count == 2 || count == 6 || count == 8; }

static enum speaker speaker_of(uint32_t count, uint32_t ch)
{
	return count == 1 ? SPK_C : (enum speaker)ch;      /* 2, 6 and 8 share the first roles */
}

static bool on_left(enum speaker s) { return s == SPK_L || s == SPK_LS || s == SPK_LB; }
static bool on_right(enum speaker s) { return s == SPK_R || s == SPK_RS || s == SPK_RB; }
static bool surround(enum speaker s) { return s == SPK_LS || s == SPK_RS || s == SPK_LB || s == SPK_RB; }

/* the level of source channel s (of sc) in destination channel d (of dc) */
static float default_level(uint32_t sc, uint32_t s, uint32_t dc, uint32_t d)
{
	if (!layout_known(sc) || !layout_known(dc)) {
		char why[160];
		snprintf(why, sizeof(why), "libSceNgs2: a default channel map from %u into %u channels (Ariel maps 1, 2, "
			 "6 and 8 only)\n", sc, dc);
		ariel_stop(why);
	}
	if (sc == dc)
		return s == d ? 1.0f : 0.0f;
	enum speaker from = speaker_of(sc, s), to = speaker_of(dc, d);
	if (from == SPK_LFE)
		return to == SPK_LFE ? 1.0f : 0.0f;     /* kept where the layout has one, else left out */
	if (dc == 1) {
		if (from == SPK_C)
			return 1.0f;
		return surround(from) ? MINUS_6DB : MINUS_3DB;
	}
	if (dc == 2) {
		if (from == SPK_C)
			return MINUS_3DB;
		if (from == SPK_L || from == SPK_R)
			return from == (to == SPK_L ? SPK_L : SPK_R) ? 1.0f : 0.0f;
		return (to == SPK_L && on_left(from)) || (to == SPK_R && on_right(from)) ? MINUS_3DB : 0.0f;
	}
	/* into 5.1 or 7.1 */
	if (from == to)
		return 1.0f;
	if (NGS2_MUTATION != 1 && dc == 6 && ((from == SPK_LB && to == SPK_LS) || (from == SPK_RB && to == SPK_RS)))
		return 1.0f;
	return 0.0f;
}

static uint32_t in_channels(const struct ngs2_voice *v) { return v->in_channels ? v->in_channels : v->channels; }

/* a source voice's output through one of its ports into a mixer voice's input (Render.cpp:311-335,
 * the levels laid out [dest x source channels + source]; no ramp when a level changes: the new
 * level holds from the grain's first sample) */
static void mix_port(const struct ngs2_voice *src, const struct ngs2_port *p, struct ngs2_voice *dst, uint32_t grain)
{
	uint32_t sc = src->channels, dc = in_channels(dst);
	const float *m = NULL;
	uint32_t n = 0;
	if (p->matrix >= 0 && src->matrix_n[p->matrix]) {
		m = src->matrix + (size_t)p->matrix * NGS2_MATRIX_LEVELS;
		n = src->matrix_n[p->matrix];
	}
	for (uint32_t d = 0; d < dc; d++)
		for (uint32_t s = 0; s < sc; s++) {
			uint32_t k = d * sc + s;
			float level = p->volume * (m ? (k < n ? m[k] : 0.0f) : default_level(sc, s, dc, d));
			if (level == 0.0f)
				continue;
			const float *x = src->out + (size_t)s * grain;
			float *y = dst->out + (size_t)d * grain;
			for (uint32_t i = 0; i < grain; i++)
				y[i] += x[i] * level;
		}
}

/* the render's scratch: every voice's buffer, then each output's mix */
static float *g_arena;
static size_t g_arena_cap, g_arena_used;
static float *arena(size_t n)
{
	float *p = g_arena + g_arena_used;
	g_arena_used += n;
	memset(p, 0, n * sizeof(float));
	return p;
}

static bool is_mixer(uint32_t id)
{
	return id == RACK_SUBMIXER || id == RACK_MASTERING || id == RACK_CSUBMIXER || id == RACK_CMASTERING;
}

/* ---- the reverberator (sdk/PROPOSAL-ngs2-reverb.md, option A): Ariel's own design from the public
 * literature, not the console's network. Mono input (the channels but LFE, power-preserving fold)
 * through a room HF low-pass; early reflections = 4 taps between the reflections delay and the
 * start of the late part; the late part = 8 parallel feedback combs with a one-pole low-pass in
 * each loop (Schroeder 1962, Moorer 1979; the loop filter after Jot and Chaigne 1991), then 4
 * series all-passes per output channel (lengths spread per channel). Output per channel:
 * dry x input (the default map when the counts differ) + wet x (early + late); the LFE channel
 * takes the dry path only. The constants below are Ariel's choices, written here */
static const float RV_TAP_AT[RV_TAPS] = { 0.0f, 0.31f, 0.57f, 0.83f };     /* x the reverb delay */
static const float RV_TAP_AMP[RV_TAPS] = { 1.0f, 0.8f, 0.62f, 0.47f };     /* before normalising */
static const float RV_COMB_MS[RV_COMBS] = { 29.7f, 32.3f, 35.9f, 38.3f, 41.1f, 43.9f, 47.3f, 49.9f };
static const float RV_AP_MS[RV_APS] = { 4.7f, 3.6f, 2.3f, 1.1f };

/* millibels to a gain; -10000 mB (the I3DL2 floor) is off */
static float rv_mb(int32_t mb) { return mb <= -10000 ? 0.0f : powf(10.0f, (float)mb / 2000.0f); }

/* the pole b of h(z) = g (1 - b) / (1 - b z^-1) so that |h| = g at DC and gh at the angle w
 * (cosine c): from g^2 (1-b)^2 = gh^2 (1 - 2 b c + b^2), the root with |b| <= 1 (the two roots
 * are reciprocal). gh > g gives b < 0 (a high boost), held so the gain at Nyquist stays < 1 */
static float rv_pole(float g, float gh, float c)
{
	if (g <= 0.0f)
		return 0.0f;
	if (gh < 1e-4f)
		gh = 1e-4f;
	float r = (gh / g) * (gh / g), a = 1.0f - r, bq = 1.0f - r * c;
	if (fabsf(a) < 1e-7f)
		return 0.0f;
	float disc = bq * bq - a * a;
	float sq = sqrtf(disc > 0.0f ? disc : 0.0f);
	float b1 = (bq - sq) / a, b2 = (bq + sq) / a;
	float b = fabsf(b1) <= 1.0f ? b1 : b2;
	if (b < 0.0f && g * (1.0f - b) / (1.0f + b) > 0.9999f)
		b = (g - 0.9999f) / (g + 0.9999f);
	return clampf_rv(b, -0.9999f, 0.9999f);
}

static uint32_t rv_samples(float seconds, uint32_t rate, uint32_t max)
{
	uint32_t n = (uint32_t)(seconds * (float)rate + 0.5f);
	return n > max ? max : n;
}

/* the coefficients from the values in force (at the first grain after a change; no ramp, as for
 * the other levels) */
static void reverb_make(struct ngs2_reverb *rv, uint32_t rate)
{
	const struct i3dl2 *p = &rv->p;
	float room = rv_mb(p->room);
	rv->wet = p->wet;
	rv->dry = p->dry;
	rv->early_gain = room * rv_mb(p->reflections);
	rv->late_gain = room * rv_mb(p->reverb);
	float c = cosf(6.28318531f * p->hf_reference / (float)rate);
	rv->room_b = rv_pole(1.0f, p->room_hf <= -10000 ? 0.0f : rv_mb(p->room_hf), c);
	/* early taps, their gains normalised to unit energy (taps on the same sample add first) */
	uint32_t t0 = rv_samples(p->reflections_delay, rate, RV_RING);
	for (uint32_t k = 0; k < RV_TAPS; k++)
		rv->tap_d[k] = t0 + rv_samples(RV_TAP_AT[k] * p->reverb_delay, rate, RV_RING);
	float e = 0.0f;
	for (uint32_t k = 0; k < RV_TAPS; k++) {
		bool first = true;
		for (uint32_t j = 0; j < k; j++)
			first = first && rv->tap_d[j] != rv->tap_d[k];
		if (!first)
			continue;
		float sum = 0.0f;
		for (uint32_t j = k; j < RV_TAPS; j++)
			if (rv->tap_d[j] == rv->tap_d[k])
				sum += RV_TAP_AMP[j];
		e += sum * sum;
	}
	for (uint32_t k = 0; k < RV_TAPS; k++) {
		if (rv->tap_d[k] > RV_RING)
			rv->tap_d[k] = RV_RING;
		rv->tap_g[k] = RV_TAP_AMP[k] / sqrtf(e);
	}
	rv->late_d = rv_samples(p->reflections_delay + p->reverb_delay, rate, RV_RING);
	/* combs: the density scales their lengths (modal density); a new density empties them. Each
	 * comb's loop gain g = 10^(-3 L / (rate T60)) falls 60 dB in the decay time; at the HF
	 * reference the gain of a decay time x the HF ratio. Each comb's output x sqrt(1 - g^2) /
	 * sqrt(8): an impulse's undamped late tail then has unit energy, so the reverb level sets it */
	bool refill = rv->density != p->density;
	rv->density = p->density;
	float scale = 0.4f + 0.6f * p->density / 100.0f;
	for (uint32_t i = 0; i < RV_COMBS; i++) {
		uint32_t len = (uint32_t)(RV_COMB_MS[i] * (float)rate / 1000.0f * scale + 0.5f);
		len = len < 1 ? 1 : len > RV_COMB_MAX ? RV_COMB_MAX : len;
		if (refill) {
			memset(rv->comb[i], 0, sizeof(rv->comb[i]));
			rv->comb_pos[i] = 0;
			rv->comb_s[i] = 0.0f;
		}
		rv->comb_len[i] = len;
		if (rv->comb_pos[i] >= len)
			rv->comb_pos[i] = 0;
		float t = (float)len / (float)rate;
		float g = powf(10.0f, -3.0f * t / p->decay_time);
		float gh = powf(10.0f, -3.0f * t / (p->decay_time * p->decay_hf_ratio));
		rv->comb_g[i] = g;
		rv->comb_b[i] = rv_pole(g, gh, c);
		rv->comb_norm[i] = sqrtf(1.0f - g * g) / sqrtf((float)RV_COMBS);
	}
	/* all-passes: gain 0.7 at full diffusion (Schroeder's value), lengths x (1 + 0.043 x channel) */
	rv->ap_gain = 0.7f * p->diffusion / 100.0f;
	for (uint32_t ch = 0; ch < NGS2_MAX_CHANNELS; ch++)
		for (uint32_t k = 0; k < RV_APS; k++) {
			uint32_t len = (uint32_t)(RV_AP_MS[k] * (float)rate / 1000.0f * (1.0f + 0.043f * (float)ch) + 0.5f);
			len = len < 1 ? 1 : len > RV_AP_MAX ? RV_AP_MAX : len;
			rv->ap_len[ch][k] = len;
			if (rv->ap_pos[ch][k] >= len)
				rv->ap_pos[ch][k] = 0;
		}
	rv->dirty = false;
}

static bool is_lfe(uint32_t ch, uint32_t count) { return ch == 3 && (count == 6 || count == 8); }

/* the reverb voice's grain: its input (mixed by its sources into v->out) copied, the output
 * written over v->out */
static void reverb_process(struct ngs2_system *s, struct ngs2_voice *v, uint32_t g)
{
	struct ngs2_reverb *rv = v->rv;
	if (rv->dirty)
		reverb_make(rv, s->rate);
	uint32_t ic = in_channels(v), oc = v->channels;
	float *in = arena((size_t)ic * g);
	memcpy(in, v->out, (size_t)ic * g * sizeof(float));
	float level[NGS2_MAX_CHANNELS][NGS2_MAX_CHANNELS];
	uint32_t folded = 0;
	for (uint32_t c = 0; c < ic; c++)
		folded += !is_lfe(c, ic);
	float fold = folded ? 1.0f / sqrtf((float)folded) : 0.0f;
	for (uint32_t d = 0; d < oc; d++)
		for (uint32_t c = 0; c < ic; c++)
			level[d][c] = ic == oc ? (c == d ? 1.0f : 0.0f) : default_level(ic, c, oc, d);
	for (uint32_t n = 0; n < g; n++) {
		float x = 0.0f;
		for (uint32_t c = 0; c < ic; c++)
			if (!is_lfe(c, ic))
				x += in[(size_t)c * g + n];
		x *= fold;
		rv->room_s = (1.0f - rv->room_b) * x + rv->room_b * rv->room_s;
		x = rv->room_s;
		/* the ring holds the past RV_RING inputs; a delay of 0 is this sample */
#define RV_PAST(d) ((d) == 0 ? x : rv->ring[(rv->ring_pos + RV_RING - (d)) % RV_RING])
		float early = 0.0f;
		for (uint32_t k = 0; k < RV_TAPS; k++)
			early += rv->tap_g[k] * RV_PAST(rv->tap_d[k]);
		float late_in = RV_PAST(rv->late_d);
#undef RV_PAST
		rv->ring[rv->ring_pos] = x;
		rv->ring_pos = rv->ring_pos + 1 == RV_RING ? 0 : rv->ring_pos + 1;
		float late = 0.0f;
		for (uint32_t i = 0; i < RV_COMBS; i++) {
			float *buf = rv->comb[i];
			uint32_t pos = rv->comb_pos[i];
			float y = buf[pos];
			rv->comb_s[i] = (1.0f - rv->comb_b[i]) * y + rv->comb_b[i] * rv->comb_s[i];
			buf[pos] = late_in + rv->comb_g[i] * rv->comb_s[i];
			rv->comb_pos[i] = pos + 1 == rv->comb_len[i] ? 0 : pos + 1;
			late += rv->comb_norm[i] * y;
		}
		for (uint32_t d = 0; d < oc; d++) {
			float dry = 0.0f;
			for (uint32_t c = 0; c < ic; c++)
				dry += level[d][c] * in[(size_t)c * g + n];
			float wet = 0.0f;
			if (!is_lfe(d, oc)) {
				float t = late;
				for (uint32_t k = 0; k < RV_APS; k++) {
					float *buf = rv->ap[d][k];
					uint32_t pos = rv->ap_pos[d][k];
					float y = buf[pos] - rv->ap_gain * t;
					buf[pos] = t + rv->ap_gain * y;
					rv->ap_pos[d][k] = pos + 1 == rv->ap_len[d][k] ? 0 : pos + 1;
					t = y;
				}
				wet = rv->early_gain * early + rv->late_gain * t;
			}
			v->out[(size_t)d * g + n] = rv->dry * dry + rv->wet * wet;
		}
	}
}

/* ---- one render's voices (research/clean-room/av-audio.md 3.7) ---- */

static bool sounding(const struct ngs2_voice *v) { return v->state == ST_PLAYING || v->state == ST_STOPPED; }

/* one grain of voice v, after every voice that feeds it (a voice of the same system with a port
 * patched to it, a non-zero port volume and a setup). A voice renders once per render, only with a
 * setup and when playing or stopped: a sampler through the resampler, a reverb voice through the
 * reverberator (every grain, sources or not), a mixer passes its input on. `has`: the voice has
 * sound this grain; a mixer has some only when a source was mixed into it. A patch cycle stops, a
 * voice patched to itself included. */
static void render_voice(struct ngs2_system *s, struct ngs2_voice *v, uint32_t g, const void *ra)
{
	if (v->rendered)
		return;
	if (v->rendering && NGS2_MUTATION == 4)
		return;
	if (v->rendering)
		STOPF(ra, "libSceNgs2: a patch cycle through %s rack voice %u (no source gives the console's order)",
		      rack_name(v->rack->rack_id), v->index);
	v->has = false;
	if (!v->channels) {
		v->rendered = true;
		return;
	}
	v->rendering = true;
	uint32_t ic = in_channels(v), width = ic > v->channels ? ic : v->channels;
	v->out = arena((size_t)width * g);
	if (sounding(v)) {
		if (is_sampler(v)) {
			sampler_render(v, g, s->rate, v->out);
			v->has = true;
		} else if (is_mixer(v->rack->rack_id) || v->rack->rack_id == RACK_REVERB) {
			bool fed = NGS2_MUTATION == 9;
			for (int r = 0; r < NGS2_RACKS; r++) {
				struct ngs2_rack *k = g_racks[r];
				if (!k || k->sys != s)
					continue;
				for (uint32_t i = 0; i < k->max_voices; i++) {
					struct ngs2_voice *u = &k->voices[i];
					if (!u->channels || (NGS2_MUTATION == 8 && u == v))
						continue;
					for (uint32_t p = 0; p < k->max_ports; p++) {
						const struct ngs2_port *pt = &u->ports[p];
						if (pt->dest != v || pt->volume == 0.0f)
							continue;
						render_voice(s, u, g, ra);
						if (u->has) {
							mix_port(u, pt, v, g);
							fed = true;
						}
					}
				}
			}
			if (v->rack->rack_id == RACK_REVERB) {
				reverb_process(s, v, g);
				fed = true;             /* its tail */
			}
			v->has = fed;
		}
	}
	v->rendering = false;
	v->rendered = true;
}

/* the floats one render needs: every set-up voice's grain (input and output channels, the larger)
 * and a reverb voice's input copy, then each buffer's mix */
static size_t render_floats(const struct ngs2_system *s, const struct ngs2_render_buffer *bufs, uint32_t n)
{
	size_t total = 0;
	for (int r = 0; r < NGS2_RACKS; r++) {
		const struct ngs2_rack *k = g_racks[r];
		if (!k || k->sys != s)
			continue;
		for (uint32_t i = 0; i < k->max_voices; i++) {
			const struct ngs2_voice *v = &k->voices[i];
			if (!v->channels)
				continue;
			uint32_t ic = in_channels(v), width = ic > v->channels ? ic : v->channels;
			total += (size_t)(width + (k->rack_id == RACK_REVERB ? ic : 0)) * s->grain;
		}
	}
	for (uint32_t b = 0; b < n; b++)
		total += (size_t)bufs[b].num_channels * s->grain;
	return total;
}

/* the mastering gains reached: the next change ramps from them */
static void gains_reached(struct ngs2_voice *v)
{
	v->fbw_now = v->fbw;
	v->lfe_now = v->lfe;
}

/* a mastering voice's grain added into its buffer's mix (planar, o channels): the default map when
 * the counts differ (a mono voice included), then the gain of each buffer channel (decided
 * 2026-12-21). That is the full-band level, except for channel 3 when neither count is below 4: the
 * LFE level. A gain changed since the last render ramps linearly over
 * this grain from the value last applied (the first gain after a setup does not). */
static void master_into(struct ngs2_voice *v, float *mix, uint32_t o, uint32_t g)
{
	uint32_t c = v->channels;
	for (uint32_t d = 0; d < o; d++) {
		bool lfe = NGS2_MUTATION != 2 && d == 3 && c >= 4 && o >= 4;
		float from = lfe ? v->lfe_now : v->fbw_now, to = lfe ? v->lfe : v->fbw;
		float *y = mix + (size_t)d * g;
		for (uint32_t sc = 0; sc < c; sc++) {
			float level = c == o ? (sc == d ? 1.0f : 0.0f) : default_level(c, sc, o, d);
			if (level == 0.0f)
				continue;
			const float *x = v->out + (size_t)sc * g;
			if (from == to) {
				for (uint32_t i = 0; i < g; i++)
					y[i] += x[i] * level * to;
			} else {
				for (uint32_t i = 0; i < g; i++)
					y[i] += x[i] * level * (from + (to - from) * (float)(i + 1) / (float)g);
			}
		}
	}
	gains_reached(v);
}

/* one grain of a buffer's mix (planar) written interleaved in the buffer's type: F32L as it is,
 * F32B byte-swapped; I16 x 32767, a NaN as 0, held to -32767..32767, truncated toward zero, I16B
 * byte-swapped */
static void write_buffer(const struct ngs2_render_buffer *b, const float *mix, uint32_t g)
{
	uint32_t o = b->num_channels;
	for (uint32_t i = 0; i < g; i++)
		for (uint32_t d = 0; d < o; d++) {
			float x = mix[(size_t)d * g + i];
			size_t at = (size_t)i * o + d;
			if (b->waveform_type == WAVE_PCM_F32L || b->waveform_type == WAVE_PCM_F32B) {
				uint32_t bits;
				memcpy(&bits, &x, 4);
				if (b->waveform_type == WAVE_PCM_F32B)
					bits = __builtin_bswap32(bits);
				memcpy((uint8_t *)b->buffer + at * 4, &bits, 4);
			} else {
				float y = isnan(x) ? 0.0f : x * 32767.0f;
				y = y > 32767.0f ? 32767.0f : y < -32767.0f ? -32767.0f : y;
				uint16_t bits = (uint16_t)(int16_t)y;
				if (b->waveform_type == WAVE_PCM_I16B)
					bits = __builtin_bswap16(bits);
				memcpy((uint8_t *)b->buffer + at * 2, &bits, 2);
			}
		}
}

/* ---- the parameters' shared rules (research/clean-room/av-audio.md 3.3, 3.4) ---- */

#define NGS2_ERR_NULL_MATRIX_LEVELS  ((int)0x804A8030)
#define NGS2_ERR_INVALID_PEAK_MODE   ((int)0x804A8093)
#define PEAK_MODE_MAX                2u     /* 0 off, 1 peak, 2 RMS */

static void reverb_trace(const struct ngs2_voice *v, uint32_t port, const struct ngs2_port *pt, const char *what,
			 const void *ra);

/* x held to lo..hi; a NaN (and -0) kept as it is */
static float hold(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

/* the voice's port, or a stop for one past the rack's ports */
static struct ngs2_port *port_at(struct ngs2_voice *v, uint32_t port, const char *what, const void *ra)
{
	if (port >= v->rack->max_ports)
		STOPF(ra, "libSceNgs2: %s on port %u of a %s rack voice of %u ports", what, port,
		      rack_name(v->rack->rack_id), v->rack->max_ports);
	return &v->ports[port];
}

/* a matrix's levels: each held to -4..4 (NaN kept), up to 64, [destination x source channels +
 * source]; count 0 on a voice with no setup clears it back to the default map; a null level
 * pointer answers 0x804A8030 and keeps the matrix (decided 2026-12-21) */
static int set_matrix(struct ngs2_voice *v, uint32_t id, uint32_t count, const float *levels, const void *ra)
{
	if (id >= v->rack->max_matrices)
		STOPF(ra, "libSceNgs2: matrix %u of a %s rack voice of %u matrices", id, rack_name(v->rack->rack_id),
		      v->rack->max_matrices);
	if (count > NGS2_MATRIX_LEVELS)
		STOPF(ra, "libSceNgs2: %u matrix levels (a matrix holds %u)", count, NGS2_MATRIX_LEVELS);
	if (count == 0) {
		if (v->channels)
			STOPF(ra, "libSceNgs2: 0 matrix levels on a set-up voice (the console's answer is not known)");
		v->matrix_n[id] = 0;
		return NGS2_OK;
	}
	if (!levels)
		return NGS2_ERR_NULL_MATRIX_LEVELS;
	float *m = v->matrix + (size_t)id * NGS2_MATRIX_LEVELS;
	for (uint32_t k = 0; k < NGS2_MATRIX_LEVELS; k++)
		m[k] = k < count ? hold(levels[k], -MAX_MATRIX_LEVEL, MAX_MATRIX_LEVEL) : 0.0f;
	v->matrix_n[id] = count;
	return NGS2_OK;
}

static void set_port_volume(struct ngs2_voice *v, uint32_t port, float level, const void *ra)
{
	struct ngs2_port *pt = port_at(v, port, "a port volume", ra);
	pt->volume = hold(level, 0.0f, MAX_PORT_VOLUME);
	reverb_trace(v, port, pt, "port volume", ra);
}

/* a port's matrix: -1 the default map, else one of the rack's matrices */
static void set_port_matrix(struct ngs2_voice *v, uint32_t port, int32_t matrix, const void *ra)
{
	struct ngs2_port *pt = port_at(v, port, "a port matrix", ra);
	if (matrix != -1 && (matrix < 0 || (uint32_t)matrix >= v->rack->max_matrices))
		STOPF(ra, "libSceNgs2: port %u given matrix %d of %u", port, matrix, v->rack->max_matrices);
	pt->matrix = matrix;
}

/* the patch graph into a reverb voice, logged (the first 32 lines in all): which voice feeds it, on
 * which port, at which volume. A trace only, to measure how much of a title's sound goes through
 * the reverb (sdk/PROPOSAL-ngs2-reverb.md); nothing in the mix changes */
static unsigned g_reverb_traced;
static void reverb_trace(const struct ngs2_voice *v, uint32_t port, const struct ngs2_port *pt,
                         const char *what, const void *ra)
{
	if (!pt->dest || pt->dest->rack->rack_id != RACK_REVERB || g_reverb_traced >= 32)
		return;
	g_reverb_traced++;
	char w[48];
	where(ra, w, sizeof(w));
	printf("[ngs2] reverb trace: %s: %s rack voice %u port %u -> reverb voice %u, volume %.4f (from %s)\n",
	       what, rack_name(v->rack->rack_id), v->index, port, pt->dest->index, (double)pt->volume, w);
}

/* a port's patch (research/clean-room/av-audio.md 3.3, id 0x0005): a null destination cuts the
 * port; otherwise a voice handle, or a rack handle naming its voice 0, of a non-sampler rack of the
 * same system; the destination's input 0 only */
static void patch(struct ngs2_voice *v, const struct p_patch *p, const void *ra)
{
	struct ngs2_port *pt = port_at(v, p->port, "a patch", ra);
	if (p->dest_input_id != 0)
		STOPF(ra, "libSceNgs2: a patch into input %u (only input 0 is modelled)", p->dest_input_id);
	if (!p->dest_handle) {
		pt->dest = NULL;
		pt->dest_input = 0;
		return;
	}
	struct ngs2_voice *dest = find_voice(p->dest_handle);
	if (!dest) {
		struct ngs2_rack *k = find_rack(p->dest_handle);
		dest = k ? &k->voices[0] : NULL;
	}
	if (!dest || is_sampler(dest) || dest->rack->sys != v->rack->sys)
		STOPF(ra, "libSceNgs2: a patch from a %s rack voice %u to %#lx: not a voice of a mixer, reverb or "
		      "mastering rack of the same system", rack_name(v->rack->rack_id), v->index,
		      (unsigned long)p->dest_handle);
	pt->dest = dest;
	pt->dest_input = 0;
	reverb_trace(v, p->port, pt, "patch", ra);
}

/* a custom rack's module parameter: 0x40000000 | module id << 8 | slot (bits 0-4) */
static int module_param(struct ngs2_voice *v, const struct ngs2_param *h, const void *ra)
{
	const struct ngs2_rack *k = v->rack;
	uint32_t module = h->id >> 8 & 0xffu, slot = h->id & 0x1fu;
	if (h->id & 0xe0u)
		STOPF(ra, "libSceNgs2: module parameter 0x%x with bits 5-7 set", h->id);
	if (slot >= k->num_modules)
		return NGS2_ERR_INVALID_PARAM_ID;
	if (k->module_id[slot] != module) {
		if (k->rack_id == RACK_CSUBMIXER)
			return NGS2_ERR_INVALID_PARAM_ID;
		STOPF(ra, "libSceNgs2: module parameter 0x%x for a %s module, slot %u holds a %s module", h->id,
		      module_name(module), slot, module_name(k->module_id[slot]));
	}
	if (module != MOD_FILTER)
		STOPF(ra, "libSceNgs2: a %s module's parameter 0x%x (only the filter is modelled)", module_name(module),
		      h->id);
	if (h->size < 48)
		STOPF(ra, "libSceNgs2: filter module parameter 0x%x of %u bytes (48 or more)", h->id, h->size);
	v->filters_set |= 1u << slot;
	declare(v, h->id, "filter module", ra);
	return NGS2_OK;
}

/* the size a parameter's structure needs, 0 for an id Ariel does not know */
static size_t param_size(uint32_t id)
{
	switch (id) {
	case P_MATRIX_LEVELS: return sizeof(struct p_matrix_levels);
	case P_PORT_VOLUME: return sizeof(struct p_port_volume);
	case P_PORT_MATRIX: return sizeof(struct p_port_matrix);
	case P_PORT_DELAY: return sizeof(struct p_port_delay);
	case P_PATCH: return sizeof(struct p_patch);
	case P_EVENT: return sizeof(struct p_event);
	case P_CALLBACK: return sizeof(struct p_callback);
	case P_S_SETUP: return sizeof(struct p_sampler_setup);
	case P_S_BLOCKS: return sizeof(struct p_blocks);
	case P_S_EXIT_LOOP: return sizeof(struct ngs2_param);
	case P_S_PITCH: return sizeof(struct p_pitch);
	case P_S_PEAK_METER: case P_SM_PEAK_METER: return sizeof(struct p_peak_meter);
	case P_S_FILTER: return sizeof(struct p_filter);
	case P_SM_SETUP: case P_M_SETUP: return sizeof(struct p_mixer_setup);
	case P_SM_USER_FX: return sizeof(struct p_user_fx);
	case P_RV_SETUP: case P_CSM_SETUP: return sizeof(struct p_reverb_setup);
	case P_RV_I3DL2: return sizeof(struct p_reverb_i3dl2);
	case P_M_GAIN: return sizeof(struct p_master_gain);
	case P_M_OUTPUT: return sizeof(struct p_master_output);
	default: return 0;
	}
}

/* a custom sampler's and a custom mastering's own ids, and the base rack's id each one means: these
 * and no others (research/clean-room/av-audio.md 3.3); any other id is left as it is */
static const struct { uint32_t own, base; } k_custom_ids[] = {
	{ P_CS_SETUP, P_S_SETUP }, { P_CS_BLOCKS, P_S_BLOCKS }, { P_CS_EXIT_LOOP, P_S_EXIT_LOOP }, { P_CS_PITCH, P_S_PITCH },
	{ P_CM_SETUP, P_M_SETUP }, { P_CM_GAIN, P_M_GAIN }, { P_CM_OUTPUT, P_M_OUTPUT },
};
static uint32_t base_id(uint32_t id)
{
	if (NGS2_MUTATION == 7 && id >> 16 == RACK_CSAMPLER)
		return (id & 0xffffu) | RACK_SAMPLER << 16;
	for (size_t i = 0; i < sizeof(k_custom_ids) / sizeof(k_custom_ids[0]); i++)
		if (k_custom_ids[i].own == id)
			return k_custom_ids[i].base;
	return id;
}

static bool io_count_known(uint32_t n) { return n == 1 || n == 2 || n == 6 || n == 8; }

/* one parameter of a VoiceControl list (research/clean-room/av-audio.md 3.3): applied, declared or
 * a stop; 0 or the module's code */
static int apply_param(struct ngs2_voice *v, const struct ngs2_param *h, const void *ra)
{
	uint32_t vr = v->rack->rack_id, pr = h->id >> 16, id = h->id;
	if (id == P_S_FILTER && vr == RACK_CSAMPLER)
		return NGS2_ERR_INVALID_PARAM_ID;
	if (pr == 0x4000u) {
		if (!IS_CUSTOM(vr))
			STOPF(ra, "libSceNgs2: module parameter 0x%x to a %s rack voice", id, rack_name(vr));
		return module_param(v, h, ra);
	}
	if (pr && pr != vr)
		STOPF(ra, "libSceNgs2: parameter 0x%x (rack 0x%x) to a %s rack voice %u", id, pr, rack_name(vr), v->index);
	id = base_id(id);
	size_t need = param_size(id);
	if (!need)
		STOPF(ra, "libSceNgs2: parameter 0x%x on a %s rack voice %u (no source names it)", h->id, rack_name(vr),
		      v->index);
	if (h->size < need)
		STOPF(ra, "libSceNgs2: parameter 0x%x of %u bytes (its structure has %zu)", h->id, h->size, need);

	switch (id) {
	case P_MATRIX_LEVELS: {
		const struct p_matrix_levels *p = (const void *)h;
		return set_matrix(v, p->matrix_id, p->num_levels, p->levels, ra);
	}
	case P_PORT_VOLUME: {
		const struct p_port_volume *p = (const void *)h;
		set_port_volume(v, p->port, p->level, ra);
		return NGS2_OK;
	}
	case P_PORT_MATRIX: {
		const struct p_port_matrix *p = (const void *)h;
		set_port_matrix(v, p->port, p->matrix_id, ra);
		return NGS2_OK;
	}
	case P_PORT_DELAY: {
		const struct p_port_delay *p = (const void *)h;
		port_at(v, p->port, "a port delay", ra)->delay = p->num_samples;
		if (p->num_samples)
			declare(v, h->id, "port delay", ra);
		return NGS2_OK;
	}
	case P_PATCH:
		patch(v, (const void *)h, ra);
		return NGS2_OK;
	case P_EVENT:
		return voice_event(v, ((const struct p_event *)(const void *)h)->event_id, ra);
	case P_CALLBACK: {
		const struct p_callback *p = (const void *)h;
		if (p->flags & ~(CB_BLOCK_END | CB_BLOCK_REPEAT))
			STOPF(ra, "libSceNgs2: callback flags 0x%x (block end 0x1 and block repeat 0x2 are known)", p->flags);
		v->callback = p->callback;
		v->callback_data = p->callback_data;
		v->callback_flags = p->flags;
		return NGS2_OK;
	}
	case P_S_SETUP:
		sampler_setup(v, &((const struct p_sampler_setup *)(const void *)h)->format, ra);
		return NGS2_OK;
	case P_S_BLOCKS:
		return add_blocks(v, (const void *)h, ra);
	case P_S_EXIT_LOOP:
		for (uint32_t i = 0; NGS2_MUTATION != 5 && i < v->nqueue; i++)
			if (v->queue[i].info.num_repeats) {
				v->queue[i].info.num_repeats = 0;
				break;
			}
		return NGS2_OK;
	case P_S_PITCH: {
		float r = ((const struct p_pitch *)(const void *)h)->ratio;
		if (isnan(r))
			STOPF(ra, "libSceNgs2: a NaN pitch on voice %u", v->index);
		v->pitch = hold(r, 0.0f, MAX_PITCH);
		return NGS2_OK;
	}
	case P_S_PEAK_METER:
	case P_SM_PEAK_METER: {
		uint32_t mode = ((const struct p_peak_meter *)(const void *)h)->detect_type;
		if (mode > PEAK_MODE_MAX)
			return NGS2_ERR_INVALID_PEAK_MODE;
		v->peak_mode = mode;
		declare(v, h->id, "peak meter", ra);
		return NGS2_OK;
	}
	case P_S_FILTER: {
		const struct p_filter *p = (const void *)h;
		if (p->index >= v->rack->max_filters || p->index >= 32)
			STOPF(ra, "libSceNgs2: filter %u of a rack of %u filters", p->index, v->rack->max_filters);
		if (p->type)
			v->filters_set |= 1u << p->index;
		else
			v->filters_set &= ~(1u << p->index);
		declare(v, h->id, "filter", ra);
		return NGS2_OK;
	}
	case P_SM_SETUP: {
		const struct p_mixer_setup *p = (const void *)h;
		if (p->flags)
			STOPF(ra, "libSceNgs2: submixer setup flags 0x%x (not modelled)", p->flags);
		mixer_setup(v, p->num_io_channels, 0, ra);
		return NGS2_OK;
	}
	case P_SM_USER_FX:
		if (((const struct p_user_fx *)(const void *)h)->handler)
			STOPF(ra, "libSceNgs2: a submixer user effect handler (the title's effect is not called yet)");
		return NGS2_OK;
	case P_RV_SETUP: {
		const struct p_reverb_setup *p = (const void *)h;
		if (p->flags)
			STOPF(ra, "libSceNgs2: reverb setup flags 0x%x (not modelled)", p->flags);
		if (!io_count_known(p->num_input_channels) || !io_count_known(p->num_output_channels))
			STOPF(ra, "libSceNgs2: reverb setup of %u in, %u out (1, 2, 6 or 8 are mapped)", p->num_input_channels,
			      p->num_output_channels);
		mixer_setup(v, p->num_output_channels, p->num_input_channels, ra);
		reverb_reset(v->rv);
		return NGS2_OK;
	}
	case P_RV_I3DL2: {
		struct i3dl2 r;
		memcpy(&r, ((const struct p_reverb_i3dl2 *)(const void *)h)->i3dl2, sizeof(r));
		const float f[] = { r.wet, r.dry, r.decay_time, r.decay_hf_ratio, r.reflections_delay, r.reverb_delay,
				    r.diffusion, r.density, r.hf_reference };
		for (size_t i = 0; i < sizeof(f) / sizeof(f[0]); i++)
			if (isnan(f[i]))
				STOPF(ra, "libSceNgs2: a NaN in the I3DL2 values of reverb voice %u", v->index);
		if (r.reflection_pattern >= 1 && r.reflection_pattern <= 15)
			declare(v, h->id, "reflection pattern", ra);
		reverb_set(v->rv, &r);
		if (g_reverb_traced < 32) {
			g_reverb_traced++;
			printf("[ngs2] reverb trace: I3DL2 of reverb voice %u: wet %.4f dry %.4f room %d room_hf %d decay "
			       "%.4f s hf_ratio %.4f reflections %d at %.4f s reverb %d at %.4f s diffusion %.1f density "
			       "%.1f hf_ref %.1f Hz\n", v->index, (double)r.wet, (double)r.dry, r.room, r.room_hf,
			       (double)r.decay_time, (double)r.decay_hf_ratio, r.reflections, (double)r.reflections_delay,
			       r.reverb, (double)r.reverb_delay, (double)r.diffusion, (double)r.density,
			       (double)r.hf_reference);
		}
		return NGS2_OK;
	}
	case P_M_SETUP: {
		const struct p_mixer_setup *p = (const void *)h;
		if (p->flags)
			STOPF(ra, "libSceNgs2: mastering setup flags 0x%x (not modelled)", p->flags);
		mixer_setup(v, p->num_io_channels, 0, ra);
		return NGS2_OK;
	}
	case P_M_GAIN: {
		const struct p_master_gain *p = (const void *)h;
		v->fbw = hold(p->fbw_level, -MAX_MASTER_GAIN, MAX_MASTER_GAIN);
		v->lfe = hold(p->lfe_level, -MAX_MASTER_GAIN, MAX_MASTER_GAIN);
		if (!v->gain_given) {
			v->fbw_now = v->fbw;
			v->lfe_now = v->lfe;
			v->gain_given = true;
		}
		return NGS2_OK;
	}
	case P_M_OUTPUT:
		v->output_id = ((const struct p_master_output *)(const void *)h)->output_id;
		return NGS2_OK;
	case P_CSM_SETUP: {
		const struct p_reverb_setup *p = (const void *)h;
		if (p->flags || p->num_input_channels != p->num_output_channels)
			STOPF(ra, "libSceNgs2: custom submixer setup of %u in, %u out, flags 0x%x (equal counts, no flags)",
			      p->num_input_channels, p->num_output_channels, p->flags);
		mixer_setup(v, p->num_output_channels, 0, ra);
		return NGS2_OK;
	}
	default:
		STOPF(ra, "libSceNgs2: parameter 0x%x on a %s rack voice %u (no source names it)", h->id, rack_name(vr),
		      v->index);
	}
	return NGS2_OK;
}

/* sceNgs2VoiceControl(voice, list) (NID uu94irFOGpA; research/clean-room/av-audio.md 3.3): a null
 * list 0x804A8360 before an unknown voice 0x804A8203; the parameters apply in list order (each
 * header's next is the byte offset to the following one, 0 ends the list), the first non-zero
 * answer is returned and the rest of the list is not applied */
int sceNgs2VoiceControl(uintptr_t voice, const struct ngs2_param *list)
{
	ARIEL_CALL_HOT("%#lx, %p", (unsigned long)voice, (const void *)list);
	const void *ra = __builtin_return_address(0);
	if (!list)
		return NGS2_ERR_NULL_PARAM_LIST;
	lock();
	struct ngs2_voice *v = find_voice(voice);
	if (!v) {
		unlock();
		return NGS2_ERR_INVALID_VOICE_HANDLE;
	}
	int r = NGS2_OK;
	for (const struct ngs2_param *h = list; h; ) {
		r = apply_param(v, h, ra);
		if (r || !h->next)
			break;
		h = (const struct ngs2_param *)(const void *)((const uint8_t *)h + h->next);
	}
	unlock();
	return r;
}

/* ---- the voice commands (research/clean-room/av-audio.md 3.4) ---- */

/* a command's id: the command in the low 24 bits, a port's or a matrix's index in the top 8 */
static uint32_t cmd_kind(const struct ngs2_command *c) { return c->id & 0xffffffu; }
static uint32_t cmd_index(const struct ngs2_command *c) { return c->id >> 24; }
static bool volume_past_ports(const struct ngs2_voice *v, const struct ngs2_command *c)
{
	return cmd_kind(c) == C_PORT_VOLUME && cmd_index(c) >= v->rack->max_ports;
}

static int cmd_event(struct ngs2_voice *v, const struct ngs2_command *c, const void *ra)
{
	return voice_event(v, c->value.u, ra);
}
static int cmd_levels(struct ngs2_voice *v, const struct ngs2_command *c, const void *ra)
{
	return set_matrix(v, cmd_index(c), c->count, c->value.levels, ra);
}
static int cmd_volume(struct ngs2_voice *v, const struct ngs2_command *c, const void *ra)
{
	set_port_volume(v, cmd_index(c), c->value.f, ra);
	return NGS2_OK;
}
static int cmd_port_matrix(struct ngs2_voice *v, const struct ngs2_command *c, const void *ra)
{
	set_port_matrix(v, cmd_index(c), c->value.i, ra);
	return NGS2_OK;
}

#define CT_NOT_READ 0u          /* the command's type byte is not looked at */
static const struct command_rule {
	uint32_t kind, type;
	int (*apply)(struct ngs2_voice *v, const struct ngs2_command *c, const void *ra);
} k_commands[] = {
	{ C_EVENT, CT_NOT_READ, cmd_event },
	{ C_MATRIX_LEVELS, CT_FLOAT_ARRAY, cmd_levels },
	{ C_PORT_VOLUME, CT_NOT_READ, cmd_volume },
	{ C_PORT_MATRIX, CT_INT, cmd_port_matrix },
};

/* one command by its rule; a kind with no rule, or another value type, stops */
static int run_command(struct ngs2_voice *v, const struct ngs2_command *c, const void *ra)
{
	const struct command_rule *rule = k_commands, *end = k_commands + sizeof(k_commands) / sizeof(k_commands[0]);
	while (rule < end && rule->kind != cmd_kind(c))
		rule++;
	if (rule == end || (rule->type != CT_NOT_READ && rule->type != c->type))
		STOPF(ra, "libSceNgs2: voice command 0x%x of type 0x%x on a %s rack voice %u (no source names it)", c->id,
		      c->type, rack_name(v->rack->rack_id), v->index);
	return rule->apply(v, c, ra);
}

/* the port volumes a batch opens with, held back until the batch shows whether they may apply: the
 * last command of each port, and whether one named a port the voice lacks */
struct held_volumes {
	const struct ngs2_command *of_port[NGS2_MAX_PORTS];
	bool past_ports;
};
static void apply_held(struct ngs2_voice *v, const struct held_volumes *held, const void *ra)
{
	for (uint32_t p = 0; p < v->rack->max_ports; p++)
		if (held->of_port[p])
			cmd_volume(v, held->of_port[p], ra);
}

/* sceNgs2VoiceRunCommands(voice, commands, n) (NID AbYvTOZ8Pts): an unknown voice 0x804A8203. The
 * volumes at the head of the batch are held; when the batch is nothing else and one names a port the
 * voice lacks, the answer is 0x804A8357 and none applies (decided 2026-12-21: on any port count).
 * Other commands run in order, the first non-zero answer returned and the rest skipped. A volume
 * past the ports in a batch of several kinds stops the run wherever it stands, the skipped rest
 * included. */
int sceNgs2VoiceRunCommands(uintptr_t voice, const struct ngs2_command *cmds, size_t n)
{
	ARIEL_CALL_HOT("%#lx, %p, %zu", (unsigned long)voice, (const void *)cmds, n);
	const void *ra = __builtin_return_address(0);
	lock();
	struct ngs2_voice *v = find_voice(voice);
	if (!v) {
		unlock();
		return NGS2_ERR_INVALID_VOICE_HANDLE;
	}
	if (!cmds && n)
		STOPF(ra, "libSceNgs2: %zu voice commands at a null pointer (the console's answer is not known)", n);
	if (n > SIZE_MAX / sizeof(*cmds) && NGS2_MUTATION != 15)
		STOPF(ra, "libSceNgs2: %zu voice commands, more than the address space holds (the console's answer is not "
		      "known)", n);
	size_t i = 0;
	struct held_volumes held = { .past_ports = false };
	for (; i < n && cmd_kind(&cmds[i]) == C_PORT_VOLUME; i++) {
		if (volume_past_ports(v, &cmds[i]))
			held.past_ports = true;
		else
			held.of_port[cmd_index(&cmds[i])] = &cmds[i];
	}
	if (held.past_ports) {
		if (i < n && NGS2_MUTATION != 3)
			STOPF(ra, "libSceNgs2: a port volume past the %u ports of a %s rack voice, in a batch with other "
			      "commands (the console's answer is not known)", v->rack->max_ports,
			      rack_name(v->rack->rack_id));
		if (NGS2_MUTATION == 10)
			apply_held(v, &held, ra);
		unlock();
		return NGS2_ERR_INVALID_OUTPUT_INDEX;
	}
	apply_held(v, &held, ra);
	int r = NGS2_OK;
	for (; i < n && (!r || NGS2_MUTATION == 11); i++)
		r = run_command(v, &cmds[i], ra);
	for (; i < n; i++)
		if (volume_past_ports(v, &cmds[i]) && NGS2_MUTATION != 14)
			STOPF(ra, "libSceNgs2: a port volume past the %u ports of a %s rack voice, after a command that "
			      "answered 0x%x (the console's answer is not known)", v->rack->max_ports,
			      rack_name(v->rack->rack_id), (unsigned)r);
	unlock();
	return r;
}

/* sceNgs2VoiceGetState(voice, state, size) (NID -TOuuAQ-buE; research/clean-room/av-audio.md 3.5):
 * an unknown voice 0x804A8203, a size below 8 0x804A8011, a null state 0x804A8010, then the size
 * must be the rack's state (0x804A8011). The published flags at +0, the error code 0; a sampler's
 * envelope 1, peak 0 (the meter is declared), its counters and its block's user data and next byte
 * (an empty voice: the flags only); a custom sampler's decoded frames at +16 */
#define STATE_HEAD 8u
int sceNgs2VoiceGetState(uintptr_t voice, void *state, size_t size)
{
	ARIEL_CALL_HOT("%#lx, %p, %zu", (unsigned long)voice, state, size);
	const void *ra = __builtin_return_address(0);
	lock();
	struct ngs2_voice *v = find_voice(voice);
	int r = NGS2_OK;
	if (!v)
		r = NGS2_ERR_INVALID_VOICE_HANDLE;
	else if (size < STATE_HEAD)
		r = NGS2_ERR_INVALID_OUT_SIZE;
	else if (!state)
		r = NGS2_ERR_INVALID_OUT_ADDRESS;
	if (r) {
		unlock();
		return r;
	}
	uint32_t id = v->rack->rack_id;
	size_t want;
	switch (id) {
	case RACK_SAMPLER: want = sizeof(struct ngs2_sampler_state); break;
	case RACK_SUBMIXER: want = sizeof(struct ngs2_submixer_state); break;
	case RACK_CSAMPLER: want = 48; break;
	default: want = STATE_HEAD; break;     /* reverb, custom mastering; mastering and custom submixer: no source */
	}
	if (size != want) {
		bool known = id != RACK_MASTERING && id != RACK_CSUBMIXER;
		unlock();
		if (!known)
			STOPF(ra, "libSceNgs2: a %s voice state of %zu bytes (no source gives its size; 8 is taken)",
			      rack_name(id), size);
		return NGS2_ERR_INVALID_OUT_SIZE;
	}
	memset(state, 0, size);
	struct ngs2_voice_state head = { v->flags, 0 };
	memcpy(state, &head, sizeof(head));
	bool empty = v->state == ST_EMPTY;
	if (id == RACK_SAMPLER && !empty) {
		struct ngs2_sampler_state s;
		memset(&s, 0, sizeof(s));
		s.voice = head;
		s.envelope_height = 1.0f;
		s.peak_height = 0.0f;
		s.num_decoded_samples = v->decoded_samples;
		s.decoded_data_size = v->decoded_bytes;
		s.user_data = v->wave_user;
		s.waveform_data = v->wave_data;
		memcpy(state, &s, sizeof(s));
	} else if (id == RACK_CSAMPLER && !empty) {
		uint64_t decoded = v->decoded_samples;
		memcpy((uint8_t *)state + 16, &decoded, sizeof(decoded));
	}
	unlock();
	return NGS2_OK;
}

int sceNgs2VoiceGetStateFlags(uintptr_t voice, uint32_t *flags)
{
	ARIEL_CALL_HOT("%#lx, %p", (unsigned long)voice, (void *)flags);
	if (!flags)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	lock();
	struct ngs2_voice *v = find_voice(voice);
	int r = v ? NGS2_OK : NGS2_ERR_INVALID_VOICE_HANDLE;
	if (v)
		*flags = v->flags;
	unlock();
	return r;
}

/* bytes per sample of a render buffer type, 0 for a type the module refuses */
static uint32_t render_sample_bytes(uint32_t type)
{
	switch (type) {
	case WAVE_PCM_I16L: case WAVE_PCM_I16B: return 2;
	case WAVE_PCM_F32L: case WAVE_PCM_F32B: return 4;
	default: return 0;
	}
}

#define NGS2_MAX_RENDER_BUFFERS 31u

struct pending_call { ngs2_callback_fn fn; struct ngs2_callback_info info; };

/* sceNgs2SystemRender(system, buffers, n) (NID i0VnXM-C9fc; research/clean-room/av-audio.md 3.7):
 * one grain of every voice of the system into the title's buffers. The module's checks first (the
 * system, then n, then each buffer's type and pointer), then what Ariel cannot take stops (no
 * buffer, a channel count outside 1..8, a buffer shorter than one grain). After the mix: a stopped
 * voice becomes empty, every voice's flags are published, the render counts go up; the block
 * callbacks are called last, outside the lock, in the order the blocks ended or repeated. */
static unsigned g_render_trace = UINT32_MAX;     /* ARIEL_AUDIO_TRACE's period, read once */

int sceNgs2SystemRender(uintptr_t system, const struct ngs2_render_buffer *bufs, uint32_t n)
{
	ARIEL_CALL_HOT("%#lx, %p, %u", (unsigned long)system, (const void *)bufs, n);
	const void *ra = __builtin_return_address(0);
	lock();
	struct ngs2_system *s = find_system(system);
	int r = NGS2_OK;
	if (!s)
		r = NGS2_ERR_INVALID_SYSTEM_HANDLE;
	else if (n > NGS2_MAX_RENDER_BUFFERS)
		r = NGS2_ERR_INVALID_NUM_RENDER_BUF;
	for (uint32_t b = 0; !r && bufs && b < n; b++) {
		if (!render_sample_bytes(bufs[b].waveform_type))
			r = NGS2_ERR_INVALID_WAVEFORM_TYPE;
		else if (!bufs[b].buffer)
			r = NGS2_ERR_INVALID_RENDER_BUFFER;
	}
	if (r) {
		unlock();
		return r;
	}
	if (!bufs || !n) {
		unlock();
		STOPF(ra, "libSceNgs2: a render with %u buffer(s) at %p (what the module renders then is not known)", n,
		      (const void *)bufs);
	}
	uint32_t g = s->grain;
	for (uint32_t b = 0; b < n; b++) {
		const struct ngs2_render_buffer *rb = &bufs[b];
		if (rb->num_channels == 0 || rb->num_channels > NGS2_MAX_CHANNELS ||
		    rb->buffer_size < (size_t)g * rb->num_channels * render_sample_bytes(rb->waveform_type)) {
			unlock();
			STOPF(ra, "libSceNgs2: render buffer %u of %u channels and %zu bytes (one grain of %u frames)", b,
			      rb->num_channels, rb->buffer_size, g);
		}
	}

	/* the scratch */
	size_t need = render_floats(s, bufs, n);
	if (need > g_arena_cap) {
		float *grown = realloc(g_arena, need * sizeof(float));
		if (!grown) {
			unlock();
			ariel_stop("libSceNgs2: out of memory for a render's scratch\n");
		}
		g_arena = grown;
		g_arena_cap = need;
	}
	g_arena_used = 0;
	g_ncbs = 0;

	/* every voice, its sources first */
	for (int k = 0; k < NGS2_RACKS; k++)
		if (g_racks[k] && g_racks[k]->sys == s)
			for (uint32_t i = 0; i < g_racks[k]->max_voices; i++)
				g_racks[k]->voices[i].rendered = g_racks[k]->voices[i].rendering = false;
	for (int k = 0; k < NGS2_RACKS; k++)
		if (g_racks[k] && g_racks[k]->sys == s)
			for (uint32_t i = 0; i < g_racks[k]->max_voices; i++)
				render_voice(s, &g_racks[k]->voices[i], g, ra);

	/* the mastering voices into the buffers */
	float *mix[NGS2_MAX_RENDER_BUFFERS];
	for (uint32_t b = 0; b < n; b++)
		mix[b] = arena((size_t)bufs[b].num_channels * g);
	for (int k = 0; k < NGS2_RACKS; k++) {
		struct ngs2_rack *rk = g_racks[k];
		if (!rk || rk->sys != s || !is_mastering_rack(rk->rack_id))
			continue;
		for (uint32_t i = 0; i < rk->max_voices; i++) {
			struct ngs2_voice *v = &rk->voices[i];
			if (!v->has) {
				if (v->channels && sounding(v) && NGS2_MUTATION != 13)
					gains_reached(v);       /* a silent grain: the ramp passes unheard */
				continue;
			}
			if (v->output_id >= n) {
				unlock();
				STOPF(ra, "libSceNgs2: mastering voice %u writes buffer %u of %u", v->index, v->output_id, n);
			}
			master_into(v, mix[v->output_id], bufs[v->output_id].num_channels, g);
		}
	}
	for (uint32_t b = 0; b < n; b++)
		write_buffer(&bufs[b], mix[b], g);

	/* the states after the grain */
	for (int k = 0; k < NGS2_RACKS; k++) {
		struct ngs2_rack *rk = g_racks[k];
		if (!rk || rk->sys != s)
			continue;
		for (uint32_t i = 0; i < rk->max_voices; i++) {
			struct ngs2_voice *v = &rk->voices[i];
			if (v->state == ST_STOPPED)
				v->state = ST_EMPTY;
			uint32_t f = v->state;
			if (v->state == ST_PAUSED && is_sampler(v) && (v->flags & SF_PAUSED))
				f |= SF_PLAYING;        /* paused for a second render */
			if (v->state == ST_PLAYING && is_sampler(v) && v->accepts && v->starved)
				f |= SF_EMPTY;
			v->flags = f;
		}
		rk->renders++;
	}
	s->renders++;

	/* the callbacks to make, copied while the voices cannot change */
	struct pending_call *calls = NULL;
	unsigned ncalls = 0;
	if (g_ncbs) {
		calls = malloc(g_ncbs * sizeof(*calls));
		if (!calls) {
			unlock();
			ariel_stop("libSceNgs2: out of memory for the block callbacks\n");
		}
		for (unsigned i = 0; i < g_ncbs; i++) {
			const struct ngs2_voice *v = g_cbs[i].v;
			if (!v->callback || !(v->callback_flags & g_cbs[i].info.flag))
				continue;
			calls[ncalls].fn = v->callback;
			calls[ncalls].info = g_cbs[i].info;
			calls[ncalls].info.callback_data = v->callback_data;
			ncalls++;
		}
	}

	/* ARIEL_AUDIO_TRACE: each buffer's peak per window */
	if (g_render_trace == UINT32_MAX)
		g_render_trace = audio_trace_period(getenv("ARIEL_AUDIO_TRACE"));
	if (g_render_trace)
		for (uint32_t b = 0; b < n && b < NGS2_MAX_RENDER_BUFFERS; b++) {
			struct audio_trace closed;
			float pk = audio_trace_peak(mix[b], (size_t)bufs[b].num_channels * g, 1);
			if (audio_trace_add(&s->trace[b], ariel_process_start_us(), audio_trace_now_us(), g_render_trace, pk,
					    &closed))
				printf("[audiotrace] ngs2 system %u buffer %u: %llu-%llu s: %llu grains, %llu not silent, peak "
				       "%.4f\n", s->uid, b, (unsigned long long)(closed.window * g_render_trace),
				       (unsigned long long)((closed.window + 1) * g_render_trace),
				       (unsigned long long)closed.blocks, (unsigned long long)closed.loud, (double)closed.peak);
		}
	uint64_t renders = s->renders, ended = s->blocks_ended;
	uint32_t uid = s->uid;
	unlock();

	if (renders == 1)
		printf("[ngs2] system %u: first render, %u buffer(s), grain %u\n", uid, n, g);
	else if (renders % NGS2_LOG_RENDERS == 0)
		printf("[ngs2] system %u: %llu renders, %llu blocks ended so far\n", uid, (unsigned long long)renders,
		       (unsigned long long)ended);
	for (unsigned i = 0; i < ncalls; i++)
		calls[i].fn(&calls[i].info);
	free(calls);
	return NGS2_OK;
}

/* ---- Geom (Geom.cpp) ---- */
struct geom_vec { float x, y, z; };
struct geom_listener_param {
	struct geom_vec position, orient_front, orient_up, velocity;
	float sound_speed;
	uint32_t reserved[2];
};
_Static_assert(sizeof(struct geom_listener_param) == 60, "Ngs2GeomListenerParam");
struct geom_listener_work {
	float matrix[4][4];
	struct geom_vec velocity;
	float sound_speed;
	uint32_t coordinate;
	uint32_t reserved[3];
};
_Static_assert(sizeof(struct geom_listener_work) == 96, "Ngs2GeomListenerWork");
struct geom_source_param {
	struct geom_vec position, velocity, direction;
	float cone_inner_level, cone_inner_angle, cone_outer_level, cone_outer_angle;
	uint32_t rolloff_model;
	float rolloff_max_distance, rolloff_factor, rolloff_reference_distance;
	float doppler_factor, fbw_level, lfe_level, max_level, min_level, radius;
	uint32_t num_speakers, matrix_format;
	uint32_t reserved[2];
};
_Static_assert(sizeof(struct geom_source_param) == 108, "Ngs2GeomSourceParam");
struct geom_attribute {
	float pitch_ratio;
	float level[64];
	struct geom_vec a3d_position;
	float a3d_volume;
	uint32_t a3d_reserved[4];
	uint32_t reserved[4];
};
_Static_assert(sizeof(struct geom_attribute) == 308, "Ngs2GeomAttribute");

int sceNgs2GeomResetListenerParam(struct geom_listener_param *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	memset(p, 0, sizeof(*p));
	p->orient_front.z = 1.0f;
	p->orient_up.y = 1.0f;
	p->sound_speed = 343.0f;
	return NGS2_OK;
}

int sceNgs2GeomResetSourceParam(struct geom_source_param *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return NGS2_ERR_INVALID_OUT_ADDRESS;
	memset(p, 0, sizeof(*p));
	p->direction.z = 1.0f;
	p->cone_inner_level = 1.0f;
	p->cone_inner_angle = 360.0f;
	p->cone_outer_level = 1.0f;
	p->cone_outer_angle = 360.0f;
	p->rolloff_max_distance = 1000000.0f;
	p->rolloff_factor = 1.0f;
	p->rolloff_reference_distance = 1.0f;
	p->doppler_factor = 1.0f;
	p->fbw_level = 1.0f;
	p->lfe_level = 1.0f;
	p->max_level = 1.0f;
	p->num_speakers = 2;
	p->matrix_format = 2;
	return NGS2_OK;
}

/* ---- Geom: the listener's view and a source's attributes (research/clean-room/av-audio.md 3.9) ---- */

#define NGS2_ERR_INVALID_GEOM_WORK ((int)0x804A8010)
#define GEOM_FLAG_OTHER_HAND       1u
#define GEOM_SPEAKERS_MAX          8u
#define GEOM_LEVEL_ROW             8u     /* the attribute's level matrix: 8-wide rows */

static float v_dot(struct geom_vec a, struct geom_vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float v_len(struct geom_vec a) { return sqrtf(v_dot(a, a)); }
static bool v_finite(struct geom_vec a) { return isfinite(a.x) && isfinite(a.y) && isfinite(a.z); }
static struct geom_vec v_scale(struct geom_vec a, float k) { return (struct geom_vec){ a.x * k, a.y * k, a.z * k }; }
static struct geom_vec v_sub(struct geom_vec a, struct geom_vec b) { return (struct geom_vec){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static struct geom_vec v_cross(struct geom_vec a, struct geom_vec b)
{
	return (struct geom_vec){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

/* sceNgs2GeomCalcListener(param, work, flags) (NID 1WsleK-MTkE): a null parameter 0x804A8461, a
 * null work 0x804A8010, flags above 1 0x804A8463, in that order. Bad vectors (not finite, or a zero
 * front or up) and a sound speed not finite and positive stop the run (no console code). The work
 * is a world-to-listener transform: rows 0, 1, 2 the listener's right, up and front unit axes, each
 * row's column 3 minus that axis's dot product with the position, row 3 (0, 0, 0, 1). Up is made
 * perpendicular to front; when the two are parallel (a title passes front = up) another axis, the
 * world axis least along front, stands in for up (Ariel's choice). Right = up x front, so the reset
 * listener gives the identity; flags 1 (the other handedness) negates the right row. */
int sceNgs2GeomCalcListener(const struct geom_listener_param *p, struct geom_listener_work *w, uint32_t flags)
{
	ARIEL_CALL_HOT("%p, %p, %u", (const void *)p, (void *)w, flags);
	const void *ra = __builtin_return_address(0);
	if (!p)
		return NGS2_ERR_INVALID_GEOM_LISTENER;
	if (!w)
		return NGS2_ERR_INVALID_GEOM_WORK;
	if (flags > GEOM_FLAG_OTHER_HAND)
		return NGS2_ERR_INVALID_GEOM_FLAG;
	if (!v_finite(p->position) || !v_finite(p->orient_front) || !v_finite(p->orient_up) || !v_finite(p->velocity) ||
	    v_len(p->orient_front) == 0.0f || v_len(p->orient_up) == 0.0f || !isfinite(p->sound_speed) ||
	    p->sound_speed <= 0.0f)
		STOPF(ra, "libSceNgs2: a listener with a vector not finite, a zero front or up, or a sound speed of %g "
		      "(the console's answer is not known)", (double)p->sound_speed);
	struct geom_vec front = v_scale(p->orient_front, 1.0f / v_len(p->orient_front));
	struct geom_vec up = v_sub(p->orient_up, v_scale(front, v_dot(p->orient_up, front)));
	if (v_len(up) < 1e-6f * v_len(p->orient_up)) {
		/* up along front: the world axis least along front */
		float ax = fabsf(front.x), ay = fabsf(front.y), az = fabsf(front.z);
		struct geom_vec axis = ay <= ax && ay <= az ? (struct geom_vec){ 0, 1, 0 }
				     : ax <= az ? (struct geom_vec){ 1, 0, 0 } : (struct geom_vec){ 0, 0, 1 };
		up = v_sub(axis, v_scale(front, v_dot(axis, front)));
	}
	up = v_scale(up, 1.0f / v_len(up));
	struct geom_vec right = v_cross(up, front);
	if (flags & GEOM_FLAG_OTHER_HAND)
		right = v_scale(right, -1.0f);
	const struct geom_vec axes[3] = { right, up, front };
	memset(w, 0, sizeof(*w));
	for (int r = 0; r < 3; r++) {
		w->matrix[r][0] = axes[r].x;
		w->matrix[r][1] = axes[r].y;
		w->matrix[r][2] = axes[r].z;
		w->matrix[r][3] = -v_dot(axes[r], p->position);
	}
	w->matrix[3][3] = 1.0f;
	w->velocity = p->velocity;
	w->sound_speed = p->sound_speed;
	w->coordinate = flags;
	return NGS2_OK;
}

/* sceNgs2GeomApply(listener, source, attribute, flags) (NID eF8yRCC6W64): a null attribute
 * 0x804A8010; a null listener or source stops. No source gives the console's attributes: Ariel's
 * own pass-through (decided 2026-12-21): pitch 1, the source's position, its full-band level held
 * to its min..max level as the volume, the level matrix the identity over its speakers (held to
 * 1..8, 8-wide rows) at that volume, the rest 0. Distance, cone, panning and Doppler are not
 * modelled (said once). */
int sceNgs2GeomApply(const struct geom_listener_work *l, const struct geom_source_param *s, struct geom_attribute *out,
		     uint32_t flags)
{
	ARIEL_CALL_HOT("%p, %p, %p, %#x", (const void *)l, (const void *)s, (void *)out, flags);
	const void *ra = __builtin_return_address(0);
	if (!out)
		return NGS2_ERR_INVALID_GEOM_WORK;
	if (!l || !s)
		STOPF(ra, "libSceNgs2: GeomApply with a null listener %p or source %p", (const void *)l, (const void *)s);
	float volume = s->fbw_level;
	if (volume < s->min_level)
		volume = s->min_level;
	if (volume > s->max_level)
		volume = s->max_level;
	uint32_t speakers = s->num_speakers < 1 ? 1 : s->num_speakers > GEOM_SPEAKERS_MAX ? GEOM_SPEAKERS_MAX
											: s->num_speakers;
	memset(out, 0, sizeof(*out));
	out->pitch_ratio = 1.0f;
	for (uint32_t c = 0; c < speakers; c++)
		out->level[c * GEOM_LEVEL_ROW + c] = volume;
	out->a3d_position = s->position;
	out->a3d_volume = volume;
	static int said;
	if (!said++)
		printf("[ngs2] GeomApply: the source passes through (distance, cone, panning and Doppler are not "
		       "modelled; flags %#x)\n", flags);
	return NGS2_OK;
}
