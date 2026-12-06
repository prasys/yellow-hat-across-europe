<p align="center"><img src="docs/icon.png" width="160" alt="A yellow boater on a blue sky"></p>

# The Little Girl in the Yellow Hat

**Madeline: European Adventures** (Creative Wonders, 1996) and **Madeline and
the Magnificent Puppet Show** (1995), running as native apps on modern
computers, from your own discs. No emulators, no messing around with a lot of
settings.

**[Download the latest release](https://github.com/prasys/yellow-hat-across-europe/releases/latest)**
for Windows, macOS or Linux. Its Master Launcher lists both games: choose one,
point it at your own copy of that game's disc, and play.

## Why I made this

When I was a kid I played this game and it really helped me understand
different cultures, and a lot more. So I thought, why don't we preserve it, so
people can share it with their whanau (family) and their kids, running on
modern hardware.

Each game's own program is statically recompiled to C with
[pcrecomp](https://github.com/sp00nznet/pcrecomp) and linked against a small
host that stands in for its Windows: `MADEURO.EXE` (a 148 KB Win32s/WinG
executable) on a Windows 95-shaped Win32 host, and `MATE.EXE` (a 185 KB Win16
program) on this project's own Win16 runtime. Both share one 640x480
256-colour screen, sound and settings. You can download a ready-made build, or
make that build yourself from your own discs.

## Features

What this port adds over the 1996 game. The Playing section, the options table
and Picture modes below have the detail.

**Any screen size**

- The 640x480 picture scales to any window, or to full screen with F11.
- Five scaling modes on F12 (`scale=`): `smooth` (the default), `sharp`, `crt`
  with the scan lines of an old monitor, `nearest` for the original blocky
  pixels, and `integer` for whole multiples only.
- In full screen, the sides of a wide screen fill with a soft blur of the
  picture, or stay black (`bars=`).

**A cleaner picture**

- Smoothing (F10, on by default) melts the 256 colour dithering into flat paint
  and keeps the ink lines.
- Optional xBR (upscaling!) (F8, off by default) doubles the picture and redraws slanted
  edges without stair-steps.


**Printing**

- The game's Print button, on the painting screen, makes a PDF of the picture
  in `prints/` beside the saves.
- On a Mac the system print dialog then opens over it: pick a printer, or use
  its PDF menu to save the page somewhere else. On Windows and Linux the PDF
  opens in your viewer, to print from there.

**Controllers and touch**

- Any pad SDL knows drives the pointer: Xbox-style, PlayStation, Switch, the
  Steam Deck's. The buttons are listed under Playing, and Back is full screen.
- With a controller or a touch screen, a keyboard is drawn over the sign-in
  book, so a name can be typed without a keyboard.

**Two games, one launcher**

- The Master Launcher lists *European Adventures* and *The Magnificent Puppet
  Show*, with each game's disc, saved games and status.
- Shared picture, controller and full-screen settings live in one
  `settings.ini`; each game keeps its own disc and its own options.
- European Adventures keeps the folder v01 already used, so existing saves and
  a built engine stay exactly where they were. The Puppet Show gets its own
  folder under the app's.

**Smaller conveniences**

- Skip the opening movies (`skip_intro`, European Adventures).
- The last saved name is typed into the sign-in book for you (`remember_name`,
  European Adventures).
- F9 saves a screenshot into `screenshots/`, beside the saves.
- Closing the window asks before quitting unsaved, as Alt+F4 did in the
  original.

If you would rather build it from source, the steps below do that.


## Where to get the game & How to get started 

**You need your own copy of the game.** This repository contains no game code,
art or sound, and neither does the program it builds: the lift is made on your
machine from your disc, and the game reads its art and sound straight from your
disc while it runs.

Both games have been out of print for decades. Any one of these will do:

- **A disc you already own.** Make an ISO of it (on a Mac, Disk Utility, then
  File > New Image > Image from the disc). The app takes that file as it is,
  and so does `make extract` below. This is the cleanest route.
- **A second-hand disc.** Copies turn up on eBay and in charity shops. Same
  steps once it arrives.
- **An abandonware copy.** An image is listed at
  [Old Games Download](https://oldgamesdownload.com/game/madeline-european-adventures-u9z/)
  (the Windows ISO, English). This project is not connected with that site.
  Abandonware is not a licence: the copyright still belongs to its owners, so
  a copy you own is the honest way to run it.

*The Magnificent Puppet Show* (1995) is on its own disc, and the same rules
apply: use a copy you own, make an ISO of it, and add that disc to the
launcher. The launcher tells the two games apart and keeps their files
separate.

Once built, the app is for your own machine only. It contains code made from
your copy of the game, so please do not pass it on.

## Downloads

The easy way to play: download the latest release from the
[releases page](https://github.com/prasys/yellow-hat-across-europe/releases/latest)
and pick the file for your computer.

### On Windows 10/11 (64-bit)

Download `The_Little_Girl_in_the_Yellow_Hat-windows-x86_64.zip` (92 MB), then
extract all of it. Run `The Little Girl in the Yellow Hat.exe` from the
extracted folder, not from inside the zip. The Master Launcher opens with both
games listed; use **Add Disc…** for the one you want to play.

Windows will say the publisher is unknown, because the app is not signed:
choose More info, then Run anyway.

Shared settings are in `%APPDATA%\TheLittleGirlInTheYellowHat\settings.ini`.
European Adventures keeps its saves in `%APPDATA%\MadelineEuropeanAdventures`;
the Puppet Show's are under `%APPDATA%\TheLittleGirlInTheYellowHat\games\puppet-show`.

### On a Mac (macOS 13 or later, Apple silicon)

Download `The_Little_Girl_in_the_Yellow_Hat-macos-arm64.dmg` (117 MB). Open it
and drag **The Little Girl in the Yellow Hat** to Applications.

Apple has not signed the app, so macOS blocks the first open. Go to System
Settings, then Privacy & Security, scroll down, then Open Anyway.

There is no Intel Mac build.

Shared settings are in
`~/Library/Application Support/TheLittleGirlInTheYellowHat/settings.ini`.
European Adventures keeps its saves in
`~/Library/Application Support/MadelineEuropeanAdventures`; the Puppet Show's
are under `~/Library/Application Support/TheLittleGirlInTheYellowHat/games/puppet-show`.

### On Linux (x86-64 or aarch64)

Download the AppImage for your CPU:
`The_Little_Girl_in_the_Yellow_Hat-x86_64.AppImage` (about 120 MB) or
`The_Little_Girl_in_the_Yellow_Hat-aarch64.AppImage` (about 112 MB). It needs
glibc 2.39 or newer, which means Ubuntu 24.04, Fedora 40 and later.

Make it executable, then run it:

```sh
chmod +x The_Little_Girl_in_the_Yellow_Hat-x86_64.AppImage
./The_Little_Girl_in_the_Yellow_Hat-x86_64.AppImage
```

Your file manager does the same through "Allow executing as program".

Music needs a General MIDI SoundFont installed, for example `soundfont-fluid`
or `fluid-soundfont-gm`. Without one, the game plays silently.

Shared settings are in
`~/.local/share/the-little-girl-in-the-yellow-hat/settings.ini`. European
Adventures keeps its saves in `~/.local/share/madeline-european-adventures`;
the Puppet Show's are under `~/.local/share/the-little-girl-in-the-yellow-hat/games/puppet-show`.

### Your first run, on every system

None of these files holds any of the games. Open the app, pick a game in the
library, then choose your own disc image for it: either the `.iso` or the
`.zip` it was downloaded in. **Add Disc…** works out which game the disc is.
The app unpacks it and translates that game's program on your computer, which
takes a minute or two the first time and again after an app update. Then press
Play. Nothing else needs installing: the app carries its own Python and the
zig C compiler, and the translated engine lives in the game's data folder
(`engine/` beside its saves), not inside the app.

The engine is built from your disc, so it is for your own machine. Do not pass
the data folder on.


## What you need

To download a release, you need a copy of the game, as above, and a computer
with one of the systems listed in Downloads.

To build it from source, you also need:

- A Mac on macOS 13 or later (Apple silicon or Intel), a Windows 10/11 PC
  (64-bit), or a Linux PC (x86-64).
- About 700 MB free for the unpacked disc, plus room for the build.
- A terminal. On the Mac that is Terminal; on Windows it is the MSYS2 shell;
  on Linux, any terminal. Copy the commands below one at a time.

## Build it on a Mac

**1. Install the libraries.** Homebrew does it in one line. `uv` is optional:
without it the lift makes its own `python3 -m venv`.

```sh
brew install sdl2 sdl2_ttf uv
```

**2. Get the code and its one submodule**, which is the recompiler:

```sh
git clone https://github.com/prasys/yellow-hat-across-europe.git
cd yellow-hat-across-europe
git submodule update --init
```

**3. Unpack your disc, once.** Point `ISO=` at your own image:

```sh
make extract ISO=/path/to/your/Madeline_European_Adventures.iso
```

The disc's files land in `game/cd/`, which git ignores. If you already have
them in a folder, skip this step and use `make CD=/that/folder` and
`build/madeline /that/folder`.

**4. Build the game.** This lifts `MADEURO.EXE` and compiles it, about fifteen
seconds on a recent Mac:

```sh
make                                   # European Adventures: build/madeline
make GAME=mate                         # The Puppet Show: build/mate/madeline-mate
```

**5. Open the app.**

```sh
make launch                            # build the Master Launcher and open it
```

`make launch` builds `build/The Little Girl in the Yellow Hat.app` and opens
it. With both engines built, both games in its library are ready. `make run`
starts European Adventures directly instead (`make GAME=mate run` starts the
Puppet Show).

## Build it on Windows 10/11 (64-bit)

The same program builds on Windows with [MSYS2](https://www.msys2.org/). Install
it from that page, then open **MSYS2 UCRT64** from the Start menu. Every command
below goes in that shell.

**1. Install the build tools and libraries.**

```sh
pacman -S --needed make git diffutils mingw-w64-ucrt-x86_64-gcc \
  mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_ttf \
  mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-python-capstone
```

**2. Get the code and its one submodule.**

```sh
git clone https://github.com/prasys/yellow-hat-across-europe.git
cd yellow-hat-across-europe
git submodule update --init
```

**3. Unpack your disc, once.** MSYS2 paths start at the drive, so a file on
your Desktop is `/c/Users/you/Desktop/...`:

```sh
make extract ISO=/c/Users/you/Desktop/Madeline_European_Adventures.iso
```

**4. Build it.**

```sh
make                                   # European Adventures: build/madeline.exe
make GAME=mate                         # The Puppet Show: build/mate/madeline-mate.exe
```

**5. Open the launcher.**

```sh
make launch                            # build the Master Launcher and open it
```

`make launch` builds the folder `build/The Little Girl in the Yellow Hat` and
opens `The Little Girl in the Yellow Hat.exe` in it: the Master Launcher, with
the engine and the DLLs it needs beside it, so it also starts from Explorer.
It can unpack a disc image itself (Windows mounts it) and rebuilds that game's
engine for a different disc through the MSYS2 it was built with. `make run`
starts European Adventures directly instead, from the MSYS2 shell. Shared
settings are in `%APPDATA%\TheLittleGirlInTheYellowHat\settings.ini`;
European Adventures' saves are in `%APPDATA%\MadelineEuropeanAdventures`, the
Puppet Show's in `%APPDATA%\TheLittleGirlInTheYellowHat\games\puppet-show`.
What the game printed on its last run from the launcher is in `last-run.log`
in its folder. As on the Mac, `build/The Little Girl in the Yellow Hat`
contains code made from your copy of a game: do not pass it on. ([brief 05](docs/briefs/05-windows-build.md) has
what is left.)

## Build it on Linux (x86-64)

**1. Install the build tools and libraries.** FluidSynth and a SoundFont play
the music; GTK 4 draws the launcher.

```sh
# Arch, CachyOS, Manjaro:
sudo pacman -S --needed base-devel git sdl2 sdl2_ttf fluidsynth soundfont-fluid gtk4 python 7zip
# Debian, Ubuntu:
sudo apt install build-essential git pkg-config libsdl2-dev libsdl2-ttf-dev \
  libfluidsynth-dev fluid-soundfont-gm libgtk-4-dev python3-venv 7zip
```

**2. Get the code and its one submodule.**

```sh
git clone https://github.com/prasys/yellow-hat-across-europe.git
cd yellow-hat-across-europe
git submodule update --init
```

**3. Unpack your disc, once.**

```sh
make extract ISO=/path/to/your/Madeline_European_Adventures.iso
```

**4. Build it.**

```sh
make                                   # European Adventures: build/madeline
make GAME=mate                         # The Puppet Show: build/mate/madeline-mate
```

**5. Open the launcher.**

```sh
make launch                            # the launcher: settings and a Play button
make desktop                           # optional: put it in your desktop's menu (make undesktop removes it)
```

`make launch` builds the folder `build/app` and opens the Master Launcher in
it: the same window as on the Mac and Windows. It unpacks a disc image itself
(with the kit, 7z or bsdtar), rebuilds a game's engine for a different disc
through this checkout, shows which SoundFont the music will use and lets you
choose another, and lists the saved games. `make run` starts European
Adventures directly instead. What the game printed on its last run from the
launcher is in `last-run.log` in its folder. As on the other systems,
`build/app` contains code made from your copy of a game: do not pass it on.

Shared settings are in
`~/.local/share/the-little-girl-in-the-yellow-hat/settings.ini`
(`$XDG_DATA_HOME`). European Adventures' saves are in
`~/.local/share/madeline-european-adventures/`; the Puppet Show's are in
`~/.local/share/the-little-girl-in-the-yellow-hat/games/puppet-show/`. The
packages above install a General MIDI SoundFont where it is looked for; any
other `.sf2` can be chosen in the launcher or named with `soundfont=` in
`settings.ini`. Without FluidSynth or a SoundFont the games play with speech
and effects and no music (they say so once at start). SDL draws on Wayland
itself when it can; `SDL_VIDEODRIVER=x11` runs it through XWayland instead.
arm64 Linux should build the same way (CI builds it); neither game has been
played on one.

## Playing

- The mouse does everything; the sign-in book takes your name from the keyboard
  (or from one drawn on the screen: see below).
- **Enter** (or Esc) stops the movie that is playing. `--skip-intro` does that
  for the two opening movies by itself.
- **Saving happens in one place only: MENU (bottom right of a scene), then
  QUIT.** There is no save key, and Esc does nothing inside a scene. Closing
  the window instead makes the game ask "Exiting this way will NOT save your
  game... are you sure?".
- Each name signed into the book has its own saved game (ten at most), found
  by the exact name: the game never lists them. To make carrying on easy, the
  name you last saved under is typed into the book for you. Click the red
  arrow, then "old game". Backspace clears it if you want another name.
- **A game controller** plays it too (any pad SDL knows: Xbox-style, the
  Steam Deck's). The left stick or the cross moves the pointer, the right
  stick moves it slowly for small targets, **A** (or the right trigger) is
  the mouse button, **B** is Esc, **Start** is Enter (stops a movie),
  **Back** is full screen. Plug it in before or while playing.
- **No keyboard?** With a controller or a touch screen, a keyboard is drawn
  on the screen when the sign-in book opens: press its keys with A or a
  finger. On the pad the cross steps from key to key, **B** is Backspace,
  **X** is Shift, **Start** continues, **Y** closes and opens the keyboard.
  Its bottom-left keys hide it and move it to the top of the screen.
  Pressing a real key puts it away.
- **F8** turns xBR edge redrawing on and off (see Picture modes).
- **F10** turns picture smoothing on and off, **F11** full screen, **F12**
  cycles the scaling (smooth, sharp, CRT, ...). These are remembered.
  **F9** saves a screenshot (to `screenshots/` beside the saves).
- **Printing.** The Print button on the painting screen asks "Would you like to print?" as it always did. Yes makes a PDF of the
  picture in `prints/` beside the saves and, on a Mac, opens the system
  print dialog for it: pick a printer there, or its PDF menu to save a copy
  somewhere else. On Windows and Linux the PDF is opened in your PDF viewer,
  to print from there.
- European Adventures' saves are in
  `~/Library/Application Support/MadelineEuropeanAdventures/CWONDERS/MADEURO/`
  (Linux: `~/.local/share/madeline-european-adventures/CWONDERS/MADEURO/`).
  The Puppet Show has five slots in
  `<app folder>/games/puppet-show/MATE/MAD320/`; the launcher lists only slots
  that have actually been saved, not the blank ones the installer copied from
  the disc.
- The Puppet Show signs in the same way, then saves a slot when you leave the
  theatre; it asks "Exit?" first.

Options: set them in the Master Launcher, or on the command line, or in the
files it and the engines read. Settings every game shares live in
`settings.ini` in the app's folder (`~/Library/Application
Support/TheLittleGirlInTheYellowHat/settings.ini` on a Mac); a game's disc
and its own options live in its `madeline.ini` (for European Adventures, the
old `~/Library/Application Support/MadelineEuropeanAdventures/madeline.ini`).
The tables say which is which:

| Command line | File | |
|---|---|---|
| `--skip-intro` | `madeline.ini` | `skip_intro=1`: go straight to the main menu (European Adventures) |
| | `madeline.ini` | `remember_name=0`: do not type the last saved name into the sign-in book (European Adventures) |
| | `madeline.ini` | `cd=/path`: the folder with that game's disc files |
| `--fullscreen` | `settings.ini` | `fullscreen=1`: start full screen |
| | `settings.ini` | `smooth=0`: show the original pixels, no melting of the 256-colour dithering (F10) |
| | `settings.ini` | `upscale=xbr`: redraw edges at twice the size before scaling, so slanted ink lines lose their stair-steps (F8). Off by default |
| | `settings.ini` | `scale=sharp`: scaling to the window: `smooth` (default), `sharp`, `crt`, `nearest`, `integer` (F12) |
| | `settings.ini` | `gamepad=0`: ignore game controllers |
| | `settings.ini` | `pointer=game`: the game's own pointers, which change shape over things you can click (the girl, arrows over doors). By default a plain arrow everywhere |
| | `settings.ini` | `bars=black`: black beside the picture when full screen, instead of a blur of it |
| | `settings.ini` | `soundfont=/path/to.sf2`: Linux, the SoundFont the music is played with (else a system one is looked for) |

```sh
build/madeline --skip-intro game/cd
```

## The app

![the Master Launcher with both games in the library, European Adventures' disc ready, its saved games and shared picture settings](docs/launcher.png)

The Master Launcher's one window has a library on the left and, for the game
chosen, its disc, saved games and settings on the right. Each game has a
badge: **Add disc**, **Build**, or **Ready**. Its icon and the hat in its
header are drawn by the project (`launcher/make_icon.swift`); nothing in it
comes from either game. **Add Disc…** takes an `.iso`, the `.zip` it came in,
or a folder, and works out which game it is (a compilation holding both games
is recognised too).

### What happens when you choose a disc

Neither game's program can be shipped, so it is made on your computer from
your disc. Choosing a disc image sets this off, in the folders shown:

| Step | What | Where it goes |
|---|---|---|
| 1. Unpack | The `.iso` is unpacked by the kit (a release) or the system's `bsdtar` (a checkout). A folder you chose is used where it is. | `<game folder>/disc/` |
| 2. Check | The engine is asked whether it was built from this disc's EXE (`--check`). If yes, stop here. | |
| 3. Lift | pcrecomp translates the game's program into C: 932 functions for `MADEURO.EXE` (148 KB of 1996 x86 code), the Win16 program's segments for `MATE.EXE`. | `build/gen/` (or `build/mate/gen/`) in the source checkout |
| 4. Compile | That C is compiled and linked with the host (`src/`) and the game's runtime into the engine. | `build/madeline` or `build/mate/madeline-mate`, then copied into the app |
| 5. Play | The engine reads the art, sound and scripts straight from the unpacked disc. | European Adventures: `.../MadelineEuropeanAdventures/CWONDERS/MADEURO/`. Puppet Show: `<app folder>/games/puppet-show/MATE/MAD320/` |

Steps 3 and 4 take about fifteen seconds for European Adventures (a minute or
two for the Puppet Show the first time) and only happen for a disc the engine
was not already built for; the window shows "Engine built for this disc" when
it is ready. They need the source checkout the app was built from (the app
remembers where that is), the Xcode command-line tools and Homebrew's SDL2.
Because the app then contains code made from your copy of a game, it is for
your own machine: do not pass it on.

### Ways to run it, in one line each

| | |
|---|---|
| `make launch` | Build the Master Launcher and open it: the library, settings, saved games, Play. |
| `make run` | Build and start European Adventures directly, with the settings last saved. |
| `make GAME=mate run` | The same for The Magnificent Puppet Show. |
| `build/madeline --skip-intro game/cd` | Straight to European Adventures' main menu. |
| `build/madeline --fullscreen game/cd` | Full screen (`--windowed` for a window). |
| `build/madeline --check game/cd` | Only say whether this engine was built for that disc (exit 0 yes, 3 no). |
| `make CD=/other/disc` | Rebuild European Adventures' engine for a different disc folder. |
| `make GAME=mate CD=/other/disc` | The same for the Puppet Show. |
| `scripts/playtest.sh OUT "SCRIPT"` | No window, fast-forwarded, scripted clicks and screenshots: for testing (`MADELINE_GAME=mate` for the Puppet Show). |

### Picture modes, in one line each

**Smoothing** (F10, `smooth=`): on, the 256-colour speckle is melted into flat
washes of paint and ink lines are kept; off, you see the original pixels.

**xBR** (F8, `upscale=xbr`): off, the 640x480 picture goes to the scaling
below as it is; on, it is first doubled to 1280x960 by Hyllian's xBR rule,
which finds diagonal edges and redraws them smooth. Characters and ink
outlines gain the most; painted backgrounds lose a little brush texture. It
comes after smoothing and works with or without it. Screenshots (F9) are of
the doubled picture while it is on.

**Scaling** (F12, `scale=`) is how the 640x480 picture is enlarged to the window:

| Mode | |
|---|---|
| `smooth` | Soft, anti-aliased enlargement. The default; best with smoothing on. |
| `sharp` | Crisp pixel edges: enlarged in whole steps first, then blended only for the remainder. |
| `crt` | `sharp`, with the dark scan lines of an old glass monitor. |
| `nearest` | Every pixel a hard square: exactly the original, blocky. |
| `integer` | Like `nearest`, but only at whole multiples (2x, 3x), with a border around it. |

**Beside the picture** (`bars=`): `blur` fills the sides of a wide screen with
a soft blur of the picture; `black` leaves them black.

## What works

Played by hand in a window and found working. Checked by scripted
play-throughs (see Testing): start-up, both opening movies,
the main menu, sign-in, the options screen, a new game through its opening into
the Paris station, clicking around a scene, quitting with a save, and loading
that save with "old game". Sound effects, speech and movie soundtracks play
through SDL; the MIDI music plays through macOS's built-in synthesizer.
On Windows 11 the same play-throughs pass and the game has been started in a
window and looked and listened to once (2026-11-17), through Windows' own
MIDI synthesizer; it has had far less play there than on the Mac.
On Linux (CachyOS, x86-64, Wayland; 2026-11-21) the lift builds and the same
headless play-throughs pass: start-up, menu, sign-in, a new game to the Paris
station, quitting with a save, and "old game" from it. A window opens on
Wayland. The MIDI music through FluidSynth has been checked by its traces
(loaded, played, its end reported to the game) but not yet listened to, and
nobody has played the Linux build by hand yet.

Printing (2026-11-21): a scripted play-through paints a picture, presses
Print and gets a PDF that matches the screen; the Mac's print dialog has been
seen to open over an SDL window but has not been driven by a person from
inside the game, and the Windows and Linux hand-over (opening the PDF) has
not been run at all.

Game controller and on-screen keyboard (2026-11-21): scripted play-throughs
drive the pointer with a pretend pad, sign in with it and with taps on the
keyboard drawn over the book, and reach the options screen. No real
controller or touch screen has been tried yet, on any system.

The releases (2026-11-22): v01 is out, with the Windows zip, the macOS dmg and
the two Linux AppImages. The Linux AppImage, built in an Ubuntu 24.04 container
exactly as CI builds it, was run on CachyOS: pointed at the downloaded `.zip`,
its launcher unpacked the disc, built the engine with the bundled kit in under a
minute and showed it ready, and that engine boots to the main menu headless
(`tests/game.sh`). The Windows zip is cross-built on Linux and selftested on a
real Windows runner; the macOS dmg is built and selftested on a Mac runner.
Neither of those two has been played with a real disc.

*Madeline and the Magnificent Puppet Show* (2026-12-06, Mac):
`make GAME=mate` lifts its Win16 `MATE.EXE` and builds `build/mate/madeline-mate`
on this project's own Win16 runtime. Played by hand in a window on macOS
(Apple silicon) from the Master Launcher and found working; scripted
play-throughs pass its start-up checks and show the logos, the whole opening
movie, the name screen (typed, and on the game's own keyboard; it spells the
name aloud), the theatre menu and the school scene, with speech paced by the
sound actually played; closing asks "Exit?" and saves the slot. Deep
activities (painting, puppet show, French/Spanish) and loading a saved slot back
remain untested.

The Master Launcher (2026-12-06): one window on macOS, Linux and Windows with
both games in a library, each game's own disc, saves and settings, and a
shared `settings.ini` for picture, controller and full-screen options. Opened
and tested on macOS (Apple silicon) with both games, and checked by its own
window snapshots on macOS for both games (an engine built for each disc, both
listed Ready, European Adventures' extra options shown and the Puppet Show's
hidden), and built cleanly as a stub app on macOS. The Linux and Windows
launchers build and pass syntax checks; nobody has clicked through them yet.
A release now carries both games' kits, so either can be built from the
player's own disc.

Known gaps: only the first scene and the activities' first screens have been
played by the tests. [docs/ROADMAP.md](docs/ROADMAP.md) lists everything still
to build.

## Where this is going

The next big thing I want is the game on a tablet: iPads and iPhones, and
Android tablets. The picture is 4:3 and the mouse is nearly all the game asks
for, which suits a touch screen. Two pieces are already in: `src/core/osk.c` draws a
keyboard on the screen for the sign-in book when there are no real keys, and
`src/core/pad.c` already tells a finger tap from a mouse click. What is missing is
real hardware to try it on, and a way to build the game for those devices.

A tablet with a game controller is the shortest road to playing on one today,
because a controller works and a touch screen has never been near it.

The order I want to take these in is in [docs/ROADMAP.md](docs/ROADMAP.md).

## How it works

```
your disc ──extract──> game/cd/MADEURO.EXE ──pcrecomp──> build/gen/*.c  (932 functions)
                                                              │
        src/ (this repo) + pcrecomp's win32hle runtime ───────┴──> build/madeline
```

| File | What it does |
|---|---|
| `games/catalog.json` | The games this app knows (European Adventures and The Magnificent Puppet Show) |
| `src/games/euro/euro.c` | European Adventures itself: the CD-ROM drive check, the installer's registry entry, skipping the opening, remembering the player's name, where typing is wanted |
| `src/runtime/win32/host32.c` | The Win32 runtime: maps your disc as `D:`, a folder in your home as `C:`, boots the image; the clock, the window's size, messages, cursors |
| `src/runtime/win32/gdi32_shim.c` | GDI + `WING32.DLL` and the printer's calls, onto the core's screen and PDF page |
| `src/runtime/win32/winmm32_shim.c` | `waveOut` and MCI, onto the core's sound |
| `src/games/mate/` | The Magnificent Puppet Show: its installer's registry values and files, and the three 386 blitters the recompiler cannot lift (`use32.c`) |
| `src/runtime/win16/` | The Win16 runtime, on SDL and the core with no Windows underneath: the NE file's segments and resources, memory and huge blocks, files and DOS calls, the window and its messages, GDI and WinG, waveOut, MCI and the multimedia timer |
| `src/core/display.c` | The display: a palette-indexed 640x480 screen, so palette fades and colour cycling work as on 256-colour Windows; smooths the dithering; draws the mouse pointer |
| `src/core/xbr.c` | The optional xBR doubling of the picture |
| `src/core/print_core.c` | The printer: the game's one printed page, kept as a PDF. `src/mac/print_mac.m` puts the Mac's print dialog on it |
| `src/core/mixer.c`, `audio_core.c` | Sound on SDL audio, with buffers reported done when actually heard (the game times animation by it); the music's sequencer |
| `src/core/midi.c` | Standard MIDI Files on AudioToolbox; on Linux, FluidSynth into SDL's audio |
| `src/core/config.c`, `platform.c` | Settings (a game's `madeline.ini` over the app's `settings.ini`), the clock, message boxes; where the player's files live on each system |
| `src/win/` | Windows only: the POSIX calls pcrecomp's Win32 layer makes, on the Windows API; MIDI on MCI; opening a printed PDF |
| `src/core/pad.c` | A game controller as the mouse and a few keys; tells mouse-and-keys, touch and pad apart |
| `src/core/osk.c` | The keyboard drawn on the screen for the sign-in book, when there are no real keys |
| `src/core/debug.c` | A script driver for tests; screenshots |
| `launcher/` | The macOS Master Launcher: a SwiftUI library, settings and Play button around the engines (`Catalog.swift`, `Settings.swift`, `LauncherApp.swift`). `launcher/win/`: the same window on Win32; `launcher/linux/`: on GTK 4. All three read `games/catalog.json` and keep the same settings contract as `src/core/config.c` |
| `third_party/pcrecomp` | The recompiler and the Win32 layer (submodule) |

[docs/NOTES.md](docs/NOTES.md) has what was learned about the executable;
[AGENTS.md](AGENTS.md) is the guide for anyone (or any agent) changing the code.

## Testing

```sh
make lint      # warnings as errors in src/ and the launcher, clang-tidy, shellcheck, ruff
make test      # the kit's tests, both engines' start and their agreement with the kit;
               # with a game in game/cd (game/mate-cd), also a boot to its menu (name screen)
```

Both run in CI (`.github/workflows/build.yml`) on every system, without the
game. Lint tools that are not installed are skipped locally (`LINT_STRICT=1`
makes that an error, as in CI).

`scripts/playtest.sh` runs the game headless with its clock sped up, feeds it
clicks and keys, and writes screenshots plus a contact sheet:

```sh
scripts/playtest.sh /tmp/out "68000 click 320 280; 100000 type MAX; 112000 click 560 440; 150000 shot menu.bmp; 151000 quit"
```

`MADELINE_GAME=mate` plays The Magnificent Puppet Show instead
(`build/mate/madeline-mate`, `game/mate-cd`).

Times are milliseconds on the game's clock. Useful switches when something
breaks: `MADELINE_TRACE=1` (every Win32 call), `HLE_FILETRACE=1` (file opens),
`MADELINE_GFXTRACE=1`, `MADELINE_AUDIOTRACE=1`. `scripts/dis.sh 405b90 405c10`
prints the original instructions for an address range from the lift.

## Credits

Recompiler and Win32 runtime: [sp00nznet/pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT).
Madeline: European Adventures is the work of Creative Wonders and Vortex Media
Arts; Madeline is a trademark of its owners. This project is not affiliated
with them.
