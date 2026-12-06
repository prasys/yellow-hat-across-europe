/*
 * screen16.c - what win32hle's SDL presenter (screen.o) asks of the runtime
 * it shows, answered by the Win16 runtime.
 *
 * The presenter is the one piece of win32hle this runtime links: the window,
 * its scaling (F12), blurred bars, full screen (F11), and the mouse and keys
 * as Windows messages, the same as for the Win32 game. It was written to sit
 * on win32hle, so it calls back into it by these names (hle_input_mouse,
 * hle_gdi_window_frame ...); here they are this runtime's queue and the
 * core's picture. None of win32hle's guest CPU or memory is involved.
 *
 * The declarations are repeated, not included: win32hle.h brings the
 * 32-bit runtime's headers, whose data would be defined twice.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "win16_rt.h"

/* ---- the picture the presenter shows (display.c hands it over) ---- */
static uint8_t *g_px;
static int g_w, g_h, g_pitch, g_bpp;
static volatile unsigned g_seq;
void (*hle_gdi_window_hook)(void);
void (*hle_dd_primary_hook)(void);
void (*hle_cursor_hook)(int x, int y);
void (*hle_input_relative_hook)(int on);

void w16_present_surface(uint8_t *px, int w, int h, int pitch, int bpp) { g_px = px, g_w = w, g_h = h, g_pitch = pitch, g_bpp = bpp; g_seq++; }
void w16_present_touched(void) { g_seq++; if (hle_gdi_window_hook) hle_gdi_window_hook(); }
int hle_gdi_window_frame(const uint8_t **px, int *w, int *h, int *pitch, int *bpp, unsigned *seq);
int hle_gdi_window_frame(const uint8_t **px, int *w, int *h, int *pitch, int *bpp, unsigned *seq) {
    if (!g_px) return 0;
    *px = g_px, *w = g_w, *h = g_h, *pitch = g_pitch, *bpp = g_bpp;
    if (seq) *seq = g_seq;
    return 1;
}
/* No DirectDraw: the screen mode is the game's 640x480 in 256 colours. */
int hle_dd_frame(const uint8_t **px, int *w, int *h, int *pitch, int *bpp, const uint32_t **palette, unsigned *seq);
int hle_dd_frame(const uint8_t **px, int *w, int *h, int *pitch, int *bpp, const uint32_t **palette, unsigned *seq) {
    (void)px; (void)w; (void)h; (void)pitch; (void)bpp; (void)palette; (void)seq;
    return 0;
}
void hle_dd_mode(int *w, int *h, int *bpp);
void hle_dd_mode(int *w, int *h, int *bpp) { *w = MADELINE_SCR_W, *h = MADELINE_SCR_H, *bpp = 8; }
int hle_dd_flipping(void);
int hle_dd_flipping(void) { return 0; }

/* ---- input, as messages to the game's window ---- */
void hle_input_mouse(uint32_t message, int x, int y);
void hle_input_mouse(uint32_t message, int x, int y) { w16_input_mouse(message, x, y); }
void hle_input_key(int down, uint32_t vk, uint32_t scan);
void hle_input_key(int down, uint32_t vk, uint32_t scan) { w16_input_key(down, vk, scan); }
void hle_input_position(int *x, int *y);
void hle_input_position(int *x, int *y) { w16_input_position(x, y); }
void hle_input_motion(int dx, int dy);
void hle_input_motion(int dx, int dy) { (void)dx; (void)dy; }
void hle_input_wheel(int delta);
void hle_input_wheel(int delta) { (void)delta; }
void hle_post_message(uint32_t hwnd, uint32_t message, uint32_t wparam, uint32_t lparam);
void hle_post_message(uint32_t hwnd, uint32_t message, uint32_t wparam, uint32_t lparam) {
    w16_post((uint16_t)hwnd, (uint16_t)message, (uint16_t)wparam, lparam);
}
uint32_t hle_first_hwnd(void);
uint32_t hle_first_hwnd(void) { return W16_HWND; }

/* ---- the cursor (the presenter shows the system's only over its menus) ---- */
typedef struct { uint32_t handle; int hot_x, hot_y; uint8_t and_mask[128], xor_mask[128]; } hle_cursor_image_t;
const hle_cursor_image_t *hle_cursor_image(uint32_t handle);
const hle_cursor_image_t *hle_cursor_image(uint32_t handle) {
    static hle_cursor_image_t img;
    madeline_cursor_t c;
    if (!w16_cursor_image(handle, &c)) return NULL;
    img.handle = handle, img.hot_x = c.hot_x, img.hot_y = c.hot_y;
    memcpy(img.and_mask, c.and_mask, 128), memcpy(img.xor_mask, c.xor_mask, 128);
    return &img;
}
uint32_t hle_current_cursor(void);
uint32_t hle_current_cursor(void) { return w16_current_cursor(); }

/* ---- the rest ---- */
static void (*g_pump_hook)(void);
void hle_set_pump_hook(void (*fn)(void));
void hle_set_pump_hook(void (*fn)(void)) { g_pump_hook = fn; }
void hle_block_begin(void);
void hle_block_begin(void) {}                  /* one thread: nothing waits for the machine */
void hle_block_end(void);
void hle_block_end(void) {}
void hle_exit(int code);
void hle_exit(int code) { w16_exit(code); }
uint32_t hle_ticks_ms(void);
uint32_t hle_ticks_ms(void) {                  /* the wall's, for the presenter's pacing */
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}
const char *w16_font_file(void);               /* gdi16.c */
const char *hle_font_file(const char *face, int bold, int italic);
const char *hle_font_file(const char *face, int bold, int italic) { (void)face; (void)bold; (void)italic; return w16_font_file(); }
