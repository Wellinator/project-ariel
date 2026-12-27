/* SPDX-License-Identifier: MIT */
/*
 * ArielOS - what the launcher tells PID 1 about its own start (sdk/PROPOSAL-system-update.md, point 3).
 * Read by os/init/init.c, written by shell/launcher/on_screen.h; the test stand-in
 * (usr/lib/arielos/launcher-stand-in) repeats the values.
 */
#ifndef ARIEL_LAUNCHER_START_H
#define ARIEL_LAUNCHER_START_H

/* The launcher's first flip was delivered (the kernel's page flip event): its pid in decimal. PID 1 believes it
 * only for the launcher it has running, so a file left by an earlier start says nothing. */
#define LAUNCHER_SHOWN "/run/ariel/launcher-shown"

/* The exit status "every connector says disconnected": nothing to draw on, no evidence about this system. PID 1 starts the
 * launcher again every few seconds until there is a monitor, however long that is. No other end of the launcher uses it (Ariel's own number, away from the launcher's 1 to 9 and the shell's 126 and up). */
#define LAUNCHER_NO_MONITOR 20

/* The exit status "this screen is not one I can draw on" (the mode is smaller than the launcher's picture, and the display
 * refuses the picture scaled to it but would take a part of it unscaled: shell/launcher/picture.h). As little evidence
 * about this system as no monitor, and another thing to tell the user; but PID 1 gives up after three of them. A display
 * that refuses both is a failure of the system, 1. */
#define LAUNCHER_SCREEN_UNUSABLE 21

#endif
