/*
 * gdi16.c - GDI and WinG for a Win16 game, on the core's 256-colour screen
 * (src/core/display.c).
 *
 * Everything is 8 bits a pixel, as on the palette device the game asks for
 * ("ERR: Set 256 colors" otherwise): a device context draws into the screen's
 * indices, a bitmap of its own (CreateCompatibleBitmap), or a WinG bitmap,
 * whose pixels are in guest memory where the game writes them directly. A
 * colour the game names by RGB is the nearest index in the hardware palette,
 * as Windows matches a pen's or brush's colour on a palette device.
 *
 * MATE.EXE draws each frame into a bottom-up 640x480 WinG bitmap and
 * WinGBitBlt's it to its window (docs/NOTES-MATE.md, "Drawing"); its paint
 * and puppet parts also use memory DCs with lines, a paint bucket
 * (ExtFloodFill), clip rectangles and bounds. Text is its CreateFont
 * "MADELINE" face, which no system had: Windows fell back to the OEM
 * (Terminal) font, a fixed-pitch bold face. It is drawn here with a
 * monospaced bold TrueType font from the system, each character fitted to
 * the cell the game asked for.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL_ttf.h>
#include "win16_rt.h"

#define SCR_W MADELINE_SCR_W
#define SCR_H MADELINE_SCR_H
static int g_trace;

/* ------------------------------------------------------------ objects */
enum { O_FREE, O_DC, O_BITMAP, O_PALETTE, O_PEN, O_BRUSH, O_FONT, O_REGION };
typedef struct {
    uint8_t *px;                                         /* O_BITMAP: host pixels (top-down), or NULL: a WinG bitmap's in guest memory (sel) */
    int type;
    int w, h, stride, topdown;
    uint32_t ctab[256];
    /* O_PALETTE */
    int n;
    uint32_t c[256];
    /* O_PEN, O_BRUSH */
    uint32_t color;
    int style, width;
    /* O_FONT */
    int fh, fw, weight;
    /* O_REGION: a rectangle */
    int r[4];
    /* O_DC */
    int screen;
    int rop2, bkmode, x, y, has_clip, clip[4], bounds_on, bounds[4];
    uint32_t text, bk;
    uint16_t bmp, pen, brush, font, pal;
    uint16_t sel;                                        /* O_BITMAP: a WinG bitmap's block */
} obj_t;
#define MAX_OBJ 1024
#define H0 0x2000u                                       /* handle of object 0 */
static obj_t g_o[MAX_OBJ];
enum { S_WHITE_BRUSH = 0, S_BLACK_BRUSH = 4, S_NULL_BRUSH = 5, S_WHITE_PEN = 6, S_BLACK_PEN = 7, S_NULL_PEN = 8,
       S_SYSTEM_FONT = 13, S_DEFAULT_PALETTE = 15, S_LAST = 16, S_DEFAULT_BITMAP = 17, S_DYNAMIC = 32 };

static obj_t *OBJ(uint16_t h, int type) {
    uint32_t i = (uint32_t)h - H0;
    return h >= H0 && i < MAX_OBJ && g_o[i].type == type ? &g_o[i] : NULL;
}
static uint16_t obj_new(int type) {
    for (int i = S_DYNAMIC; i < MAX_OBJ; i++) if (g_o[i].type == O_FREE) {
        memset(&g_o[i], 0, sizeof g_o[i]);
        g_o[i].type = type;
        return (uint16_t)(H0 + (uint32_t)i);
    }
    fprintf(stderr, "[gdi] out of GDI objects\n");
    return 0;
}
static int stock(uint16_t h) { return h >= H0 && h - H0 < S_DYNAMIC; }

void w16_gdi_init(void) {
    g_trace = getenv("MADELINE_GFXTRACE") != NULL;
    g_o[S_WHITE_BRUSH].type = O_BRUSH, g_o[S_WHITE_BRUSH].color = 0xFFFFFF;
    for (int i = 1; i <= 3; i++) g_o[i].type = O_BRUSH, g_o[i].color = (uint32_t)(0xC0 - 0x40 * (i - 1)) * 0x010101u;
    g_o[S_BLACK_BRUSH].type = O_BRUSH, g_o[S_BLACK_BRUSH].color = 0;
    g_o[S_NULL_BRUSH].type = O_BRUSH, g_o[S_NULL_BRUSH].style = 1;          /* BS_NULL */
    g_o[S_WHITE_PEN].type = O_PEN, g_o[S_WHITE_PEN].color = 0xFFFFFF, g_o[S_WHITE_PEN].width = 1;
    g_o[S_BLACK_PEN].type = O_PEN, g_o[S_BLACK_PEN].color = 0, g_o[S_BLACK_PEN].width = 1;
    g_o[S_NULL_PEN].type = O_PEN, g_o[S_NULL_PEN].style = 5;                 /* PS_NULL */
    for (int i = 10; i <= 14; i++) g_o[i].type = O_FONT, g_o[i].fh = 16, g_o[i].fw = 8, g_o[i].weight = 700;
    g_o[16].type = O_FONT, g_o[16].fh = 16, g_o[16].fw = 8, g_o[16].weight = 700;
    g_o[S_DEFAULT_PALETTE].type = O_PALETTE, g_o[S_DEFAULT_PALETTE].n = 20;
    g_o[S_DEFAULT_BITMAP].type = O_BITMAP, g_o[S_DEFAULT_BITMAP].w = g_o[S_DEFAULT_BITMAP].h = 1;
    g_o[S_DEFAULT_BITMAP].stride = 4, g_o[S_DEFAULT_BITMAP].topdown = 1, g_o[S_DEFAULT_BITMAP].px = (uint8_t *)calloc(1, 4);
    madeline_display_init();
}

/* ------------------------------------------------------------ device contexts */
static uint16_t dc_new(int screen) {
    uint16_t h = obj_new(O_DC);
    obj_t *d = OBJ(h, O_DC);
    if (!d) return 0;
    d->screen = screen, d->bmp = screen ? 0 : (uint16_t)(H0 + S_DEFAULT_BITMAP);
    d->pen = (uint16_t)(H0 + S_BLACK_PEN), d->brush = (uint16_t)(H0 + S_WHITE_BRUSH), d->font = (uint16_t)(H0 + S_SYSTEM_FONT);
    d->pal = (uint16_t)(H0 + S_DEFAULT_PALETTE), d->rop2 = 13 /* R2_COPYPEN */, d->bkmode = 2 /* OPAQUE */;
    d->text = 0, d->bk = 0xFFFFFF;
    return h;
}
uint16_t w16_gdi_window_dc(void) { return dc_new(1); }
void w16_gdi_release_dc(uint16_t hdc) { obj_t *d = OBJ(hdc, O_DC); if (d && d->screen) d->type = O_FREE; }

/* A surface: rows from the top, pitch bytes apart (negative: a bottom-up DIB). */
typedef struct { uint8_t *top; int w, h, pitch, screen; } surf_t;
static int surface(obj_t *d, surf_t *s) {
    if (!d) return 0;
    if (d->screen) { s->top = madeline_display_indices(), s->w = SCR_W, s->h = SCR_H, s->pitch = SCR_W, s->screen = 1; return 1; }
    obj_t *b = OBJ(d->bmp, O_BITMAP);
    if (!b || !b->w || !b->h) return 0;
    uint8_t *base = b->sel ? w16_ptr2(b->sel, 0) : b->px;
    if (!base) return 0;
    s->w = b->w, s->h = b->h, s->screen = 0;
    s->top = b->topdown ? base : base + (size_t)(b->h - 1) * (size_t)b->stride;
    s->pitch = b->topdown ? b->stride : -b->stride;
    return 1;
}
static inline uint8_t *at(const surf_t *s, int x, int y) { return s->top + (ptrdiff_t)y * s->pitch + x; }
/* Where a DC may draw: its surface, inside its clip rectangle. */
static void limits(const obj_t *d, const surf_t *s, int *x0, int *y0, int *x1, int *y1) {
    *x0 = 0, *y0 = 0, *x1 = s->w, *y1 = s->h;
    if (d->has_clip) {
        if (d->clip[0] > *x0) *x0 = d->clip[0];
        if (d->clip[1] > *y0) *y0 = d->clip[1];
        if (d->clip[2] < *x1) *x1 = d->clip[2];
        if (d->clip[3] < *y1) *y1 = d->clip[3];
    }
}
/* Drawn into x0,y0 - x1,y1 (not clipped yet): the bounds, and the screen. */
static void drawn(obj_t *d, const surf_t *s, int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    if (x0 >= x1 || y0 >= y1) return;
    if (d->bounds_on) {
        int *b = d->bounds;
        if (b[0] >= b[2] || b[1] >= b[3]) b[0] = x0, b[1] = y0, b[2] = x1, b[3] = y1;
        else { if (x0 < b[0]) b[0] = x0; if (y0 < b[1]) b[1] = y0; if (x1 > b[2]) b[2] = x1; if (y1 > b[3]) b[3] = y1; }
    }
    if (s->screen) { w16_caret_overwritten(x0, y0, x1, y1); madeline_display_damage(x0, y0, x1, y1); }
}

/* ------------------------------------------------------------ colours */
static uint32_t rgb_of_ref(uint32_t c) { return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }   /* COLORREF -> 0xRRGGBB */
static uint32_t ref_of_rgb(uint32_t c) { return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }
static uint8_t nearest_in(const uint32_t *c, int n, uint32_t rgb) {
    int best = 0; long bd = -1;
    int r = (int)(rgb >> 16 & 0xFF), g = (int)(rgb >> 8 & 0xFF), b = (int)(rgb & 0xFF);
    for (int i = 0; i < n; i++) {
        int dr = r - (int)(c[i] >> 16 & 0xFF), dg = g - (int)(c[i] >> 8 & 0xFF), db = b - (int)(c[i] & 0xFF);
        long dd = (long)dr * dr + (long)dg * dg + (long)db * db;
        if (bd < 0 || dd < bd) { bd = dd, best = i; if (!dd) break; }
    }
    return (uint8_t)best;
}
static uint8_t index_of(const obj_t *d, uint32_t ref) {
    if ((ref >> 24) == 1) return (uint8_t)ref;                       /* PALETTEINDEX */
    obj_t *p = d ? OBJ(d->pal, O_PALETTE) : NULL;
    if ((ref >> 24) == 2 && p && p->n > 20) return nearest_in(p->c, p->n, rgb_of_ref(ref));   /* PALETTERGB */
    return madeline_display_nearest(rgb_of_ref(ref));
}

/* ------------------------------------------------------------ USER's DC calls */
void USER_GETDC(CPU *cpu) { ARGS(2); (void)W(); RET(dc_new(1)); }
void USER_RELEASEDC(CPU *cpu) { ARGS(4); (void)W(); uint16_t h = W(); w16_gdi_release_dc(h); RET(1); }

/* ------------------------------------------------------------ DCs and objects */
void GDI_CREATECOMPATIBLEDC(CPU *cpu) { ARGS(2); (void)W(); RET(dc_new(0)); }
void GDI_DELETEDC(CPU *cpu) { ARGS(2); obj_t *d = OBJ(W(), O_DC); if (d) d->type = O_FREE; RET(d != NULL); }
void GDI_GETDEVICECAPS(CPU *cpu) {
    ARGS(4);
    (void)W(); uint16_t i = W(), v = 0;
    switch (i) {
    case 2:  v = 1; break;                               /* TECHNOLOGY: DT_RASDISPLAY */
    case 4:  v = 208; break;                             /* HORZSIZE, mm */
    case 6:  v = 156; break;                             /* VERTSIZE */
    case 8:  v = SCR_W; break;                           /* HORZRES */
    case 10: v = SCR_H; break;                           /* VERTRES */
    case 12: v = 8; break;                               /* BITSPIXEL: a 256-colour screen */
    case 14: v = 1; break;                               /* PLANES */
    case 24: v = 20; break;                              /* NUMCOLORS: the static ones */
    case 38: v = 0x0001 | 0x0008 | 0x0080 | 0x0100 | 0x0200 | 0x0800; break;   /* RASTERCAPS: BITBLT, BITMAP64, DI_BITMAP, PALETTE, DIBTODEV, STRETCHDIB */
    case 88: case 90: v = 96; break;                     /* LOGPIXELSX/Y */
    case 104: v = 256; break;                            /* SIZEPALETTE */
    case 106: v = 20; break;                             /* NUMRESERVED */
    case 108: v = 18; break;                             /* COLORRES */
    }
    RET(v);
}
void GDI_GETSTOCKOBJECT(CPU *cpu) { ARGS(2); uint16_t i = W(); RET(i <= S_LAST && g_o[i].type ? H0 + i : 0); }
void GDI_SELECTCLIPRGN(CPU *cpu);
void GDI_SELECTOBJECT(CPU *cpu) {
    ARGS(4);
    uint16_t hdc = W(), h = W(), old = 0;
    obj_t *d = OBJ(hdc, O_DC), *o = h >= H0 && h - H0 < MAX_OBJ ? &g_o[h - H0] : NULL;
    if (!d || !o || o->type == O_FREE) RET(0);
    switch (o->type) {
    case O_BITMAP: if (d->screen) RET(0); old = d->bmp, d->bmp = h; break;
    case O_PEN:    old = d->pen, d->pen = h; break;
    case O_BRUSH:  old = d->brush, d->brush = h; break;
    case O_FONT:   old = d->font, d->font = h; break;
    case O_REGION:
        d->has_clip = 1, memcpy(d->clip, o->r, sizeof d->clip);
        RET(o->r[0] < o->r[2] && o->r[1] < o->r[3] ? 2 /* SIMPLEREGION */ : 1 /* NULLREGION */);
    default: RET(0);
    }
    RET(old);
}
void GDI_DELETEOBJECT(CPU *cpu) {
    ARGS(2);
    uint16_t h = W();
    obj_t *o = h >= H0 && h - H0 < MAX_OBJ ? &g_o[h - H0] : NULL;
    if (!o || o->type == O_FREE || o->type == O_DC) RET(0);
    if (stock(h)) RET(1);
    if (o->type == O_BITMAP) { free(o->px); if (o->sel) w16_global_free(o->sel); }
    o->type = O_FREE;
    RET(1);
}
void GDI_CREATECOMPATIBLEBITMAP(CPU *cpu) {     /* (hdc, w, h): 8 bits a pixel, as the screen */
    ARGS(6);
    (void)W(); int16_t w = SW(), h = SW();
    if (w <= 0 || h <= 0) RET(0);
    uint16_t hb = obj_new(O_BITMAP);
    obj_t *b = OBJ(hb, O_BITMAP);
    if (!b) RET(0);
    b->w = w, b->h = h, b->stride = (w + 3) & ~3, b->topdown = 1;
    b->px = (uint8_t *)calloc((size_t)b->stride, (size_t)h);
    if (g_trace) fprintf(stderr, "[gfx] CreateCompatibleBitmap %dx%d = %04X\n", w, h, hb);
    RET(hb);
}
void GDI_CREATEPEN(CPU *cpu) {
    ARGS(8);
    int16_t style = SW(), width = SW(); uint32_t c = L();
    uint16_t h = obj_new(O_PEN);
    obj_t *p = OBJ(h, O_PEN);
    if (p) p->style = style, p->width = width > 0 ? width : 1, p->color = c;
    RET(h);
}
void GDI_CREATESOLIDBRUSH(CPU *cpu) {
    ARGS(4);
    uint32_t c = L();
    uint16_t h = obj_new(O_BRUSH);
    obj_t *b = OBJ(h, O_BRUSH);
    if (b) b->color = c;
    RET(h);
}
void GDI_SETROP2(CPU *cpu) { ARGS(4); obj_t *d = OBJ(W(), O_DC); int16_t m = SW(); int old = d ? d->rop2 : 0; if (d && m >= 1 && m <= 16) d->rop2 = m; RET(old); }
void GDI_GETROP2(CPU *cpu) { ARGS(2); obj_t *d = OBJ(W(), O_DC); RET(d ? d->rop2 : 0); }
void GDI_SETBKMODE(CPU *cpu) { ARGS(4); obj_t *d = OBJ(W(), O_DC); int16_t m = SW(); int old = d ? d->bkmode : 0; if (d) d->bkmode = m; RET(old); }
void GDI_SETTEXTCOLOR(CPU *cpu) { ARGS(6); obj_t *d = OBJ(W(), O_DC); uint32_t c = L(), old = d ? d->text : 0; if (d) d->text = c; RET(old); }

/* ------------------------------------------------------------ regions, clipping, bounds */
void GDI_CREATERECTRGN(CPU *cpu) {
    ARGS(8);
    int16_t l = SW(), t = SW(), r = SW(), b = SW();
    uint16_t h = obj_new(O_REGION);
    obj_t *o = OBJ(h, O_REGION);
    if (o) o->r[0] = l, o->r[1] = t, o->r[2] = r, o->r[3] = b;
    RET(h);
}
void GDI_SELECTCLIPRGN(CPU *cpu) {
    ARGS(4);
    obj_t *d = OBJ(W(), O_DC), *o = OBJ(W(), O_REGION);
    if (!d) RET(0);                                      /* ERROR */
    if (!o) { d->has_clip = 0; RET(2); }
    d->has_clip = 1, memcpy(d->clip, o->r, sizeof d->clip);
    RET(o->r[0] < o->r[2] && o->r[1] < o->r[3] ? 2 : 1);
}
void GDI_OFFSETCLIPRGN(CPU *cpu) {
    ARGS(6);
    obj_t *d = OBJ(W(), O_DC); int16_t x = SW(), y = SW();
    if (!d) RET(0);
    if (d->has_clip) d->clip[0] += x, d->clip[2] += x, d->clip[1] += y, d->clip[3] += y;
    RET(2);
}
void GDI_PTINREGION(CPU *cpu) {
    ARGS(6);
    obj_t *o = OBJ(W(), O_REGION); int16_t x = SW(), y = SW();
    RET(o && x >= o->r[0] && x < o->r[2] && y >= o->r[1] && y < o->r[3]);
}
#define DCB_RESET 1u
#define DCB_ACCUMULATE 2u
#define DCB_ENABLE 4u
#define DCB_DISABLE 8u
void GDI_SETBOUNDSRECT(CPU *cpu) {              /* (hdc, RECT far *, flags) */
    ARGS(8);
    obj_t *d = OBJ(W(), O_DC); uint8_t *rp = w16_ptr(L()); uint16_t flags = W();
    if (!d) RET(0);
    uint16_t was = (uint16_t)((d->bounds_on ? DCB_ENABLE : DCB_DISABLE) | (d->bounds[0] < d->bounds[2] ? DCB_ACCUMULATE | DCB_RESET : DCB_RESET));
    if (flags & DCB_RESET) memset(d->bounds, 0, sizeof d->bounds);
    if ((flags & DCB_ACCUMULATE) && rp) {
        int16_t r[4];
        memcpy(r, rp, 8);
        int *b = d->bounds;
        if (b[0] >= b[2] || b[1] >= b[3]) b[0] = r[0], b[1] = r[1], b[2] = r[2], b[3] = r[3];
        else { if (r[0] < b[0]) b[0] = r[0]; if (r[1] < b[1]) b[1] = r[1]; if (r[2] > b[2]) b[2] = r[2]; if (r[3] > b[3]) b[3] = r[3]; }
    }
    if (flags & DCB_ENABLE) d->bounds_on = 1;
    if (flags & DCB_DISABLE) d->bounds_on = 0;
    RET(was);
}
void GDI_GETBOUNDSRECT(CPU *cpu) {              /* (hdc, RECT far *, flags) */
    ARGS(8);
    obj_t *d = OBJ(W(), O_DC); uint8_t *rp = w16_ptr(L()); uint16_t flags = W();
    if (!d) RET(0);
    int set = d->bounds[0] < d->bounds[2] && d->bounds[1] < d->bounds[3];
    if (rp) { int16_t r[4] = { (int16_t)d->bounds[0], (int16_t)d->bounds[1], (int16_t)d->bounds[2], (int16_t)d->bounds[3] }; memcpy(rp, r, 8); }
    if (flags & DCB_RESET) memset(d->bounds, 0, sizeof d->bounds);
    RET(set ? DCB_ACCUMULATE | DCB_RESET : DCB_RESET);
}

/* ------------------------------------------------------------ blits */
static uint8_t rop3(uint8_t code, uint8_t p, uint8_t s, uint8_t dd) {
    uint8_t r = 0;
    for (int i = 0; i < 8; i++)
        if (code >> i & 1) r |= (uint8_t)((i & 4 ? p : (uint8_t)~p) & (i & 2 ? s : (uint8_t)~s) & (i & 1 ? dd : (uint8_t)~dd));
    return r;
}
/* BitBlt and WinGBitBlt: a rectangle of src at sx,sy onto dst at dx,dy. */
static int blit(uint16_t hdst, int dx, int dy, int w, int h, uint16_t hsrc, int sx, int sy, uint32_t rop) {
    obj_t *d = OBJ(hdst, O_DC), *sd = OBJ(hsrc, O_DC);
    surf_t D, S;
    if (!d || !surface(d, &D) || w <= 0 || h <= 0) return 0;
    uint8_t code = (uint8_t)(rop >> 16);
    int use_src = ((code >> 2) ^ code) & 0x33, use_pat = ((code >> 4) ^ code) & 0x0F;
    if (use_src && (!sd || !surface(sd, &S))) return 0;
    int x0, y0, x1, y1;
    limits(d, &D, &x0, &y0, &x1, &y1);
    int ox = dx, oy = dy;                                /* clip, keeping source and destination in step */
    if (dx < x0) w -= x0 - dx, sx += x0 - dx, dx = x0;
    if (dy < y0) h -= y0 - dy, sy += y0 - dy, dy = y0;
    if (dx + w > x1) w = x1 - dx;
    if (dy + h > y1) h = y1 - dy;
    if (use_src) {
        if (sx < 0) w += sx, dx -= sx, sx = 0;
        if (sy < 0) h += sy, dy -= sy, sy = 0;
        if (sx + w > S.w) w = S.w - sx;
        if (sy + h > S.h) h = S.h - sy;
    }
    (void)ox; (void)oy;
    if (w <= 0 || h <= 0) return 1;
    if (use_src && !d->screen && !sd->screen && sd == d) {               /* the same bitmap: through a copy */
        uint8_t *tmp = (uint8_t *)malloc((size_t)w * (size_t)h);
        if (!tmp) return 0;
        for (int j = 0; j < h; j++) memcpy(tmp + (size_t)j * (size_t)w, at(&S, sx, sy + j), (size_t)w);
        S.top = tmp, S.pitch = w;
        if (code == 0xCC) for (int j = 0; j < h; j++) memcpy(at(&D, dx, dy + j), at(&S, 0, j), (size_t)w);
        else for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { uint8_t *q = at(&D, dx + i, dy + j); *q = rop3(code, 0, *at(&S, i, j), *q); }
        free(tmp);
    } else if (code == 0xCC) {                                           /* SRCCOPY */
        for (int j = 0; j < h; j++) memmove(at(&D, dx, dy + j), at(&S, sx, sy + j), (size_t)w);
    } else {
        obj_t *br = OBJ(d->brush, O_BRUSH);
        uint8_t p = use_pat && br ? index_of(d, br->color) : 0;
        if (code == 0x00) p = madeline_display_nearest(0), code = 0xF0;                 /* BLACKNESS */
        else if (code == 0xFF) p = madeline_display_nearest(0xFFFFFF), code = 0xF0;     /* WHITENESS */
        for (int j = 0; j < h; j++) {
            uint8_t *q = at(&D, dx, dy + j);
            const uint8_t *s = use_src ? at(&S, sx, sy + j) : NULL;
            for (int i = 0; i < w; i++) q[i] = rop3(code, p, s ? s[i] : 0, q[i]);
        }
    }
    drawn(d, &D, dx, dy, dx + w, dy + h);
    return 1;
}
void GDI_BITBLT(CPU *cpu) {
    ARGS(20);
    uint16_t hd = W(); int16_t x = SW(), y = SW(), w = SW(), h = SW(); uint16_t hs = W(); int16_t sx = SW(), sy = SW(); uint32_t rop = L();
    RET(blit(hd, x, y, w, h, hs, sx, sy, rop));
}

/* GetDIBits(hdc, bitmap, first line, lines, bits, BITMAPINFO, usage): the
 * bitmap's rows as a DIB (8 or 24 bits; bottom-up unless the height is
 * negative), and its colours (DIB_RGB_COLORS 0: the palette's; 1: indices). */
void GDI_GETDIBITS(CPU *cpu) {
    ARGS(18);
    (void)W(); obj_t *b = OBJ(W(), O_BITMAP); uint16_t first = W(), lines = W(); uint8_t *bits = w16_ptr(L()), *bmi = w16_ptr(L()); uint16_t usage = W();
    if (!b || !bmi) RET(0);
    int32_t bw, bh;
    memcpy(&bw, bmi + 4, 4), memcpy(&bh, bmi + 8, 4);
    int bpp = bmi[14] | bmi[15] << 8;
    if (!bits || !bpp) {                                 /* just describe it */
        int32_t w = b->w, h = b->h, size = ((b->w + 3) & ~3) * b->h;
        memcpy(bmi + 4, &w, 4), memcpy(bmi + 8, &h, 4);
        bmi[12] = 1, bmi[13] = 0, bmi[14] = 8, bmi[15] = 0;
        memset(bmi + 16, 0, 4), memcpy(bmi + 20, &size, 4);
        RET(b->h);
    }
    if (bpp != 8 && bpp != 24) RET(0);
    uint32_t hw[256];
    madeline_display_palette_get(hw);
    uint8_t *tab = bmi + (bmi[0] | bmi[1] << 8);
    if (bpp == 8)
        for (int k = 0; k < 256; k++) {
            if (usage == 1) { tab[2 * k] = (uint8_t)k, tab[2 * k + 1] = 0; }
            else tab[4 * k] = (uint8_t)hw[k], tab[4 * k + 1] = (uint8_t)(hw[k] >> 8), tab[4 * k + 2] = (uint8_t)(hw[k] >> 16), tab[4 * k + 3] = 0;
        }
    obj_t tmp_dc;
    memset(&tmp_dc, 0, sizeof tmp_dc);
    tmp_dc.bmp = (uint16_t)(H0 + (uint32_t)(b - g_o));
    surf_t S;
    if (!surface(&tmp_dc, &S)) RET(0);
    int topdown = bh < 0, pitch = (b->w * bpp / 8 + 3) & ~3, n = 0;
    for (int k = 0; k < lines; k++) {
        int line = first + k;                            /* DIB line: 0 is the bottom one of a bottom-up DIB */
        int y = topdown ? line : b->h - 1 - line;
        if (y < 0 || y >= b->h) break;
        uint8_t *dst = bits + (size_t)k * (size_t)pitch;
        const uint8_t *src = at(&S, 0, y);
        if (bpp == 8) memcpy(dst, src, (size_t)b->w);
        else for (int i = 0; i < b->w; i++) dst[3 * i] = (uint8_t)hw[src[i]], dst[3 * i + 1] = (uint8_t)(hw[src[i]] >> 8), dst[3 * i + 2] = (uint8_t)(hw[src[i]] >> 16);
        n++;
    }
    RET(n);
}

/* ------------------------------------------------------------ pixels, lines, fills */
static uint8_t rop2(int mode, uint8_t p, uint8_t d) {
    int t = mode - 1;
    uint8_t r = 0;
    for (int bit = 0; bit < 8; bit++) {
        int pb = p >> bit & 1, db = d >> bit & 1;
        if (t >> (pb * 2 + db) & 1) r |= (uint8_t)(1 << bit);
    }
    return r;
}
void GDI_GETPIXEL(CPU *cpu) {
    ARGS(6);
    obj_t *d = OBJ(W(), O_DC); int16_t x = SW(), y = SW();
    surf_t s;
    if (!d || !surface(d, &s) || x < 0 || y < 0 || x >= s.w || y >= s.h) RET(0xFFFFFFFFu);   /* CLR_INVALID */
    uint32_t hw[256];
    madeline_display_palette_get(hw);
    RET(ref_of_rgb(hw[*at(&s, x, y)]));
}
void GDI_MOVETO(CPU *cpu) {
    ARGS(6);
    obj_t *d = OBJ(W(), O_DC); int16_t x = SW(), y = SW();
    if (!d) RET(0);
    uint32_t old = (uint32_t)(uint16_t)d->x | (uint32_t)(uint16_t)d->y << 16;
    d->x = x, d->y = y;
    RET(old);
}
void GDI_LINETO(CPU *cpu) {                         /* the pen from where it is to x,y, not drawing the last point */
    ARGS(6);
    obj_t *d = OBJ(W(), O_DC); int16_t x = SW(), y = SW();
    surf_t s;
    if (!d) RET(0);
    int ax = d->x, ay = d->y;
    d->x = x, d->y = y;
    obj_t *pen = OBJ(d->pen, O_PEN);
    if (!pen || pen->style == 5 || !surface(d, &s)) RET(1);
    uint8_t c = index_of(d, pen->color);
    int pw = pen->width > 1 ? pen->width : 1, r = pw / 2;
    int x0, y0, x1, y1;
    limits(d, &s, &x0, &y0, &x1, &y1);
    int bx0 = (ax < x ? ax : x) - r, by0 = (ay < y ? ay : y) - r, bx1 = (ax > x ? ax : x) + r + 1, by1 = (ay > y ? ay : y) + r + 1;
    int bw = bx1 - bx0, bh = by1 - by0;
    uint8_t *mask = (uint8_t *)calloc((size_t)bw, (size_t)bh);   /* each pixel once, whatever the width */
    if (!mask) RET(0);
    int dx = abs(x - ax), sxs = ax < x ? 1 : -1, dy = -abs(y - ay), sys = ay < y ? 1 : -1, err = dx + dy, px = ax, py = ay;
    while (px != x || py != y) {
        if (pw == 1) mask[(py - by0) * bw + (px - bx0)] = 1;
        else
            for (int j = -r; j < pw - r; j++)
                for (int i = -r; i < pw - r; i++)
                    if (pw < 3 || (2 * i + 1 - pw % 2) * (2 * i + 1 - pw % 2) + (2 * j + 1 - pw % 2) * (2 * j + 1 - pw % 2) <= pw * pw)
                        mask[(py + j - by0) * bw + (px + i - bx0)] = 1;
        int e2 = 2 * err;
        if (e2 >= dy) err += dy, px += sxs;
        if (e2 <= dx) err += dx, py += sys;
    }
    for (int j = 0; j < bh; j++)
        for (int i = 0; i < bw; i++) {
            int qx = bx0 + i, qy = by0 + j;
            if (!mask[j * bw + i] || qx < x0 || qy < y0 || qx >= x1 || qy >= y1) continue;
            uint8_t *q = at(&s, qx, qy);
            *q = d->rop2 == 13 ? c : rop2(d->rop2, c, *q);
        }
    free(mask);
    drawn(d, &s, bx0, by0, bx1, by1);
    RET(1);
}
/* ExtFloodFill(hdc, x, y, colour, type): the paint bucket. FLOODFILLBORDER 0:
 * out to the colour; FLOODFILLSURFACE 1: over the colour. With the brush. */
void GDI_EXTFLOODFILL(CPU *cpu) {
    ARGS(12);
    obj_t *d = OBJ(W(), O_DC); int16_t x = SW(), y = SW(); uint32_t ref = L(); uint16_t type = W();
    surf_t s;
    if (!d || !surface(d, &s)) RET(0);
    int x0, y0, x1, y1;
    limits(d, &s, &x0, &y0, &x1, &y1);
    if (x < x0 || y < y0 || x >= x1 || y >= y1) RET(0);
    obj_t *br = OBJ(d->brush, O_BRUSH);
    if (!br || br->style == 1) RET(0);
    uint8_t c = index_of(d, ref), fill = index_of(d, br->color);
#define INSIDE(px, py) (type ? *at(&s, px, py) == c : *at(&s, px, py) != c)
    if (!INSIDE(x, y)) RET(0);
    int w = x1 - x0, h = y1 - y0;
    uint8_t *seen = (uint8_t *)calloc((size_t)w, (size_t)h);
    int *stack = (int *)malloc(sizeof(int) * 2 * (size_t)(w * h + 1));
    if (!seen || !stack) { free(seen); free(stack); RET(0); }
    int n = 0, minx = x, miny = y, maxx = x, maxy = y;
    stack[n++] = x, stack[n++] = y;
    while (n) {
        int py = stack[--n], px = stack[--n];
        if (seen[(py - y0) * w + (px - x0)] || !INSIDE(px, py)) continue;
        int l = px, r = px;                              /* the run along this line */
        while (l > x0 && !seen[(py - y0) * w + (l - 1 - x0)] && INSIDE(l - 1, py)) l--;
        while (r + 1 < x1 && !seen[(py - y0) * w + (r + 1 - x0)] && INSIDE(r + 1, py)) r++;
        for (int i = l; i <= r; i++) {
            seen[(py - y0) * w + (i - x0)] = 1;
            for (int dy = -1; dy <= 1; dy += 2) {
                int qy = py + dy;
                if (qy < y0 || qy >= y1 || seen[(qy - y0) * w + (i - x0)] || n + 2 > 2 * (w * h + 1)) continue;
                if (INSIDE(i, qy) && (i == l || !INSIDE(i - 1, qy) || seen[(qy - y0) * w + (i - 1 - x0)])) stack[n++] = i, stack[n++] = qy;
            }
        }
        if (l < minx) minx = l;
        if (r > maxx) maxx = r;
        if (py < miny) miny = py;
        if (py > maxy) maxy = py;
    }
#undef INSIDE
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (seen[j * w + i]) *at(&s, x0 + i, y0 + j) = fill;
    free(seen), free(stack);
    drawn(d, &s, minx, miny, maxx + 1, maxy + 1);
    RET(1);
}

/* ------------------------------------------------------------ palettes */
static uint32_t g_screen_pal;                            /* the palette realized on the screen */
static uint32_t entry(const uint8_t *e) { return (uint32_t)e[0] << 16 | (uint32_t)e[1] << 8 | e[2]; }   /* PALETTEENTRY r,g,b,flags */
void GDI_CREATEPALETTE(CPU *cpu) {
    ARGS(4);
    const uint8_t *lp = w16_ptr(L());
    if (!lp) RET(0);
    uint16_t h = obj_new(O_PALETTE);
    obj_t *p = OBJ(h, O_PALETTE);
    if (!p) RET(0);
    p->n = (lp[2] | lp[3] << 8) > 256 ? 256 : (lp[2] | lp[3] << 8);
    for (int k = 0; k < p->n; k++) p->c[k] = entry(lp + 4 + 4 * k);
    if (g_trace) fprintf(stderr, "[gfx] CreatePalette: %d colours = %04X\n", p->n, h);
    RET(h);
}
void USER_SELECTPALETTE(CPU *cpu) {
    ARGS(6);
    obj_t *d = OBJ(W(), O_DC); uint16_t h = W(); (void)W();
    if (!d || !OBJ(h, O_PALETTE)) RET(0);
    uint16_t old = d->pal;
    d->pal = h;
    RET(old);
}
void USER_REALIZEPALETTE(CPU *cpu) {
    ARGS(2);
    obj_t *d = OBJ(W(), O_DC);
    obj_t *p = d ? OBJ(d->pal, O_PALETTE) : NULL;
    if (!p || d->pal == H0 + S_DEFAULT_PALETTE) RET(0);
    if (d->screen || d->pal == g_screen_pal) {
        madeline_display_palette_realize(p->c, p->n);
        g_screen_pal = d->pal;
    }
    RET(p->n);
}
void GDI_ANIMATEPALETTE(CPU *cpu) {                 /* (hpal, first, count, entries): on the screen at once */
    ARGS(10);
    uint16_t h = W(), start = W(), n = W(); const uint8_t *e = w16_ptr(L());
    obj_t *p = OBJ(h, O_PALETTE);
    if (!p || !e || start >= 256) RET(0);
    if (start + n > 256) n = (uint16_t)(256 - start);
    for (int k = 0; k < n; k++) p->c[start + k] = entry(e + 4 * k);
    if (h == g_screen_pal) madeline_display_palette_animate(p->c + start, start, n);
    RET(0);
}
void GDI_SETPALETTEENTRIES(CPU *cpu) {              /* the same, for the next RealizePalette */
    ARGS(10);
    uint16_t h = W(), start = W(), n = W(); const uint8_t *e = w16_ptr(L());
    obj_t *p = OBJ(h, O_PALETTE);
    if (!p || !e || start >= 256) RET(0);
    if (start + n > 256) n = (uint16_t)(256 - start);
    for (int k = 0; k < n; k++) p->c[start + k] = entry(e + 4 * k);
    if (start + n > p->n) p->n = start + n;
    RET(n);
}
void GDI_GETPALETTEENTRIES(CPU *cpu) {
    ARGS(10);
    uint16_t h = W(), start = W(), n = W(); uint8_t *e = w16_ptr(L());
    obj_t *p = OBJ(h, O_PALETTE);
    if (!p) RET(0);
    if (!e) RET(p->n);
    uint16_t k = 0;
    for (; k < n && start + k < 256; k++) {
        uint32_t c = p->c[start + k];
        e[4 * k] = (uint8_t)(c >> 16), e[4 * k + 1] = (uint8_t)(c >> 8), e[4 * k + 2] = (uint8_t)c, e[4 * k + 3] = 0;
    }
    RET(k);
}
void GDI_GETSYSTEMPALETTEENTRIES(CPU *cpu) {
    ARGS(10);
    (void)W(); uint16_t start = W(), n = W(); uint8_t *e = w16_ptr(L());
    if (!e) RET(256);
    uint32_t hw[256];
    madeline_display_palette_get(hw);
    uint16_t k = 0;
    for (; k < n && start + k < 256; k++) e[4 * k] = (uint8_t)(hw[start + k] >> 16), e[4 * k + 1] = (uint8_t)(hw[start + k] >> 8), e[4 * k + 2] = (uint8_t)hw[start + k], e[4 * k + 3] = 0;
    RET(k);
}
void GDI_GETNEARESTPALETTEINDEX(CPU *cpu) {
    ARGS(6);
    obj_t *p = OBJ(W(), O_PALETTE); uint32_t ref = L();
    if (!p || !p->n) RET(0);
    RET(nearest_in(p->c, p->n, rgb_of_ref(ref)));
}
void GDI_SETSYSTEMPALETTEUSE(CPU *cpu) { ARGS(4); (void)W(); (void)W(); RET(1 /* SYSPAL_STATIC */); }

/* ------------------------------------------------------------ WinG */
void WING_WINGCREATEDC(CPU *cpu) { ARGS(0); RET(dc_new(0)); }
void WING_WINGRECOMMENDDIBFORMAT(CPU *cpu) {        /* the screen's: 640 by 480, top-down, 8 bits */
    ARGS(4);
    uint8_t *b = w16_ptr(L());
    if (!b) RET(0);
    int32_t v[3] = { 40, SCR_W, -SCR_H };
    memset(b, 0, 40);
    memcpy(b, v, 12);
    b[12] = 1, b[14] = 8;
    RET(1);
}
void WING_WINGCREATEBITMAP(CPU *cpu) {              /* (hdc, BITMAPINFO far *, void far * far *bits) */
    ARGS(10);
    (void)W(); const uint8_t *bmi = w16_ptr(L()); uint32_t pp = L();
    if (!bmi) RET(0);
    int32_t w, h;
    memcpy(&w, bmi + 4, 4), memcpy(&h, bmi + 8, 4);
    if (bmi[14] != 8 || w <= 0 || !h) { fprintf(stderr, "[gfx] WinGCreateBitmap: %dx%d, %d bpp is not a WinG bitmap\n", w, h, bmi[14]); RET(0); }
    uint16_t hb = obj_new(O_BITMAP);
    obj_t *b = OBJ(hb, O_BITMAP);
    if (!b) RET(0);
    b->w = w, b->h = h < 0 ? -h : h, b->topdown = h < 0, b->stride = (w + 3) & ~3;
    b->sel = w16_global_alloc((uint32_t)b->stride * (uint32_t)b->h);    /* tiled: the game walks it with huge pointers */
    if (!b->sel) { b->type = O_FREE; RET(0); }
    const uint8_t *q = bmi + (bmi[0] | bmi[1] << 8);
    for (int k = 0; k < 256; k++) b->ctab[k] = (uint32_t)q[4 * k + 2] << 16 | (uint32_t)q[4 * k + 1] << 8 | q[4 * k];
    uint8_t *out = w16_ptr(pp);
    if (out) { uint32_t fp = (uint32_t)b->sel << 16; memcpy(out, &fp, 4); }
    if (g_trace) fprintf(stderr, "[gfx] WinGCreateBitmap: %dx%d %s at %04X:0000 = %04X\n", b->w, b->h, b->topdown ? "top-down" : "bottom-up", b->sel, hb);
    RET(hb);
}
void WING_WINGSETDIBCOLORTABLE(CPU *cpu) {          /* (hdc, first, count, RGBQUAD far *) */
    ARGS(10);
    obj_t *d = OBJ(W(), O_DC); uint16_t start = W(), n = W(); const uint8_t *q = w16_ptr(L());
    obj_t *b = d ? OBJ(d->bmp, O_BITMAP) : NULL;
    if (!b || !q || start >= 256) RET(0);
    if (start + n > 256) n = (uint16_t)(256 - start);
    for (int k = 0; k < n; k++) b->ctab[start + k] = (uint32_t)q[4 * k + 2] << 16 | (uint32_t)q[4 * k + 1] << 8 | q[4 * k];
    if (!madeline_display_palette_realized()) madeline_display_palette_animate(b->ctab + start, start, n);
    RET(n);
}
void WING_WINGBITBLT(CPU *cpu) {                    /* (dst, x, y, w, h, src, xs, ys) */
    ARGS(16);
    uint16_t hd = W(); int16_t x = SW(), y = SW(), w = SW(), h = SW(); uint16_t hs = W(); int16_t sx = SW(), sy = SW();
    obj_t *s = OBJ(hs, O_DC), *b = s ? OBJ(s->bmp, O_BITMAP) : NULL;
    if (b && !madeline_display_palette_realized()) madeline_display_palette_set(b->ctab, 0, 256);
    RET(blit(hd, x, y, w, h, hs, sx, sy, 0x00CC0020u));
}

/* ------------------------------------------------------------ text */
static const char *const k_fonts[] = {
    "/System/Library/Fonts/Supplemental/Courier New Bold.ttf",
    "/Library/Fonts/Courier New Bold.ttf",
    "/System/Library/Fonts/Menlo.ttc",
    "/System/Library/Fonts/Monaco.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
    "/usr/share/fonts/dejavu/DejaVuSansMono-Bold.ttf",
    "/usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
    "/usr/share/fonts/liberation-mono/LiberationMono-Bold.ttf",
    "/usr/share/fonts/truetype/freefont/FreeMonoBold.ttf",
    "C:/Windows/Fonts/courbd.ttf",
    "C:/Windows/Fonts/consolab.ttf",
    NULL
};
static const char *font_file(void) {
    static const char *found;
    static int looked;
    if (!looked) {
        looked = 1;
        const char *e = getenv("MADELINE_FONT");
        if (e && *e) { found = e; return found; }
        for (int i = 0; k_fonts[i]; i++) { FILE *f = fopen(k_fonts[i], "rb"); if (f) { fclose(f); found = k_fonts[i]; break; } }
        if (!found) fprintf(stderr, "[gdi] no monospaced TrueType font found: the game's text is not drawn (MADELINE_FONT=<file.ttf>)\n");
    }
    return found;
}
const char *w16_font_file(void) { return font_file(); }
static TTF_Font *ttf_at(int h) {                    /* a font whose lines are about h pixels */
    static struct { int h; TTF_Font *f; } cache[8];
    static int n;
    if (h < 4) h = 4;
    for (int i = 0; i < n; i++) if (cache[i].h == h) return cache[i].f;
    const char *file = font_file();
    if (!file || (!TTF_WasInit() && TTF_Init() != 0)) return NULL;
    TTF_Font *f = TTF_OpenFont(file, h);
    if (f && TTF_FontHeight(f) > 0 && TTF_FontHeight(f) != h) {
        int pt = h * h / TTF_FontHeight(f);
        TTF_CloseFont(f);
        f = TTF_OpenFont(file, pt > 2 ? pt : 2);
    }
    if (f && !strstr(file, "Bold") && !strstr(file, "bd")) TTF_SetFontStyle(f, TTF_STYLE_BOLD);
    if (n < 8) cache[n].h = h, cache[n++].f = f;
    return f;
}
/* The cell of one character: the game's width and height (CreateFont's),
 * or the font's own advance when it asked for none. */
static void font_cell(obj_t *d, int ch, int *cw, int *chh, TTF_Font **ff) {
    obj_t *f = OBJ(d->font, O_FONT);
    int fh = f && f->fh ? (f->fh < 0 ? -f->fh : f->fh) : 16, fw = f ? f->fw : 0;
    TTF_Font *t = ttf_at(fh);
    int adv = fw ? fw : fh / 2;
    if (!fw && t) { int mnx, mxx, mny, mxy; if (TTF_GlyphMetrics(t, (uint16_t)ch, &mnx, &mxx, &mny, &mxy, &adv) != 0) adv = fh / 2; }
    *cw = adv, *chh = fh, *ff = t;
}
static uint32_t text_extent(obj_t *d, const char *s, int n) {
    int w = 0, h = 16;
    for (int i = 0; i < n; i++) { int cw; TTF_Font *t; font_cell(d, (unsigned char)s[i], &cw, &h, &t); w += cw; }
    if (!n) { int cw; TTF_Font *t; font_cell(d, ' ', &cw, &h, &t); }
    return (uint32_t)(uint16_t)w | (uint32_t)(uint16_t)h << 16;
}
void GDI_CREATEFONT(CPU *cpu) {
    ARGS(30);
    int16_t h = SW(), w = SW(); (void)SW(); (void)SW(); int16_t weight = SW();
    for (int i = 0; i < 8; i++) (void)W();
    const char *face = w16_str(L());
    uint16_t hf = obj_new(O_FONT);
    obj_t *f = OBJ(hf, O_FONT);
    if (f) f->fh = h, f->fw = w < 0 ? -w : w, f->weight = weight;
    if (g_trace) fprintf(stderr, "[gfx] CreateFont(\"%s\", %dx%d, weight %d) = %04X\n", face ? face : "", w, h, weight, hf);
    RET(hf);
}
void GDI_GETTEXTEXTENT(CPU *cpu) {
    ARGS(8);
    obj_t *d = OBJ(W(), O_DC); const char *s = w16_str(L()); int16_t n = SW();
    if (!d || !s || n < 0) RET(0);
    RET(text_extent(d, s, n));
}
void GDI_TEXTOUT(CPU *cpu) {
    ARGS(12);
    obj_t *d = OBJ(W(), O_DC); int16_t x = SW(), y = SW(); const char *str = w16_str(L()); int16_t n = SW();
    surf_t s;
    if (!d || !str || n <= 0 || !surface(d, &s)) RET(0);
    if (g_trace) fprintf(stderr, "[gfx] TextOut(%d,%d,\"%.*s\")\n", x, y, n, str);
    int x0, y0, x1, y1, cx = x, hgt = 16;
    limits(d, &s, &x0, &y0, &x1, &y1);
    uint8_t fg = index_of(d, d->text), bg = index_of(d, d->bk);
    SDL_Color white = { 255, 255, 255, 255 };
    for (int i = 0; i < n; i++) {
        int cw, ch = (unsigned char)str[i];
        TTF_Font *t;
        font_cell(d, ch, &cw, &hgt, &t);
        SDL_Surface *g = t && ch > ' ' ? TTF_RenderGlyph_Solid(t, (uint16_t)ch, white) : NULL;
        int gadv = cw;
        if (g && t) { int mnx, mxx, mny, mxy; if (TTF_GlyphMetrics(t, (uint16_t)ch, &mnx, &mxx, &mny, &mxy, &gadv) != 0 || gadv <= 0) gadv = g->w; }
        int gh = t ? TTF_FontHeight(t) : hgt;
        for (int j = 0; j < hgt; j++)
            for (int k = 0; k < cw; k++) {
                int px = cx + k, py = y + j;
                if (px < x0 || py < y0 || px >= x1 || py >= y1) continue;
                int on = 0;
                if (g) {                                 /* the glyph's advance box, fitted to the cell */
                    int gx = k * gadv / cw, gy = j * gh / hgt;
                    if (gx < g->w && gy < g->h) on = ((const uint8_t *)g->pixels)[gy * g->pitch + gx] != 0;
                }
                if (on) *at(&s, px, py) = fg;
                else if (d->bkmode == 2) *at(&s, px, py) = bg;
            }
        if (g) SDL_FreeSurface(g);
        cx += cw;
    }
    drawn(d, &s, x, y, cx, y + hgt);
    RET(1);
}
