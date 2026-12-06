/*
 * host16.c - the Win16 runtime's host: an NE game lifted by pcrecomp
 * (tools/ne), run on its runtime/win16/cpu.h, with this project's core for
 * its screen, sound and input, and this folder for Windows 3.1.
 *
 *   <engine> [--skip-intro|--intro] [--fullscreen|--windowed] [--headless] [--check] <path to the extracted CD>
 *
 * The same choices can be kept in madeline.ini in the data folder; the
 * command line wins. --check says whether the disc's EXE is the one this
 * program was lifted from (exit 0), another (3), or missing (66).
 *
 * This file starts the game (the disc as D:, the data folder as C:, the
 * settings, the NE's segments from the disc), runs the lifted code's
 * indirect calls and interrupts, calls into the guest for the window and
 * timer procedures, answers the registry (SHELL) and WIN87EM, and is the
 * core's way back into the runtime (madeline_runtime_ops_t).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>
#include <sys/stat.h>
#include "win16_rt.h"

static CPU g_cpu;
CPU *w16 = &g_cpu;
const madeline_win16_hooks_t *w16_hooks;
int w16_trace;

/* ------------------------------------------------------------ what the lifted code links to */
const char *g_fn_ring[RECOMP_FN_RING_SIZE];
unsigned g_fn_ring_pos;
int g_fncount, g_watch_ds;
uint16_t g_wsel;
void recomp_fn_hit(const char *n) { (void)n; }
void recomp_sel_write(uint16_t seg, uint16_t off, uint16_t val) { (void)seg; (void)off; (void)val; }
void dump_fn_ring(int n) {
    if (n <= 0 || n > 32) n = 16;
    fprintf(stderr, "[win16] the last lifted functions entered, newest first:\n");
    for (int i = 0; i < n && (unsigned)i < g_fn_ring_pos; i++) {
        const char *fn = g_fn_ring[(g_fn_ring_pos - 1 - (unsigned)i) & (RECOMP_FN_RING_SIZE - 1)];
        if (fn) fprintf(stderr, "[win16]   %s\n", fn);
    }
}
static void die(const char *what) {
    fflush(stdout);
    fprintf(stderr, "FATAL: %s\n", what);
    dump_fn_ring(16);
    w16_exit(70);
}
void recomp_unreachable(const char *seg, unsigned off) {
    char b[96];
    snprintf(b, sizeof b, "no lifted function at seg%s:%04X (a branch the lift did not decode)", seg, off);
    die(b);
}
void recomp_div0(const char *kind) {
    char b[96];
    snprintf(b, sizeof b, "divide by zero (%s): the game would have stopped here on Windows too", kind ? kind : "?");
    die(b);
}
void dispatch_far(CPU *cpu, uint16_t seg, uint16_t off) {
    if (recomp_dispatch_lookup(cpu, seg, off)) return;
    char b[96];
    snprintf(b, sizeof b, "no lifted function at %04X:%04X (a far call through a pointer)", seg, off);
    die(b);
}
void dispatch_near(CPU *cpu, uint16_t seg, uint16_t off) {
    if (recomp_dispatch_lookup(cpu, seg, off)) return;
    char b[96];
    snprintf(b, sizeof b, "no lifted function at %04X:%04X (a near call through a pointer)", seg, off);
    die(b);
}

/* ------------------------------------------------------------ calling the guest */
uint32_t w16_call_far(uint16_t sel, uint16_t off, const uint16_t *words, int n) {
    CPU saved = *w16;
    for (int i = 0; i < n; i++) push16(w16, words[i]);
    push16(w16, 0xFFFF);                                 /* a far return address nobody follows: the C return is the RETF */
    push16(w16, 0x0000);
    w16->ds = madeline_ne_dgroup, w16->cs = sel;
    if (!recomp_dispatch_lookup(w16, sel, off)) {
        char b[96];
        snprintf(b, sizeof b, "no lifted function at %04X:%04X (a callback)", sel, off);
        die(b);
    }
    if (w16->sp != saved.sp) {
        static int said;
        if (!said++) fprintf(stderr, "[win16] the callback at %04X:%04X left the stack %d bytes out\n", sel, off, (int)(int16_t)(w16->sp - saved.sp));
    }
    uint32_t r = (uint32_t)w16->ax | (uint32_t)w16->dx << 16;
    *w16 = saved;
    return r;
}
void w16_exit(int code) {
    static int leaving;
    if (leaving++) exit(code);
    if (madeline_wave_is_open()) madeline_wave_close();
    madeline_mci_close();
    fflush(stdout);
    fflush(stderr);
    exit(code);
}

/* ------------------------------------------------------------ SHELL: the registry */
/* Win16's registry is HKEY_CLASSES_ROOT only, one value a key. A key the game
 * opens is remembered by its path; the game's own file says what is there. */
#define HKEY_CLASSES_ROOT 1u
#define MAX_KEYS 16
static char g_keys[MAX_KEYS][128];
static int key_path(uint32_t hkey, const char *sub, char *out, size_t n) {
    const char *base = hkey == HKEY_CLASSES_ROOT ? "" : hkey >= 0x100u && hkey < 0x100u + MAX_KEYS && g_keys[hkey - 0x100u][0] ? g_keys[hkey - 0x100u] : NULL;
    if (!base) return 0;
    snprintf(out, n, "%s%s%s", base, base[0] && sub && sub[0] ? "\\" : "", sub ? sub : "");
    return 1;
}
void SHELL_REGOPENKEY(CPU *cpu) {               /* (HKEY, subkey, HKEY far *) */
    ARGS(12);
    uint32_t hkey = L(); const char *sub = w16_str(L()); uint8_t *out = w16_ptr(L());
    char path[128];
    if (!key_path(hkey, sub, path, sizeof path)) RET(2u /* ERROR_BADKEY */);
    for (int i = 0; i < MAX_KEYS; i++) if (!g_keys[i][0] || !strcmp(g_keys[i], path)) {
        snprintf(g_keys[i], sizeof g_keys[i], "%s", path);
        uint32_t h = 0x100u + (uint32_t)i;
        if (out) memcpy(out, &h, 4);
        RET(0);
    }
    RET(2u);
}
void SHELL_REGQUERYVALUE(CPU *cpu) {            /* (HKEY, subkey, value, LONG far *size) */
    ARGS(16);
    uint32_t hkey = L(); const char *sub = w16_str(L()); char *val = (char *)w16_ptr(L()); uint8_t *pcb = w16_ptr(L());
    char path[128], v[260];
    if (!key_path(hkey, sub, path, sizeof path) || !w16_hooks || !w16_hooks->registry || !w16_hooks->registry(path, v, sizeof v)) {
        W16_TRACE("RegQueryValue(%s): none\n", path);
        RET(2u /* ERROR_BADKEY */);
    }
    int32_t cb = 0;
    if (pcb) memcpy(&cb, pcb, 4);
    int32_t need = (int32_t)strlen(v) + 1;
    if (val && cb > 0) { int32_t k = need < cb ? need : cb; memcpy(val, v, (size_t)k); val[k - 1] = 0; }
    if (pcb) memcpy(pcb, &need, 4);
    if (getenv("HLE_FILETRACE")) fprintf(stderr, "[reg] HKCR\\%s = \"%s\"\n", path, v);
    RET(0);
}
void SHELL_REGCLOSEKEY(CPU *cpu) { ARGS(4); (void)L(); RET(0); }

/* WIN87EM's __fpMath (register call, BX the function): Borland's RTL starts
 * and stops the emulator with it. The x87 instructions are lifted as they are,
 * as on a machine with an FPU, so there is nothing to do: AX 0, all is well. */
void WIN87EM___FPMATH(CPU *cpu) { cpu->ax = 0; cpu->sp = (uint16_t)(cpu->sp + 4); }

/* ------------------------------------------------------------ the core's view */
static void rt_post_close(void) { w16_post(W16_HWND, WM_CLOSE, 0, 0); }
static void rt_post_message(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp) { w16_post((uint16_t)hwnd, (uint16_t)msg, (uint16_t)wp, lp); }
/* `peek ADDR`: below 64 KB an offset in DGROUP, else selector:offset. */
static uint32_t rt_peek_u32(uint32_t addr) {
    const uint8_t *p = addr < 0x10000u ? w16_ptr2(madeline_ne_dgroup, (uint16_t)addr) : w16_ptr(addr);
    uint32_t v = 0;
    if (p) memcpy(&v, p, 4);
    return v;
}
static void rt_debug_win_info(void) {
    fprintf(stderr, "[script] window %04X: 0,0 - %d,%d; DS %04X SS:SP %04X:%04X\n", W16_HWND, MADELINE_SCR_W, MADELINE_SCR_H, w16->ds, w16->ss, w16->sp);
}
static void rt_nothing(void) {}
static madeline_osk_mode_t rt_osk_mode(void) { return OSK_NONE; }
static uint32_t rt_screen_id(void) { return w16_hooks && w16_hooks->screen_id ? w16_hooks->screen_id() : 0; }
static int rt_input_ready(void) { return w16_hooks && w16_hooks->input_ready ? w16_hooks->input_ready() : 1; }
static const madeline_runtime_ops_t k_ops = {
    .input_mouse = w16_input_mouse,
    .input_key = w16_input_key,
    .input_position = w16_input_position,
    .type_key = w16_type_key,
    .cursor_shown = w16_cursor_shown,
    .current_cursor = w16_current_cursor,
    .cursor_image = w16_cursor_image,
    .post_close = rt_post_close,
    .post_message = rt_post_message,
    .peek_u32 = rt_peek_u32,
    .debug_win_info = rt_debug_win_info,
    .exit_guest = w16_exit,
    .block_begin = rt_nothing,
    .block_end = rt_nothing,
    .present_surface = w16_present_surface,
    .present_touched = w16_present_touched,
    .osk_mode_query = rt_osk_mode,
    .screen_id = rt_screen_id,
    .input_ready = rt_input_ready,
};

/* ------------------------------------------------------------ start */
static void screen_settings_changed(const char *scale, int bars, int fullscreen) {
    madeline_ini_set("scale", scale);
    madeline_ini_set("bars", bars ? "blur" : "black");
    madeline_ini_set("fullscreen", fullscreen ? "1" : "0");
}
static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

#define GUEST_MEMORY (96u * 1024u * 1024u)

int madeline_win16_main(const madeline_game_t *game, const madeline_win16_hooks_t *hooks, int argc, char **argv) {
    const char *cd = NULL;
    int headless = getenv("MADELINE_HEADLESS") != NULL, fullscreen = -1, skip_intro = -1, check_only = 0;
    madeline_game = game;
    w16_hooks = hooks;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--fullscreen")) fullscreen = 1;
        else if (!strcmp(argv[i], "--windowed")) fullscreen = 0;
        else if (!strcmp(argv[i], "--skip-intro")) skip_intro = 1;
        else if (!strcmp(argv[i], "--intro")) skip_intro = 0;
        else if (!strcmp(argv[i], "--check")) check_only = 1;
        else if (argv[i][0] == '-') { fprintf(stderr, "madeline: unknown option %s\n", argv[i]); return 64; }
        else cd = argv[i];
    }
    if (skip_intro < 0 && getenv("MADELINE_SKIP_INTRO")) skip_intro = 1;

    char root[PATH_MAX], exe[PATH_MAX + 64], save[PATH_MAX + 64], cd_ini[PATH_MAX];
    madeline_game_data_dir(game, save, sizeof save);
    madeline_make_dirs(save);
    madeline_config_init(save);

    /* D: is the disc: the folder named on the command line, else MADELINE_CD,
     * else the one the launcher remembered (cd= in madeline.ini), else ./game/mate-cd. */
    if (!cd) cd = getenv("MADELINE_CD");
    if (!cd && madeline_ini_get("cd", cd_ini, sizeof cd_ini) && cd_ini[0]) cd = cd_ini;
    if (!cd) cd = "game/mate-cd";
    if (!realpath(cd, root)) {
        fprintf(stderr, "madeline: no game folder at '%s'.\nExtract your own CD first.\n", cd);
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
         * its own lift. */
        uint32_t crc, size;
        if (!madeline_file_cksum(exe, &crc, &size) || crc != madeline_lift_cksum || size != madeline_lift_size) {
            fprintf(stderr, "madeline: this program was built from a different %s than the one in '%s'.\n"
                            "Rebuild it for this disc, or: make GAME=mate CD='%s'\n", game->exe_relpath, root, root);
            return 3;
        }
        if (check_only) return 0;
    }

    char scale[32] = "smooth", bars[32] = "blur";
    if (fullscreen < 0) fullscreen = madeline_ini_flag("fullscreen", 0);
    if (skip_intro < 0) skip_intro = madeline_ini_flag("skip_intro", 0);
    int smooth = madeline_ini_flag("smooth", 1) && !getenv("MADELINE_RAW");
    madeline_ini_get("scale", scale, sizeof scale);
    madeline_ini_get("bars", bars, sizeof bars);
    madeline_headless = headless;
    w16_trace = getenv("MADELINE_TRACE") != NULL;
    if (getenv("MADELINE_SOUNDFONT")) snprintf(madeline_soundfont, sizeof madeline_soundfont, "%s", getenv("MADELINE_SOUNDFONT"));
    else madeline_ini_get("soundfont", madeline_soundfont, sizeof madeline_soundfont);

    /* The machine: memory, then the game's segments from its EXE. */
    cpu_init(w16);
    w16_mem_init(GUEST_MEMORY);
    if (!w16_ne_open(exe) || !w16_ne_load()) {
        fprintf(stderr, "madeline: %s does not have the segments this program was lifted with\n", exe);
        return 3;
    }
    w16_files_init(root, save);
    if (hooks && hooks->prepare) hooks->prepare(save, root, skip_intro);

    madeline_core_set_ops(&k_ops);
    w16_gdi_init();
    madeline_display_smooth(smooth);
    {
        char pointer[16] = "plain";
        madeline_ini_get("pointer", pointer, sizeof pointer);
        madeline_display_plain_pointer(strcmp(pointer, "game") != 0);
    }
    {
        char upscale[32] = "";
        const char *e = getenv("MADELINE_UPSCALE");
        if (e) snprintf(upscale, sizeof upscale, "%s", e); else madeline_ini_get("upscale", upscale, sizeof upscale);
        madeline_display_upscale(!strcmp(upscale, "xbr"));
    }
    if (!hle_screen_scale(scale)) hle_screen_scale("smooth");
    hle_screen_bars(strcmp(bars, "black") != 0);
    hle_screen_settings_hook = screen_settings_changed;
    hle_screen_confine(0);
    if (hle_screen_open(game->title, fullscreen, headless) != 0 && !headless) {
        fprintf(stderr, "madeline: could not open a window\n");
        return 70;
    }
    madeline_pad_init(madeline_ini_flag("gamepad", 1));
    madeline_screenshots_init(save);

    /* The task, as Windows starts one: DS = SS = DGROUP (the instance), the
     * stack at its top, ES the PSP, BX the stack's size and CX the heap's. */
    uint16_t sp = madeline_ne_entry_sp;
    w16_local_init(madeline_ne_dgroup, sp, 0xFFF0u);
    w16->cs = madeline_ne_entry_cs, w16->ip = madeline_ne_entry_ip;
    w16->ds = w16->ss = madeline_ne_dgroup, w16->sp = sp;
    w16->es = w16_task_psp();
    w16->bx = madeline_ne_stack_size, w16->cx = madeline_ne_heap_size;
    w16->di = madeline_ne_dgroup, w16->si = 0, w16->ax = 0, w16->bp = 0;
    push16(w16, 0xFFFF);
    push16(w16, 0x0000);
    if (!recomp_dispatch_lookup(w16, madeline_ne_entry_cs, madeline_ne_entry_ip)) {
        fprintf(stderr, "madeline: no lifted code at the entry point %u:%04X (an empty lift?)\n", madeline_ne_entry_cs, madeline_ne_entry_ip);
        return 65;
    }
    w16_exit(w16->al);
    return 0;
}
