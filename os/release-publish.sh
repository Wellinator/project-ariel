#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# The only part of a release that talks to GitHub (.github/workflows/release.yml; docs/RELEASE.md).
# Needs gh with GH_TOKEN (contents: write, or drafts are not listed) and GH_REPO=<owner>/<name>.
#
#   os/release-publish.sh free TAG      stops when a release for TAG exists, a draft included, or when
#                                       TAG on GitHub cannot be read or names another commit than HEAD
#   os/release-publish.sh create TAG KIND VERSION TITLE NOTES_FILE
#                                       KIND release: a draft; daily: a published pre-release
#
# create makes ONE draft and works on it by its id: an upload that fails is tried again on that same
# draft, up to 3 times a file, and a draft that cannot be completed is deleted. Another release of the
# same tag, made by hand meanwhile, is never touched. A daily build is published only when its five
# files are whole. The update manifest must describe this tag, this commit and the system file beside
# it, or no draft is made. The tag must still name the commit built, before the draft is made and again
# after the uploads: if it names another, the draft is deleted; if it cannot be read, the complete
# draft stays and nothing is published. Controls, with a stand-in gh: os/release-test.sh.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && { pwd -W 2>/dev/null || pwd; })"
tries=3
wait_s="${ARIEL_RETRY_WAIT:-30}"   # the test sets 0
say() { echo "release-publish: $*" >&2; }
die() { say "$*"; exit 1; }

retry() {   # command...: its output, from the first of $tries runs that succeeds
    local i o
    for ((i = 1; i <= tries; i++)); do
        if o="$("$@")"; then [ -z "$o" ] || printf '%s\n' "$o"; return 0; fi
        say "failed ($i of $tries): $1 $2"
        [ "$i" = "$tries" ] || sleep "$wait_s"
    done
    return 1
}

# The list, not `gh release view`: GitHub lists drafts to who may push ("List releases",
# docs.github.com/en/rest/releases/releases), and a failed read is an error here, while `view` fails
# the same way for "none" and for "could not read".
free() {
    local found
    found="$(retry gh api --paginate "repos/$GH_REPO/releases?per_page=100" \
        --jq ".[] | select(.tag_name == \"$tag\") | \"\(.id) draft=\(.draft)\"")" || { say "cannot read the releases"; return 1; }
    [ -z "$found" ] || { say "a release for $tag exists already (${found//$'\n'/, }): delete it on GitHub, then run this again"; return 1; }
}

# The commit the tag names. "Get a reference" (docs.github.com/en/rest/git/refs) looks only among the
# tags and answers 404 when none has this very name. A light tag's object is the commit; an annotated
# tag's is a tag object, read with "Get a tag" (docs.github.com/en/rest/git/tags), which can name
# another one. Not "Get a commit" with tags/<name>: it answers 422 for an annotated tag (seen
# 2026-12-23 on git/git v2.47.0; 200 for the light actions/checkout v4.2.2).
tag_commit() {
    local o i
    o="$(retry gh api "repos/$GH_REPO/git/ref/tags/$tag" \
        --jq "select(.ref == \"refs/tags/$tag\") | \"\(.object.type) \(.object.sha)\"")" || return 1
    for ((i = 0; i < 5; i++)); do
        [[ "$o" =~ ^(commit|tag)\ [0-9a-f]{40}$ ]] || break
        if [ "${o% *}" = commit ]; then echo "${o#* }"; return 0; fi
        o="$(retry gh api "repos/$GH_REPO/git/tags/${o#* }" --jq '"\(.object.type) \(.object.sha)"')" || return 1
    done
    say "$tag leads to no commit on GitHub (last answer: ${o:-another name})"
    return 1
}

tag_unmoved() {   # 1: it names another commit; 2: not read
    local now
    now="$(tag_commit)" || { say "cannot read $tag on GitHub (the tag deleted, or no answer)"; return 2; }
    [ "$now" = "$head" ] || { say "$tag was moved: it is $now on GitHub, this build is $head"; return 1; }
}

tag_before() {   # the same, while there is no draft of this run
    local rc=0
    tag_unmoved || rc=$?
    [ "$rc" != 1 ] || die "no draft was made: the tag's new commit needs a run of its own"
    [ "$rc" = 0 ] || die "no draft was made. Look at the tag on GitHub: if it names $head, run this again; if it is gone, push it again"
}

asset() {   # file: "<id> <size> <state>" of it in this draft, nothing when it is not there
    gh api "repos/$GH_REPO/releases/$id/assets?per_page=100" \
        --jq ".[] | select(.name == \"$1\") | \"\(.id) \(.size) \(.state)\""
}

# "Upload a release asset" (docs.github.com/en/rest/releases/assets): the raw bytes to
# uploads.github.com, the media type in Content-Type; a name already there is refused (422), and a
# failed upload can leave an empty asset in the state "starter", to be deleted. Not `gh release
# upload`: it finds the release by its tag, which a draft made by hand can share. `gh api --input`
# streams the file with its size as Content-Length (cli/cli v2.106.0, pkg/cmd/api/http.go, api.go).
upload() {   # file: what an earlier try left is deleted, the file sent, its size and state read back
    local got
    got="$(asset "$1")" || return 1
    if [ -n "$got" ]; then gh api -X DELETE "repos/$GH_REPO/releases/assets/${got%% *}" || return 1; fi
    gh api -X POST "https://uploads.github.com/repos/$GH_REPO/releases/$id/assets?name=$1" \
        -H "Content-Type: application/octet-stream" --input "$1" --silent || return 1
    got="$(asset "$1")" || return 1
    [ "${got#* }" = "$(stat -c %s "$1") uploaded" ] || { say "$1 is not whole on GitHub (${got:-absent})"; return 1; }
}

drop() {   # why
    say "$1"
    retry gh api -X DELETE "repos/$GH_REPO/releases/$id" \
        || die "GitHub did not confirm the deletion: look there, and delete the draft of $tag if it is still listed. Nothing is published"
    die "the draft of $tag was deleted, nothing is published"
}

create() {   # kind, version, title, notes file
    local pre f notes rc=0
    case "$1 $tag" in
        "release v"*) pre=false ;;
        "daily daily-"*) pre=true ;;
        *) die "the kind $1 does not match the tag $tag" ;;
    esac
    notes="$(cat "$4")"
    cd "$here/out"
    local files=("arielos-$2.img.xz" "arielos-$2.img.xz.sha256" "arielos-$2-gpl-sources.tar"
        "arielos-$2.efi" arielos-update.txt)
    for f in "${files[@]}"; do [ -s "$f" ] || die "no os/out/$f"; done
    # The manifest's name is the same for every version: one left by another build must not go out,
    # nor one with a line missing, there twice or added by hand (the keys: os/release.sh cmd_manifest).
    [ "$(cut -d' ' -f1 arielos-update.txt | tr '\n' ' ')" = \
        "arielos-update version tag commit file size sha256 data-version min-version " ] ||
        die "os/out/arielos-update.txt has not the manifest's lines: run os/release.sh manifest $tag"
    for f in "arielos-update 1" "version $2" "tag $tag" "commit $head" "file arielos-$2.efi" "size $(stat -c %s "arielos-$2.efi")" \
        "sha256 $(sha256sum < "arielos-$2.efi" | cut -d' ' -f1)"; do
        grep -qxF -- "$f" arielos-update.txt || die "os/out/arielos-update.txt does not say \"$f\": run os/release.sh manifest $tag"
    done
    tag_before
    free || exit 1
    # Not tried again: a request whose answer was lost may have made the draft.
    id="$(gh api -X POST "repos/$GH_REPO/releases" -f tag_name="$tag" -f name="$3" -f body="$notes" \
        -F draft=true -F prerelease="$pre" --jq .id)" || die "the draft was not made: if GitHub shows one for $tag, delete it, then run this again"
    [[ "$id" =~ ^[0-9]+$ ]] || die "GitHub gave no id for the draft: delete it there, then run this again"
    for f in "${files[@]}"; do retry upload "$f" || drop "$f could not be uploaded"; done
    tag_unmoved || rc=$?
    [ "$rc" != 1 ] || drop "the tag no longer names the commit that was built"
    [ "$rc" = 0 ] || die "the draft of $tag is complete and was kept, not published. Look at the tag on GitHub: if it still names $head, publish the draft (a v tag: after its board test); if not, delete the draft"
    if [ "$1" = daily ]; then
        retry gh api -X PATCH "repos/$GH_REPO/releases/$id" -F draft=false -F prerelease=true -f make_latest=false --jq .html_url \
            || die "the draft of $tag is complete but GitHub did not confirm its publication: look there, and publish or delete it"
    else
        echo "the draft of $tag is complete"
    fi
}

tag="${2:-}"
: "${GH_REPO:?}"
[[ "$tag" =~ ^(v[0-9.]+|daily-[0-9-]+)$ ]] || die "not a release tag: $tag"
head="$(git -C "$here" rev-parse HEAD)"
case "${1:-}" in
    free) tag_before; free ;;
    create) [ $# = 6 ] || die "usage: create TAG KIND VERSION TITLE NOTES_FILE"; create "${@:3}" ;;
    *) die "usage: free TAG | create TAG KIND VERSION TITLE NOTES_FILE" ;;
esac
