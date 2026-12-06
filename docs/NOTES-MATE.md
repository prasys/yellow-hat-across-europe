# Notes on MATE.EXE

*Madeline and the Magnificent Puppet Show* (Creative Wonders / Vortex Media
Arts, 1995): what a second, Win16, port would need to know, and how each thing
was found. Phase 0 spike, 2026-12-06; Phase 2 (the Win16 runtime,
`src/runtime/win16/`, and `make GAME=mate`) the same day: its findings are
in "Phase 2" at the end. Addresses are `segment:offset` in the NE file's own
numbering.

## The binary

- NE, Windows 3.x, linker 6.1, Borland C++ 1994 (the copyright string is in
  DGROUP). Module name `MADELINE`. 185,360 bytes, SHA-256
  `f79fe024a1a489f95ac88c8f59e8cc2b2464c07ba42cacda623ba81ae74f67d8`.
- 14 segments: 13 code (115,387 bytes) and DGROUP (seg 14, 4,824 bytes, the
  stack too). Entry `1:0000` (Borland startup, `InitTask` ...). 2,981
  relocations: 886 internal, 2,095 import references, plus 414 OSFIXUPs (see
  "Floating point").
- Exports: `WINMAIN` (2:0000), `@WNDPROC$QUIUIUIL` (2:0419),
  `@TIMECALLBACK$QUSUSULULUL` (2:03FA).
- Seven imported modules: GDI (35), KERNEL (38), USER (43), MMSYSTEM (15),
  SHELL (3), WING (5), WIN87EM (1): 140 imports, 139 of them called
  (`KERNEL.__AHSHIFT` is an absolute value). The full list with purges is at
  the end.
- Resources: 26 cursors in 29 cursor groups (ids 1000-1026; the arrow is
  1007), 3 icons, 3 bitmaps, and a string table that names most data files
  (folders `MAD010`...`MAD380`, `MOVIEn.MVE`, `100-nn.MAV`, `MAD0n.SAV`,
  `SCRN26n.BMP`, `WORDS.DAT`, `FRENCH`, `SPANISH`). No font resource.

## The disc

`MATE\` holds the game: `MATE.EXE`, 35 `MADnnn` scene folders (one `.DAT`,
`SCRNnnn.BMP` and a mask `MSCRNnnn.BMP` each; 1,613 `.MAV` sound files with a
`MAV8` header; 8 `.MVE` movies, `MVE4`, in `MAD380`; 14 `.PUP` puppet files in
`MAD250`; one `.PCX`), and `SYSTEM\` with WinG 1.0 (`WING.DLL`, `WING32.DLL`,
`WINGDE.DLL`, `WINGDIB.DRV`, `WINGPAL.WND`, `DVA.386`). The root has the Vortex
installer (`SETUP.EXE` -> `INSTALL.W16`, `INSTALL.INF`), and two other
programs (`THINK`, `SSAW` demo) that are not this game. `bsdtar` unpacks this
ISO correctly (it does not for the European Adventures disc).

## Start-up (WINMAIN, seg 2)

1. `SetErrorMode(0x8001)`; `GetSystemMetrics(SM_CXSCREEN/CYSCREEN)`; the
   640x480 play area is centred: `[0x10E6] = (cx-640)/2`, `[0x10E8] =
   (cy-480)/2`. Every mouse position is tested against that box and has the
   origin subtracted.
2. `RegisterClass`: class `MADELINE`, style `CS_HREDRAW|CS_VREDRAW`, wndproc
   2:0419, `LoadIcon(hInst, 1)`, **no class cursor**, `BLACK_BRUSH`.
3. `CreateWindow("MADELINE", NULL, WS_POPUP|WS_VISIBLE, 0, 0, cx, cy, ...)`:
   the whole screen, not 640x480.
4. **Paths, from the registry** (`SHELL.RegOpenKey/RegQueryValue`, 2:0112):
   `RegOpenKey(HKEY_CLASSES_ROOT, "Madeline")`, then `RegQueryValue` for the
   subkeys `CDPATH` (into DS:0x1062) and `HDPATH` (into DS:0xFE2), each with
   `cb = 256`. Win16 registry values are the default value of a subkey, so the
   data lives at `HKCR\Madeline\CDPATH` and `HKCR\Madeline\HDPATH`. Results are
   not checked. The buffers are only 128 bytes apart and `HDPATH`'s runs into
   `CDPATH`'s, `CDPATH`'s into the screen-size words at 0x10E2: **a path of
   128 characters or more corrupts state**. No `GetPrivateProfileString`,
   `GetProfileString`, `MATE.INI` or `GetDriveType`: none is imported.
5. **Current directory as the path model.** 2:1B11(n) selects a root: n=1 HDPATH,
   n=2 CDPATH; it takes `(path[0] & 0xDF) - 'A'` as the drive, sets it with
   INT 21h AH=0Eh (Borland `_chdrive`), then `chdir(path)` with INT 21h
   AH=3Bh. Startup selects the CD (n=2). Data files are then opened with
   *relative* names (`_lopen`, `mmioOpen`), after a `chdir` into the scene
   folder. It switches to HDPATH for music, saves and the scratch pictures and
   back afterwards. So the host needs a per-task current drive and directory,
   and the INT 21h functions 0Eh, 19h, 3Bh (also used: 2Ah/2Bh/2Ch/2Dh, 30h,
   42h, 40h, 44h, 4Ch, 5700h; INT 31h five times, from the RTL).
6. `GetDC` / `GetDeviceCaps(BITSPIXEL)` must be **8**, or "ERR: Set 256
   colors" and exit.
7. `timeBeginPeriod(125)`; `timeSetEvent(125 ms, 25, MakeProcInstance(
   TIMECALLBACK), 0, TIME_PERIODIC)`; failure is "ERR: Timer".
8. 4:17AC: `GlobalCompact(6,000,000)` then `GetFreeSpace(0)` must be
   **>= 5,000,000**, or "ERR: Req. 5MB free". Then two `GlobalAlloc(0x158C)`.
9. 3:04D4 opens wave out (below); failure is "ERR: Sound".
10. `SetHandleCount(255)`, `WinGCreateDC`, the WinG bitmap (below),
    `LoadCursor(hInst, 1007)` + `SetCursor`, `ShowWindow`, `SetFocus`.
11. **Tuning values**, 10:0000: `HKCR\Madeline\Processor`, `rdSize`, `rdTime`,
    `CBuffer`, each through `atoi`/`atol` of a stack buffer that is *not*
    cleared first (a missing key leaves garbage). `Processor == 586` picks
    the larger movies. The installer writes them:

    | Subkey | Value written by `INSTALL.W16` |
    |---|---|
    | `CDPATH` | `<CD root>\MATE` (`"%s%c%s"` / `"%s%s"`) |
    | `HDPATH` | the install folder, default `C:\MATE` |
    | `Processor` | `486`, or `586` if the player picks "Pentium (larger movies)" |
    | `rdSize` | `330` (a literal) |
    | `rdTime` | `120` (a literal) |
    | `CBuffer` | `3500000` (a literal) |

    The installer also refuses to go on outside 256 colours and puts WinG
    into the Windows system folder.

## The loop, the timer and exit

- The main loop is a plain `GetMessage` / `TranslateMessage` /
  `DispatchMessage`. Before each `GetMessage`, if `[0x86]` is set (a failed
  file read), it shows "An Error with the CD has occurred. Exiting."
  (`MB_ICONHAND|MB_SYSTEMMODAL`) and sends itself 0xC003.
- **The game is clocked by its timer.** TIMECALLBACK (2:03FA) does one thing:
  `PostMessage(0xFFFF /* HWND_BROADCAST */, 0xC000, 0, 0)`, every 125 ms, from
  the interrupt-time callback. The window procedure runs its state machine
  (`[0x76]`) on 0xC000, and after *every* message it handles it drains queued
  0xC000s with `PeekMessage(.., 0xC000, 0xC000, PM_REMOVE|PM_NOYIELD)` so ticks
  never pile up. The host has to deliver a broadcast post to the game's window
  and wake a blocked `GetMessage` for it. Movie and sound waits elsewhere
  spin on `GetCurrentTime` (16 sites in seg 10), with
  `GetAsyncKeyState(VK_ESCAPE / VK_RETURN)` to skip.
- Window procedure messages: `WM_DESTROY`, `WM_SETFOCUS` (repaint),
  `WM_PAINT`, `WM_CLOSE` and `WM_QUERYENDSESSION`, `WM_QUIT`/0xC003 (leave at
  once), `WM_CHAR` (Enter, Esc, `M`/`m`; typed letters when a text field is
  up), `WM_SYSCOMMAND` (eats `SC_TASKLIST`, `SC_SCREENSAVE`, `SC_PREVWINDOW`),
  `WM_MOUSEMOVE`, `WM_LBUTTONDOWN/UP`, `MM_MCINOTIFY` (0x3B9: restart music on
  `MCI_NOTIFY_SUCCESSFUL`), 0x403 (`WM_USER+3`, sent to itself) and 0xC000.
- **Exit:** `WM_CLOSE` asks `MessageBox("Exit?", "MADELINE",
  MB_OKCANCEL|MB_ICONHAND|MB_SYSTEMMODAL)`; Cancel goes on. Otherwise
  (2:1930): `IDC_WAIT` cursor, **save the current slot** (if the state word
  `+0x99` is 1-5), `DestroyWindow`; `WM_DESTROY` posts quit; after the loop:
  kill the timer, `timeEndPeriod`, free the WinG bitmap and DC,
  `UnregisterClass`, delete the palette.
- Cursor: one `SetCursor(LoadCursor(hInst, id))` per change (25 sites, ids
  1000-1026), `ShowCursor(FALSE/TRUE)` around movies (20 sites). There is no
  class cursor, so a host that resets the cursor on `WM_SETCURSOR` would
  undo the game's choice.
- Text entry draws its own caret: `CreateCaret`/`SetCaretPos`/`ShowCaret`/
  `HideCaret`/`DestroyCaret`.

## Drawing

- WinG, as in European Adventures, but **bottom-up**: 4:16FA calls
  `WinGRecommendDIBFormat` then overwrites width 640, height **+480**, 8 bpp,
  `biCompression = 0`, and `WinGCreateBitmap(winGDC, &bmi, &bits /* DS:0x7A */)`.
  Two more 640x480 buffers come from `GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,
  0x4B000)`: 300 KB blocks, addressed with huge pointers (`__AHSHIFT` is
  imported), so the host's `GlobalAlloc` must give tiled selectors for blocks
  over 64 KB. `WinGBitBlt` (20 sites) shows the result; `_hmemcpy` copies
  between the buffers.
- Palette: one `CreatePalette`, then `SelectPalette`/`RealizePalette`, and
  2:1A76 dispatches `AnimatePalette` / `SetPaletteEntries` /
  `GetPaletteEntries` on it; `WinGSetDIBColorTable` (4 sites),
  `GetSystemPaletteEntries`, `GetNearestPaletteIndex`, and
  `SetSystemPaletteUse(hdc, SYSPAL_STATIC)` at 4:137F.
- Ordinary GDI on memory DCs in seg 6/7 (the painting / puppet parts):
  `CreateCompatibleDC/Bitmap`, `BitBlt`, `GetDIBits`, `MoveTo/LineTo`,
  `SetROP2`/`GetROP2`, `CreatePen`, `CreateSolidBrush`, `ExtFloodFill` (5
  sites: a paint bucket), `GetPixel`, `SetBoundsRect`/`GetBoundsRect`,
  `CreateRectRgn`/`SelectClipRgn`/`OffsetClipRgn`/`PtInRegion`.
- **Text:** `CreateFont(h, w, 0, 0, FW_BOLD, 0, 0, 0, OEM_CHARSET,
  0, 0, 0, FF_DECORATIVE, "MADELINE")`, at 16x12 and 28x24 (seg 5) and a
  variable size (seg 4); `SetBkMode`, `SetTextColor`, `TextOut` (8 sites),
  `GetTextExtent` (6). No font named MADELINE is on the disc or installed,
  so on Windows this fell back to an OEM-charset face (the Terminal font).
  What it looked like needs checking on real Windows 3.1 / 95.
- **No printing**: no `CreateDC`, `StretchDIBits`, `Escape` or COMMDLG.

## Sound and music

- **waveOut**, 3:04D8: `waveOutOpen(&hwo, 0, {PCM, 1 ch, 22050 Hz, 22050 B/s,
  align 1, 8 bit}, hwnd, 0, WAVE_ALLOWSYNC)`: the window is passed but the
  flags ask for **no callback**, and `MM_WOM_DONE` is not handled, so buffers
  are polled. Headers are `0x20` bytes; `dwFlags` is set to 0 or 0x10 before
  `waveOutPrepareHeader`/`waveOutWrite`. Same pacing rule as MADEURO.EXE
  (mark done when played), to be confirmed with a trace in Phase 2.
- `.MAV` and `.DAT` files are read with `mmioOpen(name, NULL,
  MMIO_READ | MMIO_EXCLUSIVE [| MMIO_ALLOCBUF])`, `mmioSeek`, `mmioRead`,
  `mmioClose`.
- **Music**, 3:086B: `MCI_STOP` + `MCI_CLOSE` (wait) on the old device, then
  `MCI_OPEN` with `MCI_OPEN_TYPE|MCI_OPEN_ELEMENT|MCI_WAIT`, type `sequencer`,
  `mad1/2/3/5.mid` by relative name from `HDPATH\MAD010` (the installer
  copies them; they are also on the disc), and `MCI_PLAY` with `MCI_NOTIFY` to
  the window. Then it goes back to CDPATH.

## Floating point

- Borland's Win16 floating point: x87 instructions are in the code (the lift
  has ~600 x87 operations, mostly 32/64/80-bit loads and stores, compares and
  `fxam`), each marked by an OSFIXUP relocation (414 of them) that Windows
  used to turn into emulator interrupts when no FPU was present. Keeping the
  bytes as they are (real x87) is what Windows did on a 486DX/Pentium, and
  what the lift does.
- `WIN87EM.__fpMath` (ordinal 1, register call, purge 0) is called four times
  from the RTL at 1:3405-3430: with `BX = 1`, `2` and `3` (init, term, and
  set the exception handler), after `LoadLibrary("WIN87EM")`. A host
  `__fpMath` that returns `AX = 0` and touches nothing else should do. The
  `%s: %s error` / `DOMAIN`... strings are the RTL's `matherr`.

## Saved games

- Five slots, `HDPATH\MAD320\MAD01.SAV` to `MAD05.SAV`; the files must exist
  (the installer copies blank ones). Opened `_lopen(.., OF_READWRITE)`; a
  missing one is created with `_lcreat`.
- Every file is **634,701 bytes**: a 1,467-byte (0x5BB) state block (the game
  state at its global block `+0x7C`), then three 211,078-byte (0x33886)
  Windows BMP files, each 600x350 8-bit with a 256-colour palette. The
  pictures are the player's work: on load they are copied to
  `HDPATH\MAD260\SCRN264.BMP`-`SCRN266.BMP`, and on save copied back.
- In the state block: offset 0x1D is the slot number (1-5), and 0x1F, 0x21,
  0x23 are set to 1 when the game writes it. No player name or text appears
  in the blank files; the rest is game flags (to be mapped if needed).
- So HDPATH has to be a writable folder, seeded on first run with everything
  `INSTALL.INF` copies: `MATE.EXE` (not needed by us), `MAD010\MAD1.MID`,
  `MAD2.MID`, `MAD3.MID`, `MAD5.MID`, `MAD260\SCRN261.BMP`-`SCRN266.BMP`,
  `MAD320\MAD01.SAV`-`MAD05.SAV`. Those are game files from the player's disc,
  copied into their data folder, never into this repository.

## Lifting it (Phase 0 spike)

pcrecomp 837e037. From the checkout root, with the checkout's `.venv`:

```sh
mkdir -p build/mate-spike
.venv/bin/python third_party/pcrecomp/tools/ne/ne_parse.py game/mate-cd/MATE/MATE.EXE
.venv/bin/python third_party/pcrecomp/tools/ne/ne_decode.py game/mate-cd/MATE/MATE.EXE --summary
.venv/bin/python third_party/pcrecomp/tools/ne/ne_codemap.py game/mate-cd/MATE/MATE.EXE build/mate-spike/MATE.codemap.json
# the Win16 ordinal names, from Wine's .spec files (downloads a few hundred KB):
.venv/bin/python third_party/pcrecomp/tools/ne/wine_spec_to_json.py -o build/mate-spike/win16_imports.json
PCRECOMP_WIN16_IMPORTS=$PWD/build/mate-spike/win16_imports.json \
  .venv/bin/python third_party/pcrecomp/tools/ne/ne_link.py --work build/mate-spike \
    --shims third_party/pcrecomp/runtime/win16/host game/mate-cd/MATE/MATE.EXE
.venv/bin/python third_party/pcrecomp/tools/ne/patch_borland_eh.py --work build/mate-spike game/mate-cd/MATE/MATE.EXE
```

- Without the ordinal map (`win16_imports.json` is not shipped with pcrecomp)
  85 imports stay `Ord<n>` with no purge. The map is written into `build/`
  rather than `tools/ne/`, to leave the submodule alone.
- Takes under 2 s. Native code map: 414 functions, 39,361 instruction heads
  (`ne_decode --summary` counts 3,929 functions / 40,367 instructions by its
  own linear count). The lift: 3,929 C functions (one per branch target),
  72,287 lines in 13 `segNNN.c`, 0 unresolved calls, 0 indirect-call misses
  at lift time. Image 198,160 bytes, 886 relocations applied, 14 selectors.
- `ne_link.py` exits 1 because **13 imports have no purge** in pcrecomp's
  table. From Wine's specs: `GDI.EXTFLOODFILL` 12, `GETBOUNDSRECT` 8,
  `GETNEARESTPALETTEINDEX` 6, `OFFSETCLIPRGN` 6, `SETBOUNDSRECT` 8;
  `KERNEL.LSTRCPYN` 10; `MMSYSTEM.MMIOOPEN` 12, `MMIOCLOSE` 4, `MMIOREAD` 10,
  `MMIOSEEK` 8; `SHELL.REGOPENKEY` 12, `REGQUERYVALUE` 16, `REGCLOSEKEY` 4.
  A hand-written shim for each, in this project, clears it (the check skips
  names that have one); the values also belong upstream.
- `patch_borland_eh.py` applies: Borland's EH chain walker is at 12:141A.
- 73 `UNHANDLED` decodes, all in 62 bodies at addresses that are *not* code
  heads (e.g. 1:14F3 where 1:14F0 is), in seg 1 (Borland RTL) and segs 12-13:
  speculative entries that decode zeros or data. Nothing calls them; only the
  dispatch table lists them, so they matter only if an indirect call lands
  there.
- `cc -c` (Apple clang, macOS arm64) of all 16 generated files against
  `runtime/win16/cpu.h`: all compile, 0 warnings at default flags.

## pcrecomp's Win16 runtime on macOS / Linux

| File | Builds here? | What it needs |
|---|---|---|
| `runtime/win16/cpu.h` | yes | portable C99 + `<math.h>`; guest memory is `cpu->mem[]` |
| `runtime/win16/recomp_stubs.c` | yes | stdio only |
| `host/ne_resources.c` | yes | stdio; `long` sizes only |
| `host/main.c` | no: `<windows.h>` | `CreateThread` watchdog, `SetThreadStackGuarantee`, `GetModuleFileNameA`, `GetFullPathNameA`, `GetFileAttributesA` |
| `host/win16_impl.c` (3,129 lines) | no: `<windows.h>` | KERNEL memory/file/INI shims: `Get/WritePrivateProfileString`, `FindFirstFile`, `PlaySound`, `CreateDIBSection`/`StretchDIBits` for WinG, `GetLocalTime`; also `dos_int21` (lacks 0Eh, 19h, 3Bh, 57h) |
| `host/win32_backend.c` (3,321 lines) | no: `<windows.h>` | the whole USER/GDI bridge onto real Win32 windows, DCs, fonts, menus, dialogs, message pump (~150 Win32 calls) |
| `host/mmsystem.c` | no: `<windows.h>`, `<mmsystem.h>` | MCI by string/command to real Win32 MCI, `timeSetEvent`; no real `waveOut` ("ponytail") |
| `host/screensaver.c` | no: `<windows.h>` | not needed for this game |

Only the CPU core, the resource reader and the stubs are portable. The Win16
host is "Win16 on Win32", the counterpart of what `win32hle` + `src/` replace
for MADEURO.EXE. And for this game it lacks, even on Windows: `SHELL.RegOpenKey`
/`RegQueryValue`/`RegCloseKey` (only `RegCreateKey`/`RegSetValue` exist),
`waveOut*`, `mmio*`, `WIN87EM.__fpMath`, the caret calls, `SetSystemPaletteUse`,
`GetROP2`, `PtInRegion`, `ExtFloodFill`, the bounds-rect and clip-region
offset calls, `lstrcpyn`, `SetHandleCount`, broadcast `PostMessage`, and
INT 21h drive/directory calls.

## Imports (140)

`purge` is the PASCAL argument bytes (`gen_win16_stubs.py`; `?` = not in
pcrecomp's table, value from Wine's spec in brackets); `*` = no hand-written
shim in `runtime/win16/host`, so a generated "unimplemented" stub.

- **GDI**: AnimatePalette 10, BitBlt 20, CreateCompatibleBitmap 6,
  CreateCompatibleDC 2, CreateFont 30, CreatePalette 4, CreatePen 8,
  CreateRectRgn 8, CreateSolidBrush 4, DeleteDC 2, DeleteObject 2,
  ExtFloodFill ?[12]*, GetBoundsRect ?[8]*, GetDeviceCaps 4, GetDIBits 18,
  GetNearestPaletteIndex ?[6]*, GetPaletteEntries 10, GetPixel 6, GetROP2 2*,
  GetStockObject 2, GetSystemPaletteEntries 10, GetTextExtent 8, LineTo 6,
  MoveTo 6, OffsetClipRgn ?[6]*, PtInRegion 6*, SelectClipRgn 4,
  SelectObject 4, SetBkMode 4, SetBoundsRect ?[8]*, SetPaletteEntries 10,
  SetROP2 4, SetSystemPaletteUse 4*, SetTextColor 6, TextOut 12.
- **KERNEL**: FreeProcInstance 4, GetCurrentTask 0, GetDOSEnvironment 0,
  GetFreeSpace 2, GetModuleFileName 8, GetModuleUsage 2, GetWinFlags 0,
  GlobalAlloc 6, GlobalCompact 4, GlobalFree 2, GlobalHandle 2, GlobalLock 2,
  GlobalReAlloc 8, GlobalSize 2, GlobalUnlock 2, hmemcpy 12, InitTask 0,
  LoadLibrary 4, LocalAlloc 4, LocalFree 2, LocalLock 2, LocalUnlock 2,
  lstrcat 8, lstrcpy 8, lstrcpyn ?[10]*, MakeProcInstance 6, SetErrorMode 2,
  SetHandleCount 2*, WaitEvent 2, _hread 10, _hwrite 10, _lclose 2,
  _lcreat 6, _llseek 8, _lopen 6, _lread 8, _lwrite 8, __AHSHIFT (value).
- **USER**: BeginPaint 6, CreateCaret 8*, CreateWindow 30, DefWindowProc 10,
  DestroyCaret 0*, DestroyWindow 2, DispatchMessage 4, EndPaint 6,
  EnumTaskWindows 10, GetAsyncKeyState 2, GetCurrentTime 0, GetCursorPos 4,
  GetDC 2, GetMessage 10, GetSystemMetrics 2, GetWindowWord 4, HideCaret 2*,
  InitApp 2, IntersectRect 12, InvalidateRect 8, LoadCursor 6, LoadIcon 6,
  LoadString 10, MessageBox 12, PeekMessage 12, PostMessage 10,
  PostQuitMessage 2, RealizePalette 2, RegisterClass 4, ReleaseDC 4,
  SelectPalette 6, SendMessage 10, SetActiveWindow 2, SetCaretPos 4*,
  SetCursor 2, SetFocus 2, ShowCaret 2*, ShowCursor 2, ShowWindow 4,
  TranslateMessage 4, UnregisterClass 6, UpdateWindow 2, wsprintf (cdecl).
- **MMSYSTEM**: mciSendCommand 12, mmioClose ?[4]*, mmioOpen ?[12]*,
  mmioRead ?[10]*, mmioSeek ?[8]*, timeBeginPeriod 2, timeEndPeriod 2,
  timeKillEvent 2, timeSetEvent 14, waveOutClose 2*, waveOutOpen 22*,
  waveOutPrepareHeader 8*, waveOutReset 2*, waveOutUnprepareHeader 8*,
  waveOutWrite 8*.
- **SHELL**: RegCloseKey ?[4]*, RegOpenKey ?[12]*, RegQueryValue ?[16]*.
- **WING**: WinGBitBlt 16, WinGCreateBitmap, WinGCreateDC,
  WinGRecommendDIBFormat, WinGSetDIBColorTable 10 (all hand-written).
- **WIN87EM**: __fpMath 0* (register call).

## Phase 2: what bring-up found (2026-12-06)

The engine is `build/mate/madeline-mate` (`make GAME=mate`), on
`src/runtime/win16/` and `src/games/mate/`. Played headless: start-up, the
logos, the opening movie, the name screen, the theatre menu, the school.

- **The lift** is `scripts/lift_mate.sh`: `ne_link.py` with the ordinal map
  `src/runtime/win16/win16_imports.json` (no download) and `--shims
  src/runtime/win16`, where all 140 imports are written by hand, so the
  generated stubs file is empty and `ne_link.py` exits 0; then
  `patch_borland_eh.py`, then `scripts/ne_entry.py` writes `win16_entry.c`
  (the segment table, the entry point, DGROUP and its stack, the guard base).
  The flat image (`mem_image.bin`) is deleted: `ne_loader.c` loads the
  segments from the disc's EXE and applies the 886 internal relocations
  itself (imports and the 414 OSFIXUPs are left: the lift calls the shims,
  and the x87 bytes stay x87).
- **Segment 11 is 386 code.** Its three routines (11:0024 and 11:0114, a
  colour-keyed copy one way and the other; 11:020C, a plain rectangle copy)
  each start with `xor eax,eax / mov ah,80h / add eax,eax / jb stub`: a carry
  only in 16-bit mode. The stub reads its own CS descriptor (INT 31h 0Bh),
  sets the D bit (`or byte es:[di+6],40h`) and writes it back (0Ch); the IRET
  reloads CS and the code runs on as 32-bit, with 32-bit offsets into the
  300 KB screens. pcrecomp decodes NE code as 16-bit only, which made the
  stub loop for ever on the first movie frame. The routines are in
  `src/games/mate/use32.c`; the lift's segment 11 is deleted and the
  dispatch table made again. Quirk kept: 11:0114 copies destination to source
  for whole groups of four pixels but source to destination for a row's last
  0-3 (its tail loop is 11:0024's).
- **Huge pointers are stepped by 8, literally.** Most of the code steps them
  through `__AHSHIFT`, but the movie player's ring buffer (10:1FCC: `shr bx,3
  / shr ax,3 / sub dx,[11D0] / sbb ax,bx`) works out the room left with a
  shift of 3. With tiles 1 apart the read pointer came back from the end of
  the buffer three tiles too far, and the last fifth of every movie was
  noise. So the selectors are Windows' (8k+7, tiles 8 apart: `kernel16.c`,
  "selectors") and the lift is made with `--selector-step 8`.
- **Memory seen:** three `GlobalAlloc(0x158C)` and a few small blocks at
  start, two 300 KB screens (0x4B000), the WinG bitmap (640x480 bottom-up),
  the movie ring (`CBuffer`, 3,500,000 bytes, read 3.5 MB at once then
  refilled in pieces as it is used) and three 22,050-byte sound buffers.
  96 MB of guest memory is plenty.
- **Sound:** `waveOutOpen` with `WAVE_ALLOWSYNC` only. The game keeps one
  2,758-byte buffer (125 ms at 22,050 Hz) going a tick, and each is polled
  for `WHDR_DONE`; with the flag set when the core has played it, the
  spoken prompt of the name screen took 6,775 ms of game clock for 6,875 ms
  of sound. **Input is ignored while it speaks** (typed keys arrive as
  `WM_KEYDOWN`/`WM_CHAR` and are dropped), as in European Adventures.
- **Music:** `MCI_OPEN` of `sequencer` `mad2.mid` (the theatre) and
  `mad5.mid` (the school), by relative name in `C:\MATE\MAD010`, then
  `MCI_PLAY` with `MCI_NOTIFY`. The core plays MIDI at normal speed only, so
  headless tests see the calls, not the music.
- **The name screen** spells the typed name aloud letter by letter
  (`300-27M.MAV` ...), then PLAY goes to the theatre (MAD320), which reads
  all five `MAD0n.SAV` and the six `SCRN26n.BMP`.
- **Exit:** `WM_CLOSE` -> "Exit?" -> OK writes the current slot
  (`MAD05.SAV` for a new player: slot byte 0x1D = 5, 0x1F/0x21/0x23 = 1) and
  copies `SCRN264-266.BMP` into it, then exit 0 through INT 21h 4Ch.
- **INT 21h** in practice: 0Eh, 19h, 3Bh (chdir into the scene folder and
  back), 3Dh/3Fh/42h/3Eh through `_lopen`/`_lread`/`_hread`/`_llseek`, 4Ch;
  INT 31h only the 0Bh/0Ch of segment 11's stub.
- **Text** is the CreateFont `MADELINE` face at 16x12 (the name screen's
  prompt), drawn with a monospaced bold TrueType font fitted to the 12x16
  cell; the typed name is a smaller size. Legible; whether it looks like
  Windows' fallback is still to be compared.
- **Startup checks** pass: `GetDeviceCaps(BITSPIXEL)` 8,
  `timeSetEvent(125)`, `GetFreeSpace` over 5,000,000, `waveOutOpen`.
