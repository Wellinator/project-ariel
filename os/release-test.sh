#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# os/release.sh on a scratch repository, os/image/gpl-sources.sh on a fake legal-info, the sources'
# README on this tree's archive, and os/release-publish.sh on a stand-in gh. Every refusal is a
# control: one thing wrong, and the message must name it. Needs bash, git, tar and jq (docker and gh
# are stand-ins; the --jq filters run in the real jq, which GitHub's runner has and Git Bash does not:
# on Windows, run it in a Linux container); the first step of .github/workflows/release.yml.
set -uo pipefail
command -v jq >/dev/null || { echo "release-test: no jq here" >&2; exit 2; }
unset MSYS_NO_PATHCONV   # Git Bash on Windows: git.exe needs the scratch paths converted
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
bad=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1: $2"; bad=$((bad + 1)); }
accepts() {   # name, text the output must hold, command...
    local n="$1" want="$2" out; shift 2
    if out="$("$@" 2>&1)" && grep -qF -- "$want" <<<"$out"; then pass "$n"; else fail "$n" "$out"; fi
}
refuses() {   # name, text of the refusal, command...
    local n="$1" want="$2" out; shift 2
    if out="$("$@" 2>&1)"; then fail "control: $n" "accepted"
    elif grep -qF -- "$want" <<<"$out"; then pass "control: $n"; else fail "control: $n" "$out"; fi
}

# The scratch repository: one commit per version; origin/main is a plain ref here.
r="$t/r"; vf=os/br2-external/board/arielos/rootfs-overlay/etc/arielos-version
export GIT_CONFIG_GLOBAL=/dev/null GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@example.invalid
export GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@example.invalid
mkdir -p "$r/$(dirname "$vf")" "$r/os/out"
cp "$here/release.sh" "$r/os/"
echo 'out/' > "$r/.gitignore"
rg() { git -C "$r" "$@"; }
rg init -q -b main
at() { echo "$1" > "$r/$vf"; rg add -A; rg commit -q -m "version $1"; rg update-ref refs/remotes/origin/main HEAD; }
chk() { bash "$r/os/release.sh" check "$1"; }

at 0.1.0-dev
rg tag daily-2026-12-24; rg tag daily-2026-02-30; rg tag -a -m x v0.1.0
accepts "a daily tag on a -dev version" "title=Daily Build 2026-12-24" chk daily-2026-12-24
refuses "v0.1.0 while the file says 0.1.0-dev" "disagree" chk v0.1.0
refuses "a date that does not exist" "no such date" chk daily-2026-02-30
refuses "a name with a command in it" "not a release tag" chk 'v0.1.0$(id)'
refuses "a pre-release number" "not a release tag" chk v0.1.0-rc1
refuses "a tag that is not there" "no tag" chk daily-2026-12-25
rg tag -d v0.1.0 >/dev/null

at 0.1.0
rg tag -a -m "First release" -m "Boots into the launcher." v0.1.0
rg tag -a -m x v0.2.0; rg tag daily-2026-12-26
accepts "v0.1.0 on version 0.1.0" "kind=release" chk v0.1.0
refuses "v0.2.0 on version 0.1.0" "disagree" chk v0.2.0
refuses "a daily tag on a release version" "needs <next>-dev" chk daily-2026-12-26
echo 0.1.0-dev > "$r/$vf"
refuses "the tree at another commit" "not at daily-2026-12-24" chk daily-2026-12-24
echo 0.1.0 > "$r/$vf"
echo "abc  arielos-0.1.0.img.xz" > "$r/os/out/arielos-0.1.0.img.xz.sha256"
accepts "the notes hold the tag's message" "Boots into the launcher." bash "$r/os/release.sh" notes v0.1.0
accepts "the notes hold the SHA-256" 'SHA-256 of the image: `abc`' bash "$r/os/release.sh" notes v0.1.0
rg tag -d v0.1.0 >/dev/null; rg tag v0.1.0
refuses "a light v tag" "annotated" chk v0.1.0

# release.sh manifest: a system file as os/build.sh build leaves it, then one thing wrong at a time.
o="$r/os/out"; efi="$o/arielos-0.1.0.efi"
system_file() {   # its first bytes
    printf '%s, a system file' "$1" > "$efi"
    (cd "$o" && sha256sum arielos-0.1.0.efi > arielos-0.1.0.efi.sha256); rg describe --always > "$o/arielos-0.1.0.commit"
}
man() { bash "$r/os/release.sh" manifest "${1:-v0.1.0}"; }
rg tag -d v0.1.0 >/dev/null; rg tag -a -m x v0.1.0
system_file MZ
accepts "the manifest of the system file just built" "arielos-update 1" man
cat > "$t/want" <<T
arielos-update 1
version 0.1.0
tag v0.1.0
commit $(rg rev-parse HEAD)
file arielos-0.1.0.efi
size 17
sha256 $(printf 'MZ, a system file' | sha256sum | cut -d' ' -f1)
data-version 1
min-version 0.1.0
T
if cmp -s "$t/want" "$o/arielos-update.txt"; then pass "the manifest's text, byte for byte"
else fail "the manifest's text, byte for byte" "$(cat "$o/arielos-update.txt")"; fi
accepts "the notes name the system file" 'arielos-0.1.0.efi` | the system alone' bash "$r/os/release.sh" notes v0.1.0
accepts "the notes name the manifest" 'arielos-update.txt` | what a console reads' bash "$r/os/release.sh" notes v0.1.0
refuses "a manifest for a tag of another version" "disagree" man v0.2.0
if [ ! -e "$o/arielos-update.txt" ]; then pass "a refusal leaves no older manifest"
else fail "a refusal leaves no older manifest" "it is there"; fi
printf 'MZ, a system filE' > "$efi"
refuses "a system file changed after its .sha256" "its .sha256 file says" man
system_file ZM
refuses "a system file that is not an EFI program" "no MZ" man
system_file MZ; echo 1234567 > "$o/arielos-0.1.0.commit"
refuses "a system file of another commit" "the system file in os/out is 1234567" man
echo >> "$r/os/release.sh"; rg describe --always --dirty > "$o/arielos-0.1.0.commit"
refuses "a system file built from a changed tree" "-dirty, the tree's commit is" man
cp "$here/release.sh" "$r/os/"; rm "$o/arielos-0.1.0.commit"
refuses "a system file with no commit" "no os/out/arielos-0.1.0.commit" man
system_file MZ; rm "$efi.sha256"
refuses "a system file with no .sha256" "no os/out/arielos-0.1.0.efi.sha256" man
rm "$efi"
refuses "a manifest with no system file" "no os/out/arielos-0.1.0.efi:" man
rm "$o/arielos-0.1.0.commit"

rg checkout -q -b fix/x; echo 0.1.1 > "$r/$vf"; rg commit -q -am side; rg tag -a -m x v0.1.1
rg update-ref refs/remotes/origin/fix/x HEAD; rg update-ref refs/remotes/origin/release/actions HEAD
refuses "a commit outside main and release/<x.y>" "is not on origin's main" chk v0.1.1
rg update-ref refs/remotes/origin/release/0.1 HEAD
accepts "a commit on release/0.1" "version=0.1.1" chk v0.1.1

# A fake legal-info: a GPL package, an LGPL one, and an MIT package without a source.
l="$t/legal-info"
fake() {
    rm -rf "$l" "$t/out.tar"; mkdir -p "$l/sources/busybox-1.0" "$l/sources/glib-2" "$t/buildroot"
    echo all: > "$t/buildroot/Makefile"; echo gz > "$t/tree.tar.gz"
    echo src > "$l/sources/busybox-1.0/busybox-1.0.tar"; echo src > "$l/sources/glib-2/glib-2.tar"
    cat > "$l/manifest.csv" <<'T'
"PACKAGE","VERSION","LICENSE","LICENSE FILES","SOURCE ARCHIVE","SOURCE SITE","DEPENDENCIES WITH LICENSES"
"busybox","1.0","GPL-2.0, bzip2-1.0.6","LICENSE","busybox-1.0.tar","https://example.invalid",""
"glib","2","LGPL-2.1+","COPYING","glib-2.tar","https://example.invalid",""
"small","2","MIT","LICENSE","not saved","","busybox [GPL-2.0]"
T
    sums
}
sums() { (cd "$l" && find . -type f ! -name legal-info.sha256 -exec sha256sum {} + > ../sums && mv ../sums legal-info.sha256); }
src() { bash "$here/image/gpl-sources.sh" "$l" "$t/buildroot" "$t/tree.tar.gz" "$t/out.tar"; }
fake; accepts "the sources' tar" "2 GPL packages" src
accepts "the tar holds the source archive" "legal-info/sources/busybox-1.0/busybox-1.0.tar" tar -tf "$t/out.tar"
accepts "the tar holds Buildroot" "buildroot.tar.gz" tar -tf "$t/out.tar"
accepts "the tar holds Ariel's tree" "ariel.tar.gz" tar -tf "$t/out.tar"
fake; echo cut > "$l/sources/busybox-1.0/busybox-1.0.tar"
refuses "a changed source archive" "does not match" src
fake; rm "$l/sources/busybox-1.0/busybox-1.0.tar"; sums
refuses "a GPL package without its source" "busybox 1.0 is GPL" src
fake; rm "$l/sources/glib-2/glib-2.tar"; sums
refuses "an LGPL package without its source" "glib 2 is GPL" src
fake; sed -i '/GPL-2.0, \|LGPL/d' "$l/manifest.csv"; sums
refuses "a manifest with no GPL package" "names no GPL package" src
fake; export ARIEL_ASSET_LIMIT=100
refuses "a tar over the size limit" "must be under 100" src
unset ARIEL_ASSET_LIMIT
if [ ! -e "$t/out.tar" ] && [ ! -e "$t/out.tar.tmp" ]; then pass "a refusal leaves no tar"; else fail "a refusal leaves no tar" "$(ls "$t")"; fi

# Stand-ins, first in PATH: neither docker nor gh is ever really called from here on.
mkdir "$t/bin"
cat > "$t/bin/docker" <<'T'
#!/usr/bin/env bash
# `run` with ARIEL_COMMIT is the image build: it leaves the files os/build.sh build expects.
out='' commit=''
for a in "$@"; do
    case "$a" in *:/work/out) out="${a%:/work/out}" ;; ARIEL_COMMIT=*) commit="${a#*=}" ;; esac
done
case "$1" in
    image) echo sha256:stand-in ;;
    run)
        [ -n "$commit" ] || exit 0
        cd "$out" || exit 1
        n="arielos-$(cat ../br2-external/board/arielos/rootfs-overlay/etc/arielos-version)"
        for f in "$n.img.xz" "$n.efi"; do echo x > "$f"; sha256sum "$f" > "$f.sha256"; done
        echo "$commit" > "$n.commit" ;;
esac
T
cat > "$t/bin/gh" <<'T'
#!/usr/bin/env bash
# GitHub as files in $GHS. refs: "tag type sha" a line. tags/<sha>: the "type sha" a tag object names.
# releases: "id tag draft pre-release latest" a line.
# assets/<release>/<name>: "id size state". It answers in JSON, through the caller's --jq filter.
# Switches: fail (uploads still to fail, leaving a starter asset), cut (uploads still to arrive
# short), move / gone (the tag moves / cannot be read from the first upload on), rival (a draft of the
# same tag made by hand at the first upload), down (the releases cannot be read), noid (a draft made,
# its id lost), nopatch (publishing fails), nodrop (a release is deleted, the answer lost), loose (a
# tag asked for by the start of its name is found, which GitHub does not do).
cd "$GHS" || exit 1
echo "$*" >> log
no() { echo "the stand-in gh: $*" >&2; exit 1; }
# An HTTP error as gh gives it: GitHub's JSON on stdout, not filtered, and gh's own line on stderr.
http() { echo "{\"message\":\"$2\",\"status\":\"$1\"}"; echo "gh: $2 (HTTP $1)" >&2; exit 1; }
less() { local n; n="$(cat "$1" 2>/dev/null || echo 0)"; [ "$n" -gt 0 ] && echo $((n - 1)) > "$1"; }
[ "$1" = api ] || no "not gh api: $*"
shift; m=GET p='' q=. type='' in='' silent=''; declare -A v=()
while [ $# -gt 0 ]; do
    case "$1" in
        -X) m="$2"; shift ;;
        --jq) q="$2"; shift ;;
        -H) type="$2"; shift ;;
        --input) in="$2"; shift ;;
        -f) v[${2%%=*}]="\"${2#*=}\""; shift ;;   # a string
        -F) v[${2%%=*}]="${2#*=}"; shift ;;       # true, false: typed
        --paginate) ;;
        --silent) silent=1 ;;
        -*) no "unknown option $1" ;;
        *) p="$1" ;;
    esac
    shift
done
answer() { [ -n "$silent" ] || jq -r "$q"; }
list() { local IFS=,; echo "[$*]" | answer; }
rel=repos/o/r/releases; up="https://uploads.github.com/$rel/"; js=()
case "$m $p" in
    "GET $rel?per_page=100")
        [ ! -e down ] || no down
        while read -r id tag draft pre _; do
            js+=("{\"id\":$id,\"tag_name\":\"$tag\",\"draft\":$draft,\"prerelease\":$pre}")
        done < releases
        list "${js[@]}" ;;
    # As GitHub answered on 2026-12-23: the commit of a light tag, 422 for an annotated or missing one.
    "GET repos/o/r/commits/tags/"*)
        read -r _ type sha < <(grep "^${p##*/} " refs)
        [ "$type" = commit ] || http 422 "No commit found for SHA: tags/${p##*/}"
        echo "{\"sha\":\"$sha\"}" | answer ;;
    "GET repos/o/r/git/ref/tags/"*)
        end=' '; [ ! -e loose ] || end=''
        read -r tag type sha < <(grep "^${p##*/}$end" refs) || http 404 "Not Found"
        echo "{\"ref\":\"refs/tags/$tag\",\"object\":{\"sha\":\"$sha\",\"type\":\"$type\"}}" | answer ;;
    "GET repos/o/r/git/tags/"*)
        [ -e "tags/${p##*/}" ] || http 404 "Not Found"
        read -r type sha < "tags/${p##*/}"
        echo "{\"sha\":\"${p##*/}\",\"tag\":\"x\",\"object\":{\"sha\":\"$sha\",\"type\":\"$type\"}}" | answer ;;
    "POST $rel")
        id=$((100 + $(wc -l < releases))); tag="${v[tag_name]//\"/}"
        echo "$id $tag ${v[draft]:-false} ${v[prerelease]:-false} -" >> releases; mkdir -p "assets/$id"
        if [ -e noid ]; then echo '{}' | answer; else echo "{\"id\":$id}" | answer; fi ;;
    "GET $rel/"*"/assets?per_page=100")
        id="${p#"$rel"/}"; id="${id%%/*}"
        for f in "assets/$id"/*; do
            [ -e "$f" ] || continue
            read -r a size state < "$f"
            js+=("{\"id\":$a,\"name\":\"${f##*/}\",\"size\":$size,\"state\":\"$state\"}")
        done
        list "${js[@]}" ;;
    "POST $up"*"/assets?name="*)
        id="${p#"$up"}"; id="${id%%/*}"; f="assets/$id/${p#*name=}"
        [ "$type" = "Content-Type: application/octet-stream" ] || no "HTTP 400: no media type"
        [ -d "assets/$id" ] || no "HTTP 404"
        if [ -e rival ] && [ ! -d assets/50 ]; then
            read -r _ tag _ < releases
            echo "50 $tag true false -" >> releases; mkdir assets/50
            for r in 9.img.xz 9.img.xz.sha256 9-gpl-sources.tar 9.efi update.txt; do echo "5 7 uploaded" > "assets/50/arielos-$r"; done
        fi
        [ ! -e move ] || sed -i -E "s/ .*/ commit $(printf '%040d' 1)/" refs
        [ ! -e gone ] || : > refs
        [ ! -e "$f" ] || no "HTTP 422: already_exists"
        a="$(cat next 2>/dev/null || echo 1000)"; echo $((a + 1)) > next
        if less fail; then echo "$a 0 starter" > "$f"; no "HTTP 502"; fi
        if less cut; then echo "$a 1 uploaded" > "$f"; else echo "$a $(stat -c %s "$OUT/$in") uploaded" > "$f"; fi
        echo '{}' | answer ;;
    "DELETE $rel/assets/"*)
        for f in assets/*/*; do read -r a _ < "$f"; if [ "$a" = "${p##*/}" ]; then rm "$f"; exit 0; fi; done
        no "HTTP 404" ;;
    "DELETE $rel/"*)
        [ -d "assets/${p##*/}" ] || http 404 "Not Found"
        rm -r "assets/${p##*/}"; sed -i "/^${p##*/} /d" releases
        [ ! -e nodrop ] || no "HTTP 502" ;;
    "PATCH $rel/"*)
        [ ! -e nopatch ] || no "HTTP 502"
        latest="${v[make_latest]:-true}"
        sed -i -E "s/^(${p##*/} [^ ]+) .*/\1 ${v[draft]} ${v[prerelease]} latest=${latest//\"/}/" releases
        echo '{"html_url":"https://example.invalid/r"}' | answer ;;
    *) no "unknown request: $m $p" ;;
esac
T
chmod +x "$t/bin/docker" "$t/bin/gh"
export PATH="$t/bin:$PATH"

# release.sh sources: the image in os/out must be the tree's, and the tree clean.
rg checkout -q -f main
mkdir -p "$r/os/docker"; echo 'ARG BR_VERSION=1' > "$r/os/docker/Dockerfile"; echo 'echo vol' > "$r/os/build.sh"
rg add -A; rg commit -q -m "what sources needs"
sources() { bash "$r/os/release.sh" sources; }
stamp="$r/os/out/arielos-$(cat "$r/$vf").commit"
refuses "sources with no image built" "run os/build.sh build first" sources
rg describe --always > "$stamp"
accepts "sources of the image just built" "" sources
echo 1234567 > "$stamp"
refuses "sources of another commit's image" "the image in os/out is 1234567" sources
rg describe --always > "$stamp"; echo x > "$r/os/new.c"
refuses "sources with an untracked file" "fresh clone" sources
rm "$r/os/new.c"; echo '# x' >> "$r/os/docker/Dockerfile"; rg describe --always --dirty > "$stamp"
refuses "sources with a changed file" "fresh clone" sources
rg checkout -q -f main

# The tar's README, its commands run as written on this tree's own archive: os/build.sh reaches the
# end of a build (the stand-in docker's) with the same files as the commit. No git identity is set.
fake
g() { git -C "$(cd "$here" && { pwd -W 2>/dev/null || pwd; })/.." "$@"; }
g archive --format=tar.gz --prefix=ariel/ HEAD > "$t/tree.tar.gz"
src >/dev/null; mkdir "$t/x"; tar -xf "$t/out.tar" -C "$t/x"
sed -n 's/^    \([^ ]\)/\1/p' "$t/x/README-SOURCES.txt" > "$t/readme.sh"
follow() {
    (cd "$t/x" && rm -rf ariel && env -u GIT_AUTHOR_NAME -u GIT_AUTHOR_EMAIL -u GIT_COMMITTER_NAME \
        -u GIT_COMMITTER_EMAIL -u ARIEL_OS_BUILD_VOLUME bash -e "$t/$1")
}
accepts "the README's commands build the image" "OK" follow readme.sh
# Not on Git Bash: NTFS keeps no such mode.
if [ "$(uname -s)" = Linux ]; then
    mode="$(stat -c %a "$t/x/ariel/os/out")"
    if [ "$mode" = 777 ]; then pass "the README opens os/out to the builder's user"
    else fail "the README opens os/out to the builder's user" "$mode"; fi
fi
if [ "$(git -C "$t/x/ariel" ls-files | LC_ALL=C sort)" = "$(g ls-tree -r --name-only HEAD | LC_ALL=C sort)" ]
then pass "the README's repository has the commit's files"; else fail "the README's repository has the commit's files" "they differ"; fi
grep -v '^git init' "$t/readme.sh" > "$t/nogit.sh"
refuses "the README without its git line" "not a git repository" follow nogit.sh

# release-publish.sh against the stand-in gh. After each case: what GitHub is left with.
export GHS="$t/gh" OUT="$r/os/out" GH_REPO=o/r ARIEL_RETRY_WAIT=0
cp "$here/release-publish.sh" "$r/os/"
for f in .img.xz .img.xz.sha256 -gpl-sources.tar .efi; do echo "file $f" > "$OUT/arielos-9$f"; done
echo notes > "$t/notes.md"
built="$(rg rev-parse HEAD)"; other="$(printf '%040d' 1)"; o1="$(printf '%040d' 11)"; o2="$(printf '%040d' 12)"
github() {   # v9 annotated, the daily tag light, as docs/RELEASE.md makes them; no release
    rm -rf "$GHS"; mkdir -p "$GHS/assets" "$GHS/tags"; : > "$GHS/releases"
    printf '%s\n' "v9 tag $o1" "daily-2026-12-24 commit $built" > "$GHS/refs"; echo "commit $built" > "$GHS/tags/$o1"
}
pub() { bash "$r/os/release-publish.sh" "$@"; }
free() { pub free v9; }
manifest() {   # tag: the lines create compares, for the files above
    printf '%s\n' "arielos-update 1" "version 9" "tag $1" "commit $built" "file arielos-9.efi" \
        "size $(stat -c %s "$OUT/arielos-9.efi")" "sha256 $(sha256sum < "$OUT/arielos-9.efi" | cut -d' ' -f1)" \
        "data-version 1" "min-version 0.1.0" > "$OUT/arielos-update.txt"
}
spoil() { :; }   # what a case does to the manifest before create reads it
draft() { manifest v9; spoil; pub create v9 release 9 "ArielOS 9" "$t/notes.md"; }
daily() { manifest daily-2026-12-24; pub create daily-2026-12-24 daily 9 "Daily Build 2026-12-24" "$t/notes.md"; }
left() {   # name, the releases expected, the number of whole files in this run's (id 100)
    local rel n=0 f; rel="$(cat "$GHS/releases")"
    for f in "$OUT"/arielos-9* "$OUT/arielos-update.txt"; do
        case "$(cat "$GHS/assets/100/${f##*/}" 2>/dev/null)" in *" $(stat -c %s "$f") uploaded") n=$((n + 1)) ;; esac
    done
    if [ "$rel" = "$2" ] && [ "$n" = "$3" ]; then pass "$1"; else fail "$1" "releases: $rel; files: $n"; fi
}
sent() {   # name, pattern, how many of the requests must match it
    local n; n="$(grep -cE -- "$2" "$GHS/log")"
    if [ "$n" = "$3" ]; then pass "$1"; else fail "$1" "$n: $(cat "$GHS/log")"; fi
}
mine="100 v9 true false -"; public="100 daily-2026-12-24 false true latest=false"
github; accepts "no release yet" "" free
echo "90 v8 false false latest=true" > "$GHS/releases"
accepts "a release of another tag" "" free
github; accepts "a version" "the draft of v9 is complete" draft
left "a version leaves one draft, five files" "$mine" 5
refuses "the early check with a draft of the tag" "100 draft=true" free
refuses "a second run with a draft of the tag" "exists already" draft
left "the second run touches nothing" "$mine" 5
github; accepts "a daily build" "https://example.invalid/r" daily
left "a daily build is published once, a pre-release and not the latest" "$public" 5
github; refuses "a version's tag as a daily build" "does not match" pub create v9 daily 9 x "$t/notes.md"
refuses "a daily tag as a version" "does not match" pub create daily-2026-12-24 release 9 x "$t/notes.md"
left "a kind that does not match makes no release" "" 0
mv "$OUT/arielos-9-gpl-sources.tar" "$t/kept"
refuses "a missing file" "no os/out/arielos-9-gpl-sources.tar" draft
: > "$OUT/arielos-9-gpl-sources.tar"
refuses "an empty file" "no os/out/arielos-9-gpl-sources.tar" draft
mv "$t/kept" "$OUT/arielos-9-gpl-sources.tar"
left "a missing file makes no release" "" 0
spoil() { rm "$OUT/arielos-update.txt"; }
refuses "no manifest" "no os/out/arielos-update.txt" draft
for f in version tag commit file size sha256; do
    spoil() { sed -i "s/^$f .*/$f other/" "$OUT/arielos-update.txt"; }
    refuses "a manifest with another $f" "does not say \"$f " draft
done
spoil() { sed -i '/^min-version /d' "$OUT/arielos-update.txt"; }
refuses "a manifest with a line missing" "has not the manifest's lines" draft
spoil() { echo "sha256 $(printf '0%.0s' {1..64})" >> "$OUT/arielos-update.txt"; }
refuses "a manifest with a second sha256" "has not the manifest's lines" draft
spoil() { sed -i '1s/1$/2/' "$OUT/arielos-update.txt"; }
refuses "a manifest of another format" 'does not say "arielos-update 1"' draft
spoil() { :; }
left "a wrong manifest makes no release" "" 0
touch "$GHS/noid"
refuses "a draft whose id was not given" "gave no id" draft
sent "nothing is sent without an id" "uploads|PATCH|DELETE" 0
github; touch "$GHS/down"
refuses "releases that cannot be read" "cannot read the releases" free
github; echo "commit $other" > "$GHS/tags/$o1"
refuses "the early check with a tag that names another commit" "was moved" free
refuses "a tag moved during the build" "was moved" draft
left "a moved tag makes no release" "" 0
sent "it is seen before a draft is made" "POST" 0
github; : > "$GHS/refs"
refuses "the early check with a tag that is not there" "cannot read v9" free
refuses "a tag deleted during the build" "cannot read v9" draft
refuses "an unread tag says what to do next" "if it names $built, run this again" draft
left "a deleted tag makes no release" "" 0

# The kinds of tag, and the endpoint that cannot read an annotated one.
github; echo "v9 commit $built" > "$GHS/refs"
accepts "a light tag is read" "" free
sent "a light tag needs one request" "/git/" 1
github; echo "tag $o2" > "$GHS/tags/$o1"; echo "commit $built" > "$GHS/tags/$o2"
accepts "a tag of a tag is read" "" free
github; echo "tag $o1" > "$GHS/tags/$o1"
refuses "tags that never reach a commit" "leads to no commit" free
sent "they are followed 5 times" "/git/tags/" 5
github; echo "tree $other" > "$GHS/tags/$o1"
refuses "a tag of a tree" "leads to no commit" free
github; echo "v9.1 commit $built" > "$GHS/refs"
refuses "a tag whose name only starts the same" "cannot read v9" free
touch "$GHS/loose"
refuses "the same, were GitHub to answer with it" "another name" free
sed '/^tag_commit() {/a gh api "repos/$GH_REPO/commits/tags/$tag" --jq .sha; return' "$here/release-publish.sh" > "$r/os/release-publish.sh"
github; refuses "the old endpoint with an annotated tag" "HTTP 422" free
echo "v9 commit $built" > "$GHS/refs"
accepts "the old endpoint with a light tag" "" free
sent "the old endpoint was the only one asked for the tag" "commits/tags/v9" 2
sent "and the new one was not" "/git/" 0
cp "$here/release-publish.sh" "$r/os/"

github; touch "$GHS/move"
refuses "a tag moved during the uploads" "nothing is published" daily
left "a tag moved during the uploads leaves no release" "" 0
github; touch "$GHS/gone"
refuses "a tag that cannot be read after the uploads" "was kept, not published" daily
left "a tag that cannot be read leaves the complete draft" "100 daily-2026-12-24 true true -" 5
github; echo 1 > "$GHS/fail"
accepts "an upload that fails once" "is complete" draft
left "an upload that fails once leaves one draft" "$mine" 5
github; echo 1 > "$GHS/cut"
accepts "an upload that arrives short once" "is complete" draft
left "an upload that arrives short leaves one draft" "$mine" 5
github; echo 99 > "$GHS/fail"
refuses "an upload that always fails" "nothing is published" daily
left "an upload that always fails leaves no release" "" 0
sent "it is tried 3 times" "uploads.github.com" 3
github; echo 99 > "$GHS/fail"; touch "$GHS/nodrop"
refuses "a deletion whose answer was lost" "GitHub did not confirm the deletion: look there" daily
left "the draft was deleted all the same" "" 0
github; touch "$GHS/nopatch"
refuses "a publication GitHub does not confirm" "publish or delete it" daily
left "an unconfirmed publication leaves its draft" "100 daily-2026-12-24 true true -" 5

# A draft of the same tag made by hand during the uploads, with files of the same names.
rival() {   # name
    if [ "$(cat "$GHS"/assets/50/* 2>/dev/null)" = "$(for _ in 1 2 3 4 5; do echo '5 7 uploaded'; done)" ]; then pass "$1"
    else fail "$1" "$(grep -r . "$GHS/assets")"; fi
}
github; touch "$GHS/rival"; echo 1 > "$GHS/fail"
accepts "a second draft of the tag, an upload failing once" "example.invalid/r" daily
left "this run's draft is the one published" "$public"$'\n50 daily-2026-12-24 true false -' 5
rival "the second draft's files are untouched"
github; touch "$GHS/rival"; echo 99 > "$GHS/fail"
refuses "a second draft of the tag, uploads always failing" "nothing is published" draft
left "only this run's draft is deleted" "50 v9 true false -" 0
rival "the second draft's files are untouched by the deletion"

echo "release-test: $bad failed"
[ "$bad" = 0 ]
