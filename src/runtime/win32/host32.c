/*
 * host32.c - the Win32 runtime's host: a PE32 game lifted by pcrecomp, run
 * on win32hle, with this project's core for its screen, sound and input.
 *
 * The game's own code is lifted to C and linked into this program; win32hle
 * answers the Win32 calls it makes on libc + SDL2. This file starts it (the
 * disc as D:, the data folder as C:, the settings), answers the calls about
 * its window, messages, clock, cursors and message boxes, and is the core's
 * way back into the runtime (madeline_runtime_ops_t).
 *
 *   <engine> [--skip-intro] [--fullscreen|--windowed] [--headless] [--check] <path to the extracted CD>
 *
 * The same choices can be kept in madeline.ini in the data folder
 * (skip_intro, fullscreen, remember_name, smooth, upscale, scale, bars,
 * gamepad, pointer, soundfont); the command line wins.
 *
 * No game data is built into this program: it maps the game's EXE from the
 * CD folder at run time for its data sections and resources.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#include "win32hle.h"
#include "host.h"
#include "win32_rt.h"

/* Which EXE this program's code was lifted from: its POSIX cksum and size,
 * defined by the generated lift_id.c. They are linked in rather than
 * compiled into this file so that a release can carry the host already built
 * and link it to a lift made on the player's machine (kit/madeline_kit.py). */
extern const uint32_t madeline_lift_cksum, madeline_lift_size;

static const madeline_win32_hooks_t *g_hooks;

#define WM_CLOSE      0x0010u
#define WM_KEYUP      0x0101u
#define WM_SYSCOMMAND 0x0112u
#define SC_CLOSE      0xF060u

/* ---- typing for the player ----
 * A key pressed for the player (a remembered name, the keyboard on the
 * screen). A capital needs Shift, and win32hle decides the letter's case when
 * the game translates the key press, from Shift as it is at that moment, not
 * as it was when the key was queued: Shift pressed and let go around the key
 * all at once gives a small letter. So Shift stays down until the game has
 * taken the key's release out of its queue (the PeekMessageA shim sees it
 * go), or for three seconds if it never does. */
static uint32_t g_shift_for, g_shift_at;                 /* the key Shift is held for, and since when */
void madeline_type(uint32_t vk, int shifted) {
    if (shifted && !g_shift_for) hle_input_key(1, 0x10, 0);
    hle_input_key(1, vk, 0);
    hle_input_key(0, vk, 0);
    if (shifted) g_shift_for = vk, g_shift_at = (uint32_t)(madeline_clock_ns() / 1000000u);
}
static void shift_release(void) { g_shift_for = 0; hle_input_key(0, 0x10, 0); }

/* ---- waiting ----
 * Both ways the game waits come through here: it spins on timeGetTime, or on
 * PeekMessage with an empty queue (madeline_idle is the message pump's hook).
 * Either way a spin within one millisecond is slept out, and the things that
 * must move while the game waits - sound, the test script - are moved. */
static void runtime_tick(uint32_t now) {
    if (g_hooks && g_hooks->tick) g_hooks->tick(now);
    if (g_shift_for && (int32_t)(now - g_shift_at) >= 3000) shift_release();   /* signed: the press may be a millisecond after this tick's now */
}
static uint32_t idle_tick(void) {
    static uint32_t last, same;
    uint32_t now = (uint32_t)(madeline_clock_ns() / 1000000u);
    if (now != last) last = now, same = 0;
    else if (++same >= 8) {
        hle_block_begin(); usleep(300); hle_block_end();
        now = (uint32_t)(madeline_clock_ns() / 1000000u);
        if (now != last) last = now, same = 0;
    }
    madeline_core_tick(now, runtime_tick);
    return now;
}
/* The clock. The game paces everything - a movie's frames, a fade, a wait
 * for a sound - by spinning on timeGetTime until enough has passed, as a 1996
 * game with the machine to itself would. Asked again within the same
 * millisecond, this sleeps out the rest of it instead of burning a core.
 * A wait on the clock alone (a movie, a line of speech) does not pump
 * messages, so nothing would read the mouse and the pointer would freeze:
 * the window's events are taken here too, a hundred times a second. */
static void m_timeGetTime(void) {
    static uint32_t pumped;
    uint32_t now = idle_tick();
    if (now - pumped >= 10) { pumped = now; hle_screen_pump(); madeline_display_pointer(); }
    RET(now, 0);
}

/* The game makes its window 0 by 0 and has Windows maximize it
 * (ShowWindow(SW_SHOWMAXIMIZED)); win32hle shows it but leaves its size alone,
 * and a window with no area is never under the mouse. Give it the screen. */
static void maximize_window(void) {
    static int done;
    uint32_t h = done ? 0 : hle_first_hwnd();
    int l, t, r, b;
    if (!h || !hle_window_screen_rect(h, &l, &t, &r, &b)) return;
    done = 1;
    if (r - l >= 640 && b - t >= 480) return;
    uint32_t args[6] = { h, 0, 0, 640, 480, 0 };
    hle_call_guest(hle_resolve("MoveWindow"), 6, args);
}
static void madeline_idle(void) { hle_screen_pump(); maximize_window(); idle_tick(); }

/* win32hle's own shim for a name this file also answers: the registry keeps
 * every registration and resolves a name to the first, so the stock one is
 * the last. Shim addresses are evenly spaced; the first two give the spacing. */
static uint32_t stock_shim_va(const char *name) {
    int n = hle_shim_total(), found = -1;
    for (int i = 0; i < n; i++) if (!strcmp(hle_shim_name_at(i), name)) found = i;
    if (found < 1) return 0;
    uint32_t va0 = hle_resolve(hle_shim_name_at(0)), va1 = hle_resolve(hle_shim_name_at(1));
    return va0 + (uint32_t)found * (va1 - va0);
}
/* Run it in place of the caller: same arguments on the guest stack, its return.
 * The lookup has to be made for every call (it is what selects the shim). */
static void stock_shim_call(uint32_t va) {
    recomp_func_t fn = va ? recomp_lookup_import(va) : NULL;
    if (!fn) { hle_fatal("no stock shim to pass a call on to"); return; }   /* hle_fatal aborts, but is not declared noreturn */
    fn();
}

/* Closing the window. On Windows the game's borderless window is closed with
 * Alt+F4, which arrives as WM_SYSCOMMAND/SC_CLOSE; the game answers that by
 * asking "Exiting this way will NOT save your game... are you sure?". The
 * presenter's close button and Cmd+Q arrive as a bare WM_CLOSE, which the game
 * does not handle, so the window would just go and the game with it, unsaved
 * and unasked. A WM_CLOSE that reaches DefWindowProc is turned back into the
 * message the game knows. (Its own exit destroys the window directly.) */
static void m_DefWindowProcA(void) {                     /* (hwnd, msg, wparam, lparam) */
    static uint32_t stock;
    if (A32(1) == WM_CLOSE) { hle_send(A32(0), WM_SYSCOMMAND, SC_CLOSE, 0); RET(0, 4); }
    if (!stock) stock = stock_shim_va("DefWindowProcA");
    stock_shim_call(stock);
}

/* The game's messages, watched as it removes them from the queue (PeekMessageA
 * is the only way this game reads them).
 * A press on the host's keyboard (osk.c) is not the game's: the message is
 * taken as the game removes it from the queue, whichever of the mouse, a
 * finger, the pad or a test script made it, and WM_NULL is left in its place
 * (the game's window procedure passes that on to DefWindowProc). */
static void m_PeekMessageA(void) {                       /* (msg, hwnd, min, max, remove) */
    static uint32_t stock;
    uint32_t msg = A32(0), remove = A32(4) & 1;
    if (!stock) stock = stock_shim_va("PeekMessageA");
    stock_shim_call(stock);
    if (!g_eax || !remove || !msg) return;
    if (g_shift_for && MEM32(msg + 4) == WM_KEYUP && MEM32(msg + 8) == g_shift_for) shift_release();
    uint32_t l = MEM32(msg + 12);
    if (madeline_osk_message(MEM32(msg + 4), (int16_t)(l & 0xFFFF), (int16_t)(l >> 16))) MEM32(msg + 4) = 0;
}

/* Cursors. The game calls LoadCursorA every time the pointer moves onto a
 * different kind of spot (0x403140 onwards: the mask byte under the pointer
 * picks resource 2, 8, 10...), then SetCursor. Windows hands back the same
 * shared handle for a resource each time; win32hle keeps a new copy per call,
 * in room for 16, and past that answers with its stand-in, which is drawn as
 * a plain arrow. So after a minute of play every cursor was the arrow: the
 * first handle for each (instance, name) is kept here and given again. */
static void m_LoadCursorA(void) {                        /* (hinst, name) */
    static uint32_t stock, seen_inst[32], seen_name[32], seen_handle[32];
    static int seen;
    uint32_t hinst = A32(0), name = A32(1);
    if (name < 0x10000u)                                 /* an id (a string name could move) */
        for (int i = 0; i < seen; i++)
            if (seen_inst[i] == hinst && seen_name[i] == name) RET(seen_handle[i], 2);
    if (!stock) stock = stock_shim_va("LoadCursorA");
    stock_shim_call(stock);
    if (name < 0x10000u && seen < 32) seen_inst[seen] = hinst, seen_name[seen] = name, seen_handle[seen++] = g_eax;
}

/* Message boxes: shown (config.c), not just printed. */
static void m_MessageBoxA(void) {                        /* (hwnd, text, caption, type) */
    const char *text = ASTR(1) ? ASTR(1) : "", *caption = ASTR(2) ? ASTR(2) : "Madeline";
    RET(madeline_msgbox(caption, text, A32(3)), 4);
}

const win32hle_shim madeline_win32_host_shims[] = {
    { "DefWindowProcA", m_DefWindowProcA }, { "MessageBoxA", m_MessageBoxA }, { "PeekMessageA", m_PeekMessageA },
    { "timeGetTime", m_timeGetTime }, { "LoadCursorA", m_LoadCursorA },
    { 0, 0 }
};

/* ---- the core's view of this runtime ---- */
static int rt_cursor_image(uint32_t handle, madeline_cursor_t *out) {
    const hle_cursor_image_t *img = handle ? hle_cursor_image(handle) : NULL;
    if (!img) return 0;
    out->hot_x = img->hot_x, out->hot_y = img->hot_y;
    memcpy(out->and_mask, img->and_mask, sizeof out->and_mask);
    memcpy(out->xor_mask, img->xor_mask, sizeof out->xor_mask);
    return 1;
}
static void rt_post_close(void) { hle_post_message(hle_first_hwnd(), WM_CLOSE, 0, 0); }
static uint32_t rt_peek_u32(uint32_t addr) { return MEM32(addr); }
static void rt_debug_win_info(void) {
    int l = 0, t = 0, r = 0, b = 0;
    uint32_t h = hle_first_hwnd();
    hle_window_screen_rect(h, &l, &t, &r, &b);
    fprintf(stderr, "[script] window %08X: %d,%d - %d,%d style %08X, at 320,240: %08X\n", h, l, t, r, b,
            hle_window_style(h), hle_window_at(320, 240, NULL, NULL));
}
static madeline_osk_mode_t rt_osk_mode(void) { return g_hooks && g_hooks->osk_mode ? g_hooks->osk_mode() : OSK_NONE; }
static uint32_t rt_screen_id(void) { return g_hooks && g_hooks->screen_id ? g_hooks->screen_id() : 0; }
static int rt_input_ready(void) { return g_hooks && g_hooks->input_ready ? g_hooks->input_ready() : 1; }

static const madeline_runtime_ops_t k_ops = {
    .input_mouse = hle_input_mouse,
    .input_key = hle_input_key,
    .input_position = hle_input_position,
    .type_key = madeline_type,
    .cursor_shown = hle_cursor_shown,
    .current_cursor = hle_current_cursor,
    .cursor_image = rt_cursor_image,
    .post_close = rt_post_close,
    .post_message = hle_post_message,
    .peek_u32 = rt_peek_u32,
    .debug_win_info = rt_debug_win_info,
    .exit_guest = hle_exit,
    .block_begin = hle_block_begin,
    .block_end = hle_block_end,
    .present_surface = hle_gdi_window_surface,
    .present_touched = hle_gdi_window_touched,
    .osk_mode_query = rt_osk_mode,
    .screen_id = rt_screen_id,
    .input_ready = rt_input_ready,
};

/* ---- start ---- */
static void screen_settings_changed(const char *scale, int bars, int fullscreen) {
    madeline_ini_set("scale", scale);
    madeline_ini_set("bars", bars ? "blur" : "black");
    madeline_ini_set("fullscreen", fullscreen ? "1" : "0");
}

static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

int madeline_win32_main(const madeline_game_t *game, const madeline_win32_hooks_t *hooks, int argc, char **argv) {
    const char *cd = NULL;
    int headless = getenv("MADELINE_HEADLESS") != NULL, fullscreen = -1, skip_intro = -1, check_only = 0;
    madeline_game = game;
    g_hooks = hooks;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--fullscreen")) fullscreen = 1;
        else if (!strcmp(argv[i], "--windowed")) fullscreen = 0;
        else if (!strcmp(argv[i], "--skip-intro")) skip_intro = 1;
        else if (!strcmp(argv[i], "--intro")) skip_intro = 0;
        else if (!strcmp(argv[i], "--check")) check_only = 1;       /* is this the disc I was built for? exit 0 yes, 3 no */
        else if (argv[i][0] == '-') { fprintf(stderr, "madeline: unknown option %s\n", argv[i]); return 64; }
        else cd = argv[i];
    }
    if (skip_intro < 0 && getenv("MADELINE_SKIP_INTRO")) skip_intro = 1;

    /* The data folder (per system and game: platform.c) is the C: drive;
     * the settings file is in it. */
    char root[PATH_MAX], exe[PATH_MAX + 64], save[PATH_MAX + 64], cd_ini[PATH_MAX];
    madeline_game_data_dir(game, save, sizeof save);
    madeline_make_dirs(save);
    madeline_config_init(save);

    /* D: is the disc: the folder named on the command line, else MADELINE_CD,
     * else the one the launcher remembered (cd= in madeline.ini), else ./game/cd. */
    if (!cd) cd = getenv("MADELINE_CD");
    if (!cd && madeline_ini_get("cd", cd_ini, sizeof cd_ini) && cd_ini[0]) cd = cd_ini;
    if (!cd) cd = "game/cd";
    if (!realpath(cd, root)) {
        fprintf(stderr, "madeline: no game folder at '%s'.\n"
                        "Extract your own CD first: scripts/extract_iso.sh <your.iso>\n", cd);
        return 66;
    }
    snprintf(exe, sizeof exe, "%s/%s", root, game->exe_relpath);
    if (!exists(exe)) {
        fprintf(stderr, "madeline: %s not found - is '%s' the extracted CD?\n", exe, root);
        return 66;
    }
    {
        /* This program is the game's code, lifted from one particular EXE; it
         * reads that file again for its data. Another build of the game needs
         * its own lift: rebuild with `make CD=<that disc>`. */
        uint32_t crc, size;
        if (!madeline_file_cksum(exe, &crc, &size) || crc != madeline_lift_cksum || size != madeline_lift_size) {
            fprintf(stderr, "madeline: this program was built from a different %s than the one in '%s'.\n"
                            "Rebuild it for this disc (the launcher does it), or: make CD='%s'\n", game->exe_relpath, root, root);
            return 3;
        }
        if (check_only) return 0;
    }

    char scale[32] = "smooth", bars[32] = "blur";
    int smooth;
    if (fullscreen < 0) fullscreen = madeline_ini_flag("fullscreen", 0);
    if (skip_intro < 0) skip_intro = madeline_ini_flag("skip_intro", 0);
    smooth = madeline_ini_flag("smooth", 1) && !getenv("MADELINE_RAW");
    madeline_ini_get("scale", scale, sizeof scale);
    madeline_ini_get("bars", bars, sizeof bars);
    madeline_headless = headless;
    if (getenv("MADELINE_SOUNDFONT")) snprintf(madeline_soundfont, sizeof madeline_soundfont, "%s", getenv("MADELINE_SOUNDFONT"));
    else madeline_ini_get("soundfont", madeline_soundfont, sizeof madeline_soundfont);
    if (hooks && hooks->prepare) hooks->prepare(save, skip_intro);

    if (hooks && hooks->shims) win32hle_register(hooks->shims);   /* ours first: the first of a name wins */
    win32hle_register(madeline_win32_host_shims);
    win32hle_register(madeline_print32_shims);
    win32hle_register(madeline_gdi32_shims);
    win32hle_register(madeline_winmm32_shims);
    recomp_host_init();
    madeline_core_set_ops(&k_ops);
    madeline_gdi32_init();
    madeline_display_smooth(smooth);
    {
        char pointer[16] = "plain";
        madeline_ini_get("pointer", pointer, sizeof pointer);
        madeline_display_plain_pointer(strcmp(pointer, "game") != 0);
    }
    {
        /* upscale=xbr: the picture doubled with its edges redrawn (xbr.c). Off unless asked for. */
        char upscale[32] = "";
        const char *e = getenv("MADELINE_UPSCALE");
        if (e) snprintf(upscale, sizeof upscale, "%s", e); else madeline_ini_get("upscale", upscale, sizeof upscale);
        madeline_display_upscale(!strcmp(upscale, "xbr"));
    }
    /* The picture is 640x480 on a display many times that: it is scaled up
     * smoothly unless the player chose otherwise (F12), with a blur of itself
     * beside it where the screen is wider. */
    if (!hle_screen_scale(scale)) hle_screen_scale("smooth");
    hle_screen_bars(strcmp(bars, "black") != 0);
    hle_screen_settings_hook = screen_settings_changed;
    if (getenv("MADELINE_TRACE")) win32hle_trace = 1;
    hle_set_drive('D', root);
    hle_set_drive('C', save);

    /* The game opens some files by bare relative name ("mad400\\palanim.dat"):
     * it expects to be started in the disc's root. */
    if (chdir(root) != 0) { perror(root); return 66; }

    hle_set_module_path(exe);
    hle_set_command_line(hooks && hooks->command_line ? hooks->command_line : "D:\\GAME.EXE");

    hle_screen_confine(0);                      /* a point-and-click game in a window: the mouse is free to leave */
    if (hle_screen_open(game->title, fullscreen, headless) != 0 && !headless) {
        fprintf(stderr, "madeline: could not open a window\n");
        return 70;
    }
    madeline_pad_init(madeline_ini_flag("gamepad", 1));
    madeline_screenshots_init(save);
    madeline_print_init(save);
    hle_set_pump_hook(madeline_idle);           /* the presenter's pump, then ours */
    if (recomp_host_boot_permissive(exe) != 0) return 65;
    return (int)recomp_host_run();
}
