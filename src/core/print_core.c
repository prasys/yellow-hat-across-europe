/*
 * print_core.c - the printed page: the pictures the game sent, as a PDF.
 *
 * MADEURO.EXE prints one way (0x40FBB0, called with a picture and its size):
 * it asks "Would you like to print?", reads the default printer from WIN.INI
 * (GetProfileStringA "windows" / "device": "name,driver,port"), opens it with
 * CreateDCA, checks a few GetDeviceCaps answers, and then sends one page:
 * StartDocA, StartPage, a single StretchDIBits of the picture (8-bit, with
 * its colours) across the page's whole width and three quarters of that in
 * height, EndPage, EndDoc. No print dialog, no choice of printer.
 *
 * There is no 1996 printer driver here, so the runtime's printer shims
 * (src/runtime/win32/gdi32_shim.c) and this file are one. The page is kept
 * as the picture the game sent, at the size it sent it, and at EndDoc it
 * becomes a PDF in <data folder>/prints. That file is then handed to the
 * system: the print dialog on a Mac (which also saves PDFs), the PDF viewer
 * elsewhere (madeline_print_hand_over). Headless, the PDF is all that happens.
 *
 * One thing is not as a 1996 printer did it. The game's 4:3 box is not the
 * shape of either picture it prints (a painting is 596x349, the other
 * 548x290), so on paper they came out stretched tall, by a quarter and by
 * two fifths. Here a picture keeps the width it was given and its own shape,
 * and the page ends where the pictures do (keep_shape, write_pdf).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core.h"

/* The sheet the game is told of: 10 by 7.5 inches at 300 dots to the inch,
 * which its 4:3 box fills exactly. Any real paper is chosen later, in the
 * print dialog, which fits the page onto it. */
#define DPI     MADELINE_PRINT_DPI
#define PAGE_W  MADELINE_PRINT_PAGE_W
#define PAGE_H  MADELINE_PRINT_PAGE_H

typedef struct { int w, h, x, y, dw, dh; uint8_t *rgb; } piece_t;   /* a picture and where on the page it goes */
#define MAX_PIECES 8
static piece_t g_piece[MAX_PIECES];
static int     g_pieces;
static char    g_title[64], g_dir[1100];
static int     g_trace = -1;
int madeline_print_trace(void) { if (g_trace < 0) g_trace = getenv("MADELINE_GFXTRACE") != NULL; return g_trace; }

void madeline_print_init(const char *save_root) { snprintf(g_dir, sizeof g_dir, "%s/prints", save_root); }

static void forget_page(void) {
    for (int i = 0; i < g_pieces; i++) free(g_piece[i].rgb);
    g_pieces = 0;
}

/* ---- the page as a PDF: one page, each picture an image stretched to its place ---- */
/* The colours are a monitor's (sRGB, near enough: its primaries, gamma 2.2).
 * Left as "device" colours, a Mac shows and prints them visibly off: the
 * paint box's red turns orange. */
static const char k_srgb[] = "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [2.2 2.2 2.2] "
                             "/Matrix [0.4124 0.2126 0.0193 0.3576 0.7152 0.1192 0.1805 0.0722 0.9505] >>]";
static int write_pdf(const char *file) {
    FILE *f = fopen(file, "wb");
    if (!f) { perror(file); return 0; }
    long at[4 + 2 * MAX_PIECES];
    int n = 0;
    char body[160 * MAX_PIECES];
    size_t len = 0;
    const double pt = 72.0 / DPI;
    int page_h = 1;                                      /* the page stops under the lowest picture */
    for (int i = 0; i < g_pieces; i++) if (g_piece[i].y + g_piece[i].dh > page_h) page_h = g_piece[i].y + g_piece[i].dh;
    for (int i = 0; i < g_pieces; i++) {                 /* PDF measures from the bottom of the page */
        const piece_t *p = &g_piece[i];
        len += (size_t)snprintf(body + len, sizeof body - len, "q %.2f 0 0 %.2f %.2f %.2f cm /P%d Do Q\n",
                                p->dw * pt, p->dh * pt, p->x * pt, (page_h - p->y - p->dh) * pt, i);
    }
    fprintf(f, "%%PDF-1.4\n%%\xE2\xE3\xCF\xD3\n");
    at[n++] = ftell(f); fprintf(f, "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    at[n++] = ftell(f); fprintf(f, "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n");
    at[n++] = ftell(f);
    fprintf(f, "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Contents 4 0 R /Resources << /XObject <<", PAGE_W * pt, page_h * pt);
    for (int i = 0; i < g_pieces; i++) fprintf(f, " /P%d %d 0 R", i, 5 + i);
    fprintf(f, " >> >> >>\nendobj\n");
    at[n++] = ftell(f); fprintf(f, "4 0 obj\n<< /Length %lu >>\nstream\n%sendstream\nendobj\n", (unsigned long)len, body);
    for (int i = 0; i < g_pieces; i++) {
        const piece_t *p = &g_piece[i];
        at[n++] = ftell(f);
        fprintf(f, "%d 0 obj\n<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace %s /BitsPerComponent 8 /Length %lu >>\nstream\n",
                5 + i, p->w, p->h, k_srgb, (unsigned long)p->w * (unsigned long)p->h * 3ul);
        fwrite(p->rgb, 3, (size_t)p->w * (size_t)p->h, f);
        fprintf(f, "\nendstream\nendobj\n");
    }
    at[n] = ftell(f);
    fprintf(f, "%d 0 obj\n<< /Title (%s) /Creator (%s) >>\nendobj\n", n + 1, g_title,
            madeline_game && madeline_game->title ? madeline_game->title : "Madeline");
    long xref = ftell(f);
    fprintf(f, "xref\n0 %d\n0000000000 65535 f \n", n + 2);
    for (int i = 0; i <= n; i++) fprintf(f, "%010ld 00000 n \n", at[i]);
    fprintf(f, "trailer\n<< /Size %d /Root 1 0 R /Info %d 0 R >>\nstartxref\n%ld\n%%%%EOF\n", n + 2, n + 1, xref);
    int ok = !ferror(f);
    return fclose(f) == 0 && ok;
}

/* ---- the document ---- */
void madeline_print_begin_doc(const char *name) {
    size_t k = 0;
    for (; name && *name && k + 1 < sizeof g_title; name++)      /* a PDF string: no brackets or backslashes */
        if (*name >= ' ' && *name < 127 && !strchr("()\\", *name)) g_title[k++] = *name;
    g_title[k] = 0;
    forget_page();
}
void madeline_print_abort_doc(void) { forget_page(); }

int madeline_print_add_piece_rgb(int w, int h, const uint8_t *rgb, int x, int y, int dw, int dh) {
    if (g_pieces == MAX_PIECES) { fprintf(stderr, "[print] more than %d pictures on a page: the rest are left out\n", MAX_PIECES); return 0; }
    piece_t *p = &g_piece[g_pieces];
    p->rgb = (uint8_t *)malloc((size_t)w * (size_t)h * 3);
    if (!p->rgb) return 0;
    memcpy(p->rgb, rgb, (size_t)w * (size_t)h * 3);
    p->w = w, p->h = h, p->x = x, p->y = y, p->dw = dw, p->dh = dh < 1 ? 1 : dh;
    g_pieces++;
    return 1;
}

int madeline_print_end_doc(void) {
    if (!g_pieces) return 1;                             /* an empty job prints nothing */
    char file[1200], stamp[32];
    static int n;
    time_t t = time(NULL);
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&t));
    madeline_make_dirs(g_dir[0] ? g_dir : ".");
    snprintf(file, sizeof file, "%s/madeline-%s-%02d.pdf", g_dir[0] ? g_dir : ".", stamp, n++ % 100);
    int ok = write_pdf(file);
    forget_page();
    if (!ok) { fprintf(stderr, "[print] could not write %s\n", file); return 0; }
    fprintf(stderr, "[print] %s\n", file);
    if (!madeline_headless) {
        if (madeline_ops) madeline_ops->block_begin();   /* a dialog may sit there a while: the game's clock should not see it */
        if (!madeline_print_hand_over(file, g_title)) fprintf(stderr, "[print] nothing here opens a PDF: it is in %s\n", g_dir);
        if (madeline_ops) madeline_ops->block_end();
    }
    return 1;
}
