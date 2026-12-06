/*
 * user16.c - USER for a Win16 game: its window and messages, the mouse and
 * keys, the clock, the cursor, the caret, message boxes, wsprintf.
 *
 * The game has one window, made the size of the screen (640x480 here, so the
 * play area it centres is at 0,0). Its messages go through one queue:
 * the presenter's mouse and keys (screen16.c), the test script and pad
 * (src/core), and the game's own posts. MATE.EXE is clocked by a multimedia
 * timer whose callback broadcasts message 0xC000 (docs/NOTES-MATE.md, "The
 * loop, the timer and exit"): HWND_BROADCAST reaches this window, and a
 * GetMessage that is waiting runs the timers, so the tick arrives.
 *
 * The game waits in GetMessage, or by spinning on GetCurrentTime (a movie, a
 * line of speech). Both come to w16_idle, which sleeps out a spin within the
 * same millisecond, keeps the window's events moving, runs the timers and
 * moves everything the core moves while the game waits (sound, the script).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "win16_rt.h"

/* ------------------------------------------------------------ the clock and waiting */
uint32_t w16_now(void) { return (uint32_t)(madeline_clock_ns() / 1000000u); }

static void caret_tick(uint32_t now);
static void runtime_tick(uint32_t now) {
    caret_tick(now);
    if (w16_hooks && w16_hooks->tick) w16_hooks->tick(now);
}
uint32_t w16_idle(void) {
    static uint32_t last, same, pumped;
    uint32_t now = w16_now();
    if (now != last) last = now, same = 0;
    else if (++same >= 8) {
        usleep(300);
        now = w16_now();
        if (now != last) last = now, same = 0;
    }
    if (now - pumped >= 10) { pumped = now; hle_screen_pump(); }
    w16_timers_run(now);
    madeline_core_tick(now, runtime_tick);
    return now;
}
void USER_GETCURRENTTIME(CPU *cpu) { ARGS(0); RET(w16_idle()); }

/* ------------------------------------------------------------ the window */
static struct {
    int exists, visible, invalid;
    uint32_t wndproc;                       /* far pointer */
    uint16_t focus;
} g_win;
static char g_class[64];
static uint32_t g_class_proc;
static int g_quit, g_quit_code;

void USER_INITAPP(CPU *cpu) { ARGS(2); (void)W(); RET(1); }
void USER_REGISTERCLASS(CPU *cpu) {         /* (WNDCLASS far *) */
    ARGS(4);
    const uint8_t *wc = w16_ptr(L());
    if (!wc) RET(0);
    g_class_proc = (uint32_t)(wc[2] | wc[3] << 8) | (uint32_t)(wc[4] | wc[5] << 8) << 16;
    const char *name = w16_str((uint32_t)(wc[22] | wc[23] << 8) | (uint32_t)(wc[24] | wc[25] << 8) << 16);
    snprintf(g_class, sizeof g_class, "%s", name ? name : "");
    W16_TRACE("RegisterClass(%s): window procedure %04X:%04X\n", g_class, g_class_proc >> 16, g_class_proc & 0xFFFF);
    RET(1);
}
void USER_UNREGISTERCLASS(CPU *cpu) { ARGS(6); (void)L(); (void)W(); RET(1); }
void USER_CREATEWINDOW(CPU *cpu) {
    ARGS(30);
    uint32_t cls = L(), title = L(), style = L();
    int16_t x = SW(), y = SW(), w = SW(), h = SW();
    (void)cls; (void)title;
    W16_TRACE("CreateWindow(%s, style %08X, %d,%d %dx%d)\n", g_class, style, x, y, w, h);
    g_win.exists = 1, g_win.wndproc = g_class_proc, g_win.visible = (style & 0x10000000u) != 0, g_win.invalid = 1;
    RET(W16_HWND);
}
void USER_DESTROYWINDOW(CPU *cpu) {
    ARGS(2);
    uint16_t h = W();
    if (h != W16_HWND || !g_win.exists) RET(0);
    w16_send(W16_HWND, WM_DESTROY, 0, 0);
    g_win.exists = 0, g_win.visible = 0;
    RET(1);
}
void USER_SHOWWINDOW(CPU *cpu) {
    ARGS(4);
    (void)W(); uint16_t cmd = W();
    int was = g_win.visible;
    g_win.visible = cmd != 0;
    if (g_win.visible && !was) g_win.invalid = 1;
    RET(was);
}
void USER_UPDATEWINDOW(CPU *cpu) {
    ARGS(2);
    (void)W();
    if (g_win.exists && g_win.visible && g_win.invalid) w16_send(W16_HWND, WM_PAINT, 0, 0);
    RET(0);
}
void USER_INVALIDATERECT(CPU *cpu) { ARGS(8); (void)W(); (void)L(); (void)W(); g_win.invalid = 1; RET(0); }
void USER_SETFOCUS(CPU *cpu) { ARGS(2); uint16_t h = W(), was = g_win.focus; g_win.focus = h; RET(was); }
void USER_SETACTIVEWINDOW(CPU *cpu) { ARGS(2); (void)W(); RET(W16_HWND); }
void USER_GETWINDOWWORD(CPU *cpu) {         /* (hwnd, index): GWW_HINSTANCE -6 */
    ARGS(4);
    (void)W(); int16_t i = SW();
    RET(i == -6 ? madeline_ne_dgroup : 0);
}
void USER_ENUMTASKWINDOWS(CPU *cpu) {       /* (task, proc, lParam): the one window */
    ARGS(10);
    (void)W(); uint32_t proc = L(), lp = L();
    if (g_win.exists && proc) {
        uint16_t words[3] = { W16_HWND, (uint16_t)(lp >> 16), (uint16_t)lp };
        w16_call_far((uint16_t)(proc >> 16), (uint16_t)proc, words, 3);
    }
    RET(1);
}
void USER_GETSYSTEMMETRICS(CPU *cpu) {
    ARGS(2);
    switch (W()) {
    case 0: RET(MADELINE_SCR_W);                         /* SM_CXSCREEN: so the game's play area is at 0,0 */
    case 1: RET(MADELINE_SCR_H);
    case 4: RET(20);                                     /* SM_CYCAPTION */
    case 13: case 14: RET(32);                           /* SM_CXCURSOR, SM_CYCURSOR */
    case 19: RET(1);                                     /* SM_MOUSEPRESENT */
    }
    RET(0);
}
void USER_INTERSECTRECT(CPU *cpu) {         /* (dst, a, b): RECTs of four shorts */
    ARGS(12);
    uint8_t *d = w16_ptr(L()), *a = w16_ptr(L()), *b = w16_ptr(L());
    if (!d || !a || !b) RET(0);
    int16_t r[4], p[4], q[4];
    memcpy(p, a, 8), memcpy(q, b, 8);
    r[0] = p[0] > q[0] ? p[0] : q[0], r[1] = p[1] > q[1] ? p[1] : q[1];
    r[2] = p[2] < q[2] ? p[2] : q[2], r[3] = p[3] < q[3] ? p[3] : q[3];
    if (r[0] >= r[2] || r[1] >= r[3]) { memset(d, 0, 8); RET(0); }
    memcpy(d, r, 8);
    RET(1);
}
uint16_t w16_gdi_window_dc(void);           /* gdi16.c */
void w16_gdi_release_dc(uint16_t hdc);
void USER_BEGINPAINT(CPU *cpu) {            /* (hwnd, PAINTSTRUCT far *) -> hdc */
    ARGS(6);
    (void)W(); uint8_t *ps = w16_ptr(L());
    uint16_t hdc = w16_gdi_window_dc();
    if (ps) {
        int16_t rc[4] = { 0, 0, MADELINE_SCR_W, MADELINE_SCR_H };
        memset(ps, 0, 32);
        ps[0] = (uint8_t)hdc, ps[1] = (uint8_t)(hdc >> 8);
        memcpy(ps + 4, rc, 8);
    }
    g_win.invalid = 0;
    RET(hdc);
}
void USER_ENDPAINT(CPU *cpu) {
    ARGS(6);
    (void)W(); const uint8_t *ps = w16_ptr(L());
    if (ps) w16_gdi_release_dc((uint16_t)(ps[0] | ps[1] << 8));
    RET(0);
}

/* ------------------------------------------------------------ the queue */
typedef struct { uint16_t hwnd, msg, wparam; uint32_t lparam, time; int16_t x, y; } msg_t;
#define QMAX 512
static msg_t g_q[QMAX];
static int g_nq;
static int g_mx = MADELINE_SCR_W / 2, g_my = MADELINE_SCR_H / 2, g_buttons;
static uint8_t g_keys[256], g_latch[256];

void w16_post(uint16_t hwnd, uint16_t msg, uint16_t wparam, uint32_t lparam) {
    if (hwnd == HWND_BROADCAST || hwnd == 0) hwnd = W16_HWND;      /* every top-level window: this one */
    if (msg == WM_MOUSEMOVE && g_nq && g_q[g_nq - 1].msg == WM_MOUSEMOVE) g_nq--;   /* moves are not queued up */
    if (g_nq == QMAX) {
        if (msg == 0xC000u) return;                      /* a tick the game has not taken: one is enough */
        memmove(g_q, g_q + 1, sizeof g_q - sizeof *g_q), g_nq--;
    }
    msg_t *m = &g_q[g_nq++];
    m->hwnd = hwnd, m->msg = msg, m->wparam = wparam, m->lparam = lparam, m->time = w16_now();
    m->x = (int16_t)g_mx, m->y = (int16_t)g_my;
}
uint32_t w16_send(uint16_t hwnd, uint16_t msg, uint16_t wparam, uint32_t lparam) {
    if ((hwnd != W16_HWND && hwnd != HWND_BROADCAST) || !g_win.exists || !g_win.wndproc) return 0;
    uint16_t words[5] = { W16_HWND, msg, wparam, (uint16_t)(lparam >> 16), (uint16_t)lparam };
    return w16_call_far((uint16_t)(g_win.wndproc >> 16), (uint16_t)g_win.wndproc, words, 5);
}
static void put_msg(uint32_t fp, const msg_t *m) {   /* Win16 MSG: hwnd, message, wParam, lParam, time, pt */
    uint8_t *p = w16_ptr(fp);
    if (!p) return;
    memcpy(p, &m->hwnd, 2), memcpy(p + 2, &m->msg, 2), memcpy(p + 4, &m->wparam, 2);
    memcpy(p + 6, &m->lparam, 4), memcpy(p + 10, &m->time, 4), memcpy(p + 14, &m->x, 2), memcpy(p + 16, &m->y, 2);
}
/* The first message for the filter (min..max, both 0: any): 1 and *m. */
static int take(uint16_t lo, uint16_t hi, int remove, msg_t *m) {
    for (int i = 0; i < g_nq; i++) {
        uint16_t k = g_q[i].msg;
        if ((lo || hi) && (k < lo || k > hi)) continue;
        *m = g_q[i];
        if (remove) memmove(&g_q[i], &g_q[i + 1], (size_t)(g_nq - i - 1) * sizeof *g_q), g_nq--;
        return 1;
    }
    if (g_quit && (!(lo || hi) || (WM_QUIT >= lo && WM_QUIT <= hi))) {
        memset(m, 0, sizeof *m);
        m->msg = WM_QUIT, m->wparam = (uint16_t)g_quit_code, m->time = w16_now();
        if (remove) g_quit = 0;
        return 1;
    }
    if (g_win.exists && g_win.visible && g_win.invalid && (!(lo || hi) || (WM_PAINT >= lo && WM_PAINT <= hi))) {
        memset(m, 0, sizeof *m);                         /* WM_PAINT: when nothing else is waiting, until painted */
        m->hwnd = W16_HWND, m->msg = WM_PAINT, m->time = w16_now();
        return 1;
    }
    return 0;
}
void USER_GETMESSAGE(CPU *cpu) {            /* (MSG far *, hwnd, min, max) */
    ARGS(10);
    uint32_t out = L(); (void)W(); uint16_t lo = W(), hi = W();
    msg_t m;
    while (!take(lo, hi, 1, &m)) {
        w16_idle();
        if (!g_nq) { usleep(500); w16_idle(); }
    }
    put_msg(out, &m);
    RET(m.msg != WM_QUIT);
}
void USER_PEEKMESSAGE(CPU *cpu) {           /* (MSG far *, hwnd, min, max, flags: PM_REMOVE 1) */
    ARGS(12);
    uint32_t out = L(); (void)W(); uint16_t lo = W(), hi = W(), flags = W();
    msg_t m;
    /* A peek for one kind of message (the window procedure draining its
     * ticks) only looks; one for anything is a wait, and lets time pass. */
    if (!take(lo, hi, flags & 1, &m)) {
        if (!(lo || hi)) w16_idle();
        RET(0);
    }
    put_msg(out, &m);
    RET(1);
}
static int char_of(uint16_t vk) {           /* what TranslateMessage makes of a key: 0 none */
    int shift = g_keys[0x10] != 0;
    if (vk >= 'A' && vk <= 'Z') return shift ? vk : vk + 32;
    if (vk >= '0' && vk <= '9' && !shift) return vk;
    if (vk >= 0x60 && vk <= 0x69) return '0' + vk - 0x60;     /* the keypad */
    switch (vk) {
    case 0x08: case 0x09: case 0x0D: case 0x1B: case 0x20: return vk;
    case 0xBE: return '.';
    case 0xBC: return ',';
    case 0xBD: return '-';
    case 0xDE: return shift ? '"' : '\'';
    }
    return 0;
}
void USER_TRANSLATEMESSAGE(CPU *cpu) {
    ARGS(4);
    const uint8_t *p = w16_ptr(L());
    if (!p) RET(0);
    uint16_t msg = (uint16_t)(p[2] | p[3] << 8), vk = (uint16_t)(p[4] | p[5] << 8);
    int c = msg == WM_KEYDOWN ? char_of(vk) : 0;
    if (!c) RET(0);
    /* WM_CHAR is the next message the game gets */
    if (g_nq == QMAX) g_nq--;
    memmove(g_q + 1, g_q, (size_t)g_nq * sizeof *g_q), g_nq++;
    g_q[0].hwnd = W16_HWND, g_q[0].msg = WM_CHAR, g_q[0].wparam = (uint16_t)c;
    g_q[0].lparam = (uint32_t)(p[6] | p[7] << 8) | (uint32_t)(p[8] | p[9] << 8) << 16, g_q[0].time = w16_now();
    g_q[0].x = (int16_t)g_mx, g_q[0].y = (int16_t)g_my;
    RET(1);
}
void USER_DISPATCHMESSAGE(CPU *cpu) {
    ARGS(4);
    const uint8_t *p = w16_ptr(L());
    if (!p) RET(0);
    uint16_t hwnd = (uint16_t)(p[0] | p[1] << 8), msg = (uint16_t)(p[2] | p[3] << 8), wp = (uint16_t)(p[4] | p[5] << 8);
    uint32_t lp = (uint32_t)(p[6] | p[7] << 8) | (uint32_t)(p[8] | p[9] << 8) << 16;
    static int msg_trace = -1;
    if (msg_trace < 0) msg_trace = getenv("HLE_MSGTRACE") != NULL;
    if (msg_trace && msg != 0xC000u && msg != WM_MOUSEMOVE) fprintf(stderr, "[msg] %04X wParam %04X lParam %08X\n", msg, wp, lp);
    RET(w16_send(hwnd, msg, wp, lp));
}
void USER_POSTMESSAGE(CPU *cpu) {
    ARGS(10);
    uint16_t h = W(), msg = W(), wp = W(); uint32_t lp = L();
    w16_post(h, msg, wp, lp);
    RET(1);
}
void USER_SENDMESSAGE(CPU *cpu) {
    ARGS(10);
    uint16_t h = W(), msg = W(), wp = W(); uint32_t lp = L();
    RET(w16_send(h, msg, wp, lp));
}
void USER_POSTQUITMESSAGE(CPU *cpu) { ARGS(2); g_quit_code = SW(); g_quit = 1; RET(0); }
/* What the game leaves to Windows. Its close (the window's button, Cmd+Q) is
 * WM_CLOSE, which the game answers itself ("Exit?"); if it did not, Windows
 * would destroy the window. */
void USER_DEFWINDOWPROC(CPU *cpu) {
    ARGS(10);
    uint16_t h = W(), msg = W(), wp = W(); (void)L();
    switch (msg) {
    case WM_CLOSE:
        if (g_win.exists) { w16_send(h, WM_DESTROY, 0, 0); g_win.exists = 0; }
        RET(0);
    case WM_SYSCOMMAND: if ((wp & 0xFFF0u) == 0xF060u) w16_post(h, WM_CLOSE, 0, 0); RET(0);
    case WM_PAINT: g_win.invalid = 0; RET(0);
    case 0x0014: RET(1);                                 /* WM_ERASEBKGND */
    case 0x0011: RET(1);                                 /* WM_QUERYENDSESSION */
    }
    RET(0);
}

/* ------------------------------------------------------------ input */
void w16_input_mouse(uint32_t msg, int x, int y) {
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= MADELINE_SCR_W) x = MADELINE_SCR_W - 1;
    if (y >= MADELINE_SCR_H) y = MADELINE_SCR_H - 1;
    g_mx = x, g_my = y;
    if (msg == WM_LBUTTONDOWN) g_buttons |= 1, g_latch[1] = 1;
    else if (msg == WM_LBUTTONUP) g_buttons &= ~1;
    else if (msg == WM_RBUTTONDOWN) g_buttons |= 2, g_latch[2] = 1;
    else if (msg == WM_RBUTTONUP) g_buttons &= ~2;
    else if (msg != WM_MOUSEMOVE) return;                /* a double click (the class does not ask for them) */
    if (!g_win.exists) return;
    w16_post(W16_HWND, (uint16_t)msg, (uint16_t)((g_buttons & 1 ? 1 : 0) | (g_buttons & 2 ? 2 : 0) | (g_keys[0x10] ? 4 : 0)),
             (uint32_t)(uint16_t)x | (uint32_t)(uint16_t)y << 16);
}
void w16_input_key(int down, uint32_t vk, uint32_t scan) {
    if (vk > 255) return;
    if (down) { if (!g_keys[vk]) g_latch[vk] = 1; g_keys[vk] = 1; }
    else g_keys[vk] = 0;
    if (!g_win.exists) return;
    if (vk == 0x12 || vk == 0x79) return;                /* Alt and F10: the system's */
    w16_post(W16_HWND, down ? WM_KEYDOWN : WM_KEYUP, (uint16_t)vk, 1u | (scan & 0xFFu) << 16 | (down ? 0 : 0xC0000000u));
}
void w16_input_position(int *x, int *y) { *x = g_mx, *y = g_my; }
void w16_type_key(uint32_t vk, int shifted) {
    if (shifted) w16_input_key(1, 0x10, 0x2A);
    w16_input_key(1, vk, 0);
    w16_input_key(0, vk, 0);
    if (shifted) w16_input_key(0, 0x10, 0x2A);
}
/* A key that went down and up between two looks still reads as down once:
 * movies are skipped by polling Escape and Enter (seg 10). */
void USER_GETASYNCKEYSTATE(CPU *cpu) {
    ARGS(2);
    uint16_t vk = W() & 0xFF;
    int down = vk == 1 ? (g_buttons & 1) : vk == 2 ? (g_buttons & 2) != 0 : g_keys[vk];
    uint16_t r = (uint16_t)((down || g_latch[vk] ? 0x8000u : 0) | (g_latch[vk] ? 1u : 0));
    g_latch[vk] = 0;
    RET(r);
}
void USER_GETCURSORPOS(CPU *cpu) {
    ARGS(4);
    uint8_t *p = w16_ptr(L());
    if (p) { int16_t pt[2] = { (int16_t)g_mx, (int16_t)g_my }; memcpy(p, pt, 4); }
    RET(0);
}

/* ------------------------------------------------------------ the cursor */
#define MAX_CURSORS 40
static struct { uint16_t handle, id; int has; madeline_cursor_t img; } g_cur[MAX_CURSORS];
static int g_ncur, g_show_count;
static uint16_t g_cursor;
void USER_LOADCURSOR(CPU *cpu) {            /* (hinst, name): the same handle for the same cursor */
    ARGS(6);
    uint16_t inst = W(); uint32_t name = L();
    if (name > 0xFFFFu) RET(0x0B00u);                    /* by name: not in this game */
    uint16_t id = (uint16_t)name;
    if (!inst) RET(0x0B00u + (id & 0x00FFu));            /* a system cursor (IDC_ARROW, IDC_WAIT): the plain arrow */
    for (int i = 0; i < g_ncur; i++) if (g_cur[i].id == id) RET(g_cur[i].handle);
    if (g_ncur == MAX_CURSORS) RET(0x0B00u);
    g_cur[g_ncur].id = id, g_cur[g_ncur].handle = (uint16_t)(0x0C00u + g_ncur);
    g_cur[g_ncur].has = w16_ne_cursor(id, &g_cur[g_ncur].img);
    if (!g_cur[g_ncur].has) fprintf(stderr, "[win16] LoadCursor(%u): no such cursor\n", id);
    RET(g_cur[g_ncur++].handle);
}
/* No class cursor, and nothing resets it on WM_SETCURSOR: the game's choice stands. */
void USER_SETCURSOR(CPU *cpu) { ARGS(2); uint16_t was = g_cursor; g_cursor = W(); RET(was); }
void USER_SHOWCURSOR(CPU *cpu) { ARGS(2); g_show_count += W() ? 1 : -1; RET((uint16_t)g_show_count); }
void USER_LOADICON(CPU *cpu) { ARGS(6); (void)W(); (void)L(); RET(0x0D01u); }
int w16_cursor_shown(void) { return g_show_count >= 0 && g_cursor != 0; }
uint32_t w16_current_cursor(void) { return g_cursor; }
int w16_cursor_image(uint32_t handle, madeline_cursor_t *out) {
    for (int i = 0; i < g_ncur; i++) if (g_cur[i].handle == handle && g_cur[i].has) { *out = g_cur[i].img; return 1; }
    return 0;
}

/* ------------------------------------------------------------ the caret
 * Text entry (the game's name fields) uses Windows' caret: a block inverted
 * on the screen, blinking. Here it is inverted in the screen's indices
 * (XOR 0xFF, as Windows does on a palette device) every half second; a
 * drawing over it takes it away until the next blink. */
static struct { int exists, shown, drawn, x, y, w, h; uint32_t at; } g_caret;
static void caret_flip(void) {
    uint8_t *s = madeline_display_indices();
    for (int j = 0; j < g_caret.h; j++)
        for (int i = 0; i < g_caret.w; i++) {
            int x = g_caret.x + i, y = g_caret.y + j;
            if (x >= 0 && y >= 0 && x < MADELINE_SCR_W && y < MADELINE_SCR_H) s[y * MADELINE_SCR_W + x] ^= 0xFF;
        }
    g_caret.drawn = !g_caret.drawn;
    madeline_display_damage(g_caret.x, g_caret.y, g_caret.x + g_caret.w, g_caret.y + g_caret.h);
}
static void caret_hide(void) { if (g_caret.drawn) caret_flip(); }
void w16_caret_overwritten(int x0, int y0, int x1, int y1) {
    if (g_caret.drawn && x0 < g_caret.x + g_caret.w && x1 > g_caret.x && y0 < g_caret.y + g_caret.h && y1 > g_caret.y) g_caret.drawn = 0;
}
static void caret_tick(uint32_t now) {
    if (!g_caret.exists || g_caret.shown <= 0) return;
    if (now - g_caret.at < 500) return;
    g_caret.at = now;
    caret_flip();
}
void USER_CREATECARET(CPU *cpu) {           /* (hwnd, bitmap, width, height) */
    ARGS(8);
    (void)W(); (void)W(); int16_t w = SW(), h = SW();
    caret_hide();
    g_caret.exists = 1, g_caret.shown = 0, g_caret.drawn = 0, g_caret.w = w > 0 ? w : 1, g_caret.h = h > 0 ? h : 16;
    RET(0);
}
void USER_SETCARETPOS(CPU *cpu) { ARGS(4); int16_t x = SW(), y = SW(); caret_hide(); g_caret.x = x, g_caret.y = y; RET(0); }
void USER_SHOWCARET(CPU *cpu) { ARGS(2); (void)W(); if (g_caret.exists && ++g_caret.shown == 1) { g_caret.at = w16_now(); caret_flip(); } RET(0); }
void USER_HIDECARET(CPU *cpu) { ARGS(2); (void)W(); if (g_caret.exists && g_caret.shown-- == 1) caret_hide(); RET(0); }
void USER_DESTROYCARET(CPU *cpu) { ARGS(0); caret_hide(); memset(&g_caret, 0, sizeof g_caret); RET(1); }

/* ------------------------------------------------------------ text */
void USER_MESSAGEBOX(CPU *cpu) {            /* (hwnd, text, caption, type) */
    ARGS(12);
    (void)W(); uint32_t t = L(), c = L(); uint16_t type = W();
    const char *text = w16_str(t) ? w16_str(t) : "", *caption = w16_str(c) ? w16_str(c) : "Madeline";
    RET(madeline_msgbox(caption, text, type));
}
void USER_LOADSTRING(CPU *cpu) {            /* (hinst, id, buffer, size) -> length */
    ARGS(10);
    (void)W(); uint16_t id = W(); uint32_t buf = L(); int16_t n = SW();
    char *out = (char *)w16_ptr(buf);
    if (!out || n <= 0) RET(0);
    out[0] = 0;
    RET(w16_ne_string(id, out, (size_t)n));
}
/* wsprintf(buffer, format, ...): cdecl, so the caller takes its arguments
 * back; they are read upwards from the first. %s is always a far pointer. */
void USER__WSPRINTF(CPU *cpu) {
    uint16_t at = (uint16_t)(cpu->sp + 4);
    uint32_t bufp = mem_read32(cpu, cpu->ss, at), fmtp = mem_read32(cpu, cpu->ss, (uint16_t)(at + 4));
    char *out = (char *)w16_ptr(bufp), tmp[1100];
    const char *f = w16_str(fmtp);
    size_t n = 0;
    at = (uint16_t)(at + 8);
    if (!out || !f) { cpu->ax = 0; cpu->sp = (uint16_t)(cpu->sp + 4); return; }
    while (*f && n < 1024) {
        if (*f != '%') { tmp[n++] = *f++; continue; }
        char spec[32];
        int k = 0, is_long = 0;
        spec[k++] = *f++;
        while (*f && strchr("-#0 +", *f) && k < 20) spec[k++] = *f++;
        while (*f >= '0' && *f <= '9' && k < 24) spec[k++] = *f++;
        if (*f == '.') { spec[k++] = *f++; while (*f >= '0' && *f <= '9' && k < 28) spec[k++] = *f++; }
        if (*f == 'l' || *f == 'L') is_long = 1, f++;
        char conv = *f ? *f++ : 0;
        char piece[300];
        piece[0] = 0;
        switch (conv) {
        case 'd': case 'i': case 'u': case 'x': case 'X': {
            uint32_t v;
            if (is_long) v = mem_read32(cpu, cpu->ss, at), at = (uint16_t)(at + 4);
            else { v = mem_read16(cpu, cpu->ss, at), at = (uint16_t)(at + 2); if (conv == 'd' || conv == 'i') v = (uint32_t)(int32_t)(int16_t)v; }
            spec[k++] = conv == 'i' ? 'd' : conv, spec[k] = 0;
            snprintf(piece, sizeof piece, spec, v);
            break;
        }
        case 'c': {
            uint16_t v = mem_read16(cpu, cpu->ss, at);
            at = (uint16_t)(at + 2);
            piece[0] = (char)v, piece[1] = 0;
            break;
        }
        case 's': {
            const char *s = w16_str(mem_read32(cpu, cpu->ss, at));
            at = (uint16_t)(at + 4);
            spec[k++] = 's', spec[k] = 0;
            snprintf(piece, sizeof piece, spec, s ? s : "(null)");
            break;
        }
        case '%': piece[0] = '%', piece[1] = 0; break;
        default: break;
        }
        for (const char *p = piece; *p && n < 1024; p++) tmp[n++] = *p;
    }
    tmp[n] = 0;
    memcpy(out, tmp, n + 1);
    cpu->ax = (uint16_t)n, cpu->dx = 0;
    cpu->sp = (uint16_t)(cpu->sp + 4);
}
