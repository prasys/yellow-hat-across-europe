# Roadmap: what still needs building

Status as of 2026-12-06: European Adventures and The Magnificent Puppet Show
both run on macOS (Apple silicon) in a window, launched from the Master
Launcher, and have been started and tested by the owner. Scripted tests cover
each game's start-up (and European Adventures through the Paris station; the
Puppet Show headless through its logos, opening movie, name screen, theatre and
school scenes). The Master Launcher carries the same library and settings
contract on macOS, Linux and Windows.

Ordered by how much each matters to someone actually playing.

## 1. Prove the whole game, not just the first scene

- [ ] **Walk every location.** There are 45 `MADnnn` folders; only `MAD000`,
      `MAD050`, `MAD130`, `MAD380`, `MAD390` have been entered. Each new screen
      can reach code never run before. What to watch for: `unimplemented
      import`, `no lifted function at 0x…` (a function the recompiler missed,
      reachable only through a pointer: fix by seeding the lift), and a screen
      that stalls (a wait loop the idle hook does not see).
- [ ] **The activities** (the "activities" button: painting with the brush /
      bucket / eraser cursors, postcards, and the rest). Painting is the likely
      user of the drawing paths that are thin today.
- [ ] **A recorded play-through as a regression test**: extend
      `scripts/playtest.sh` scripts into a small set (`tests/*.script`) with
      the expected sequence of files opened, so a change can be checked without
      looking at pictures. Needs "wait until file X is opened" in `debug.c`
      instead of fixed times, which are fragile.
- [ ] **Other releases.** Only one English build of `MADEURO.EXE` is known
      (`docs/MADEURO.sha256`). A different pressing or language (a French
      release, if one exists) will lift, but addresses quoted in the notes may
      differ; `lift.sh` warns on a checksum mismatch.

## 2. Gaps in the host

- [ ] **`TextOutA`** is a no-op (`src/runtime/win32/gdi32_shim.c`). Not seen called yet; if a screen
      draws text with it, render with SDL_ttf into the indexed screen.
- [x] **Printing** (2026-11-21): `src/core/print_core.c` is the printer. The page the
      game sends becomes a PDF in `prints/` beside the saves and is handed to
      the macOS print dialog (`src/mac/print_mac.m`), or opened in the PDF
      viewer on Windows and Linux. Before this, Yes to "Would you like to
      print?" ended the game: `GetProfileStringA` was an unimplemented import.
      Checked: a headless play-through to the painting screen, a bucket of
      red, Print, and the PDF rendered and compared with the screenshot; the
      dialog opening from a test program with an SDL window.
- [ ] **Printing, to try by hand** (nobody has yet). In the real window,
      once windowed and once full screen (F11): ACTIVITIES at the station,
      Painting, a picture, the red arrow, paint something, Print, Yes.
      - The Mac's print dialog comes up in front of the game, with the
        picture in its preview, the right way up and not stretched.
      - Cancel: back in the game, which still takes clicks, with the pointer
        and the sound as they were.
      - Print to a real printer: the picture fills the sheet's width, and
        the colours are the screen's (the red is red, not orange).
      - PDF menu, Save as PDF: the file opens, one page.
      - `prints/` beside the saves has one PDF for each Yes, Cancel included.
      - No to the game's question: nothing happens and no PDF is written.
      - Print twice in one sitting.
      - The same on Windows: the PDF opens in the viewer.
      - Is the picture's own shape wanted, or the original's 4:3 stretch
        (`keep_shape` in `print.c`)? Decide after seeing one on paper.
- [ ] Printing, left: nobody has pressed Print or Cancel in the dialog from
      inside the game (full screen especially); the game's second Print
      button (a 548x290 picture, the postcards by the look of it: see NOTES)
      was not reached by a script, only the painting's (screen 32); `print_win.c` and the `xdg-open` branch are
      unrun; a real print dialog on Windows (`PrintDlg`) instead of the
      viewer; the picture goes out as its raw 256-colour pixels, without the
      smoothing the screen gets.
- [ ] **`StretchDIBits`** handles 8-bit and 24-bit sources to the screen only;
      1/4/16-bit and RLE are refused with a log line.
- [x] **Mouse pointer** (2026-11-15): drawn into the picture by the host
      (`src/core/display.c`), from the game's own cursor resources, so it scales with the
      window and needs nothing from the window system. Shown in headless
      screenshots too. Still to confirm by eye in the real window.
      Since 2026-11-21 a plain arrow by default (`pointer=plain`): the game's
      changing shapes (the girl, the arrows over doors) only with
      `pointer=game`, a switch in both launchers. The game's shapes had
      turned into a plain arrow after a minute of play: it reloads a cursor
      at every change and win32hle ran out of room (fixed in `src/runtime/win32/host32.c`).
- [ ] **Volume / mute**, and pausing when the window loses focus.
- [x] **Window close** (2026-11-15): the close button / Cmd+Q now reaches the
      game as `SC_CLOSE`, so it asks before quitting unsaved, and message
      boxes are real dialogs (`SDL_ShowMessageBox`). The dialog itself has
      only been exercised headless (auto-answered): confirm it by eye.
- [x] **Remembered name** (2026-11-15): the newest save's name is typed into
      the sign-in book (`remember_name`, on by default). A picker for several
      players' names is not built: the book would need text drawn on its
      right-hand page.
- [x] **Game controller and a keyboard on the screen** (2026-11-21, issue
      7): `src/core/pad.c` turns a controller into the mouse and a few keys
      (`gamepad=0` turns it off, a switch in both launchers); `src/core/osk.c`
      draws a keyboard over the sign-in book for a player using a pad or a
      touch screen, and takes its own clicks out of the game's messages.
      Checked headless, with the script's new `pad` and `touch` verbs: the
      pointer moved by cross and both sticks, the title to the options
      screen with the pad alone, a name typed by pad and by taps (capitals,
      Backspace, hide, move, the tab that reopens it), with xBR on, and that
      a mouse-and-keys run shows no keyboard. The windowed start-up path ran
      under SDL's dummy drivers with no pad attached.
- [ ] Controller and touch, to try by hand (nobody has: no real pad or
      touch screen has been near it).
      - A pad plugged in before starting and one plugged in while playing
        are both found (`[pad] <name>` in the log); pulled out and put back.
      - The pointer's speed feels right on the left stick, the right stick
        and the cross; A held and moved drags (painting).
      - A whole sitting with the pad alone: title, name, new game, a scene,
        MENU, QUIT, and the save is there. On the Steam Deck too.
      - Back toggles full screen.
      - A touch screen: a tap clicks where the finger is, the keyboard
        comes up at the book, its keys are big enough for a finger, and a
        mouse click or a real key puts it away. Whether Windows reports a
        finger as SDL's touch at all through sdl2-compat is not known; if
        not, the keyboard never shows there.
      - The Windows launcher's new box (built by nobody yet: no Windows
        machine in this change).
- [ ] Controller and touch, left: a first key tapped while the book is
      still asking "what's your name?" is lost, as a real key is (the
      keyboard could wait for the speech to end, if that can be read);
      screen 14 takes typing and only gets the small tab that opens the
      keyboard, since nobody has seen it; no way to rebind buttons; a
      shoulder button to jump between hot spots (needs the mask); no rumble.
- [ ] **A way to save without quitting.** The game only saves on MENU → QUIT.
      Options, cheapest first: (a) make Esc in a scene open the game's own
      menu, by having the host click the MENU button; (b) a host "save and
      keep playing" key that calls the game's save routine directly (near
      `0x401830`; needs its preconditions understood first); (c) save
      automatically when the window is closed instead of asking. (b) and (c)
      change how the original behaves: decide before building.

## 3. Making it something a non-programmer can use

- [x] **Launcher app** (2026-11-15): `make app` builds a SwiftUI launcher
      (`launcher/`) around the engine: disc chooser (ISO or folder), settings,
      saved games, Play. Layout checked from its own window snapshot; the
      controls have not been clicked through by a person yet.
- [x] **A self-contained app** (2026-11-22): `release.yml` makes a dmg
      (macOS, Apple silicon), a zip (Windows) and an AppImage (Linux x86-64,
      aarch64) holding the launcher and a kit (`kit/madeline_kit.py`, a
      portable Python, zig, the host already compiled, SDL), but no engine.
      Not done: Apple signing and notarization, an Intel Mac build, a
      SoundFont in the AppImage (on a system without one, such as a Steam
      Deck, the music is silent).
- [ ] **Launcher extras**: pick which saved game to continue (ties in with
      brief 01), volume, a screenshots browser, delete a save.
- [x] **Build from the launcher** (2026-11-15): choosing a disc the engine
      was not built for runs lift + compile from the app (needs the source
      checkout, compiler tools and Homebrew SDL). The rebuild path itself has
      only been run for the same disc; a second, different pressing of the
      game has never been tried.
- [x] **The lift happens on the player's machine** (2026-11-22). The kit
      lifts with pcrecomp under its own Python (split into ~14 files), compiles
      with zig on every core and links the host's prebuilt objects; the lift
      id is a linked `lift_id.c` so that `main.o` can be prebuilt. 40-50 s on
      a 12-core x86-64 machine, the first time; the lift is deleted after.
      The engine goes in the data folder, stamped with the kit's version, so
      an app update rebuilds it. Checked end to end on Linux only (see the
      README's "What works").
- [ ] **Read the ISO directly** instead of extracting 626 MB (mount with
      `hdiutil`, or a small ISO9660 reader behind `hle_set_drive`). The kit
      now reads ISO 9660 itself (pycdlib), for unpacking only.
- [x] **Settings file** (2026-11-15): `madeline.ini` is read and written;
      F10/F11/F12 choices are remembered. A volume setting is still missing.
- [x] **Smoothing** (2026-11-15): on by default. `src/core/display.c` melts the 256-colour
      dithering with a colour-aware 5x5 average (ink lines are left alone) and
      the presenter scales smoothly, blurred bars when full screen. Pixel-art
      scalers (xBR, hqx) were tried on a captured frame and rejected: they
      turn the dither into a wormy texture.
- [x] **xBR after smoothing** (2026-11-17): `upscale=xbr` (F8, a box in the
      Windows launcher), off by default. `src/core/xbr.c` doubles the smoothed
      picture with Hyllian's xBR rule; on the picture after smoothing it does
      not make the worms it made of the raw dither. About 7 ms for a whole
      screen on 8 threads (Windows 11 desktop), changed parts only. It reaches
      the presenter through its 16-bit compose hook, so the mouse is
      untouched. Chosen over Anime4K after a side-by-side on six screens
      (Anime4K's shaders run through ffmpeg's libplacebo): Anime4K kept more
      brush texture but did less for the characters' outlines, its sharpest
      mode damaged small text, and it needs a neural network on the CPU or a
      shader path. Checked: headless shots, one look at a real window on
      Windows, a save and quit with it on. Not yet: played through with it
      on, the movies watched for speed, macOS or Linux built with it.
- [x] xBR in the macOS launcher (2026-11-21): a toggle under Picture, as in
      the Windows one. macOS builds with xBR and headless shots are right
      (1280x960); a real window with it on has not been looked at yet.
- [ ] xBR, left: 3x or 4x for very large screens; Anime4K as a second
      choice if a shader path ever exists.
- [ ] `scripts/playtest.sh` cannot make its contact sheet with ffmpeg builds
      that lack file-pattern input (MSYS2's): the shots are still written.
- [x] **Intro skip** (2026-11-15): `--skip-intro` or `skip_intro=1` in
      `madeline.ini`. The original already stops a movie on Enter; the host
      presses it for the two opening movies. Uses two addresses from this
      build of the EXE (`src/games/euro/euro.c`).
- [ ] Code signing / notarization of the releases (macOS: Developer ID and
      notarytool; Windows: Authenticode). They are distributed now, ad hoc
      signed on macOS only. (Distribution stays "bring your own disc": the
      releases hold no game.)
- [ ] The releases' size: 100-130 MB each, most of it zig (its compiler
      alone is 120-180 MB unpacked). A smaller C compiler (TinyCC) would do
      if its code is fast enough and it targets all three systems.

## 4. Other platforms

Order: Linux, then Windows, then tablets. Full checklists are in the briefs; the summary:

**Linux** ([brief 04](briefs/04-linux-build.md)):

- [x] Per-system data folder (`src/core/platform.c`, XDG on Linux) and scripts
      that do not need macOS tools (2026-11-15; run on Linux 2026-11-21).
- [x] First build (2026-11-21, CachyOS x86-64, GCC 16, SDL 2.32): built and
      lifted with no source change. win32hle's 15 selftests pass based, with
      `RECOMP_MEM_BASE=0x100000000000` (48-bit address space). An arm64
      kernel with a 39-bit address space could not map that; untried.
- [x] Headless playtest to the station, save on quit, "old game" from it
      (2026-11-21). Case: every file the game asked for was found; the only
      miss is `mad400\palanim.dat`, which is not on the disc (NOTES).
- [x] MIDI through FluidSynth (2026-11-21): `src/core/midi.c` renders into a
      win32hle mixer stream on its own thread; `soundfont=` or the system's
      SoundFont; silent with one line when there is none. Checked by trace
      with a made-up SoundFont: the tune loads, plays, and its end is reported
      (`MM_MCINOTIFY`). With Arch's `soundfont-fluid` installed,
      `FluidR3_GM.sf2` is found by itself and loads in 75 ms. Not yet
      listened to.
- [x] Desktop entry (`make desktop`, the icon redrawn as `launcher/icon.svg`)
      and CI on x86-64 and arm64, with and without FluidSynth (2026-11-21).
- [x] Played by hand in a window (2026-11-22, KDE Plasma, Wayland) with
      speech and music, and reported good; the close button's Yes then
      crashed (below).
- [ ] Left to look at: X11 (`SDL_VIDEODRIVER=x11`), the pointer at a
      fractional display scale, each of F8-F12 one by one.
- [x] **Launcher** (2026-11-22): `launcher/linux/launcher.c`, the Windows
      launcher's window on GTK 4 (chosen over SDL3 and libadwaita), plus a
      Music row for the SoundFont. `make app` puts it in `build/app/` with the
      engine; `make desktop` puts that in the menu under one app id with the
      engine's window. Checked against a test folder by pictures of its
      window (dark and light themes): unpacking the ISO, the engine check,
      building the engine for a disc when it is missing, the saves list, an
      unreadable `soundfont=`, unknown `madeline.ini` lines kept. Play and
      the file choosers have not been clicked through by a person yet.
- [x] **Launcher: the controller and pointer switches** (2026-12-06). The GTK
      launcher now has both, and keeps `madeline.ini` / `settings.ini` lines it
      does not know, so a setting made by hand survives.
- [ ] **Crash on quitting by the close button** (found 2026-11-22, Linux,
      by hand): answering Yes to "Exiting this way will NOT save..." can end
      in a segfault. The game's `WM_DESTROY` handler (`0x40648F`) frees its
      scene, including the 300 KB click mask (`[0x41E524]`, a `GlobalAlloc`
      block); a `WM_MOUSEMOVE` still queued is then dispatched and hit-tests
      the freed mask (`0x403109`). win32hle unmaps a large block on free, so
      the read faults; Windows 95's heap kept it readable. Nothing is lost
      (the player chose not to save). Fix host-side: keep large freed blocks
      mapped for a while (a `GlobalFree` override in `src/`), or drop mouse
      messages after `WM_DESTROY`. Not yet reproduced headless.

**Windows** ([brief 05](briefs/05-windows-build.md)) - a real port:

- [ ] Interim: the Linux build under WSL2/WSLg, documented. (Skipped: the
      real port below was done first.)
- [x] MinGW-w64 build of the same host (not pcrecomp's `native32`): a POSIX
      compatibility layer in `src/win/` for win32hle (`mmap` on
      `VirtualAlloc`, no sockets, small libc gaps). Built in MSYS2 UCRT64 on
      Windows 11 x64 (2026-11-17); headless playtests pass: start-up, menu,
      sign-in, new game to the Paris station, quit with a save, "old game".
- [x] Started in a window by a person and reported good, picture and sound
      (2026-11-17, Direct3D 11 and WASAPI through sdl2-compat). That was one
      short look: the F-keys, the close dialog and a long sitting have not
      been gone through one by one.
- [x] MIDI through the real `winmm` (`src/win/midi_win.c`, MCI sequencer).
- [x] **Launcher** (2026-11-17): `launcher/win/launcher.c`, the Mac
      launcher's window on plain Win32 (disc image or folder, settings, saved
      games, Play, build the engine for another disc). `make app` puts it in
      `build/The Little Girl in the Yellow Hat/` with the engine and the DLLs
      it needs (it was `build/app/` before the Master Launcher). Checked by pictures
      of its window and by pressing its controls from a script against a test
      folder: unpacking a disc image, the settings file, Play (a headless game
      to the station and a save), the build. Nobody has used it by hand yet.
- [ ] Launcher, left: the program file has no icon of its own in Explorer
      (the window's is drawn at run time); a disc folder with a space in its
      path cannot be given to `make` (a user name with a space puts one in
      `%APPDATA%`); the window is laid out for the main display's scaling
      only.
- [x] A version to hand out (2026-11-22): v01 is published. The Windows zip
      is cross-built on Linux by zig against the official SDL2 builds; it
      lifts and compiles with its own kit, no MSYS2. Its selftest passed on a
      real Windows runner in `release.yml`, and it has not been played with a
      real disc there. Left: win32hle's
      selftests on Windows; whether Defender slows the first build.
- [ ] Paths with non-ASCII characters (a user folder named in another
      script): the compatibility layer uses the ANSI file calls.

**Intel Macs**: should work unchanged; untested.

**iPad, iPhone and Android tablets** (the goal: play it on a tablet, asked for
2026-11-22):

- [ ] **Real touch input.** `src/core/pad.c` already tells touch from a mouse and
      the script driver has the `touch X Y` verb; no real touch screen has run
      it. Try a Windows touch screen first, then an iPad and an Android tablet.
- [ ] **The on-screen keyboard on a tablet**: keys big enough for a finger,
      the hide and move keys within reach, and it opens wherever the game asks
      for a name or a word, not only at the sign-in book.
- [ ] **Decide how the lift gets onto a device.** The engine has to be built
      from the player's own disc, and iOS will not compile on the device. So
      either build on a Mac and copy the engine into the app (sideloading), or
      take an Android route where the build happens on a computer. Shipping the
      lifted code inside an app store build is ruled out by the hard rule: it
      is the game's code.
- [ ] **Android first.** SDL2 is there, the host in `src/` needs no Xcode, and
      a tablet build can be made on a Linux or Mac machine. An iPad build needs
      the launcher redone in UIKit or SwiftUI and a device signing setup.
- [ ] **Layout and scaling** on a tablet screen: `integer` or `sharp` scaling
      to a 4:3 area in landscape, and where the safe-area bars go.
- [ ] **A tablet with a controller.** The pad already works, so this is the
      first way to play on a tablet, before touch is proven.

## 5. Housekeeping

- [x] **Lint and tests in CI** (2026-11-22): `make lint` (warnings as errors,
      clang-tidy's bug finders, shellcheck, ruff) and `make test` (the kit's
      tests, the engine's lift id agreeing with the kit's, a boot to the main
      menu when the game is present). Walkthrough tests are still brief 03.

- [ ] **First commit.** Nothing is committed yet (submodule staged, the rest
      untracked).
- [x] **CI** that builds the host without a game (2026-11-17):
      `.github/workflows/build.yml`. `make STUB=1` puts an empty lift in
      `build/stub`, so `src/` compiles and links against the pinned pcrecomp;
      `scripts/smoke.sh` checks the program starts; the launchers are built.
      macOS, Windows and Linux (x86-64 and arm64) must pass.
- [ ] CI, left: nothing in it plays the game (it has none). Tests that need
      no game would add to it: xBR on a made-up picture, the settings file,
      win32hle's selftests.
- [ ] **Pin and bump pcrecomp deliberately**: the submodule tracks a commit;
      upstream moves fast (see its CHANGELOG) and an update can change the
      lifter's output or a shim this host relies on.
- [ ] A LICENSE for this repository's own code (pcrecomp is MIT).
- [x] **Host split for more than one game** (2026-12-06, phase 1):
      `games/catalog.json` lists the games; `src/` is now `src/core/` (no
      guest memory: screen, sound, settings, folders, PDF, pad, keyboard,
      script), `src/runtime/win32/` (the PE32 runtime's shims on win32hle) and
      `src/games/euro/` (European Adventures, `make GAME=euro`, still
      `build/madeline`). Sound no longer goes through win32hle's DirectSound
      mixer: `src/core/mixer.c` has its own SDL device. A game with no legacy
      folder keeps its files in `<app folder>/games/<id>`, and settings the
      games share can live in the app's `settings.ini`. Checked: lint, tests,
      headless play to the options screen (same pictures and file trace as
      before the split), xBR, the keyboard on the screen, a real-time run on
      the new mixer.
- [x] **Phase 2: a Win16 runtime** for *The Magnificent Puppet Show*
      (2026-12-06; `docs/NOTES-MATE.md`, "Phase 2"): `src/runtime/win16/`
      (KERNEL, USER, GDI, WinG, MMSYSTEM, SHELL's registry, WIN87EM, INT 21h
      and 31h, the NE loader; no `<windows.h>`, no win32hle but its SDL
      presenter) and `src/games/mate/`, built by `make GAME=mate` as
      `build/mate/madeline-mate`. The lift is offline
      (`scripts/lift_mate.sh`, `src/runtime/win16/win16_imports.json`) and
      the engine needs nothing beside the disc. Checked headless: the
      start-up checks pass, the logo, the opening movie (all of it), the name
      screen (typed and on its own keyboard), the theatre menu, the school
      scene, music opened through MCI, speech paced by `WHDR_DONE`, xBR, and
      `close` asking "Exit?" and saving the slot. `make test` boots it to the
      name screen (`tests/game_mate.sh`).
- [x] **Phase 3: the Puppet Show in a release** (2026-12-06, phase 3b). The
      kit carries both games' host objects (Win32 and Win16), the Win16
      headers, `win16_shims/`, `ne_entry.py`, `win16_imports.json` and a
      `catalog.json`; its `build --game puppet-show` does what
      `scripts/lift_mate.sh` does (ne_link with `--selector-step 8`, the
      Borland EH patch, segment 11 dropped, `ne_entry.py`). `selftest` builds
      and starts each engine. The Master Launchers read the catalog.
- [x] **Phase 3b: the Master Launcher** (2026-12-06). One library window on
      macOS (SwiftUI), Linux (GTK 4) and Windows (Win32): both games, each
      game's disc/saves/status, per-game `madeline.ini` and a shared
      `settings.ini`, feature-gated options, and `--game`/`--snapshot` for
      checking. European Adventures keeps its v01 folder; the Puppet Show is
      in `<app>/games/puppet-show`. Checked by macOS snapshots of both games
      and a stub app build; the Linux and Windows launchers compile cleanly
      but nobody has clicked through them.
- [ ] Puppet Show, not seen yet: the painting screens (paint bucket,
      lines, the bounds and clip calls are written but not reached in a
      playtest), the puppet show itself, French and Spanish, and loading a saved
      slot back.
- [ ] Puppet Show text: the game asks for a font named MADELINE that no
      system had, so Windows fell back to an OEM face; drawn here with a
      monospaced bold TrueType face fitted to the cell the game asks for.
      What it really looked like on Windows 3.1/95 is still to be compared.

## Upstream (things written here that belong in pcrecomp's win32hle)

Offer these to sp00nznet/pcrecomp rather than keep them private forever:

- `RegQueryValueA` (the Win16-style call) in `advapi32.c`.
- `LoadCursorA` giving back the same handle for the same resource
  (`user32.c` keeps a new copy per call, in room for 16, then the stand-in).
- `ShowWindow(SW_SHOWMAXIMIZED)` sizing the window to the screen.
- A `waveOut` that plays, with `WHDR_DONE` on playback (`winmm.c`'s is silent).
- `mciSendCommandA` for the `sequencer` device.
- `WING32.DLL`, and `StretchDIBits` for 8-bit DIBs with `DIB_PAL_COLORS`.
- A Windows (MinGW-w64) host for win32hle: `src/win/` is that, kept outside
  the submodule. Upstream it would be `_WIN32` branches in `guest_mem.c`
  (`VirtualAlloc`), `hle_path.c` (drive-letter paths, `d_type`),
  `kernel32_ext.c` (`st_mtim`, `tm_gmtoff`, `statvfs`) and `kernel32.c`
  (the program's own path), and `wsock32.c` on Winsock.
- A real palette-device mode (`RC_PALETTE`, `AnimatePalette` reaching pixels
  already on screen); `src/core/display.c` is one self-contained way to do it.
- `GetDriveTypeA` able to report a mapped drive as a CD-ROM.
- A presenter that takes a host-made picture larger than the screen for a
  32-bit surface: `hle_screen_compose_hook` is only asked for 16-bit ones,
  so `src/core/display.c` gives it a 16-bit stand-in screen while xBR is on.
- An idle throttle for games that spin on `PeekMessage`/`timeGetTime`.
- The case of a typed letter decided when the key is queued, not when it is
  translated (or a `hle_input_char`): see `madeline_type` in `src/runtime/win32/host32.c`.
- A hook that lets a host keep an input message from the guest; here it is
  done by wrapping `PeekMessageA`.
- Game controller events are dropped by `hle_screen_pump`; `pad.c` polls
  state and looks for a new pad once a second instead of hearing of it.

And in pcrecomp's Win16 tools and runtime (`tools/ne`, `runtime/win16`):

- A Win16 ordinal map shipped with the tools: `src/runtime/win16/win16_imports.json`
  is one (GDI, KERNEL, MMSYSTEM, SHELL, USER, WIN87EM, WING), made once from
  Wine's `.spec` files; without one `wine_spec_to_json.py` downloads them.
- PASCAL purges missing from `win16.PURGE`: `GDI.EXTFLOODFILL` 12,
  `GETBOUNDSRECT` 8, `SETBOUNDSRECT` 8, `GETNEARESTPALETTEINDEX` 6,
  `OFFSETCLIPRGN` 6; `KERNEL.LSTRCPYN` 10; `MMSYSTEM.MMIOOPEN` 12,
  `MMIOCLOSE` 4, `MMIOREAD` 10, `MMIOSEEK` 8; `SHELL.REGOPENKEY` 12,
  `REGQUERYVALUE` 16, `REGCLOSEKEY` 4; `WING.WINGCREATEDC` 0,
  `WINGRECOMMENDDIBFORMAT` 4, `WINGCREATEBITMAP` 10.
- A code segment that turns itself 32-bit (DPMI 0Bh/0Ch on its own CS, then
  IRET) is lifted as 16-bit code: MATE.EXE's segment 11 is written by hand
  here (`src/games/mate/use32.c`). The lifter could take a list of USE32
  segments (or the offset after which a segment runs 32-bit).
- `runtime/win16/recomp_stubs.c` defines `dos_int21` and `int_handler` as
  aborts, so a host with its own cannot link it; `host16.c` defines the
  same trace ring and dispatch helpers itself. Weak symbols would do.
- `cpu.h` includes the lift's `mem_layout.h`, so a host built apart from the
  lift needs a stand-in (`src/runtime/win16/mem_layout.h`); only
  `RECOMP_GUARD_BASE` is shared, and could be a variable.
- A portable Win16 host (USER/GDI/KERNEL on SDL, not on Win32):
  `src/runtime/win16/` is one, for what one game asks.

## Out of scope

`SETUP.EXE`, the AOL "Wonderlink" sign-up, the screen saver (`SSAW`), and the
demos on the disc: all 16-bit Windows programs, separate from the game.
