#!/bin/bash
# SPDX-License-Identifier: MIT
# Project Ariel - runs one command with the audio device taken from PipeWire
# (sdk/PROPOSAL-audio.md, decision 3A). The SDK never talks to PipeWire: on Bazzite the plans
# take the device with the standard D-Bus reservation (org.freedesktop.ReserveDevice1.Audio0,
# owned by WirePlumber), which releases the PCM node and takes it back when the reservation
# ends. Stopping PipeWire's user units instead loses gamescope's PipeWire client
# (docs/BOARD-FACTS/sound-titles-image.md, "Sound devices").
#
#   bash shell/with_audio_device.sh <command> [args...]
# Exit: the command's, or 1 if the reservation was not acquired within 5 s.
# Without a WirePlumber of this user (the kms mode may stop it) there is nothing to take the
# device from: the command runs as is, and that is printed.
if ! pgrep -u "$(id -u)" -x wireplumber >/dev/null; then
    echo "with_audio_device: no wireplumber running for $(id -un): no reservation needed"
    "$@"
    exit $?
fi
log=$(mktemp)
pw-reserve -n Audio0 -r -a ariel >"$log" 2>&1 &
pid=$!
for _ in $(seq 50); do
    grep -q 'reserve acquired' "$log" && break
    sleep 0.1
done
if ! grep -q 'reserve acquired' "$log"; then
    echo "with_audio_device: Audio0 not acquired:"; cat "$log"
    kill "$pid" 2>/dev/null; rm -f "$log"; exit 1
fi
echo "with_audio_device: Audio0 reserved (pw-reserve pid $pid)"
"$@"
rc=$?
kill "$pid" 2>/dev/null
wait "$pid" 2>/dev/null
rm -f "$log"
echo "with_audio_device: Audio0 released"
exit $rc
