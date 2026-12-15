# Last Logon — BBS Door Game Edition

An AI-driven horror/mystery **door game for dial-up and telnet BBSes**. The caller enters
*The Neon Underground*, a 90s bulletin board, and slowly finds out that its sysop is a
serial killer. The whole board is the game: messages, mail, one-liners, bulletins, a
hidden terminal and the door games inside it all carry clues.

This fork turns Daniel Kreuzhofer's original [Last Logon](https://github.com/kreuzhofer/last-logon)
(a stand-alone SSH BBS written in TypeScript) into a native **DOOR32 door** written in C with
[OpenDoors](https://github.com/RealDeuce/OpenDoors), so any BBS can run it from a door menu.
The story, art and game data are the original's. The door is in [`door/`](door/); the original
SSH BBS is still in the rest of the repository, documented in [README-SSH.md](README-SSH.md).

```
╔══════════════════════════════════════════════════════════════╗
║  "Where the 90s never ended"                                 ║
║                                                              ║
║  The Neon Underground — now a door on your BBS               ║
╚══════════════════════════════════════════════════════════════╝
```

## Table of Contents

- [Overview](#overview)
- [Quick Start](#quick-start)
- [Requirements](#requirements)
- [Installation](#installation)
- [Setting Up the Door on Your BBS](#setting-up-the-door-on-your-bbs)
- [Configuration (AI)](#configuration-ai)
- [Screen Sizes](#screen-sizes)
- [The Game](#the-game)
- [Files](#files)
- [Building from Source](#building-from-source)
- [License](#license)

---

## Overview

- **Native door**: one `lastlogon.exe` that runs on 32-bit and 64-bit Windows. No Node, no database,
  no server to keep running. Also builds on Linux.
- **Drop files**: DOOR32.SYS, DOOR.SYS (GAP/PCBoard, DoorWay, Wildcat), DORINFOx.DEF,
  CHAIN.TXT, EXITINFO.BBS, CALLINFO.BBS, SFDOORS.DAT, TRIBBS.SYS, BBSDEV.DRP, DOORDROP.INI
  and PCBOARD.SYS. Works with Mystic, Synchronet, and other BBSes that write one of these.
- **Any screen**: 40, 80 and 132 columns, 24 rows or more. 40-column screens (phones,
  such as the [BBSTerm](https://github.com/rmiles7721/BBSTerm) Android app) get their own
  layout and art.
- **The whole Neon Underground**: message areas, mail, bulletins, voting booth, one-liners,
  who's online, last callers, profiles and stats — each caller has their own copy of the board.
- **The story**: chapters, story beats, NPCs who write back between calls, a hidden terminal,
  9 puzzles, a journal, and a branching ending.
- **Five door games inside the game**: Matrix Rain, Number Station, Memory Sequence,
  Hack the Firewall and Worm.
- **AI sysop "AXIOM"** answers mail and chat through Google Gemini. Without a key it uses
  scripted replies, so the game is fully playable offline.
- **Atmosphere effects** from the original: an animated dial-up handshake and CONNECTION ESTABLISHED,
  typed-out story screens, glitches, screen flashes and distortion as the story darkens.
  Any key skips an effect.
- **English and German**, chosen by the caller.
- **Per-caller saves**, a log of starts, AI calls and puzzles (never the API key or what callers type).

## Quick Start

1. Download `lastlogon-door-<version>.zip` from [Releases](../../releases) and unzip it to
   your doors folder, e.g. `c:\mystic\doors\lastlogon\`.
2. Add a DOOR32 menu command that runs `lastlogon.bat` with the node's drop-file folder
   (Mystic: `D3  c:\mystic\doors\lastlogon\lastlogon.bat %P`).
3. Optional: put a Google Gemini API key in `lastlogon.cfg` for the AI sysop.
4. Try it locally first: `lastlogon.exe -L`.

## Requirements

- A BBS that writes one of the drop files above. DOOR32.SYS (socket handle) is the best choice
  for telnet; FOSSIL/serial setups use the other formats as with any OpenDoors door.
- Windows, 32 or 64-bit (the release is a 32-bit EXE; it runs on the author's Windows 10 32-bit BBS), or Linux if you build it yourself.
- An ANSI terminal with the CP437 character set (SyncTERM, NetRunner, mTelnet, BBSTerm…).
- Optional: a Google Gemini API key (free tier is enough) for the AI sysop.

## Installation

1. Unzip the release into its own folder. The folder must contain `lastlogon.exe`,
   `lastlogon.bat`, `lastlogon.cfg`, `data\` and `art\`.
2. The door writes `players\` (one save file per caller) and `lastlogon.log` in that folder,
   so the BBS user account needs write access to it.
3. Run `lastlogon.exe -L` to play locally and check that everything loads.

## Setting Up the Door on Your BBS

The door must start **in its own folder** (it reads `data\`, `art\` and `lastlogon.cfg` from
the current folder). `LASTLOGON.BAT` does the `cd` for you:

```bat
cd /d %~dp0
lastlogon.exe -D %1door32.sys %LLCOLS%
```

| BBS / host | Command |
|---|---|
| **Mystic** (menu command `D3`) | `c:\mystic\doors\lastlogon\lastlogon.bat %P` |
| Mystic, 40-column callers | `c:\mystic\doors\lastlogon\lastlogon.bat %P 40` (e.g. on a menu item with ACS `!x80`) |
| Any drop file | `lastlogon.exe -D <path to the drop file>` |
| DOORDROP.INI host | set `DOORDROP_INI=<path>` or use `-D <path>\DOORDROP.INI` |
| BBSDEV.DRP host | set `BBSDEV_DRP=<path>` |
| Local play | `lastlogon.exe -L` |

Command-line options:

| Option | Meaning |
|---|---|
| `-D <file>` | Drop file to read |
| `-L` | Local mode (sysop plays at the console) |
| `-COLS n` or `-COLS nxROWS` | Screen width (40, 80, 132…), optionally with rows, e.g. `-COLS 132x37` |
| `-ROWS n` | Screen height |

## Configuration (AI)

`lastlogon.cfg` sits next to the EXE:

```ini
; provider = gemini, or none for scripted replies only
provider = gemini
model = gemini-3.7-flash
fallback_model = gemini-3.1-flash-lite
; your Gemini API key - or leave it blank and point key_file at
; another file that has an "api_key = ..." line
api_key =
key_file =
; seconds to wait for an answer
timeout = 30
```

Keep comments on their own lines (starting with `;`).

- With no key, or when a call fails, AXIOM answers with scripted lines from the game data.
- The key is only sent to `generativelanguage.googleapis.com` (in the `x-goog-api-key` header)
  and is never shown on screen or written to the log.
- `lastlogon.log` records each AI call's model, status and timing, so you can see usage.

## Screen Sizes

The door picks the size in this order:

1. `-COLS` / `-ROWS` on the command line
2. `TERM_COLS` / `TERM_ROWS` from DOORDROP.INI
3. The terminal's own answer to a cursor-position query (`ESC[6n`)
4. 80×25

| Width | Layout |
|---|---|
| 40–79 columns | Narrow layout; art from `art\<name>.c40.ans` (36 wide); up to 45 rows |
| 80–131 columns | The original 80-column layout and art |
| 132+ columns | Wide frame, the 80-column art centred in it |

## The Game

The board starts out completely normal. Horror creeps in over several calls.

| Chapter | Title | What happens |
|---|---|---|
| Prologue | Welcome to the Board | Everything seems normal. A classic BBS. |
| Chapter 1 | Something's Off | Strange messages. A user mentions disappearances. |
| Chapter 2 | The Game Begins | The sysop notices you. Direct contact. |
| Chapter 3 | Cat and Mouse | Adaptive difficulty. NPC alliances. |
| Chapter 4 | Closing In | Evidence mounting. Stakes rise. |
| Chapter 5a | Gotcha | The killer is caught. |
| Chapter 5b | Last Logon | The killer escapes. |

- **Board features unlock** as the story moves on.
- **Hidden Terminal (T)**: `ls`, `cd`, `cat`, `grep`, `decode`, with Tab completion. Files unlock
  with clues and reveal more clues.
- **9 puzzles**: answers are recognised in chat, mail replies, board posts and `decode`.
  The **Journal (J)** lists clues and solved puzzles, with hints.
- **NPCs** send first-contact mail, answer your board posts and follow up in your threads.
  A door has no server running between calls, so this happens at login and every few minutes.
  AXIOM asks "Where are you?" after 48 hours away.
- **Door Games (D)**: Matrix Rain, Number Station, Memory Sequence, Hack the Firewall and Worm,
  unlocked by chapter. They hide secrets and feed three of the puzzles.
  Arrow keys or W A S D; ESC leaves a game.
- Lists (mail, messages, areas, bulletins, polls) use lightbars (Up/Down/PgUp/PgDn/Enter)
  and also take a typed number.

## Files

```
lastlogon/
├── lastlogon.exe      the door (32-bit Windows)
├── LASTLOGON.BAT      launcher for the BBS menu
├── lastlogon.cfg      AI settings
├── README.TXT         sysop notes
├── data/              game content (JSON, converted from the original hjson)
├── art/               ANSI screens (CP437, |nn pipe colours; *.c40.ans for 40 columns)
├── players/           one save file per caller (created automatically)
└── lastlogon.log      log (created automatically)
```

In this repository, `door/` holds the door's source:

```
door/
├── src/                                  C source (OpenDoors + cJSON)
├── data/, art/                           game content and screens
├── tools/convert.py                      converts the original hjson data to JSON
├── opendoors-doordrop-pcboard.patch      OpenDoors changes (DOORDROP.INI, PCBOARD.SYS, telnet Enter fix)
├── build.sh                              Linux and 32-bit Windows build
├── LASTLOGON.BAT, lastlogon.cfg.sample, README.TXT
└── third_party/                          cJSON licence
```

## Building from Source

You need GCC, the `i686-w64-mingw32` cross compiler (for Windows), CMake and Ninja.

```sh
# 1. OpenDoors, with this door's patch
git clone https://github.com/RealDeuce/OpenDoors.git
cd OpenDoors
git checkout 2325949
git apply ../last-logon/door/opendoors-doordrop-pcboard.patch
cmake -G Ninja -B build-lin -DCMAKE_BUILD_TYPE=Release && ninja -C build-lin
cmake -G Ninja -B build-w32 -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Windows \
      -DCMAKE_C_COMPILER=i686-w64-mingw32-gcc && ninja -C build-w32
cd ..

# 2. The door
cd last-logon/door
OD=../../OpenDoors ./build.sh        # bin/lastlogon (Linux) and bin/lastlogon.exe (Windows)
```

The OpenDoors patch adds DOORDROP.INI and PCBOARD.SYS support and fixes a telnet issue
where Enter had to be pressed twice.

## License

- This door edition (`door/`): **MIT** — see [`door/LICENSE`](door/LICENSE).
- Last Logon (original game, story, content and art): MIT, © Daniel Kreuzhofer.
- OpenDoors: LGPL 2.1. It is linked statically; the full source of the door and the OpenDoors
  patch are included so it can be rebuilt and relinked.
- cJSON: MIT, © Dave Gamble and cJSON contributors.
