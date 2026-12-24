/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - A STAND-IN for the USB drives' reading state, to be replaced by the main track's header.
 *
 * The state itself (which drive is seen, mounting, scanning, done or failed; os/README/storage.md "Games on a USB
 * drive": mdev -> usr/lib/arielos/usb-mount -> /mnt/usb0..7, then the launcher's scan) is the main track's to
 * implement. This header only gives the UI track's drawing (launcher/usb_sign.h) the shape agreed in principle on
 * 2026-12-19, so swapping it for main's header is one include. Nothing here reads the system: usb_state_read() fills
 * every slot USB_PHASE_NONE, so the launcher's behaviour is unchanged until main's header lands.
 *
 *   up to USB_SLOTS drives, slot k = /mnt/usb<k>; each one:
 *     phase      NONE, SEEN, MOUNTING, SCANNING, DONE, FAILED
 *     name       the volume label or "USB drive N" (main decides the text)
 *     titles     the titles found (DONE)
 *     reason     a short text (FAILED only)
 *     change_ns  when the phase last changed (CLOCK_MONOTONIC ns)
 */
#ifndef ARIEL_LAUNCHER_USB_STATE_STANDIN_H
#define ARIEL_LAUNCHER_USB_STATE_STANDIN_H

#include <stdint.h>
#include <string.h>

#define USB_SLOTS       8               /* /mnt/usb0..7 (usr/lib/arielos/usb-mount) */
#define USB_NAME_MAX    64
#define USB_REASON_MAX  64

enum usb_phase { USB_PHASE_NONE, USB_PHASE_SEEN, USB_PHASE_MOUNTING, USB_PHASE_SCANNING, USB_PHASE_DONE,
	         USB_PHASE_FAILED };

struct usb_drive {
	enum usb_phase phase;
	char name[USB_NAME_MAX];
	unsigned titles;
	char reason[USB_REASON_MAX];
	uint64_t change_ns;
};

struct usb_state {
	struct usb_drive drive[USB_SLOTS];
};

/* The stand-in's source: no drive (every slot NONE). Main's header replaces this with the real reading. */
static inline void usb_state_read(struct usb_state *s)
{
	memset(s, 0, sizeof *s);
}

#endif /* ARIEL_LAUNCHER_USB_STATE_STANDIN_H */
