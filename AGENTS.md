# AGENTS.md

Guidance for coding agents (and people) working in this repository.

## What this is

**The Little Girl in the Yellow Hat**: a native port of *Madeline: European
Adventures* (Creative Wonders, 1996) and *Madeline and the Magnificent Puppet
Show* (1995), made by static recompilation. The project goes by its own name;
the games keep their titles. `MADEURO.EXE` (Win32) is lifted to C by
[pcrecomp](https://github.com/sp00nznet/pcrecomp) (`third_party/pcrecomp`, a
git submodule) and linked with the host in `src/`, which stands in for Windows
95; `MATE.EXE` (Win16) is lifted the same way and runs on this project's own
Win16 runtime. A Master Launcher (`launcher/`) lists both games. Read
`README.md` first, then `docs/NOTES.md` and `docs/NOTES-MATE.md` (what is known
about each executable) and `docs/ROADMAP.md` (what is left to build).

Work that is ready to be picked up is written as briefs in `docs/briefs/`;
`docs/briefs/README.md` also explains how to hand one to another agent with
Orca. If you were given a brief, its "Done when" list is your definition of
finished.

## Hard rules

0. **The launcher draws its own artwork** (a hat from two shapes). No art,
   sound, character likeness or logo from the game goes into the app or the
   repository, and the built `.app` (it contains the lift) is never shared.
1. **Never commit anything that comes from the game.** That means the disc
   (`game/`), the lifted C (`build/gen/`), screenshots of the game, extracted
   art or sound, and long disassembly listings. `game/` and `build/` are
   git-ignored; keep it that way. Short instruction snippets in notes, to
   explain a finding, are fine.
2. **Do not edit `third_party/pcrecomp`.** It is someone else's repository.
   Answer a missing or wrong Win32 call in `src/` instead (see "Overriding a
   Win32 call"). If a fix belongs upstream, note it in `docs/ROADMAP.md`.
3. **Do not patch the game's behaviour** unless asked. The aim is the original
   game running correctly, quirks included. Conveniences are host-side and
   opt-in (`--skip-intro` presses a key the game already honours).
4. **Players' saves are real files** in
   `~/Library/Application Support/MadelineEuropeanAdventures/` (European
   Adventures, kept from v01) and
   `~/Library/Application Support/TheLittleGirlInTheYellowHat/games/puppet-show/`
   (the Puppet Show). Never run a test against either folder and never delete
   from them. `scripts/playtest.sh` uses `OUT/save` (`MADELINE_SAVE_DIR`);
   the launchers put a test's games under `$MADELINE_SAVE_DIR/games/<id>` and
   give the engine that folder. Do the same in anything new.
5. `make run` opens a window and plays sound on the user's machine. Prefer the
   headless playtest for checking work; say so before launching the real thing.

## Commands

```sh
make extract ISO=/path/to.iso   # unpack a disc into game/cd (needs the user's own ISO)
make                            # lift (if needed) + build build/madeline   (~15 s clean)
make lift                       # re-run the recompiler only
make GAME=mate                  # The Magnificent Puppet Show (Win16): scripts/lift_mate.sh + build/mate/madeline-mate (game/mate-cd)
make run                        # play, in a window
make app                        # build/The Little Girl in the Yellow Hat.app: Master Launcher + European Adventures' engine
make GAME=mate engine-into-app  # add the Puppet Show's engine to that same app (either order)
make clean                      # removes build/ (the lift too)
make STUB=1                     # no game needed: an empty lift, into build/stub (what CI builds; scripts/smoke.sh checks it starts)
make GAME=mate STUB=1           # the same for the Win16 runtime, into build/stub-mate
scripts/playtest.sh OUT "SCRIPT" [speed]   # headless, fast-forwarded, screenshots + _sheet.png (MADELINE_GAME=mate: the Puppet Show)
scripts/dis.sh 405b90 405c10    # original instructions for an address range, from the lift
make lint                       # warnings as errors, clang-tidy, shellcheck, ruff (LINT_STRICT=1: missing tools fail)
make test                       # tests/run.sh: kit tests, engine/kit agreement, boot to menu if game/cd is there
scripts/package/linux.sh        # a release: AppImage (Ubuntu 24.04); windows.sh (zip, from Linux); macos.sh (dmg)
```

Requirements: `brew install sdl2 sdl2_ttf`, Python 3 with `capstone` (the lift
script makes `.venv` itself), and `ffmpeg` if you want contact sheets.
On Windows: an MSYS2 UCRT64 shell with the packages in the README; the
binary is `build/madeline.exe` and every command above is run from that shell.
On Linux: the packages in the README (SDL2, SDL2_ttf, FluidSynth and a
SoundFont, 7z, GTK 4 for the launcher); `make app` builds `build/app/`
(launcher + engine), `make desktop` adds it to the desktop's menu.

CI (`.github/workflows/build.yml`) builds `make STUB=1` and the launchers on
macOS, Windows and Linux (x86-64 and arm64; the engine also without
FluidSynth), and runs `make test` on each and `make lint` on each system
(strictly, with clang-tidy, shellcheck and ruff, on Linux). It has no game, so
it cannot tell whether the game plays. `release.yml` makes the installable
builds from a `v*` tag (a draft release) and runs each one's kit selftest on
its own system.

`make test` covers the kit and the engine's start, not the game's behaviour.
"It builds" is not verification: run a playtest that reaches the code you
changed and look at the screenshots (`tests/game.sh` only proves the boot).

## Layout

| Path | Role |
|---|---|
| `games/catalog.json` | The games the app knows: id, title, subtitle, year, group, runtime (`win32-pe`, `win16-ne`), EXE, engine name, save format, legacy data folder, features, status. The one list; all three Master Launchers, the kit and the build follow it |
| `src/core/` | What is not about any one runtime, and never includes `win32hle.h` or touches guest memory: `core.h` (the shared header, and `madeline_runtime_ops_t`, the core's only way back into the runtime), `core.c` (`madeline_core_tick`: sound, script, pad, keyboard, pointer, from the runtime's idle tick). Of pcrecomp it uses only the SDL presenter's `hle_screen_*` (screen.o), declared again in `core.h` |
| `src/core/display.c` | The palette-indexed 640x480 screen: hardware palette (set / animate / realize), dithering smoother, the pointer drawn by the host (shapes via `ops->cursor_image`), the keyboard's overlay, xBR, `madeline_frame`. `madeline_display_blit_indexed` takes top-down and bottom-up rows |
| `src/core/xbr.c` | `upscale=xbr`: the finished picture doubled by the xBR rule, for the changed part only, on a few threads. `display.c` hands it to the presenter through its 16-bit "compose" hook, which is why the mouse still counts 640x480 (see the comment there). `MADELINE_UPSCALE=xbr` for tests: `shot` then writes 1280x960; `MADELINE_GFXTRACE=1` prints its timings |
| `src/core/config.c` | Settings: `<game data dir>/madeline.ini` over the app's `settings.ini` (only the former when `MADELINE_SAVE_DIR` is set, unless `MADELINE_GLOBAL_INI`); POSIX cksum; the game's clock (`MADELINE_SPEED`); message boxes |
| `src/core/platform.c` | Per-system folders: the app's (`TheLittleGirlInTheYellowHat`, XDG `the-little-girl-in-the-yellow-hat`) and a game's (its legacy folder if it has one, else `games/<id>` in the app's; `MADELINE_SAVE_DIR` first), `mkdir -p`, `xdg-open` for a printed PDF. New OS differences go here, not in `#ifdef`s scattered through the other files |
| `src/core/mixer.c`, `audio_core.c`, `midi.c` | Sound: streams on one SDL audio device (`SDL_AudioStream` each); the wave-out device, its buffers retired when *heard*, and the MIDI sequencer, telling the runtime through callbacks; MIDI files on AudioToolbox (macOS), FluidSynth into a mixer stream (Linux, `HAVE_FLUIDSYNTH`, SoundFont list in `soundfonts.h`, shared with the Linux launcher), MCI (`src/win/midi_win.c`) |
| `src/core/print_core.c` | The printed page as a PDF in `<data folder>/prints`, then `madeline_print_hand_over` (not when headless): the print dialog in `src/mac/print_mac.m` (Objective-C, the only such file), `ShellExecute` in `src/win/print_win.c`, `xdg-open` in `platform.c`. `MADELINE_GFXTRACE=1` shows the printer's calls |
| `src/core/pad.c` | A game controller as the mouse and a few keys (`gamepad=0` is off), polled through `hle_screen_poll_hook`; and `madeline_input_device`: whether the player is on mouse and keys, touch or a pad. The script's `pad` verb feeds the same state |
| `src/core/osk.c` | The keyboard drawn on the screen (own 5x7 font) where the game wants typing and the player has no keys. Where that is, the game says (`ops->osk_mode_query`: `OSK_AUTO`, `OSK_TAB`, `OSK_ON_REQUEST`); `display.c` paints it over the picture, under the pointer; its clicks are taken out of the game's messages by the runtime (the `PeekMessageA` wrapper) |
| `src/core/debug.c` | `MADELINE_SCRIPT` test driver; F9 / `SIGUSR1` screenshots, F8 xBR, F10 smoothing |
| `src/runtime/win32/` | The Win32 (PE32) runtime, on win32hle. `host32.c`: `madeline_win32_main` (options, `D:` = disc, `C:` = data folder, settings, shim registration order, boot), the clock + idle throttle, window maximize, `DefWindowProcA`, the `PeekMessageA` wrapper, `LoadCursorA`, `MessageBoxA`, `madeline_type` (a key pressed for the player; use it for anything that needs Shift), and the `madeline_runtime_ops_t` it gives the core. `gdi32_shim.c`: GDI32 + WING32 + `GetDC`/`ReleaseDC` handles and DIBs onto `display.c`, and the printer's calls (`GetProfileStringA`, `CreateDCA`, `StartDocA`...`EndDoc`, its share of `GetDeviceCaps` / `StretchDIBits` / `DeleteDC`) onto `print_core.c`. `winmm32_shim.c`: `waveOut*` and `mciSendCommandA` onto `audio_core.c`. `win32_rt.h`: what they and a game share (`madeline_win32_hooks_t`) |
| `src/runtime/win16/` | The Win16 (NE) runtime, on pcrecomp's `runtime/win16/cpu.h`, the core and win32hle's SDL presenter only (`screen.o`; `screen16.c` answers what it asks). No `<windows.h>`, no lifted header: what it needs of a lift is linked (`gen/lift_id.c`, `gen/win16_entry.c`, `recomp_dispatch_lookup`), and `mem_layout.h` here stands in for the lift's. Every import is a `void MODULE_NAME(CPU *cpu)` (`ARGS(purge)`, `W()`/`L()`, `RET()`; `win16_rt.h`), found by `gen_win16_stubs.py` so it writes no stub. `host16.c`: `madeline_win16_main`, guest calls (`w16_call_far`), dispatch, the registry (`SHELL`), `WIN87EM`. `ne_loader.c`: segments and relocations from the disc's EXE, strings, cursors. `kernel16.c`: global/local heaps, selectors 8 apart as on Windows (`__AHINCR` 8: the lift is made with `--selector-step 8`), `D:`/`C:` with per-drive folders, INT 21h/31h. `user16.c`: window, queue (`HWND_BROADCAST`), input, the clock/idle (`w16_idle`), cursors, caret, `wsprintf`. `gdi16.c`: DCs, bitmaps, palettes, WinG, lines, flood fill, text (TrueType). `mmsys16.c`: waveOut (`WHDR_DONE` when heard), MCI, `timeSetEvent` (run from `w16_idle`), mmio. `win16_imports.json`: the Win16 ordinal names for the lift (offline) |
| `src/games/mate/` | *The Magnificent Puppet Show*: `mate.c` (its `madeline_game_t`, the registry `HKCR\Madeline\...`, seeding `<data>/MATE` from the disc as the installer did, `main()`); `use32.c` (segment 11's three 386 blitters, which pcrecomp cannot lift; `scripts/lift_mate.sh` drops the lifted segment). Built by `make GAME=mate` as `build/mate/madeline-mate` |
| `src/games/euro/euro.c` | *European Adventures*: its `madeline_game_t`, `GetDriveTypeA`, the registry (`C:\CWONDERS\MADEURO`), the addresses watched (`G_SCREEN`...), `skip_intro`, `remember_name`, where the keyboard is wanted, and `main()`. Built by `make` (`GAME=euro`, the default) as `build/madeline` |
| `src/win/` | Windows (MSYS2 UCRT64) only. `compat_win.c` + headers named after the POSIX ones (`unistd.h`, `dirent.h`, `sys/mman.h`...): first on the include path there, they give win32hle what MinGW lacks. `midi_win.c`: MIDI on MCI. `wsock_stub.c`: an empty WSOCK32. The only files that include `<windows.h>`; they include nothing of win32hle's (its Win32 constants would clash) |
| `launcher/` | The macOS Master Launcher (SwiftUI, macOS 13+): a library of the games in `games/catalog.json`, and for the chosen one its disc, saves and settings. `Catalog.swift` reads the catalog; `Settings.swift` is the path/settings contract below; `LauncherApp.swift` is the window. It edits `<global>/settings.ini` and `<game>/madeline.ini` (a new setting gets a control here, in `launcher/win/` and in `launcher/linux/`), lists saves by `save_format`, unpacks a disc image, builds the engine and runs it. Built with plain `swiftc` (`make app`), no Xcode project. `--snapshot FILE` writes a picture of its window; `--game <id>` picks the game |
| `launcher/linux/` | The same Master Launcher for Linux: one C file on GTK 4, built by `make app` into `build/app/` with the engine (`the-little-girl-in-the-yellow-hat`). File choosers go through the desktop portal. Honours `MADELINE_SAVE_DIR`, `MADELINE_KIT`, `MADELINE_ENGINE` and `MADELINE_ENGINE_LIBS`, takes a disc image or folder as its argument, `--snapshot FILE.png`, `--game <id>`. It has the controller and pointer switches. It shares the SoundFont list with the engine (`src/core/soundfonts.h`). The engine's window is given the launcher's app id (`SDL_APP_ID`...) so both sit under one desktop entry |
| `launcher/win/` | The same Master Launcher for Windows: one C file on plain Win32, built by `make app` into `build/The Little Girl in the Yellow Hat/` with the engines and their DLLs. It honours `MADELINE_SAVE_DIR`, `MADELINE_KIT` and `MADELINE_ENGINE`, takes a disc image or folder as its argument, and has `--snapshot FILE.bmp` and `--game <id>` too: check it against a test folder, never the player's |
| `scripts/` | extract, lift, playtest, dis, smoke |
| `scripts/package/` | The releases: `common.sh` (pinned versions; lays out the kit), `linux.sh` (AppImage), `windows.sh` (zip, cross-built by zig), `macos.sh` (dmg) |
| `kit/madeline_kit.py` | What a release does instead of `make`, on the player's machine: `extract` (ISO, or a zip holding one, by pycdlib), `build` (lift, compile with zig, link the prebuilt host), `check`, `selftest`. Run by the kit's own Python as `python -I -B` |
| `tests/` | `make test`: `test_kit.py` (unittest), `engine_check.sh`, `game.sh`, `run.sh` |
| `docs/` | NOTES (findings), ROADMAP (to do), `briefs/` (work orders), `MADEURO.sha256` (the build targeted) |
| `build/gen/` | Generated: the lifted game, and `lift_id.c`. Never edit by hand, never commit. The Puppet Show's is `build/mate/gen/` (`src/`, `runtime/`, `win16_entry.c`, `files.mk`) |

## How the host works (the parts that bite)

- **The engine is tied to one MADEURO.EXE.** `build/gen/lift_id.c` holds the
  POSIX cksum and size of the EXE that was lifted (linked, not included, so a
  release can carry the host prebuilt); `host32.c` refuses any other (exit 3)
  and `--check` reports it. A different disc must be re-lifted
  (`make CD=...`); the launcher does this itself through
  `make engine-into-app`, using the checkout path stored in the app
  (`Contents/Resources/source-root`).
- **A release carries no engine.** It has a kit instead (`kit/`, laid out by
  `scripts/package/`): the launcher finds `kit.json` (`MADELINE_KIT`, else a
  place beside it), and then unpacks, checks and builds through
  `madeline_kit.py`, into `<data folder>/engine` with a `kit-stamp` naming
  the kit's version and the EXE's cksum. The kit's checksum must stay POSIX
  `cksum`'s (`tests/test_kit.py` holds it to that). Linux: the engine gets
  the AppImage's libraries through `LD_LIBRARY_PATH` set on its process only
  (`MADELINE_ENGINE_LIBS`); exported to everything, Ubuntu's libraries break
  programs of a newer system (its `/bin/sh`, for one).
- **The launchers and the engines share one settings contract.**
  `src/core/platform.c` is where the app's folder and a game's folder come
  from; `src/core/config.c` reads `<game>/madeline.ini` over
  `<app>/settings.ini`. The Master Launchers keep to it: shared settings
  (`fullscreen`, `smooth`, `upscale`, `scale`, `bars`, `gamepad`, `pointer`,
  and `soundfont` on Linux) go in `settings.ini`; a game's `cd` and its own
  options (`skip_intro`, `remember_name`) go in its `madeline.ini`. European
  Adventures keeps its v01 folder; the Puppet Show is in
  `<app>/games/puppet-show`. With `MADELINE_SAVE_DIR` set, a launcher's own
  folder is `$MADELINE_SAVE_DIR/games/<id>` and it passes that plus
  `MADELINE_GLOBAL_INI=$MADELINE_SAVE_DIR/settings.ini` to the engine.
  A new setting or save format is added in all three launchers and
  `games/catalog.json`.
- **Shim ABI.** A Win32 import is a `void fn(void)` run inside the lifted
  machine. Read stdcall arguments with `A32(i)`, `APTR(i)`, `ASTR(i)`; return
  with `RET(value, argc)`. **`argc` must be the real argument count** or the
  guest stack is corrupted and the crash shows up somewhere unrelated.
  `wsprintfA`-style cdecl calls are the exception (caller cleans).
- **Guest memory is based, not flat.** Guest addresses are 32-bit offsets into
  a 4 GB mapping (`RECOMP_MEM_BASE`). Use `MEM8/16/32(va)`, `hle_ptr(va)`,
  `hle_va(ptr)`. Anything the guest will hold a pointer to must be allocated
  with `hle_alloc`, not `malloc`.
- **Overriding a Win32 call.** `win32hle_register` keeps every table and
  `hle_resolve` returns the *first* match by name, so this project's tables are
  registered in `madeline_win32_main` (`host32.c`) **before** `recomp_host_init()`
  (the game's own table first). To override a call, add it to a table in
  `src/runtime/win32/` (or the game's, if only that game needs it). To pass a
  call on to the stock version (a wrapper), use `stock_shim_va()` +
  `stock_shim_call()` in `host32.c`; never
  cache the function pointer `recomp_lookup_import` returns. To use a
  different stock shim from host code, call it as the guest would:
  `hle_call_guest(hle_resolve("MoveWindow"), 6, args)`.
- **The game waits by spinning**, on `timeGetTime` or on `PeekMessage`.
  `idle_tick()` in `host32.c` is called from both; it throttles the spin and
  calls `madeline_core_tick`, the only place sound (`madeline_audio_tick`) and
  the test script advance. A
  new wait loop that calls neither would stall both: check with
  `MADELINE_TRACE=1` what a stuck screen is calling.
- **Animation is paced by sound.** The game polls `WHDR_DONE`; a buffer must be
  marked done when it has been *played*. Do not "simplify" this to immediate
  completion: movies and speech would run at full speed.
- **The mouse pointer is drawn by the host** into the output picture
  (`madeline_display_pointer`, called from the idle tick), not by SDL. The system
  cursor stays hidden over the window. `MADELINE_NOPOINTER=1` leaves it out of
  screenshots.
- **Core and runtime.** `src/core/` holds no guest pointers: a runtime reads
  the game's structures and hands the core plain values (pixels, PCM, a
  title), and the core calls back only through `madeline_ops`. Keep it so: the
  Win16 runtime for *The Magnificent Puppet Show* (`docs/NOTES-MATE.md`) is
  to use the same core with its own `madeline_runtime_ops_t`.
- **Mouse.** The game hit-tests `GetCursorPos` (screen coordinates) against a
  mask picture, and ignores clicks while a character is speaking.

## Debugging loop

1. Reproduce headless: `scripts/playtest.sh /tmp/out "…; 200000 shot x.bmp; 201000 quit"`.
   Times are game-clock milliseconds; the default speed is 8x. Set
   `MADELINE_SKIP_INTRO=1` to reach the main menu in a few seconds (otherwise
   the intro ends around 60000). Leave generous gaps: input is dropped during
   speech, so a step that "did nothing" was often just early. Look at
   `_sheet.png`.
2. `FATAL: unimplemented import X` → implement `X` in `src/`.
   `no lifted function at 0x…` → the recompiler missed a function reached only
   through a pointer; it needs seeding at lift time (see pcrecomp's
   `disasm32 --seed-functions` and `seed_from_log.py`), not a host change.
3. Switches: `MADELINE_TRACE=1` (every import), `HLE_FILETRACE=1`,
   `HLE_MSGTRACE=1` (dispatched messages; mouse messages are not shown),
   `MADELINE_GFXTRACE=1`, `MADELINE_AUDIOTRACE=1|2`. The Win16 runtime
   (`GAME=mate`) has the same switches; `HLE_FILETRACE=2` adds every read,
   `MADELINE_MEMTRACE=1` the global blocks and `hmemcpy`, and the script's
   `peek ADDR` reads DGROUP below 64 KB, else `selector:offset`. Script verbs: `click`,
   `move`, `key`, `type`, `touch X Y` (a tap: a click from a player with no
   keys), `pad BUTTON [MS]` / `pad stick X Y MS` (a controller), `shot`,
   `peek ADDR`, `win`, `close`, `quit` (`src/core/debug.c`).
4. Printing: the script in `docs/NOTES.md` ("Printing") reaches the painting
   screen's Print button in about a minute. Headless, Yes is answered for
   you and the page lands in `OUT/save/prints/*.pdf` with no dialog; turn it
   into a picture with `sips -s format png` and look at it. The dialog itself
   only shows in a real window, so a change to `src/mac/print_mac.m` needs a
   person: `docs/ROADMAP.md` has the list to go through.
5. To see what the game does at an address, `scripts/dis.sh LO HI`. Import
   thunks are the `jmp dword ptr [0x4233xx]` stubs near `0x41CE8C`-`0x41D110`.

## Conventions

- C, 4-space indent, long lines are fine; match the surrounding file.
- Comments say *why* the game needs something and how that was learned, not
  what the next line does. A new finding about the executable also goes in
  `docs/NOTES.md`.
- Keep host code about this game. Generic Win32 behaviour that pcrecomp lacks
  is written here for now and listed under "Upstream" in the roadmap.
- Commit only when the user asks. When something is finished or newly found
  broken, update `docs/ROADMAP.md` and the "What works" section of the README
  in the same change.
