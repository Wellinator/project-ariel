# Proposal: the pad's search for a controller off the title's thread (2026-12-07)

Status: **proposed 2026-12-07**, waiting for the author. It amends point 4 of
`sdk/PROPOSAL-input.md` ("the library looks for the device again at most once a second"), approved
2026-11-05 (`docs/DECISIONS.md`, 2026-11-05, gamepad input). The API (`sdk/include/ariel/pad.h`)
does not change: same calls, same records; only where and when the search runs.

## What is needed

With no controller attached, `ariel_pad_read_state` and `ariel_pad_read` (libScePad's
`scePadReadState` / `scePadRead`, `system/libs/pad.c:507, 540`) search for one inside the call
once a second, on the title's thread. Title E's runs saw that call take 1.95-2.05 ms on average
and up to 138-142 ms, and holds of about 6.5 vblanks once a second in its menu
(`research/title-e-load-stalls.md:212-222`). A PS5 title's pad read does not look for devices.

## Facts from the sources

- `sdk/src/pad.c:236` `RESCAN_US` 1 s; `:408-414` `drain` (called by both reads) runs `scan` when
  no device is open and a second has passed; `:321-385` `scan` lists `/dev/input`, then opens
  **every** `eventN` node, reads its bits with three `EVIOCGBIT`, classifies it and closes it.
- Opening an evdev node is not free: the first opener starts the device,
  `evdev_open_device` -> `input_open_device` (Linux 6.18.62 `drivers/input/evdev.c:385-396`,
  `drivers/input/input.c:578`), i.e. the driver's own `open`.
- Measured on the board (title E's session, 2026-12-05, 20 opens and closes each, `/proc/uptime`,
  10 ms resolution): 15 ms per open and close for each of the two power buttons, 30 ms for the
  video bus and for each of the two HDMI audio jacks, about 120 ms for the five
  (`research/title-e-load-stalls.md:216-219`). Not yet shown: that the menu's holds are these scans
  (the flips' times were not compared with the scan times; same file, `:220-222`).
- The same bits are readable without opening the node: sysfs
  `/sys/class/input/eventN/device/capabilities/{ev,key,abs}` print the device's `evbit`, `keybit`,
  `absbit` (`drivers/input/input.c:1506-1527`, `input_print_bitmap` at `:1477`); `scan` already
  reads the device's path and driver from sysfs (`sdk/src/pad.c:357-360`).
- A node made by devtmpfs raises an inotify create event: devtmpfs makes it with `vfs_mknod`
  (`drivers/base/devtmpfs.c:233`), which calls `fsnotify_create` (`fs/namei.c:4300, 4327`); an
  owner or mode change goes through `notify_change` (`devtmpfs.c:243, 343`, an attribute event).
  Not yet seen on ArielOS's `/dev` (a board check in step 2).
- The PS5: the title's `scePadReadState` reads a state the system keeps; the controllers are the
  system's to connect (Accessories in the control center). Level 3 only: Kyty and shadPS4 fill the
  state from a host thread or event loop and the read copies it (`docs/PS5-ALIGNMENT.md`, rows
  `ariel_pad_open` and `ariel_pad_get_device`); not verified on a PS5.

## Options

1. **Where the search runs.**
   - **A. A thread of the SDK's pad** (started by the first `ariel_pad_open`, ended by the last
     `ariel_pad_close`): it waits on an inotify watch of `/dev/input` (create, attribute and delete
     events; no periodic wake), searches on an event and once at start, and hands the found node's
     descriptor to the pad (one atomic store); the reads only take it and read events. The title's
     thread never lists or opens a node. A disconnection seen by a read wakes the thread for the
     next search. Closest to the PS5 that the current model allows: the read copies a state, the
     connecting happens elsewhere.
   - B. The search stays in the read, but only after an inotify event (a non-blocking read of the
     watch, a few microseconds): no cost while nothing changes, the full search's cost on the
     title's thread at each plug-in.
   - D. The system connects the controller: the launcher watches `/dev/input` and hands the
     title the node's descriptor over a socket (as it hands the display lease,
     `ARIEL_DISPLAY_FD`). The PS5's split (the system owns the controllers), and the Phase 6 item
     "devices handed to it" (`docs/PS5-ALIGNMENT.md`, the "title runs as root" row); it changes
     decision 2A of `sdk/PROPOSAL-input.md` (each process reads evdev itself) and needs a launcher
     channel plus a fallback for `ariel-run` without a launcher. A later step of its own.
2. **How a candidate is judged.**
   - **A. From sysfs first**: `capabilities/ev`, `key`, `abs`, the device path and driver, and only
     a node that classifies as a pad is opened. No power button, video bus or audio jack is opened
     (their driver's `open` not run at all).
   - B. As now: open each node and ask with `EVIOCGBIT`.
3. **The once-a-second rescan.** **A. Removed** under 1A (the watch replaces it; a missed event
   is covered by the search after a read's disconnection and at start). B. Kept as a fallback
   timer in the thread (a wake each second, off the title's thread).

## Recommendation

1A + 2A + 3A. The title's thread does no search (the PS5's read); the search opens only pads; the
API, the records and `connected_count` stay as they are. 1D stays the Phase 6 direction, proposed
on its own when the image hands devices to titles.

## Steps and checks

1. `sdk/src/pad.c` on the CPU: the classification from sysfs text (a parser for
   `input_print_bitmap`'s words, highest first), the thread and the watch. `pad_test` on a fake
   `/dev/input` and `/sys/class/input` (a root folder, as the tests already do or a new
   `ARIEL_PAD_ROOT` test hook): a pad node created after open is found with no read calling
   `opendir` or `open` on a non-pad (counted by the fake); a removal disconnects; a reconnection
   adds 1 to `connected_count`. Controls: the old in-read scan counted as opening the non-pads;
   a sysfs bitmap with the pad's key bit cleared is refused.
2. The board (CPU only, unattended when the author says it is free): the cost of one search with
   sysfs on the board's five devices (20 runs, `CLOCK_MONOTONIC`, noise stated); a controller
   unplugged and plugged under `pad_test`'s live mode (inotify on ArielOS's devtmpfs seen).
3. Title E's menu with no controller, one run (the author's, the title on the board): the
   `scePadReadState` longest call and the menu's once-a-second holds against run-20261205-main1/-main2.

## To decide

1. Where the search runs: 1A (the pad's thread, recommended), 1B, or 1D now?
2. Candidates judged from sysfs before any open (2A)?
3. The once-a-second rescan removed (3A) or kept in the thread (3B)?
