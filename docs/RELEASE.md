# Making a release

How an ArielOS image reaches GitHub: by a tag, through `.github/workflows/release.yml`. Decided
2026-12-22 (`docs/DECISIONS.md`). Nothing runs by itself, and a tag is made only after the board
test.

| Tag | On | `etc/arielos-version` | Result |
|---|---|---|---|
| `daily-YYYY-MM-DD` (a light tag) | a commit of `main` | `<next>-dev` | a published pre-release, "Daily Build YYYY-MM-DD" |
| `v<version>` (annotated) | the release commit, on `main` or `release/<x.y>` | the same version | a **draft** release, "ArielOS <version>" |
| (none: Actions > Release > Run workflow) | any branch | any | a rehearsal: the whole build and its checks, nothing published |

Each release carries five files: `arielos-<version>.img.xz`, its `.sha256`,
`arielos-<version>-gpl-sources.tar` (`THIRD-PARTY.md`, "The system image"), and the two the console's
updater reads (`sdk/PROPOSAL-system-update.md`): `arielos-<version>.efi`, the system file, and
`arielos-update.txt`, its manifest. `os/release.sh manifest <tag>` writes the manifest from the built
file, and its format is described there; a rehearsal has no tag, so it makes none. The workflow stops
when the tag and `etc/arielos-version` disagree, when the commit is not on `main` or a
`release/<x.y>` branch, when the image's contents check or its QEMU boot test fails, when the
system file is not the one its `.sha256` and `.commit` describe, and when a GPL package has no source
in the tar (`os/release.sh`, `os/image/gpl-sources.sh`; their controls: `os/release-test.sh`, which
needs `jq`: on Windows, a Linux container).

The tag's release is made by `os/release-publish.sh`: one draft, on which a failed upload is tried
again (3 times a file). When an upload keeps failing, the script deletes the draft; a run that is
cancelled or dies in the middle cannot, and leaves a partial draft to delete by hand. A daily build is
made public only with its five files whole, and no draft is made when the manifest does not describe
the tag, the commit and the system file beside it. The run stops when the tag has a release already, a
draft included (looked for at the start and again before the draft is made), and when the tag on
GitHub no longer names the commit that was built (looked at at the start, before the draft is made and again
after the uploads). If the tag cannot be read after the uploads, the complete draft stays, unpublished, and the
log says what to check. Another draft of the tag, made by hand meanwhile, is not touched. A fork's tag
builds nothing.

Tried against the real GitHub on 2026-12-23, from the PC, in a temporary private repository with made-up
files and gh 2.96.0. An annotated `v` tag ended as an unpublished draft and a daily tag as a published
pre-release, each with its files whole (three then: the updater's two came on 2026-12-26); a tag that
has a release, one moved after the checkout and one that does not exist were refused with nothing made or changed; a tag moved during the uploads had its
draft deleted; a draft made by hand, before `create` or during its uploads, was left as it was. A 100 MiB
file went up in 8.6 s with gh at 39 MB of memory (peak working set), the same as for a file of a few
bytes, and its SHA-256 on GitHub was right; the same upload killed after 4 s left an asset behind, which
the second try deleted and sent again. **Not proven by it:** the workflow's own token, the runner, and a
file of the sources' real size (1.41 GB).

## Before the first tag

**No `v*` or `daily-*` tag before a rehearsal passes.** Once for a repository, all by the author:

1. [ ] The repository is public (GitHub offers "Run workflow" only for a workflow on the default branch,
       and a public repository's runner has 4 CPUs).
2. [ ] Settings > Pages > Source: GitHub Actions (`docs/SITE.md`).
3. [ ] Private vulnerability reporting turned on, in the repository's security settings: `SECURITY.md`
       sends people there.
4. [ ] The labels `title-compat` and `possible-duplicate` made. The Title compatibility form sets the
       first, and `.github/workflows/issue-duplicates.yml` runs only on it and adds the second.
5. [ ] The rehearsal (Actions > Release > Run workflow) passed, and its time and disk figures replaced
       the estimates of "What the build needs".

## Checklist: a version

1. [ ] `docs/ROADMAP.md`, "The first public release" (or the next version's list) has nothing open.
2. [ ] The full check passed: `make -j8 -k -C system check CHECK_FORCE=1`.
3. [ ] The release commit: `os/br2-external/board/arielos/rootfs-overlay/etc/arielos-version` set
       to the plain number (`0.1.0`), on `main`. For 0.1.0 the same commit, and nothing else in it,
       changes the documents that would be wrong from then on: `README.md` ("Not there yet: the first
       public release", "There is no ready-to-flash release yet") and `CONTRIBUTING.md` ("has not had
       its first public release yet") say there is a release; `README.md`, "Getting started",
       links to the Releases page, to "Write the image" (`os/README/board.md`, "Booting the board",
       step 2) and to the site; and `os/README/board.md`, "Booting the board", names the release's
       image, not `arielos-0.3`.
4. [ ] The image built from that commit (`os/build.sh build`, `os/build.sh test`) passed on the board.
5. [ ] The tag, on that commit. Its message is the release's text, in EN-US, with no commercial
       title's files or keys, and no line `TO SETTLE BEFORE THE RELEASE` left in it:
       `git tag -a v0.1.0 --cleanup=whitespace -F docs/RELEASE-NOTES-0.1.0.md`, then
       `git push origin main v0.1.0`. Without `--cleanup=whitespace` git drops every line that starts
       with `#`, so the text loses its headings (tried 2026-12-23).
6. [ ] The workflow is green and the draft is on the Releases page with its five files.
7. [ ] **The draft's own image** downloaded, its SHA-256 compared, written to a drive and booted on
       the board. It is a second build of the same commit, not the file tested in step 4 (the build
       is not reproducible byte for byte); Settings > System > About shows the version and the tag.
       In the draft's `arielos-update.txt`, `version` and `tag` are this release's, and `size` and
       `sha256` are those of the draft's own `.efi`, downloaded.
8. [ ] `compatibility.json` attached to the draft, if titles were tested (`docs/SITE.md`,
       "Compatibility").
9. [ ] **The author's ok**, then Publish on GitHub. Publishing by hand also runs the Pages workflow.
10. [ ] The next commit on `main` opens `<next>-dev`.

A draft that fails is deleted and its cause fixed with a new commit. A pushed tag is not moved: a
published version that needs a fix gets a new number. A fix of an older version (0.1.2 after 0.2.0)
is published with "Set as the latest release" off: consoles look for updates in the latest release only. A tag whose release was never published may
be deleted and made again, by the author, in this order: cancel its run if one is going, delete its
draft on GitHub, delete the tag, then make the new one. (A run whose tag moved stops by itself, and
a draft left behind stops the new run.)

## Checklist: a daily build

1. [ ] The rehearsal passed ("Before the first tag"). The commit is on `main`, reads `<next>-dev`, and its image passed on the board.
2. [ ] `git tag daily-2026-12-24 <commit>` and `git push origin daily-2026-12-24`. It is public
       as soon as the workflow ends, with the same five files. It is never "latest", so a console
       finds its `arielos-update.txt` only when pointed at this tag.
3. [ ] With a `compatibility.json`: attach it, then run the Pages workflow by hand (a release made
       with the workflow's own token starts no other workflow: docs.github.com, "Triggering a
       workflow").

## What the build needs

GitHub's limits, read on 2026-12-23, against what was measured on the development PC (8 threads):

| | GitHub-hosted runner | This build |
|---|---|---|
| Time | 6 hours a job ([limits](https://docs.github.com/en/actions/reference/limits)) | an empty build volume: 2508 s on 2026-12-18 (its `build-time.log`), with the kernel already in ccache; about 3400 s with the kernel cold (943 s against 53 s) and `legal-info`. The boot test: 1747 s |
| Processor, memory | public repository 4 CPUs, 16 GB; private 2 CPUs, 8 GB ([runners](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)) | scaled by the thread count: about 1 h 55 min on 4, 3 h 50 min on 2, plus the boot test. An estimate, not a measurement |
| Disk | 14 GB (same page) | about 24 GB: the build tree 14.6, the boot test's copies 1.4, the builder 1.3, the downloads 1.5, `legal-info` 1.3, the sources' tar 1.4, ccache up to about 2 |
| A release's file | under 2 GiB ([releases](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases)) | the image 41 MB, the sources 1.41 GB |

**The disk is over what GitHub promises.** The workflow removes toolkits the runner's image brings
(Android, .NET, Swift, Haskell, CodeQL), then stops at once if fewer than 26 GB are free. How much
that gives is not documented, so only the rehearsal proves it. No cache is used: a cache made for
one tag cannot be read by another
([caching](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching)).

If a hosted runner turns out unable, the same release is made from the PC, on the tagged commit,
with no other change: `os/build.sh build`, `os/build.sh test`, `os/release.sh check <tag>`,
`os/release.sh manifest <tag>`, `os/release.sh sources`, `os/release.sh notes <tag>`, then a draft on
GitHub with the five files.
Build it in a fresh clone: `sources` refuses a tree with an untracked file, which the build would
have copied and the sources would not hold. Make the tag before the build: an image built earlier
carries the commit's name without the tag, and `sources` and `manifest` refuse it.

The build downloads from kernel.org, buildroot.org, snapshot.debian.org, GNU, GitHub and others,
each file checked by its hash. The one address known to expire is the font's
(`os/br2-external/package/ariel-font`): Fedora moves a release's packages to its archive after its
end of life.

## Later, with contributors

`main` protected (pull requests only), a `CODEOWNERS` file, the DCO sign-off, the label
`needs-board-test` on a pull request that changes what runs on the board, and a workflow that
builds and tests pull requests without a board.
