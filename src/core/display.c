/*
 * display.c - the display the games were written for: a 640x480, 256-colour
 * Windows screen with a hardware palette.
 *
 * MADEURO.EXE draws every frame into one 8-bit WinG bitmap and WinGBitBlt's it
 * to its window; it fades and cycles colours by changing the palette under
 * pixels already on the screen (AnimatePalette). That only works on a palette
 * device, so this file is one: it keeps the screen as colour indices plus the
 * 256 colours currently "in the hardware", and re-colours the picture whenever
 * either changes. The runtime's GDI and WinG shims (src/runtime/win32/
 * gdi32_shim.c) turn the game's calls into the entry points here; nothing in
 * it knows about handles or guest memory. The finished picture, with the
 * keyboard on the screen and the mouse pointer drawn on it, is handed to the
 * presenter through the runtime (madeline_ops->present_surface).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core.h"

#define SCR_W MADELINE_SCR_W
#define SCR_H MADELINE_SCR_H

static uint8_t  g_idx[SCR_W * SCR_H];        /* the screen, as palette indices */
static uint32_t g_rgb[SCR_W * SCR_H];        /* the same picture in XRGB */
static uint32_t g_soft[SCR_W * SCR_H];       /* the picture with its dithering melted (smoothing on) */
static uint32_t g_out[SCR_W * SCR_H];        /* what the presenter shows: g_soft or g_rgb, with the mouse pointer on it */
static int      g_smooth = 1;
/* upscale=xbr: g_out at twice the size with its edges redrawn (xbr.c), kept
 * up to date for the part of g_out that changed since it was last shown. */
static uint32_t g_big[4 * SCR_W * SCR_H];
static uint16_t g_stand_in[SCR_W * SCR_H];   /* what the presenter is told the screen is, while g_big is shown (madeline_display_upscale) */
static int      g_xbr;
static int      g_dx0 = SCR_W, g_dy0 = SCR_H, g_dx1, g_dy1;   /* the changed part of g_out */
static uint32_t g_hw[256];                   /* the hardware palette, 0x00RRGGBB */
static int      g_hw_set;                    /* a palette has been realized */
static int      g_trace;

/* ---- the mouse pointer ----
 * The game uses Windows' own pointer: eight 32x32 monochrome cursors in its
 * resources, switched with SetCursor and hidden with ShowCursor during movies.
 * The host draws it into the picture itself rather than hand it to the window
 * system: it is then the right size at any scaling, and looks the same on
 * every platform. */
#define CUR 32
static struct { int shown, x, y; uint32_t handle; } g_ptr;    /* as last drawn */
static madeline_cursor_t g_ptr_img;          /* its shape, when it is one of the game's */
static int g_ptr_has_img;
/* pointer=plain (the default): the arrow below everywhere, in place of the
 * game's own shapes (the girl, the arrows over doors and exits), at the
 * player's request. pointer=game: the game's cursors as it chose them. */
static int g_plain_pointer = 1;
static const madeline_cursor_t *pointer_image(void) { return g_ptr_has_img ? &g_ptr_img : NULL; }
static void pointer_shape(void) {            /* g_ptr.handle's shape, or none: the arrow */
    g_ptr_has_img = !g_plain_pointer && madeline_ops->cursor_image(g_ptr.handle, &g_ptr_img);
}
void madeline_display_plain_pointer(int on) { g_plain_pointer = on != 0; pointer_shape(); }
static const char *const k_arrow[] = {       /* for a cursor that is not one of the game's (IDC_ARROW) */
    "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X......X", "X.......X", "X........X",
    "X.....XXXXX", "X..X..X", "X.X X..X", "XX  X..X", "X    X..X", "     X..X", "      XX", NULL };
static void pointer_rect(int *x0, int *y0, int *x1, int *y1) {
    const madeline_cursor_t *img = pointer_image();
    *x0 = g_ptr.x - (img ? img->hot_x : 0), *y0 = g_ptr.y - (img ? img->hot_y : 0);
    *x1 = *x0 + CUR, *y1 = *y0 + CUR;
}
static void plot(int x, int y, int kind) {   /* 0 black, 1 white, 2 invert */
    if (x < 0 || y < 0 || x >= SCR_W || y >= SCR_H) return;
    uint32_t *p = g_out + y * SCR_W + x;
    *p = kind == 0 ? 0x000000u : kind == 1 ? 0xFFFFFFu : *p ^ 0xFFFFFFu;
}
static void changed(int x0, int y0, int x1, int y1) {
    if (x0 < g_dx0) g_dx0 = x0;
    if (y0 < g_dy0) g_dy0 = y0;
    if (x1 > g_dx1) g_dx1 = x1;
    if (y1 > g_dy1) g_dy1 = y1;
}
static void draw_pointer(void) {
    if (!g_ptr.shown) return;
    int x0, y0, x1, y1;
    pointer_rect(&x0, &y0, &x1, &y1);
    changed(x0, y0, x1, y1);
    const madeline_cursor_t *img = pointer_image();
    if (!img) {
        for (int j = 0; k_arrow[j]; j++)
            for (int i = 0; k_arrow[j][i]; i++)
                if (k_arrow[j][i] != ' ') plot(x0 + i, y0 + j, k_arrow[j][i] == '.');
        return;
    }
    for (int j = 0; j < CUR; j++)
        for (int i = 0; i < CUR; i++) {
            int and = img->and_mask[j * 4 + i / 8] >> (7 - i % 8) & 1, xor = img->xor_mask[j * 4 + i / 8] >> (7 - i % 8) & 1;
            if (!and) plot(x0 + i, y0 + j, xor);         /* opaque: black or white */
            else if (xor) plot(x0 + i, y0 + j, 2);       /* inverts what is under it */
        }
}
static void copy_out(int x0, int y0, int x1, int y1) {
    const uint32_t *src = g_smooth ? g_soft : g_rgb;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    changed(x0, y0, x1, y1);
    for (int y = y0; y < y1 && x0 < x1; y++) memcpy(g_out + y * SCR_W + x0, src + y * SCR_W + x0, (size_t)(x1 - x0) * 4);
    if (x0 < x1 && y0 < y1) madeline_osk_paint(g_out, x0, y0, x1, y1);    /* the keyboard on the screen lies over the picture, under the pointer */
}

/* ---- smoothing ----
 * The game's pictures are paintings cut down to 256 colours, so every wash of
 * paint is a dither: two or three near colours in a speckle. Scaled up, that
 * speckle is what looks rough. Each pixel is replaced by a weighted average of
 * the pixels around it (5x5) that are close to it in colour - so a speckle
 * melts into the colour it was standing for, while an ink line, which is
 * nothing like its surroundings, averages only with itself and stays sharp.
 * The presenter then scales the result smoothly. Off: the pixels as they are. */
#define SOFT_R      2                        /* neighbourhood radius */
#define SOFT_NEAR   56                       /* how far apart (largest channel difference) two colours of one wash can be */
static void soften(int x0, int y0, int x1, int y1) {
    static const int k_w[5] = { 1, 3, 4, 3, 1 };
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            uint32_t c = g_rgb[y * SCR_W + x];
            int cr = (int)(c >> 16 & 0xFF), cg = (int)(c >> 8 & 0xFF), cb = (int)(c & 0xFF);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int j = -SOFT_R; j <= SOFT_R; j++) {
                int yy = y + j;
                if (yy < 0 || yy >= SCR_H) continue;
                const uint32_t *row = g_rgb + yy * SCR_W;
                for (int i = -SOFT_R; i <= SOFT_R; i++) {
                    int xx = x + i;
                    if (xx < 0 || xx >= SCR_W) continue;
                    uint32_t p = row[xx];
                    int pr = (int)(p >> 16 & 0xFF), pg = (int)(p >> 8 & 0xFF), pb = (int)(p & 0xFF);
                    int dr = pr - cr, dg = pg - cg, db = pb - cb;
                    if (dr < 0) dr = -dr;
                    if (dg < 0) dg = -dg;
                    if (db < 0) db = -db;
                    if (dr > SOFT_NEAR || dg > SOFT_NEAR || db > SOFT_NEAR) continue;
                    unsigned w = (unsigned)(k_w[j + SOFT_R] * k_w[i + SOFT_R]);
                    r += w * (unsigned)pr, g += w * (unsigned)pg, b += w * (unsigned)pb, n += w;
                }
            }
            g_soft[y * SCR_W + x] = (r / n) << 16 | (g / n) << 8 | (b / n);
        }
}
static void touched(void) { madeline_ops->present_touched(); }

/* Called while the game idles: follow the mouse, the cursor's shape, and whether it is hidden. */
void madeline_display_pointer(void) {
    int x, y, shown = madeline_ops->cursor_shown() && !getenv("MADELINE_NOPOINTER");
    uint32_t handle = madeline_ops->current_cursor();
    madeline_ops->input_position(&x, &y);
    if (shown == g_ptr.shown && (!shown || (x == g_ptr.x && y == g_ptr.y && handle == g_ptr.handle))) return;
    int x0, y0, x1, y1;
    pointer_rect(&x0, &y0, &x1, &y1);
    copy_out(x0, y0, x1, y1);                            /* the picture back where the pointer was */
    if (handle != g_ptr.handle) g_ptr.handle = handle, pointer_shape();
    g_ptr.shown = shown, g_ptr.x = x, g_ptr.y = y;
    draw_pointer();
    touched();
}

/* The host's own drawing over the picture changed (osk.c): that part again. */
void madeline_display_redraw(int x0, int y0, int x1, int y1) {
    int px0, py0, px1, py1;
    pointer_rect(&px0, &py0, &px1, &py1);
    if (g_ptr.shown) copy_out(px0, py0, px1, py1);
    copy_out(x0, y0, x1, y1);
    draw_pointer();
    touched();
}

/* ---- the picture ---- */
static void recolour(int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    if (y1 > SCR_H) y1 = SCR_H;
    for (int y = y0; y < y1; y++) {
        const uint8_t *s = g_idx + y * SCR_W;
        uint32_t *d = g_rgb + y * SCR_W;
        for (int x = x0; x < x1; x++) d[x] = g_hw[s[x]];
    }
    if (x0 >= x1 || y0 >= y1) return;
    if (g_smooth) {                                      /* a changed pixel changes its neighbours' averages too */
        x0 -= SOFT_R, y0 -= SOFT_R, x1 += SOFT_R, y1 += SOFT_R;
        soften(x0, y0, x1, y1);
    }
    int px0, py0, px1, py1;
    pointer_rect(&px0, &py0, &px1, &py1);
    if (g_ptr.shown && px0 < x1 && px1 > x0 && py0 < y1 && py1 > y0) {   /* drawn under the pointer: both again */
        copy_out(px0, py0, px1, py1);
        copy_out(x0, y0, x1, y1);
        draw_pointer();
    } else copy_out(x0, y0, x1, y1);
    touched();
}
static void set_hw(const uint32_t *c, int start, int n) {
    int changed = 0;
    for (int i = 0; i < n && start + i < 256; i++)
        if (g_hw[start + i] != c[i]) g_hw[start + i] = c[i], changed = 1;
    if (changed) recolour(0, 0, SCR_W, SCR_H);
}
/* The index whose hardware colour is nearest: for a DIB that brings RGB colours. */
uint8_t madeline_display_nearest(uint32_t c) {
    int best = 0; long bd = -1;
    int r = c >> 16 & 0xFF, g = c >> 8 & 0xFF, b = c & 0xFF;
    for (int i = 0; i < 256; i++) {
        int dr = r - (int)(g_hw[i] >> 16 & 0xFF), dg = g - (int)(g_hw[i] >> 8 & 0xFF), db = b - (int)(g_hw[i] & 0xFF);
        long d = (long)dr * dr + (long)dg * dg + (long)db * db;
        if (bd < 0 || d < bd) { bd = d, best = i; if (!d) break; }
    }
    return (uint8_t)best;
}
int madeline_display_smooth(int on) {                        /* -1: just ask */
    if (on >= 0 && (on != 0) != g_smooth) {
        g_smooth = on != 0;
        if (g_smooth) soften(0, 0, SCR_W, SCR_H);
        copy_out(0, 0, SCR_W, SCR_H);
        draw_pointer();
        touched();
    }
    return g_smooth;
}

/* ---- upscale=xbr ----
 * The presenter shows the window surface it is given, and maps the mouse by
 * that surface's size: handed a 1280x960 picture, it would tell the game the
 * mouse was at 1279,959. What it has instead is a hook that turns a 16-bit
 * screen into a picture twice the size, leaving the mouse alone (made for
 * another game). So while xBR is on, the presenter is told the screen is a
 * 16-bit one - a stand-in nobody draws on - and the hook hands it g_big. */
static void big_update(void) {
    if (g_dx0 < g_dx1 && g_dy0 < g_dy1) {
        clock_t t = clock();
        madeline_xbr2x(g_out, SCR_W, SCR_H, g_big, g_dx0 - 2, g_dy0 - 2, g_dx1 + 2, g_dy1 + 2);
        if (g_trace) fprintf(stderr, "[gfx] xBR %dx%d: %.1f ms\n", g_dx1 - g_dx0, g_dy1 - g_dy0, 1000.0 * (double)(clock() - t) / CLOCKS_PER_SEC);
    }
    g_dx0 = SCR_W, g_dy0 = SCR_H, g_dx1 = g_dy1 = 0;
}
static int compose(const uint8_t *px16, int pitch, int w, int h, uint32_t *out) {
    (void)px16; (void)pitch;
    if (!g_xbr || w != SCR_W || h != SCR_H) return 0;
    big_update();
    memcpy(out, g_big, sizeof g_big);
    return 1;
}
int madeline_display_upscale(int on) {                       /* -1: just ask */
    if (on >= 0 && (on != 0) != g_xbr) {
        g_xbr = on != 0;
        if (g_xbr) {
            changed(0, 0, SCR_W, SCR_H);
            hle_screen_compose_hook = compose;
            madeline_ops->present_surface((uint8_t *)g_stand_in, SCR_W, SCR_H, SCR_W * 2, 16);
        } else {
            hle_screen_compose_hook = NULL;
            madeline_ops->present_surface((uint8_t *)g_out, SCR_W, SCR_H, SCR_W * 4, 32);
        }
        touched();
    }
    return g_xbr;
}
/* The picture as it is shown: a screenshot is of what the player sees. */
const uint32_t *madeline_frame(int *w, int *h) {
    if (g_xbr) { big_update(); *w = 2 * SCR_W, *h = 2 * SCR_H; return g_big; }
    *w = SCR_W, *h = SCR_H;
    return g_out;
}

void madeline_display_init(void) {
    g_trace = getenv("MADELINE_GFXTRACE") != NULL;
    for (int i = 0; i < 256; i++) g_hw[i] = (uint32_t)i * 0x010101u;
    madeline_ops->present_surface((uint8_t *)g_out, SCR_W, SCR_H, SCR_W * 4, 32);
}

/* ---- what a runtime draws with ---- */
void madeline_display_blit_indexed(int dx, int dy, int w, int h, const uint8_t *src, int pitch, int topdown) {
    if (!src || w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        int py = dy + j;
        if (py < 0 || py >= SCR_H) continue;
        const uint8_t *row = src + (topdown ? (ptrdiff_t)j * pitch : -(ptrdiff_t)j * pitch);
        int x0 = dx, x1 = dx + w, q0 = 0;
        if (x0 < 0) q0 = -x0, x0 = 0;
        if (x1 > SCR_W) x1 = SCR_W;
        if (x1 > x0) memcpy(g_idx + py * SCR_W + x0, row + q0, (size_t)(x1 - x0));
    }
    recolour(dx, dy, dx + w, dy + h);
}
uint8_t *madeline_display_indices(void) { return g_idx; }
void madeline_display_damage(int x0, int y0, int x1, int y1) { recolour(x0, y0, x1, y1); }

void madeline_display_palette_get(uint32_t out[256]) { memcpy(out, g_hw, sizeof g_hw); }
void madeline_display_palette_set(const uint32_t *c, int start, int n) {
    for (int i = 0; i < n && start + i < 256; i++) if (start + i >= 0) g_hw[start + i] = c[i];
}
void madeline_display_palette_animate(const uint32_t *c, int start, int n) { set_hw(c, start, n); }
void madeline_display_palette_realize(const uint32_t *c, int n) { g_hw_set = 1; set_hw(c, 0, n); }
int  madeline_display_palette_realized(void) { return g_hw_set; }
