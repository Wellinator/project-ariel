// SPDX-License-Identifier: MIT
/*
 * ArielOS - boot-picture: the launcher's boot screen at rest (DESIGN.md "Boot": the lockup on
 * deep-trench) on the firmware's framebuffer, from the bring-up's first step until amdgpu takes the
 * screen. Built by the package ariel-init, installed as /usr/lib/arielos/boot-picture.
 *
 *   boot-picture draw     tty1 put in KD_GRAPHICS, then the picture written to /dev/fb0; one line
 *                         (the marker's detail). Exit 0 drawn; 2 skipped (no /dev/fb0, a pixel
 *                         format it does not write, a screen narrower than the lockup); 1 failed.
 *   boot-picture text     tty1 back in KD_TEXT (the console's text drawn again). Exit 0, or 1.
 *   boot-picture expect   the picture /dev/fb0's mode gets, as a binary PPM (P6) on stdout, nothing
 *                         drawn and tty1 untouched (the QEMU test's reference, judgement 21).
 *
 * The picture is the launcher's own, not a new design: shell/launcher/boot.h's boot_bake() (the
 * lockup baked composed, deep-trench, the ink, the moon, 4 x 4 samples a pixel, in the Aurora theme
 * as shell/launcher/library.h bakes it) for a screen yres lines tall, at the launcher's place:
 * boot_box_for(yres) (centre 960, 520 of the 1080-line grid, 360 lines tall) moved right by
 * home.h's grid_ox() (the 1920-wide grid scaled by yres / 1080, centred on a wider screen; restated
 * below), the rest deep-trench rgb(2, 10, 16) (layout.h ui_themes[UI_AURORA].deep).
 *
 * The framebuffer is the kernel's simpledrm on the firmware's EFI GOP buffer (CONFIG_DRM_SIMPLEDRM,
 * CONFIG_SYSFB_SIMPLEFB: drivers/firmware/sysfb.c sysfb_init registers a "simple-framebuffer"
 * device, drivers/gpu/drm/sysfb/simpledrm.c binds it), through its fbdev emulation (/dev/fb0,
 * fix.id "simpledrmdrmfb": drm_fb_helper.c:1709). Why the fbdev node and not a DRM dumb buffer: a
 * dumb buffer shown by SETCRTC lives as long as the program's DRM file. At its close
 * drm_fb_release (drm_framebuffer.c:790) removes the program's framebuffers, which takes the one
 * being shown off its plane, and the last close (drm_file.c:406, drm_lastclose ->
 * drm_client_dev_restore) puts the fbdev's own buffer back on the screen. The fbdev's buffer is the
 * kernel's: write(2) lands in it and marks the damage (drm_fbdev_shmem.c:38,
 * FB_GEN_DEFAULT_DEFERRED_SYSMEM_OPS), the last close flushes it to the screen
 * (fb_chrdev.c:368-377 -> fb_defio.c:436-446, flush_delayed_work), and nothing restores anything
 * when the program exits: the picture stays until amdgpu's probe removes simpledrm
 * (amdgpu_device.c:4713 aperture_remove_conflicting_pci_devices -> aperture.c:347-360,
 * sysfb_disable and the detach of every device on amdgpu's BARs).
 *
 * The console's text kept off the picture: fbcon draws into the same buffer. KDSETMODE KD_GRAPHICS
 * on tty1 (vt_ioctl.c:376-381, root's CAP_SYS_TTY_CONFIG: vt_ioctl.c:742) runs
 * do_blank_screen(1) (vt_ioctl.c:252-280, vt.c:4618-4643): the cursor hidden, console_blanked set,
 * so a tty write updates no pixel (vt.c:284-287 con_should_update); fbcon_blank with mode_switch
 * sets par->graphics and touches no pixel (fbcon.c:2234-2273, fbcon_is_active false: fbcon.c:
 * 287-293), and its mode_switch branch stops the cursor's blink work, fb_flashcursor
 * (fbcon.c:372-398), through fbcon_del_cursor_work (fbcon.c:2268-2269, 421);
 * the kernel's own messages skip a console not in KD_TEXT (vt.c:3406). The mode stays after the
 * program exits: it is the console's state, not the file's, reset only by reset_vc (vt_ioctl.c:965,
 * a VT switch under VT_PROCESS, SAK, a console's first init). `boot-picture text` (the bring-up,
 * once amdgpu has the screen or when the GPU step failed) puts KD_TEXT back: do_unblank_screen(1)
 * and fbcon redraws the console's text.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "boot.h"
#include "layout.h"

#define FB_NODE  "/dev/fb0"
#define TTY_NODE "/dev/tty1"

/* shell/launcher/home.h grid_ox(), restated (home.h pulls the whole launcher): the design grid's
 * left on the screen, the 1920 x 1080 grid scaled by h / 1080 and centred on a wider screen. */
static int grid_left(unsigned w, unsigned h)
{
	const int gw = (int)((long)UI_GRID_W * (long)h / 1080);

	return (int)w > gw ? ((int)w - gw) / 2 : 0;
}

struct mode {
	struct fb_var_screeninfo var;
	struct fb_fix_screeninfo fix;
	unsigned w, h, bpp;     /* bpp in bytes */
};

/* The fbdev's mode; 0, or 2 (skipped, *why set). */
static int mode_of(int fd, struct mode *m, char *why, size_t n)
{
	memset(m, 0, sizeof *m);
	if (ioctl(fd, FBIOGET_VSCREENINFO, &m->var) || ioctl(fd, FBIOGET_FSCREENINFO, &m->fix)) {
		snprintf(why, n, "FBIOGET_*SCREENINFO: %s", strerror(errno));
		return 2;
	}
	m->w = m->var.xres;
	m->h = m->var.yres;
	m->bpp = m->var.bits_per_pixel / 8;
	if (m->fix.type != FB_TYPE_PACKED_PIXELS || m->fix.visual != FB_VISUAL_TRUECOLOR ||
	    (m->var.bits_per_pixel != 16 && m->var.bits_per_pixel != 24 && m->var.bits_per_pixel != 32) ||
	    m->var.red.length > 8 || m->var.green.length > 8 || m->var.blue.length > 8 ||
	    m->var.red.length == 0 || m->var.green.length == 0 || m->var.blue.length == 0) {
		snprintf(why, n, "%.16s: type %u visual %u %u bpp: not a true-colour format it writes",
			 m->fix.id, m->fix.type, m->fix.visual, m->var.bits_per_pixel);
		return 2;
	}
	if (m->w == 0 || m->h == 0 || m->fix.line_length < m->w * m->bpp ||
	    (size_t)m->fix.line_length * (m->var.yoffset + m->h) > m->fix.smem_len) {
		snprintf(why, n, "%.16s: %ux%u, pitch %u, %u bytes: inconsistent", m->fix.id, m->w, m->h,
			 m->fix.line_length, m->fix.smem_len);
		return 2;
	}
	return 0;
}

/* The picture, w x h RGBA (opaque); 0, or 2 (the screen narrower than the lockup's box). */
static int compose(uint8_t **out, unsigned w, unsigned h, char *why, size_t n)
{
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const struct boot_box b = boot_box_for(h);
	const int x0 = grid_left(w, h) + b.x;
	uint8_t *p;
	size_t i;

	*out = NULL;
	if (x0 < 0 || b.y < 0 || (unsigned)x0 + b.w > w || (unsigned)b.y + b.h > h) {
		snprintf(why, n, "%ux%u: the lockup's box %ux%u at (%d, %d) is not inside", w, h, b.w, b.h, x0, b.y);
		return 2;
	}
	p = malloc((size_t)w * h * 4);
	if (!p) {
		snprintf(why, n, "%ux%u: out of memory", w, h);
		return 1;
	}
	for (i = 0; i < (size_t)w * h; i++) {
		p[i * 4 + 0] = (uint8_t)(th->deep.rgb >> 16);
		p[i * 4 + 1] = (uint8_t)(th->deep.rgb >> 8);
		p[i * 4 + 2] = (uint8_t)th->deep.rgb;
		p[i * 4 + 3] = 255;
	}
	if (boot_bake(p, w, (unsigned)x0, (unsigned)b.y, h, th)) {
		free(p);
		snprintf(why, n, "boot_bake refused %ux%u", w, h);
		return 1;
	}
	*out = p;
	snprintf(why, n, "the lockup %ux%u at (%d, %d)", b.w, b.h, x0, b.y);
	return 0;
}

/* One 8-bit channel to the fbdev's field (the top bits kept, as the field is narrower). */
static uint32_t field(unsigned v, const struct fb_bitfield *f)
{
	return (uint32_t)(v >> (8 - f->length)) << f->offset;
}

static int draw(void)
{
	char why[200], where[200];
	struct mode m;
	uint8_t *rgba, *buf;
	size_t size, off = 0;
	int fd, tty, r;

	fd = open(FB_NODE, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		printf("skipped: %s: %s (no firmware framebuffer)\n", FB_NODE, strerror(errno));
		return 2;
	}
	r = mode_of(fd, &m, why, sizeof why);
	if (r == 0)
		r = compose(&rgba, m.w, m.h, where, sizeof where);
	else
		snprintf(where, sizeof where, "%s", why);
	if (r) {
		printf("%s%s\n", r == 2 ? "skipped: " : "FAIL ", where);
		close(fd);
		return r;
	}
	size = (size_t)m.fix.line_length * m.h;
	buf = calloc(1, size);
	if (!buf) {
		printf("FAIL %ux%u: out of memory\n", m.w, m.h);
		free(rgba);
		close(fd);
		return 1;
	}
	for (unsigned y = 0; y < m.h; y++)
		for (unsigned x = 0; x < m.w; x++) {
			const uint8_t *s = rgba + ((size_t)y * m.w + x) * 4;
			const uint32_t v = field(s[0], &m.var.red) | field(s[1], &m.var.green) | field(s[2], &m.var.blue) |
					   (m.var.transp.length ? field(255, &m.var.transp) : 0);
			uint8_t *d = buf + (size_t)y * m.fix.line_length + (size_t)x * m.bpp;

			for (unsigned k = 0; k < m.bpp; k++) /* the fbdev's pixels are little-endian */
				d[k] = (uint8_t)(v >> (8 * k));
		}
	free(rgba);
	/* The console off the picture first: from here fbcon draws nothing (the file's header). */
	tty = open(TTY_NODE, O_RDWR | O_NOCTTY | O_CLOEXEC);
	if (tty >= 0 && ioctl(tty, KDSETMODE, KD_GRAPHICS) != 0) {
		printf("FAIL KDSETMODE KD_GRAPHICS on %s: %s (nothing drawn)\n", TTY_NODE, strerror(errno));
		close(tty);
		free(buf);
		close(fd);
		return 1;
	}
	if (tty >= 0)
		close(tty);
	if (lseek(fd, (off_t)m.var.yoffset * m.fix.line_length, SEEK_SET) < 0) {
		printf("FAIL lseek %s: %s\n", FB_NODE, strerror(errno));
		free(buf);
		close(fd);
		return 1;
	}
	while (off < size) {
		ssize_t w = write(fd, buf + off, size - off);

		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			printf("FAIL write %s at %zu of %zu: %s\n", FB_NODE, off, size, w < 0 ? strerror(errno) : "short");
			free(buf);
			close(fd);
			return 1;
		}
		off += (size_t)w;
	}
	free(buf);
	if (close(fd) != 0) {
		printf("FAIL close %s: %s\n", FB_NODE, strerror(errno));
		return 1;
	}
	printf("ok %ux%u %.16s %u bpp, %s, %s %s\n", m.w, m.h, m.fix.id, m.var.bits_per_pixel, where, TTY_NODE,
	       tty >= 0 ? "in KD_GRAPHICS" : "absent (no console)");
	return 0;
}

static int text(void)
{
	int tty = open(TTY_NODE, O_RDWR | O_NOCTTY | O_CLOEXEC);

	if (tty < 0 || ioctl(tty, KDSETMODE, KD_TEXT) != 0) {
		printf("FAIL KDSETMODE KD_TEXT on %s: %s\n", TTY_NODE, strerror(errno));
		if (tty >= 0)
			close(tty);
		return 1;
	}
	close(tty);
	printf("ok %s in KD_TEXT\n", TTY_NODE);
	return 0;
}

static int expect(void)
{
	char why[200];
	struct mode m;
	uint8_t *rgba;
	int fd = open(FB_NODE, O_RDONLY | O_CLOEXEC), r;

	if (fd < 0) {
		fprintf(stderr, "%s: %s\n", FB_NODE, strerror(errno));
		return 2;
	}
	r = mode_of(fd, &m, why, sizeof why);
	close(fd);
	if (r == 0)
		r = compose(&rgba, m.w, m.h, why, sizeof why);
	if (r) {
		fprintf(stderr, "%s\n", why);
		return r;
	}
	printf("P6\n%u %u\n255\n", m.w, m.h);
	for (size_t i = 0; i < (size_t)m.w * m.h; i++)
		fwrite(rgba + i * 4, 1, 3, stdout);
	free(rgba);
	return fflush(stdout) == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "draw"))
		return draw();
	if (argc == 2 && !strcmp(argv[1], "text"))
		return text();
	if (argc == 2 && !strcmp(argv[1], "expect"))
		return expect();
	fprintf(stderr, "usage: boot-picture draw | text | expect\n");
	return 2;
}
