<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="shell/design/brand/ariel-lockup.svg">
    <img src="docs/assets/ariel-lockup-light.svg" alt="Ariel" width="280">
  </picture>
</p>

<h3 align="center">Your BC-250, as a small console.</h3>

<p align="center">
  System software for the AMD BC-250: power on, pick a game with the gamepad, play.
</p>

---

## What is Ariel?

The AMD BC-250 is a mining board built on a cut-down chip of the PS5's APU family. Ariel turns
it into a small game console:

- **It boots straight into a launcher.** No desktop, no keyboard needed: you drive everything
  with a gamepad, from the couch.
- **Games talk to the GPU directly, the console way.** A title owns its memory, writes the GPU's
  command packets itself and flips its own frames to the screen. There is no Vulkan and no
  driver translation layer in between.
- **The long-term goal: PS5 games you dumped yourself, running unmodified.** Ariel has its own
  loader and its own implementation of the PS5's system libraries. The game's files are not
  converted or changed.

Ariel is made of three parts that live in this repository:

| Part | What it is |
|---|---|
| **ArielOS** | A small Linux-based system image that boots the board into the launcher |
| **The launcher** | The console's home screen: your games, settings, the Home menu over a running game |
| **The SDK and runtime** | A console-style graphics SDK (`libariel`) and `ariel-run`, which loads a PS5 title and answers its library calls |

## What works today

- ArielOS boots on the board into the launcher, with gamepad and sound.
- Games load from the system disk or from a USB drive in exFAT, and can be copied in over
  SFTP. FAT32 and NTFS drives (NTFS read only) have been tested only on a PC so far.
- Pressing Home takes you back to the launcher while the game stays open behind it, as on a
  console.
- The system updates itself from this project's releases and keeps your saves and games. When a new
  version does not start, the previous one comes back by itself. On the board, the update from 0.1.0 by
  hand, one by the new updater and the way back were tried; one from the launcher's screen was not yet.
- A few PS5 titles already run from the launcher, unmodified; others are being brought up one
  missing library at a time. The list is on the site's
  [compatibility page](https://wellinator.github.io/project-ariel/#compat).

The current version is 0.1.1; what is new:
[`docs/RELEASE-NOTES-0.1.1.md`](docs/RELEASE-NOTES-0.1.1.md). Where things stand right now is in
[`TODO.md`](TODO.md).

## What Ariel is not

- **No games, keys or console firmware are included, and none ever will be.** You can only run
  games you own and dumped from your own console. Ariel does not obtain or distribute
  games, contains no console keys and does not bypass protections: today it reads dumps that are
  already decrypted, and packages encrypted with the console's keys stay outside the project. Game
  files never enter this repository; what is published about a game is conclusions, statistics and a few pictures. The
  system image does carry the AMD GPU and Realtek network firmware files the BC-250 itself needs,
  taken from the public `linux-firmware` collection.
- **Not a PS5.** The BC-250's GPU has 24 compute units against the PS5's 36, so a game that is
  limited by shader work has about 40% less GPU on paper. Ariel's software does not change
  that.
- **Not a general-purpose PC.** Ariel is built for this one board.

Project Ariel is not affiliated with, endorsed by or sponsored by Sony or AMD; their names and those of
their products are their owners' trademarks and are used only to describe compatibility.

## Getting started

The ready-to-flash image is on the [Releases page](https://github.com/Wellinator/project-ariel/releases).
How to write it to a USB drive: [`os/README/board.md`](os/README/board.md), "Booting the board",
step 2, or the [project's site](https://wellinator.github.io/project-ariel/#install). A drive that
already runs ArielOS needs no new image: the same document, "Updating without writing the drive again".

You can also build everything from source.

You need Python 3.8+, OpenSSH and Docker (or podman). One command line works on Windows, Linux
and macOS, run from the repository root (`.\ariel` on Windows, `./ariel` elsewhere):

```
cp .env.example .env      # once: your board's address and user (stays local)
ariel status              # is the board reachable?
ariel update              # build ArielOS from this folder and send it to the board
ariel run                 # start the console on the board
ariel check               # run every CPU-side check, no board needed
ariel                     # a menu with everything above
```

How to write the image to a USB drive and boot the board for the first time:
[`os/README/board.md`](os/README/board.md). All the commands: [`tools/README.md`](tools/README.md).

## How it is built

Ariel is checked, not guessed. Every register, packet and layout it uses comes from a public
source (Mesa, the Linux kernel, LLVM), and what the SDK sends to the GPU is compared with
Mesa's RADV driver, register by register. Each finished phase was closed on the real board.

Want to dig in? Good places to start:

| Read this | To learn |
|---|---|
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | The order of the work and why |
| [`docs/PS5-ALIGNMENT.md`](docs/PS5-ALIGNMENT.md) | How closely Ariel follows the PS5, and where it differs |
| [`docs/BOARD-FACTS.md`](docs/BOARD-FACTS.md) | What was measured on the board |
| [`docs/DECISIONS.md`](docs/DECISIONS.md) | Decisions taken and still open |
| [`docs/MINI-SYSTEM.md`](docs/MINI-SYSTEM.md) | ArielOS: its layers and memory plan |
| [`docs/TITLE-PATCHES.md`](docs/TITLE-PATCHES.md) | How title patches work, and how to add one |
| [`docs/WORKFLOW.md`](docs/WORKFLOW.md) | Sources, reference tools, commands |
| [`docs/HISTORY.md`](docs/HISTORY.md) | Finished work, in full detail |

## Repository layout

| Folder | What it holds |
|---|---|
| [`os/`](os/README.md) | ArielOS, the system image (Buildroot) |
| [`shell/`](shell/README.md) | The launcher, its UI and the brand |
| [`system/`](system/) | The runtime: `ariel-run` and Ariel's PS5 libraries |
| [`sdk/`](sdk/README.md) | The SDK (`libariel`); approved design proposals in `sdk/PROPOSAL-*.md` |
| [`samples/hello/`](samples/hello/README.md) | The smallest program: a PM4 "hello world" |
| `tests/` | Test programs by area, and the board test plans in `tests/plans/` |
| [`tools/`](tools/README.md) | The `ariel` command line, the shader compiler, the RADV comparison tools |
| `research/` | One specification per PS5 library |
| `docs/` | The documents above |

## Contributing

How to report a problem, propose a change and the rules every change follows:
[`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

MIT ([`LICENSE`](LICENSE)). A few files keep the licence of their source (Apache-2.0, MIT, the
SIL Open Font License); they are listed in [`THIRD-PARTY.md`](THIRD-PARTY.md). The name and the
mark are the project's own work ([`shell/design/brand/`](shell/design/brand/README.md)).
