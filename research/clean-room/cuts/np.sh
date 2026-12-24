#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The clean-room cut for research/clean-room/np.md and np-auth.md (the NP libraries). Run from the
# repository root WITHOUT opening this script or the lines it removes:
#     bash research/clean-room/cuts/np.sh
# It cuts parts of system/libs/np_trophy2.c, np_uds.c, np_manager.c, np_commerce.c and
# np_auth_authorized_app_dialog.c, empties system/libs/np_auth.c and the three copied tests (each
# keeps only its SPDX line), and prints only names and line counts. It refuses (exit 1) before
# touching anything if a file changed since the spec was written: then ask the main session.
set -euo pipefail

sha() { python -I -c "import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest())" "$1"; }
guard() {
	if [ ! -f "$1" ]; then
		echo "cuts/np.sh: $1 not found (run from the repository root)" >&2
		exit 2
	fi
	if [ "$(sha "$1")" != "$2" ]; then
		echo "cuts/np.sh: $1 is not the file this cut was written for (it changed since the spec); ask the main session" >&2
		exit 1
	fi
}

guard system/libs/np_trophy2.c                     33e7066f6c7690eeb50a8771adee43f52d4d2869ac5cafd39a6dd25225fd79be
guard system/libs/np_uds.c                         13d870b2b22f5fbe8fd9160586b40d27720a946e1e0895472e5d9a4e86cdf6bd
guard system/libs/np_manager.c                     cd9c0b4234a0fca78c33730601289894e093372f2dc23c700bb1bd283cf542fb
guard system/libs/np_commerce.c                    2bb0d8dd94520cdcd0d0b4c3544935a40cb6d7baf423313b8cac1f0c62fe7038
guard system/libs/np_auth_authorized_app_dialog.c  72d3a60c8e6f690914a57ffd9950a15d30511d73b96b12eed27163049c0e453a
guard system/libs/np_auth.c                        a200da1346edfcf7c516478823f8858835ea7b8fc8afb140bc051416679df774
guard system/test_np_auth.c                        e72b19dcbe2475dbcf16d29c67b5f1747026668d0470aad7d695e633c1e250d8
guard system/test_np_commerce.c                    7fd14ee4f403cd761b9fc8be5f747b03a8f73a7be6be9d1a34bf25d15d6107f1
guard system/test_np_auth_authorized_app_dialog.c  5562df601b2a807765628782802dcdf87f26b5cf5d71be9c054a042eabe647ad

cut() {
	local spec=$1
	shift
	python -I tools/clean_room_cut.py "$@" --spec "$spec" > /dev/null
	echo "cuts/np.sh: $1 cut ($(wc -l < "$1") lines left)"
}

# np_trophy2.c: the header comment, and everything after the three icon stops
cut research/clean-room/np.md system/libs/np_trophy2.c lines:2-32 lines:163-1480
# np_uds.c: the header comment, the event text and size sections, and the post / estimate / text functions
cut research/clean-room/np.md system/libs/np_uds.c lines:2-19 lines:203-344 lines:484-612
# np_manager.c: the state callbacks
cut research/clean-room/np-auth.md system/libs/np_manager.c lines:87-88 sceNpRegisterStateCallbackA sceNpUnregisterStateCallbackA sceNpCheckCallback
# np_commerce.c: the header comment, the parameter rules and Open
cut research/clean-room/np-auth.md system/libs/np_commerce.c lines:2-38 lines:139-185 sceNpCommerceDialogOpen
# np_auth_authorized_app_dialog.c: the header comment, the login check and Open
cut research/clean-room/np-auth.md system/libs/np_auth_authorized_app_dialog.c lines:2-32 lines:103-114 sceNpAuthAuthorizedAppDialogOpen

# emptied whole, the SPDX line kept
for f in system/libs/np_auth.c system/test_np_auth.c system/test_np_commerce.c system/test_np_auth_authorized_app_dialog.c; do
	n=$(wc -l < "$f")
	printf '%s\n' '// SPDX-License-Identifier: MIT' > "$f"
	echo "cuts/np.sh: $f emptied ($n lines before, 1 now: the SPDX line)"
done
