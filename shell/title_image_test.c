/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title installed as a disk image, on the CPU (sdk/PROPOSAL-pkg-install.md step P4a-3).
 *
 * A package, app.pkg (step P4c), is judged beside the image: the order when a folder has more than one of the three, and a PS4
 * one, listed with its state "cannot run yet" and refused at the start before any program is called.
 *
 * 1. launcher/title_exe.h and its readers: a folder with app.exfat and sce_sys is a title for the library (lib_scan), the
 *    registration (reg_app) and Storage's list (dmg_why: nothing wrong); the library's signature changes with the image.
 *    Controls: the same folder with neither file is none of these; an eboot.bin beside the image wins; a folder of that
 *    name is no image.
 * 2. launcher/title_image.h with a stand-in for image-mount: the calls it makes, in order, for a start and an end; a mount
 *    left before; "in use" tried again; a refusal's reason; a program that never ends (left at the limit); none there.
 * The real program, a real image and the kernel: os/image/image-install-test.sh.
 */
#define _GNU_SOURCE
#include "launcher/library.h"
#include "launcher/register.h"
#include "launcher/slow_io.h"
#include "launcher/damaged.h"
#include "launcher/title_image.h"

static int fails;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}
static char top[64];
static void put(const char *rel, const char *text, mode_t mode)
{
	char p[PATH_MAX];
	snprintf(p, sizeof p, "%s/%s", top, rel);
	for (char *s = p + 1; (s = strchr(s, '/')); *s++ = '/') {
		*s = 0;
		mkdir(p, 0755);
	}
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
		chmod(p, mode);
	}
}
static const char *at(const char *rel)
{
	static char p[4][PATH_MAX];
	static unsigned k;
	k = (k + 1) % 4;
	snprintf(p[k], sizeof p[k], "%s/%s", top, rel);
	return p[k];
}
static bool calls(const char *want)
{
	char b[1024] = "";
	FILE *f = fopen(at("calls"), "r");
	if (f) {
		b[fread(b, 1, sizeof b - 1, f)] = 0;
		fclose(f);
	}
	unlink(at("calls"));
	if (strcmp(b, want))
		printf("        calls: %s        want:  %s", b, want);
	return !strcmp(b, want);
}

int main(void)
{
	static struct lib_title t[8];
	const struct lib_geom g = lib_geom_for(540);
	char id[32], run[512], why[256], want[1024];
	snprintf(top, sizeof top, "/tmp/title-image-XXXXXX");
	if (!mkdtemp(top))
		return 2;
#define PARAM(i) "{\"titleId\":\"" i "\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"Name " i "\"}}}"
	put("app/PPSA00001/app.exfat", "image", 0644);
	put("app/PPSA00001/sce_sys/param.json", PARAM("PPSA00001"), 0644);
	put("app/PPSA00002/sce_sys/param.json", PARAM("PPSA00002"), 0644);
	put("app/PPSA00003/eboot.bin", "code", 0644);
	put("app/PPSA00003/app.exfat", "image", 0644);
	put("app/PPSA00003/sce_sys/param.json", PARAM("PPSA00003"), 0644);
	put("app/PPSA00004/app.exfat/x", "a folder", 0644);
	put("app/PPSA00004/sce_sys/param.json", PARAM("PPSA00004"), 0644);

	const int n = lib_scan(at("app"), &g, t, 8);
	expect(n == 2 && !strcmp(t[0].name, "Name PPSA00001") && !strcmp(t[0].id, "PPSA00001") && !strcmp(t[1].id, "PPSA00003"),
	       "the library lists the image's title by its name, and neither folder without one");
	expect(reg_app(at("app/PPSA00001"), id, sizeof id) == 1 && !strcmp(id, "PPSA00001"), "the registration takes it");
	expect(!reg_app(at("app/PPSA00002"), id, sizeof id) && !reg_app(at("app/PPSA00004"), id, sizeof id),
	       "control: not a folder with no image, nor one where app.exfat is a folder");
	expect(!dmg_why(at("app/PPSA00001"), true), "Storage does not call it damaged");
	const char *no = dmg_why(at("app/PPSA00002"), true);
	expect(no && !strcmp(no, "No eboot.bin"), "control: the folder with neither is called damaged");
	expect(!strcmp(title_exe_name(at("app/PPSA00003")), TITLE_EXE) && !strcmp(title_exe_name(at("app/PPSA00001")), TITLE_IMAGE),
	       "an eboot.bin beside the image wins");
	const uint64_t s0 = lib_signature(at("app"));
	put("app/PPSA00001/app.exfat", "another image", 0644);
	const uint64_t s1 = lib_signature(at("app"));
	unlink(at("app/PPSA00001/app.exfat"));
	const uint64_t s2 = lib_signature(at("app"));
	expect(s0 != s1 && s1 != s2 && s0 != s2, "the library's signature changes with the image, and when it is gone");
	put("app/PPSA00001/app.exfat", "image", 0644);

	/* a package: the same readers; a PS4 one's state */
	put("pk/PPSA00011/app.pkg", "\x7f" "FIH, a package", 0644);
	put("pk/PPSA00011/sce_sys/param.json", PARAM("PPSA00011"), 0644);
	put("pk/CUSA00012/app.pkg", "\x7f" "CNT, a package", 0644);
	put("pk/CUSA00012/sce_sys/param.json", PARAM("CUSA00012"), 0644);
	put("pk/CUSA00012/sce_sys/param.sfo", "sfo", 0644);
	put("pk/PPSA00013/app.pkg", "\x7f" "CNT", 0644);
	put("pk/PPSA00013/eboot.bin", "code", 0644);
	put("pk/PPSA00013/sce_sys/param.json", PARAM("PPSA00013"), 0644);
	static struct lib_title pk[8];
	expect(lib_scan(at("pk"), &g, pk, 8) == 3 && !strcmp(pk[0].id, "CUSA00012") && pk[0].ps4 && !strcmp(pk[1].id, "PPSA00011") && !pk[1].ps4 && !pk[2].ps4,
	       "packages listed; \"cannot run yet\" is the PS4 one's alone, not a folder's with an eboot.bin beside it");
	expect(reg_app(at("pk/PPSA00011"), id, sizeof id) == 1 && reg_app(at("pk/CUSA00012"), id, sizeof id) == 1 && !strcmp(id, "CUSA00012") &&
	       !dmg_why(at("pk/PPSA00011"), true) && !dmg_why(at("pk/CUSA00012"), true), "registered, and not damaged");
	expect(!strcmp(title_exe_name(at("pk/PPSA00013")), TITLE_EXE), "an eboot.bin beside a package wins");
	put("pk/PPSA00011/app.exfat", "image", 0644);
	expect(!strcmp(title_exe_name(at("pk/PPSA00011")), TITLE_PACKAGE), "a package beside an image wins");
	const uint64_t p0 = lib_signature(at("pk"));
	put("pk/PPSA00011/app.pkg", "\x7f" "FIH, another package", 0644);
	expect(p0 != lib_signature(at("pk")), "the library's signature changes with the package");
	unlink(at("pk/PPSA00011/app.exfat"));
	/* the file's bytes say what it is, not its name */
	put("nm/CUSA00021/app.exfat", "\x7f" "CNT, a package", 0644);
	put("nm/CUSA00021/sce_sys/param.json", PARAM("CUSA00021"), 0644);
	put("nm/PPSA00022/app.exfat", "\x7f" "FIH, a package", 0644);
	put("nm/PPSA00022/sce_sys/param.json", PARAM("PPSA00022"), 0644);
	static struct lib_title nm[8];
	expect(lib_scan(at("nm"), &g, nm, 8) == 2 && nm[0].ps4 && !nm[1].ps4, "a PS4 package named app.exfat is known as one, a PS5 one not");
	expect(!strcmp(title_file_word(at("nm/PPSA00022")), "package") && !strcmp(title_file_word(at("pk/PPSA00011")), "package") &&
	       !strcmp(title_file_word(at("app/PPSA00001")), "disk image"), "a notice says \"package\" of a package, \"disk image\" of an image");

	/* the stand-in: $busy unmounts say "in use" first; the image's text "bad": refused; "stuck": never ends */
	char prog[2048];
	snprintf(prog, sizeof prog, "#!/bin/sh\nT=%s\necho \"$*\" >> $T/calls\n"
	         "if [ \"$1\" = -u ]; then [ -s $T/busy ] && { cut -c2- < $T/busy > $T/b2; mv $T/b2 $T/busy; [ -n \"$(cat $T/busy)\" ] && "
	         "{ echo 'image-mount: it is in use' >&2; exit 1; }; }; rmdir $T/mnt/$2-app0; exit; fi\n"
	         "case \"$(cat \"$1\")\" in bad) echo 'image-mount: the image is cut' >&2; exit 3;; stuck) exec sleep 30;; esac\n"
	         "mkdir -p $T/mnt/$2-app0\n", top);
	put("image-mount", prog, 0755);
	char mp[128], pg[128];
	snprintf(mp, sizeof mp, "%s", at("mnt"));
	snprintf(pg, sizeof pg, "%s", at("image-mount"));
	struct title_image m = { .prog = pg, .top = mp };
	bool up = title_image_up(&m, at("app/PPSA00001"), "PPSA00001", run, sizeof run, why, sizeof why);
	snprintf(want, sizeof want, "%s/app/PPSA00001/app.exfat PPSA00001\n", top);
	expect(up && !strcmp(run, at("mnt/PPSA00001-app0")) && !access(run, F_OK) && calls(want), "a start mounts it and runs from the mount");
	put("busy", "xxx", 0644);
	title_image_down(&m);
	expect(access(run, F_OK) && !m.name[0] && calls("-u PPSA00001\n-u PPSA00001\n-u PPSA00001\n"), "an end unmounts it, \"in use\" tried again");
	title_image_down(&m);
	expect(calls(""), "control: nothing mounted, nothing called");
	mkdir(at("mnt/PPSA00001-app0"), 0755);
	up = title_image_up(&m, at("app/PPSA00001"), "PPSA00001", run, sizeof run, why, sizeof why);
	snprintf(want, sizeof want, "-u PPSA00001\n%s/app/PPSA00001/app.exfat PPSA00001\n", top);
	expect(up && calls(want), "a mount left before is undone first");
	title_image_down(&m);
	unlink(at("calls"));
	up = title_image_up(&m, at("app/PPSA00003"), "PPSA00003", run, sizeof run, why, sizeof why);
	expect(up && !strcmp(run, at("app/PPSA00003")) && !m.name[0] && calls(""), "control: a plain folder runs from itself, nothing called");
	up = title_image_up(&m, at("pk/PPSA00011"), "PPSA00011", run, sizeof run, why, sizeof why);
	snprintf(want, sizeof want, "%s/pk/PPSA00011/app.pkg PPSA00011\n", top);
	expect(up && calls(want), "a package's start mounts app.pkg");
	title_image_down(&m);
	expect(calls("-u PPSA00011\n"), "and its end unmounts it");
	up = title_image_up(&m, at("pk/CUSA00012"), "CUSA00012", run, sizeof run, why, sizeof why);
	expect(!up && !m.name[0] && !strcmp(why, TITLE_PS4_WHY) && calls(""), "a PS4 title: refused with its reason, nothing called");
	up = title_image_up(&m, at("nm/CUSA00021"), "CUSA00021", run, sizeof run, why, sizeof why);
	expect(!up && !m.name[0] && !strcmp(why, TITLE_PS4_WHY) && calls(""), "a PS4 title named app.exfat: the same");
	put("app/PPSA00001/app.exfat", "bad", 0644);
	up = title_image_up(&m, at("app/PPSA00001"), "PPSA00001", run, sizeof run, why, sizeof why);
	expect(!up && !m.name[0] && !strcmp(why, "the image is cut"), "a refused image: no start, its reason");
	put("app/PPSA00001/app.exfat", "stuck", 0644);
	m.wait_ms = 100;
	const uint64_t t0 = slow_now();
	up = title_image_up(&m, at("app/PPSA00001"), "PPSA00001", run, sizeof run, why, sizeof why);
	expect(!up && !strcmp(why, "its drive does not answer") && slow_now() - t0 < 3000000000ull, "a program that does not end is left at the limit");
	m.prog = "/none";
	up = title_image_up(&m, at("app/PPSA00001"), "PPSA00001", run, sizeof run, why, sizeof why);
	expect(!up && !strcmp(why, "the disk image's program could not run"), "no program there: said so");
	up = title_image_up(&m, at("app/PPSA00001"), "123456789012345678901234567890123", run, sizeof run, why, sizeof why);
	expect(!up && strstr(why, "title id"), "a title id too long for a mount: said so");
	snprintf(prog, sizeof prog, "rm -rf %s", top);
	if (system(prog))
		fails++;
	printf("title_image_test: %d failure(s)\n", fails);
	return fails != 0;
}
