/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title loader: the user's options for this title, written into its modules in memory
 * (sdk/PROPOSAL-title-speed-options.md, step 3). The title's files are never changed.
 *
 * With at least one --title-option, and only then, option_load_apply reads <files>/<title id>.json
 * (loader/option_file.h). When a choice is not the default it hashes every module the file names, the ones
 * the title loads later included, picks the version, checks every write of every option, and only then
 * makes the first one. It runs after module_load of the start modules and before module_link.
 *
 * An option is applied whole or not at all. One that is not applied never stops the title's start, and one
 * that is applied cannot make one of the loader's later checks fail: the tables, the relocations and the process
 * parameters are closed to it. Ariel still reads two things of the title after it, for the title: the
 * thread-local data's first values (PT_TLS) and the unwind tables (.eh_frame). They are open to an option, as
 * all of the title's own code and data. Not applied, by name:
 * - every option, when a module is already relocated or protected (a call in the wrong place);
 * - every option, when param.json's title id is not four letters and five digits;
 * - a version of the title whose modules' SHA-256 are not the file's;
 * - an entry or an option whose "game" does not take param.json's contentVersion (option_file.h), the hash
 *   matching or not; a title without one, or with bad text there, has no option with a "game";
 * - a write that option_file.h refuses (outside the module, on a relocation, on the loader's tables or the
 *   process parameters ...);
 * - a write in a module the title loads later (sceKernelLoadStartModule): such a module could fail to load
 *   after the others were changed, so the option is refused at the start;
 * - an option that applies "live": step 9.
 * The second instance of libc.prx (libSceLibcInternal, a system library's stand-in) is not changed.
 *
 * What became of each option goes to the log and, with ARIEL_OPTION_FD in the environment, to the launcher's memory file
 * (option_file.h, "what became of the options asked for"). option_load_apply takes the variable away and closes the
 * descriptor whatever happens, so the title's code finds neither. Without the variable nothing of this is done; one that
 * names anything but that memory file is said in the log and what it names is left as it is.
 */
#ifndef ARIEL_LOADER_OPTION_LOAD_H
#define ARIEL_LOADER_OPTION_LOAD_H

#include "module.h"

/* One "<option id>=<value>" of the command line (kept, not copied), any number of them. 0; -1: out of memory. */
int option_load_arg(const char *arg);
/* title: its folder; files: the option files' folder, NULL: title-options beside this program;
 * mods[0] is the executable, title/exec_name; the others came from title/sce_module. */
void option_load_apply(const char *files, const char *title, const char *exec_name, struct module *mods, unsigned n);

#endif
