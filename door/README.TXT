LAST LOGON - OpenDoors door edition                          v0.6.0 (Phase 6)
=================================================================================
A port of "Last Logon" by Daniel Kreuzhofer (MIT license,
https://github.com/kreuzhofer/last-logon): an AI-driven horror/mystery game in
which the whole BBS - The Neon Underground - is the game, and its sysop is a
serial killer. Story text, art and game data come from the original project
(converted by tools/convert.py); English and German, as in the original.

This build: 32-bit Windows, native DOOR32 door (OpenDoors 6.3, Win32).

RUNNING IT
  Mystic (D3, DOOR32.SYS):   D3  c:\mystic\doors\lastlogon\lastlogon.exe -D %Pdoor32.sys
    (start-up folder must be the door folder; lastlogon.bat does the cd)
  Any drop file:             lastlogon.exe -D <path to the drop file>
  DOORDROP.INI host:         set DOORDROP_INI=<path>, or -D <path>\DOORDROP.INI
  BBSDEV.DRP host:           set BBSDEV_DRP=<path>
  Local play:                lastlogon.exe -L

SCREEN SIZE
  40, 80 and 132 (or wider) columns, 24 rows or more (e.g. 132x37, 132x50).
  Order: -COLS n[xROWS] / -ROWS n on the command line, then TERM_COLS/TERM_ROWS
  from DOORDROP.INI, then the terminal's own answer to ESC[6n, else 80x25.
  81-131 columns use the 80-column layout. On 40 columns the 76-column art is
  left out (art\<name>.c40.ans is used when present); on wide screens it is
  centred.

AI (lastlogon.cfg)
  The sysop AXIOM answers mail replies and chat through Google Gemini.
  api_key blank = read api_key from key_file (Elsie's aichat.cfg). Without a
  key, or when the call fails, AXIOM answers with scripted lines.

DROP FILES (OpenDoors 6.3 + this port's additions)
  DOOR32.SYS, DOOR.SYS (GAP/PCBoard, DoorWay, Wildcat), DORINFOx.DEF, CHAIN.TXT,
  EXITINFO.BBS (QuickBBS, RA 1.x/2.x), CALLINFO.BBS, SFDOORS.DAT, TRIBBS.SYS,
  BBSDEV.DRP, and - added for this door - DOORDROP.INI v1.0 and PCBOARD.SYS.
  The OpenDoors patch is in source\opendoors-doordrop-pcboard.patch.

FILES
  data\      game content (JSON, from the original hjson)
  art\       ANSI screens (CP437, |nn pipe colours)
  players\   one save file per caller (created on first use)
  source\    full source of this door and the OpenDoors patch

STATUS (Phase 6 of 6)
  Working: drop files, the Neon Underground frame (40/80/132 columns),
  welcome/login/new-user, language choice, per-caller saves, chapter
  progression, story beats (big moments full screen, the rest as mail),
  beat triggers, mail with AXIOM (AI or scripted), chat with AXIOM.
  The board itself: message areas (read, reply, post, change area, scan), new-message scan at login, bulletins, voting
  booth, one-liners (with ECHO_7's ghost lines), who's online, last callers,
  user profile, system stats. Lists (mail, messages, areas, bulletins,
  polls) have lightbars as in the original - Up/Down/PgUp/PgDn and Enter -
  and also take a typed number + Enter. Each caller has their own copy of the board,
  as in the original.
  Between calls (done at login and every few minutes, as a door has no
  server running): NPC first-contact mail, NPCs answering your board posts
  and following up in your threads, AXIOM's "Where are you?" after 48 hours.
  Investigation: Hidden Terminal (T: ls, cd, cat, grep, decode, Tab
  completion, files that unlock with clues and reveal clues), the 9 puzzles
  (answers are recognised in chat, mail replies, board posts and "decode";
  puzzle beats arrive as mail; the Journal (J) lists clues and solved puzzles
  and has a Puzzles screen with hints), the AI judges free-form answers
  (scripted check without AI), branching ending (caught / escaped) and
  THE END.
  Door Games (D): Matrix Rain, Number Station, Memory Sequence, Hack the
  Firewall and Worm, unlocked by chapter as in the original. They hide
  secrets and clues and feed the matrix_words, number_station and
  memory_glitch puzzles. Arrow keys or W A S D; ESC leaves a game.
  Enter works with one press (0.5.1: OpenDoors held a bare telnet CR until
  the next key). 40-column screens use up to 45 rows (0.6.0).
  40-column callers get art\*.c40.ans (36 wide) in place of the 76-column art.
  lastlogon.log in the door folder logs starts, AI calls (timing, status),
  puzzles and chapter changes - never the API key or what callers type.

LICENSES
  Last Logon (original game, content, art): MIT, (c) Daniel Kreuzhofer.
  OpenDoors: LGPL 2.1 (statically linked; full source of this door and the
  modified OpenDoors are included so it can be rebuilt/relinked).
  cJSON: MIT, (c) Dave Gamble and cJSON contributors.
