# SPDX-License-Identifier: MIT
# shellcheck shell=bash
# Case 15 of os/image/update-boot-test.sh, which reads this file (its functions and files are used here):
# a whole update made in the launcher's own screen, Settings > System > System Software.
#
# The launcher is the image's own program, started by PID 1 with its own arguments. QEMU has no GPU, and
# without one it ends at its first step (launcher.c main, ariel_device_open; sdk/src/device.c open_node),
# which is seen first. So a made-up card (made-up-card.c, preloaded; it draws nothing) stands under it, and its
# buttons are pressed through its own control channel (docs/WORKFLOW/development-aids.md). From there on
# everything is the product's: launcher.c's update code, ariel-system-update, ariel-update, PID 1, the loader.
# The server is this machine (release-server.py): in the guest's RAM, github.com and the host that it redirects
# to are given QEMU's address of it, and the test's CA is added to the list of CAs. No option of
# ariel-system-update is used, the image is not changed, and the container has no network.
#
# In order: the check at start refused for its certificate (control: the test's CA is not there yet); a
# check; a download whose file is damaged (control: not offered for the install); Try Again; the question
# answered Not Now (control: the judgement of "installed" says no); Install; Restart Now; the new system starts,
# is marked good, has no CA of the test, and the planted save, user file and game are unchanged (control: a
# changed one is seen).
#
# Not seen here: a single pixel (the launcher's own check says that each frame is black, and its words on the
# page are shell/update_screen_test.c's), that Restart, Power off and Play are off while it installs, and an
# install that fails (shell/update_run_test.c, update_screen_test.c), a pad, the frames' pace on the board, GitHub itself, and the new
# system's own launcher: after the restart the stand-in plays it, as in the other cases.

launcher_log=/run/ariel/launcher.log
runner=/system/ariel/system/ariel-run

said() {   # $1 regex in the launcher's log, $2 how many, $3 seconds
    local t; t=$(date +%s)
    while [ $(( $(date +%s) - t )) -lt "$3" ]; do
        [ "$(g "grep -acE '$1' $launcher_log" 2>/dev/null || true)" -ge "$2" ] 2>/dev/null && return 0
        sleep 2
    done
    return 1
}
count_said() { g "grep -acE '$1' $launcher_log" 2>/dev/null; }
pad() { g "$runner --send /tmp/ariel-ctl-\$(cat /run/ariel/launcher.pid)/sock '$1'" 2>&1; }
press() {   # one press, read by the launcher; then the time a row that changed by itself does not answer (0.5 s)
    local r; r="$(pad "press $1")"
    sleep 2
    [[ "$r" == "ok read"* ]] || { fail "15: press $1 ($2): '$r'"; return 1; }
}
place() { pad status | sed -n 's/.* screen=\([^ ]*\) .* layer=\([^ ]*\) .* item="\([^"]*\)".*/\1 \2 \3/p'; }
ends() {   # the state that the last operation ended in: "[update] now ..."
    g "grep -a '^\[update\] now ' $launcher_log | tail -n 1" 2>/dev/null
}
publish() {   # $1 the file that the server gives as 9.0.1; the manifest is b.efi's (os/release.sh cmd_manifest)
    mkdir -p site/v9.0.1 && cp "$1" site/v9.0.1/arielos-9.0.1.efi && echo v9.0.1 > site/latest &&
        printf '%s\n' 'arielos-update 1' 'version 9.0.1' 'tag v9.0.1' "commit $(printf '%040d' 1)" 'file arielos-9.0.1.efi' \
            "size $(stat -c %s b.efi)" "sha256 $(sum b.efi)" 'data-version 1' 'min-version 0.1.0' > site/v9.0.1/arielos-update.txt
}
certificates() {   # ca.pem, and server.pem for the two hosts, by it
    openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj /CN=ariel-test-ca -keyout ca.key -out ca.pem &&
        openssl req -newkey rsa:2048 -nodes -subj /CN=github.com -keyout server.key -out server.csr &&
        printf '%s\n' 'subjectAltName=DNS:github.com,DNS:release-assets.githubusercontent.com' 'basicConstraints=critical,CA:FALSE' > server.ext &&
        openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 2 -extfile server.ext -out server.crt &&
        cat server.crt server.key > server.pem
}
is_installed() {   # the boot partition has 9.0.1 beside the running system, whole, to be tried 3 times
    [ "$(names t.img loader/entries)" = "arielos-$A.conf arielos-$B+3.conf" ] && [ "$(names t.img ARIEL/SYSTEM)" = "$A.efi $B.efi" ] &&
        [ "$(espsum t.img "ARIEL/SYSTEM/$B.efi")" = "$(sum b.efi)" ]
}
ca_list='sha256sum < /etc/ssl/certs/ca-certificates.crt | cut -c1-64'

screen_case() {
    local cc=/build/arielos/host/bin/x86_64-buildroot-linux-gnu-gcc staging=/build/arielos/staging/usr/include
    "$cc" -shared -fPIC -std=gnu11 -Wall -Wextra -Werror -O2 -I/work/sdk/include -I"$staging/libdrm" -I"$staging" \
        -o card.so "$here/made-up-card.c" || { fail "15: the made-up card does not build"; return; }
    certificates > certificates.log 2>&1 || { fail "15: the certificates"; tail -5 certificates.log; return; }
    { cat b.efi; } > damaged.efi && printf 'DAMAGED!' | dd of=damaged.efi bs=1 seek=5000000 conv=notrunc 2>/dev/null
    [ "$(stat -c %s damaged.efi)" = "$(stat -c %s b.efi)" ] && ! cmp -s damaged.efi b.efi && publish damaged.efi || { fail "15: the damaged file"; return; }
    python3 -I "$here/release-server.py" site server.pem 443 > requests.log 2>&1 &
    server=$!
    cat > play-launcher <<'SH'
#!/bin/sh
# in the stand-in's place, in this guest's RAM: the real launcher, first as it is, then on the made-up card
[ -e /tmp/card-on ] || { : > /tmp/card-on; exec ./shell/ariel_launcher "$@"; }
export LD_PRELOAD=/tmp/card.so
exec ./shell/ariel_launcher "$@"
SH

    played screen || { fail "15: the disk"; return; }
    boot s1 t.img t.vars
    seen "$ready" 1 "$limit" && [ "$(started)" = "$A" ] || { fail "15: started '$(started)'"; return; }
    sow 15 || return
    local ca0; ca0="$(g "$ca_list")"
    grep -q '^listening' requests.log || { fail "15: the server: $(paste -sd'|' requests.log)"; return; }
    send card.so card.so && g 'cat > /usr/lib/arielos/launcher-stand-in' < play-launcher &&
        g 'echo "10.0.2.2 github.com release-assets.githubusercontent.com" >> /etc/hosts; touch /run/ariel/launcher-control
           kill "$(cat /run/ariel/launcher.pid)"' || { fail "15: the guest could not be prepared"; return; }

    # The real launcher, without a card and with it.
    said '^\[error\] no amdgpu node found in /dev/dri' 1 60 &&
        pass "15: control: the image's launcher with no card ends: $(g "grep -a '^\[error\] no amdgpu node' $launcher_log")" || fail "15: the launcher with no card: no such line"
    local n; n=0
    until g 'p="$(cat /run/ariel/launcher.pid)" && [ "$(cat /run/ariel/launcher-shown)" = "$p" ] && [ "$(readlink /proc/$p/exe)" = /system/ariel/shell/ariel_launcher ]' 2>/dev/null; do
        n=$((n + 1)); [ $n -lt 60 ] || { fail "15: no first flip of the launcher: $(g "tail -n 5 $launcher_log" | paste -sd'|' -)"; return; }
        sleep 2
    done
    pass "15: the image's launcher runs on the made-up card, its first flip told to PID 1"
    echo "INFO 15: $(g "grep -a '^\[ui\] frame 0, every pixel' $launcher_log") (the card draws nothing)"

    # The check at start, by itself; the system does not know the test's CA yet.
    said '^\[update\] end certificate ' 1 120 && [ "$(count_said '^\[update\] the check at start: /system')" = 1 ] && [ "$(count_said '^\[update\] now idle')" = 1 ] &&
        pass "15: control: the check at start refuses the server, whose CA the image does not have" || fail "15: the check at start: $(g "grep -a '^\[update\]' $launcher_log" | paste -sd'|' -)"
    g 'cat >> /etc/ssl/certs/ca-certificates.crt' < ca.pem || { fail "15: the CA"; return; }

    # To the page.
    said '^\[boot\] gone ' 1 60 || { fail "15: the boot screen stays"; return; }
    press r1 Library && press r1 Settings || return
    n=0
    until [ "$(place)" = "settings rail System" ] || [ $n -ge 9 ]; do n=$((n + 1)); press down "Settings' rail" || return; done
    press cross System || return
    [ "$(place)" = "settings rows System / System Software" ] && pass "15: Settings > System > System Software by the pad" || { fail "15: at '$(place)'"; return; }
    press cross "System Software" || return

    press cross "Check for Updates" || return
    said '^\[update\] now available 9\.0\.1$' 1 180 && [ "$(count_said '^\[update\] check: /system')" = 1 ] &&
        pass "15: Check for Updates: 9.0.1 is available" || { fail "15: the check: '$(ends)'"; return; }
    sleep 3
    press cross "Download Update" || return
    said '^\[update\] now failed' 1 600 && [ "$(count_said '^\[update\] end hash ')" = 1 ] && [ "$(count_said '^\[update\] now downloaded')" = 0 ] &&
        pass "15: control: a damaged file is not offered for the install: $(g "grep -a '^\[update\] end hash' $launcher_log" | cut -c1-120)" || { fail "15: the damaged download: '$(ends)'"; return; }
    publish b.efi || { fail "15: the good file"; return; }
    sleep 3
    press cross "Try Again" || return
    said '^\[update\] now downloaded 9\.0\.1$' 1 600 && [ "$(count_said '^\[update\] download: /system')" = 2 ] &&
        pass "15: Try Again: 9.0.1 downloaded and checked" || { fail "15: the download: '$(ends)'"; return; }

    sleep 3
    press cross "Install Update" && press cross "Not Now" || return
    sleep 5
    ! is_installed && [ "$(names t.img loader/entries)" = "arielos-$A.conf" ] && [ "$(count_said '^\[update\] install')" = 0 ] &&
        pass "15: control: Not Now installs nothing, and the judgement below says so: $(names t.img loader/entries)" || { fail "15: after Not Now: $(names t.img loader/entries)"; return; }
    press cross "Install Update" && press down "the question" && press cross Install || return
    said '^\[update\] now installed 9\.0\.1$' 1 600 && [ "$(count_said '^\[update\] install: /system')" = 1 ] && is_installed &&
        pass "15: Install: $(names t.img loader/entries)" || { fail "15: the install: '$(ends)', $(names t.img loader/entries)"; return; }
    kept 15

    sleep 3
    g "cat $launcher_log" > launcher.log
    mark
    pad "press cross" > /dev/null       # Restart Now: the board may go before the answer comes
    seen "$ready" 1 "$limit" && [ "$(started)" = "$B" ] && [ "$(names t.img loader/entries)" = "arielos-$A.conf arielos-$B+2-1.conf" ] ||
        { fail "15: Restart Now: started '$(started)', $(names t.img loader/entries)"; return; }
    [ "$(mtype -i t.img@@1M ::ARIEL/launcher.log 2>/dev/null | grep -ac '^\[power\] Restart: SIGTERM sent to PID 1')" = 1 ] &&
        pass "15: Restart Now: the launcher asked PID 1, and $B started" || fail "15: $B started, but the launcher's log has no restart of its own"
    seen "^ARIEL-SYSTEM: $B is marked good" 1 240 && seen '^ARIEL-INIT: system ok settled' 1 30 && [ "$(names t.img loader/entries)" = "arielos-$A.conf arielos-$B.conf" ] &&
        pass "15: $B is marked good" || fail "15: not marked good: $(names t.img loader/entries)"
    [ "$(g "$ca_list")" = "$ca0" ] && pass "15: the new system has the image's own CAs, not the test's" || fail "15: the CA list is another one"
    kept 15
    g 'printf x >> /user/ariel-test-file' && [ "$(g "$plant")" != "$planted" ] &&
        pass "15: control: a changed file of the user is seen" || fail "15: control: a changed file is not seen"
    ran 15
}
server=""
screen_case
[ -z "$server" ] || kill "$server" 2>/dev/null
echo "INFO 15: the server's requests:"; sed 's/^/     /' requests.log
stop; rm -f t.img
