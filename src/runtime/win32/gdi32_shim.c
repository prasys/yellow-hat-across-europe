/*
 * gdi32_shim.c - the game's GDI and WinG calls, and its printer's, on the
 * core's 256-colour screen (src/core/display.c) and PDF page
 * (src/core/print_core.c).
 *
 * The game's whole GDI import list (19 calls), WING32.DLL's 4 and USER32's
 * GetDC/ReleaseDC are answered here; win32hle's truecolour GDI is not
 * involved. This file owns the handles (device contexts, bitmaps, palettes)
 * and reads the game's structures (BITMAPINFO, LOGPALETTE, DOCINFO) out of
 * guest memory; what is drawn goes to the core as plain pixels and colours.
 *
 * The printer is a device context of its own (PRINTER_DC): GetDeviceCaps,
 * StretchDIBits and DeleteDC are shared with the screen and passed on by the
 * handle.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32_rt.h"

#define SCR_W MADELINE_SCR_W
#define SCR_H MADELINE_SCR_H

static int g_trace;

/* ---- handles ---- */
#define H_SCREEN_DC 0x5C000001u
#define H_WING_DC   0x5C100000u              /* + slot */
#define H_BITMAP    0x5B000000u              /* + slot */
#define H_PALETTE   0x5A000000u              /* + slot */
#define H_STOCK     0x57000000u              /* + GetStockObject's index */
#define H_OLD_BMP   0x57000100u              /* the 1x1 bitmap a new memory DC holds */
#define H_OLD_PAL   (H_STOCK + 15u)          /* DEFAULT_PALETTE */
#define PRINTER_DC  0x5D000001u

typedef struct { int used, w, h, pitch, topdown; uint8_t *bits; uint32_t ctab[256]; } bitmap_t;
typedef struct { int used, n; uint32_t c[256]; } palette_t;
typedef struct { int used; uint32_t bmp; } wingdc_t;
#define MAX_BITMAPS  64
#define MAX_PALETTES 64
#define MAX_WINGDCS  16
static bitmap_t  g_bmp[MAX_BITMAPS];
static palette_t g_pal[MAX_PALETTES];
static wingdc_t  g_wdc[MAX_WINGDCS];
static uint32_t  g_screen_pal;               /* the palette selected into the screen DC */

static bitmap_t  *BMP(uint32_t h) { uint32_t i = h - H_BITMAP;  return i < MAX_BITMAPS  && g_bmp[i].used ? &g_bmp[i] : NULL; }
static palette_t *PAL(uint32_t h) { uint32_t i = h - H_PALETTE; return i < MAX_PALETTES && g_pal[i].used ? &g_pal[i] : NULL; }
static wingdc_t  *WDC(uint32_t h) { uint32_t i = h - H_WING_DC; return i < MAX_WINGDCS  && g_wdc[i].used ? &g_wdc[i] : NULL; }

void madeline_gdi32_init(void) {
    g_trace = getenv("MADELINE_GFXTRACE") != NULL;
    madeline_display_init();
    hle_set_screen_size(SCR_W, SCR_H);
}

/* ---- the printer ---- */
static int g_print_open, g_print_doc;
static uint32_t print_caps(uint32_t index) {
    switch (index) {
        /* The game treats four "is it zero?" answers as abilities (8, 2, 1 and
         * 4: the RC_ bits of RASTERCAPS, asked for as if they were indices)
         * and shows a warning box for each that is zero. 8, 2 and 4 are real
         * indices that no printer answers with zero. 1 is not an index at all:
         * Windows 95 answered it from the middle of the driver's version and
         * technology words, which is never zero either. */
        case 1:   return 1;
        case 2:   return 2;                              /* TECHNOLOGY: DT_RASPRINTER */
        case 4:   return MADELINE_PRINT_PAGE_W * 254 / (MADELINE_PRINT_DPI * 10);   /* HORZSIZE, mm */
        case 6:   return MADELINE_PRINT_PAGE_H * 254 / (MADELINE_PRINT_DPI * 10);   /* VERTSIZE */
        case 8:   return MADELINE_PRINT_PAGE_W;          /* HORZRES */
        case 10:  return MADELINE_PRINT_PAGE_H;          /* VERTRES */
        case 12:  return 24;                             /* BITSPIXEL */
        case 14:  return 1;                              /* PLANES */
        case 24:  return (uint32_t)-1;                   /* NUMCOLORS: more than 256 */
        case 38:  return 0x0001u | 0x0008u | 0x0200u | 0x0800u;   /* RASTERCAPS: BITBLT, BITMAP64, DIBTODEV, STRETCHDIB */
        case 88: case 90: return MADELINE_PRINT_DPI;     /* LOGPIXELSX/Y */
        case 110: return MADELINE_PRINT_PAGE_W;          /* PHYSICALWIDTH */
        case 111: return MADELINE_PRINT_PAGE_H;          /* PHYSICALHEIGHT */
    }
    return 0;
}
/* StretchDIBits onto the page (arguments as for the screen, below): the part
 * of the DIB that was asked for is kept as it is, with the place it is to
 * fill. Scaling it up to the page is left to whatever shows or prints the PDF,
 * which does it better than 300 dots of our own would. Returns the lines taken. */
static uint32_t print_stretch(void) {
    int xd = (int)A32(1), yd = (int)A32(2), wd = (int)A32(3), hd = (int)A32(4);
    int xs = (int)A32(5), ys = (int)A32(6), ws = (int)A32(7), hs = (int)A32(8);
    const uint8_t *bits = (const uint8_t *)APTR(9), *bmi = (const uint8_t *)APTR(10);
    int32_t w, h;
    if (!g_print_open || !A32(9) || !A32(10) || wd <= 0 || hd <= 0 || ws <= 0 || hs <= 0) return 0;
    memcpy(&w, bmi + 4, 4), memcpy(&h, bmi + 8, 4);
    int bpp = bmi[14], topdown = h < 0;
    if (h < 0) h = -h;
    if (madeline_print_trace()) fprintf(stderr, "[print] StretchDIBits %dx%d %dbpp usage %u, %d,%d %dx%d -> %d,%d %dx%d\n", w, h, bpp, A32(11), xs, ys, ws, hs, xd, yd, wd, hd);
    if ((bpp != 8 && bpp != 24) || (bpp == 8 && A32(11) != 0) || xs < 0 || ys < 0 || xs + ws > w || ys + hs > h) {
        fprintf(stderr, "[print] StretchDIBits: a %dx%d, %d bpp picture (usage %u) is not printed\n", w, h, bpp, A32(11));
        return 0;
    }
    int32_t head;
    memcpy(&head, bmi, 4);
    const uint8_t *tab = bmi + head;                     /* RGBQUAD b,g,r,0 */
    int pitch = (w * bpp + 31) / 32 * 4;
    uint8_t *rgb = (uint8_t *)malloc((size_t)ws * (size_t)hs * 3);
    if (!rgb) return 0;
    for (int j = 0; j < hs; j++) {                       /* j: from the top of the part asked for; ys counts from the bottom of a bottom-up DIB */
        int qy = topdown ? ys + j : h - ys - hs + j;
        const uint8_t *row = bits + (size_t)(topdown ? qy : h - 1 - qy) * (size_t)pitch;
        uint8_t *d = rgb + (size_t)j * (size_t)ws * 3;
        for (int i = 0; i < ws; i++, d += 3) {
            const uint8_t *c = bpp == 8 ? tab + 4 * row[xs + i] : row + 3 * (xs + i);
            d[0] = c[2], d[1] = c[1], d[2] = c[0];
        }
    }
    /* keep_shape: the height is the picture's own at that width, not hd, the game's 4:3 (print_core.c) */
    int ok = madeline_print_add_piece_rgb(ws, hs, rgb, xd, yd, wd, (int)((long long)wd * hs / ws));
    free(rgb);
    return ok ? (uint32_t)hs : 0;
}

/* GetProfileStringA(section, key, default, buffer, size): WIN.INI. The one
 * thing the game reads is [windows] device=, the default printer, and it
 * wants three parts with commas between. Anything else gets its default, as
 * from an empty WIN.INI. */
static void p_GetProfileStringA(void) {
    const char *sec = ASTR(0), *key = ASTR(1), *def = ASTR(2), *v;
    uint32_t n = A32(4);
    char *out = ASTR(3);
    v = sec && key && !strcmp(sec, "windows") && !strcmp(key, "device") ? "Print or PDF,madeline,PDF:" : def ? def : "";
    if (!A32(3) || !n) RET(0, 5);
    snprintf(out, n, "%s", v);
    RET((uint32_t)strlen(out), 5);
}
static void p_CreateDCA(void) {                          /* (driver, device, port, DEVMODE *): only ever the printer */
    if (madeline_print_trace()) fprintf(stderr, "[print] CreateDCA(%s, %s)\n", ASTR(0) ? ASTR(0) : "", ASTR(1) ? ASTR(1) : "");
    g_print_open = 1;
    RET(PRINTER_DC, 4);
}
static void p_StartDocA(void) {                          /* (hdc, DOCINFO *: size, name, output, ...) */
    if (A32(0) != PRINTER_DC || !g_print_open) RET((uint32_t)-1, 2);
    madeline_print_begin_doc(A32(1) && MEM32(A32(1) + 4) ? (const char *)hle_ptr(MEM32(A32(1) + 4)) : "");
    g_print_doc = 1;
    RET(1, 2);                                           /* the job's number */
}
static void p_StartPage(void) { RET(A32(0) == PRINTER_DC && g_print_doc ? 1u : 0u, 1); }
static void p_EndPage(void)   { RET(A32(0) == PRINTER_DC && g_print_doc ? 1u : 0u, 1); }
static void p_AbortDoc(void)  { if (A32(0) == PRINTER_DC) { g_print_doc = 0; madeline_print_abort_doc(); } RET(1, 1); }
static void p_EndDoc(void) {
    if (A32(0) != PRINTER_DC || !g_print_doc) RET((uint32_t)-1, 1);
    g_print_doc = 0;
    RET(madeline_print_end_doc() ? 1u : (uint32_t)-1, 1);
}

const win32hle_shim madeline_print32_shims[] = {
    { "GetProfileStringA", p_GetProfileStringA }, { "CreateDCA", p_CreateDCA },
    { "StartDocA", p_StartDocA }, { "StartPage", p_StartPage }, { "EndPage", p_EndPage }, { "EndDoc", p_EndDoc }, { "AbortDoc", p_AbortDoc },
    { 0, 0 }
};

/* ---- device contexts ---- */
static void g_GetDC(void)     { RET(H_SCREEN_DC, 1); }
static void g_ReleaseDC(void) { RET(1, 2); }
static void g_DeleteDC(void) {
    wingdc_t *d = WDC(A32(0));
    if (d) d->used = 0;
    if (A32(0) == PRINTER_DC) { g_print_open = g_print_doc = 0; madeline_print_abort_doc(); }
    RET(1, 1);
}
static void g_GetDeviceCaps(void) {
    uint32_t v = 0;
    if (A32(0) == PRINTER_DC) RET(print_caps(A32(1)), 2);
    switch (A32(1)) {
        case 8:   v = SCR_W; break;                      /* HORZRES */
        case 10:  v = SCR_H; break;                      /* VERTRES */
        case 12:  v = 8; break;                          /* BITSPIXEL */
        case 14:  v = 1; break;                          /* PLANES */
        case 24:  v = 20; break;                         /* NUMCOLORS: the static ones */
        case 38:  v = 0x0100u | 0x0001u | 0x0008u | 0x0800u; break;   /* RASTERCAPS: RC_PALETTE, BITBLT, BITMAP64, STRETCHDIB */
        case 88: case 90: v = 96; break;                 /* LOGPIXELSX/Y */
        case 104: v = 256; break;                        /* SIZEPALETTE */
        case 106: v = 20; break;                         /* NUMRESERVED */
        case 108: v = 18; break;                         /* COLORRES */
    }
    RET(v, 2);
}

/* ---- objects ---- */
static void g_GetStockObject(void) { RET(H_STOCK + (A32(0) & 0xFF), 1); }
static void g_SelectObject(void) {
    wingdc_t *d = WDC(A32(0));
    if (d && BMP(A32(1))) { uint32_t old = d->bmp ? d->bmp : H_OLD_BMP; d->bmp = A32(1); RET(old, 2); }
    if (d && A32(1) == H_OLD_BMP) { uint32_t old = d->bmp; d->bmp = 0; RET(old ? old : H_OLD_BMP, 2); }
    RET(H_STOCK, 2);
}
static void g_DeleteObject(void) {
    bitmap_t *b = BMP(A32(0)); palette_t *p = PAL(A32(0));
    if (b) { hle_free(b->bits); b->used = 0; }
    if (p) { p->used = 0; if (g_screen_pal == A32(0)) g_screen_pal = 0; }
    RET(1, 1);
}
static void g_SetBkMode(void) { RET(2 /* OPAQUE */, 2); }
static void g_TextOutA(void) {
    if (g_trace) fprintf(stderr, "[gfx] TextOutA(%d,%d,\"%.*s\")\n", (int)A32(1), (int)A32(2), (int)A32(4), ASTR(3) ? ASTR(3) : "");
    RET(1, 5);
}

/* ---- palettes ---- */
static uint32_t entry(uint32_t va) { return (uint32_t)MEM8(va) << 16 | (uint32_t)MEM8(va + 1) << 8 | MEM8(va + 2); }   /* PALETTEENTRY r,g,b,flags */
static void g_CreatePalette(void) {                      /* LOGPALETTE: version, count, entries */
    uint32_t lp = A32(0);
    for (int i = 0; i < MAX_PALETTES; i++) if (!g_pal[i].used) {
        palette_t *p = &g_pal[i];
        memset(p, 0, sizeof *p);
        p->used = 1, p->n = MEM16(lp + 2) > 256 ? 256 : MEM16(lp + 2);
        for (int k = 0; k < p->n; k++) p->c[k] = entry(lp + 4 + 4u * (uint32_t)k);
        if (g_trace) fprintf(stderr, "[gfx] CreatePalette: %d colours\n", p->n);
        RET(H_PALETTE + (uint32_t)i, 1);
    }
    RET(0, 1);
}
static void g_SelectPalette(void) {
    uint32_t old = H_OLD_PAL;
    if (A32(0) == H_SCREEN_DC) { old = g_screen_pal ? g_screen_pal : H_OLD_PAL; g_screen_pal = PAL(A32(1)) ? A32(1) : 0; }
    RET(old, 3);
}
static void g_RealizePalette(void) {
    palette_t *p = A32(0) == H_SCREEN_DC ? PAL(g_screen_pal) : NULL;
    if (!p) RET(0, 1);
    madeline_display_palette_realize(p->c, p->n);
    RET((uint32_t)p->n, 1);
}
static void set_entries(int animate) {                   /* (hpal, start, count, entries) */
    palette_t *p = PAL(A32(0));
    uint32_t start = A32(1), n = A32(2), lp = A32(3);
    if (!p || !lp || start >= 256) RET(0, 4);
    if (start + n > 256) n = 256 - start;
    for (uint32_t i = 0; i < n; i++) p->c[start + i] = entry(lp + 4 * i);
    if (!animate && (int)(start + n) > p->n) p->n = (int)(start + n);
    /* AnimatePalette reaches the screen at once; SetPaletteEntries waits for RealizePalette. */
    if (animate && A32(0) == g_screen_pal && madeline_display_palette_realized()) madeline_display_palette_animate(p->c + start, (int)start, (int)n);
    RET(animate ? 1u : n, 4);
}
static void g_AnimatePalette(void)    { set_entries(1); }
static void g_SetPaletteEntries(void) { set_entries(0); }

/* ---- WinG ---- */
static int32_t rd32(const uint8_t *b, int o) { int32_t v; memcpy(&v, b + o, 4); return v; }
static void g_WinGCreateDC(void) {
    for (int i = 0; i < MAX_WINGDCS; i++) if (!g_wdc[i].used) {
        g_wdc[i].used = 1, g_wdc[i].bmp = 0;
        RET(H_WING_DC + (uint32_t)i, 0);
    }
    RET(0, 0);
}
static void g_WinGCreateBitmap(void) {                   /* (hdc, BITMAPINFO *, void **bits) */
    const uint8_t *bmi = (const uint8_t *)APTR(1);
    uint32_t pp = A32(2);
    int w = rd32(bmi, 4), h = rd32(bmi, 8), bpp = bmi[14];
    if (bpp != 8 || w <= 0 || !h) { fprintf(stderr, "[gfx] WinGCreateBitmap: %dx%d, %d bpp is not a WinG bitmap\n", w, h, bpp); RET(0, 3); }
    for (int i = 0; i < MAX_BITMAPS; i++) if (!g_bmp[i].used) {
        bitmap_t *b = &g_bmp[i];
        memset(b, 0, sizeof *b);
        b->used = 1, b->w = w, b->h = h < 0 ? -h : h, b->topdown = h < 0, b->pitch = (w + 3) & ~3;
        b->bits = (uint8_t *)hle_alloc((uint32_t)(b->pitch * b->h));
        const uint8_t *q = bmi + rd32(bmi, 0);           /* RGBQUAD b,g,r,0 */
        for (int k = 0; k < 256; k++) b->ctab[k] = (uint32_t)q[4 * k + 2] << 16 | (uint32_t)q[4 * k + 1] << 8 | q[4 * k];
        if (pp) MEM32(pp) = hle_va(b->bits);
        if (g_trace) fprintf(stderr, "[gfx] WinGCreateBitmap: %dx%d %s\n", b->w, b->h, b->topdown ? "top-down" : "bottom-up");
        RET(H_BITMAP + (uint32_t)i, 3);
    }
    RET(0, 3);
}
static void g_WinGSetDIBColorTable(void) {               /* (hdc, start, count, RGBQUAD *) */
    wingdc_t *d = WDC(A32(0));
    bitmap_t *b = d ? BMP(d->bmp) : NULL;
    uint32_t start = A32(1), n = A32(2);
    const uint8_t *q = (const uint8_t *)APTR(3);
    if (!b || !q || start >= 256) RET(0, 4);
    if (start + n > 256) n = 256 - start;
    for (uint32_t k = 0; k < n; k++) b->ctab[start + k] = (uint32_t)q[4 * k + 2] << 16 | (uint32_t)q[4 * k + 1] << 8 | q[4 * k];
    /* A game that never realizes a palette shows the bitmap's own colours. */
    if (!madeline_display_palette_realized()) madeline_display_palette_animate(b->ctab + start, (int)start, (int)n);
    RET(n, 4);
}
static void g_WinGBitBlt(void) {                         /* (dst, x, y, w, h, src, xs, ys) */
    int dx = (int)A32(1), dy = (int)A32(2), w = (int)A32(3), h = (int)A32(4), sx = (int)A32(6), sy = (int)A32(7);
    wingdc_t *s = WDC(A32(5));
    bitmap_t *b = s ? BMP(s->bmp) : NULL;
    if (A32(0) != H_SCREEN_DC || !b) RET(0, 8);
    if (!madeline_display_palette_realized()) madeline_display_palette_set(b->ctab, 0, 256);
    /* The source rectangle, clipped to the bitmap; the screen clips the rest. */
    int x0 = dx, x1 = dx + w, q0 = sx, y0 = dy, y1 = dy + h, r0 = sy;
    if (q0 < 0) x0 -= q0, q0 = 0;
    if (x1 - x0 > b->w - q0) x1 = x0 + b->w - q0;
    if (r0 < 0) y0 -= r0, r0 = 0;
    if (y1 - y0 > b->h - r0) y1 = y0 + b->h - r0;
    if (x1 > x0 && y1 > y0) {
        const uint8_t *top = b->bits + (size_t)(b->topdown ? r0 : b->h - 1 - r0) * (size_t)b->pitch + q0;
        madeline_display_blit_indexed(x0, y0, x1 - x0, y1 - y0, top, b->pitch, b->topdown);   /* re-coloured there */
    }
    if (x0 != dx || y0 != dy || x1 != dx + w || y1 != dy + h) madeline_display_damage(dx, dy, dx + w, dy + h);   /* the rest of the rectangle, as Windows would */
    RET(1, 8);
}

/* StretchDIBits(hdc, xd,yd,wd,hd, xs,ys,ws,hs, bits, bmi, usage, rop): a DIB
 * straight onto the screen. An 8-bit one's colour table is indices into the
 * selected palette (DIB_PAL_COLORS) or colours to be matched (DIB_RGB_COLORS). */
static void g_StretchDIBits(void) {
    int xd = (int)A32(1), yd = (int)A32(2), wd = (int)A32(3), hd = (int)A32(4);
    int xs = (int)A32(5), ys = (int)A32(6), ws = (int)A32(7), hs = (int)A32(8);
    const uint8_t *bits = (const uint8_t *)APTR(9), *bmi = (const uint8_t *)APTR(10);
    uint32_t usage = A32(11);
    if (A32(0) == PRINTER_DC) RET(print_stretch(), 13);
    if (A32(0) != H_SCREEN_DC || !bits || !bmi || wd <= 0 || hd <= 0 || ws <= 0 || hs <= 0) RET(0, 13);
    int w = rd32(bmi, 4), h = rd32(bmi, 8), bpp = bmi[14], topdown = h < 0;
    if (h < 0) h = -h;
    int pitch = (w * bpp + 31) / 32 * 4;
    const uint8_t *tab = bmi + rd32(bmi, 0);
    uint8_t map[256], *scr = madeline_display_indices();
    if (g_trace) fprintf(stderr, "[gfx] StretchDIBits %dx%d %dbpp usage %u -> %d,%d %dx%d\n", w, h, bpp, usage, xd, yd, wd, hd);
    if (bpp == 8)
        for (int k = 0; k < 256; k++)
            map[k] = usage == 1 ? tab[2 * k] : madeline_display_nearest((uint32_t)tab[4 * k + 2] << 16 | (uint32_t)tab[4 * k + 1] << 8 | tab[4 * k]);
    else if (bpp != 24) { fprintf(stderr, "[gfx] StretchDIBits: %d bpp not drawn\n", bpp); RET(0, 13); }
    for (int j = 0; j < hd; j++) {
        int py = yd + j, sj = j * hs / hd;
        int qy = topdown ? ys + sj : h - 1 - (ys + hs - 1 - sj);    /* row from the top of the picture */
        if (py < 0 || py >= SCR_H || qy < 0 || qy >= h) continue;
        const uint8_t *row = bits + (size_t)(topdown ? qy : h - 1 - qy) * (size_t)pitch;
        for (int i = 0; i < wd; i++) {
            int px = xd + i, qx = xs + i * ws / wd;
            if (px < 0 || px >= SCR_W || qx < 0 || qx >= w) continue;
            scr[py * SCR_W + px] = bpp == 8 ? map[row[qx]]
                : madeline_display_nearest((uint32_t)row[3 * qx + 2] << 16 | (uint32_t)row[3 * qx + 1] << 8 | row[3 * qx]);
        }
    }
    madeline_display_damage(xd, yd, xd + wd, yd + hd);
    RET((uint32_t)hs, 13);
}

const win32hle_shim madeline_gdi32_shims[] = {
    { "GetDC", g_GetDC }, { "ReleaseDC", g_ReleaseDC }, { "DeleteDC", g_DeleteDC },
    { "GetDeviceCaps", g_GetDeviceCaps }, { "GetStockObject", g_GetStockObject }, { "SelectObject", g_SelectObject },
    { "DeleteObject", g_DeleteObject }, { "SetBkMode", g_SetBkMode }, { "TextOutA", g_TextOutA },
    { "CreatePalette", g_CreatePalette }, { "SelectPalette", g_SelectPalette }, { "RealizePalette", g_RealizePalette },
    { "AnimatePalette", g_AnimatePalette }, { "SetPaletteEntries", g_SetPaletteEntries },
    { "WinGCreateDC", g_WinGCreateDC }, { "WinGCreateBitmap", g_WinGCreateBitmap },
    { "WinGSetDIBColorTable", g_WinGSetDIBColorTable }, { "WinGBitBlt", g_WinGBitBlt },
    { "StretchDIBits", g_StretchDIBits },
    { 0, 0 }
};
