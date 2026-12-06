/*
 * ne_loader.c - the game's NE file, read from the player's disc at start-up:
 * its segments into guest memory, relocated, and its resources.
 *
 * The lifted code is the game's code already; what it still needs of the
 * file is the bytes the code reads as data: DGROUP (the statics, strings,
 * tables) and any constants in the code segments (jump tables, read through
 * CS). Each segment is put in memory of its own at the selector the lift
 * numbers it with (segment n is selector n) and its internal relocations
 * are applied as Windows' loader would, so a far pointer in the data names a
 * selector the lifted code knows. Imported names need nothing: the lift
 * calls the shims directly, and an import's absolute value (__AHSHIFT) is
 * in the lifted code. So the program needs no copy of the game beside it.
 *
 * Resources are read from the same copy of the file: strings (LoadString)
 * and cursors (LoadCursor: 32x32 monochrome AND/XOR masks).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win16_rt.h"

const uint32_t madeline_ne_no_layout[1] = { 0 };

static uint8_t *g_file;                     /* the whole EXE */
static uint32_t g_size, g_ne;               /* its size; where the NE header is */
static uint16_t g_nseg;
static uint32_t g_seg_base[256];            /* each segment's flat base, by number */
static uint16_t g_dgroup_end;

static uint16_t rd16(uint32_t at) { return at + 2 <= g_size ? (uint16_t)(g_file[at] | g_file[at + 1] << 8) : 0; }
static uint32_t rd32(uint32_t at) { return (uint32_t)rd16(at) | (uint32_t)rd16(at + 2) << 16; }

int w16_ne_open(const char *exe_path) {
    FILE *f = fopen(exe_path, "rb");
    if (!f) return 0;
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (n <= 0x40 || n > 16L * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 0; }
    g_file = (uint8_t *)malloc((size_t)n);
    if (!g_file || fread(g_file, 1, (size_t)n, f) != (size_t)n) { fclose(f); return 0; }
    fclose(f);
    g_size = (uint32_t)n;
    g_ne = rd32(0x3C);
    if (rd16(0) != 0x5A4D || g_ne + 0x40 > g_size || g_file[g_ne] != 'N' || g_file[g_ne + 1] != 'E') return 0;
    g_nseg = rd16(g_ne + 0x1C);
    /* The lift's table of the segments (gen/win16_entry.c) must be this file's. */
    if (g_nseg != madeline_ne_seg_count || g_nseg >= 255) return 0;
    uint32_t tab = g_ne + rd16(g_ne + 0x22), shift = rd16(g_ne + 0x32);
    for (uint16_t i = 0; i < g_nseg; i++) {
        uint32_t e = tab + 8u * i, len = rd16(e + 2), alloc = rd16(e + 6);
        const madeline_ne_seg_t *s = &madeline_ne_segs[i];
        if (s->number != i + 1 || s->file_off != ((uint32_t)rd16(e) << shift) || s->file_len != (len || !rd16(e) ? len : 0x10000u)
            || s->min_alloc != (alloc ? alloc : 0x10000u) || s->flags != rd16(e + 4)) return 0;
    }
    return 1;
}

/* One relocation: write the target into the segment's image at off. */
static void reloc_put(uint8_t *seg, uint32_t seg_len, uint32_t off, uint8_t type, uint16_t sel, uint16_t target, int additive) {
    if (off + 2 > seg_len) return;
    uint16_t v;
    switch (type) {
    case 2:                                              /* SELECTOR */
        seg[off] = (uint8_t)sel, seg[off + 1] = (uint8_t)(sel >> 8);
        break;
    case 5:                                              /* OFFSET16 */
        v = additive ? (uint16_t)(seg[off] | seg[off + 1] << 8) + target : target;
        seg[off] = (uint8_t)v, seg[off + 1] = (uint8_t)(v >> 8);
        break;
    case 3:                                              /* FAR_PTR: offset, selector */
        if (off + 4 > seg_len) return;
        v = additive ? (uint16_t)(seg[off] | seg[off + 1] << 8) + target : target;
        seg[off] = (uint8_t)v, seg[off + 1] = (uint8_t)(v >> 8);
        seg[off + 2] = (uint8_t)sel, seg[off + 3] = (uint8_t)(sel >> 8);
        break;
    case 11:                                             /* PTR48: 32-bit offset, selector */
        if (off + 6 > seg_len) return;
        seg[off] = (uint8_t)target, seg[off + 1] = (uint8_t)(target >> 8), seg[off + 2] = 0, seg[off + 3] = 0;
        seg[off + 4] = (uint8_t)sel, seg[off + 5] = (uint8_t)(sel >> 8);
        break;
    default: break;
    }
}
/* A moveable entry's segment and offset, from the entry table (ordinal 1-based). */
static int entry_point(uint16_t ordinal, uint16_t *seg, uint16_t *off) {
    uint32_t at = g_ne + rd16(g_ne + 0x04), end = at + rd16(g_ne + 0x06);
    uint16_t ord = 1;
    while (at < end && at < g_size) {
        uint8_t count = g_file[at], kind = g_file[at + 1];
        at += 2;
        if (!count) break;
        if (!kind) { ord = (uint16_t)(ord + count); continue; }        /* unused ordinals */
        uint32_t size = kind == 0xFF ? 6 : 3;
        if (ordinal >= ord && ordinal < ord + count) {
            uint32_t e = at + (ordinal - ord) * size;
            if (kind == 0xFF) *seg = g_file[e + 3], *off = rd16(e + 4);
            else *seg = kind, *off = rd16(e + 1);
            return 1;
        }
        at += count * size, ord = (uint16_t)(ord + count);
    }
    return 0;
}

int w16_ne_load(void) {
    uint32_t applied = 0, ignored = 0;
    for (uint16_t i = 0; i < g_nseg; i++) {
        const madeline_ne_seg_t *s = &madeline_ne_segs[i];
        uint32_t size = s->min_alloc > s->file_len ? s->min_alloc : s->file_len;
        int is_dgroup = s->number == madeline_ne_dgroup;
        /* DGROUP is given its whole 64 KB: statics, then the stack, then the
         * local heap (Windows grows it to that much when asked). */
        uint32_t room = is_dgroup ? 0x10000u : size;
        uint32_t base = w16_flat_alloc(room);
        if (!base) return 0;
        g_seg_base[s->number] = base;
        w16_sel_reserve((uint16_t)s->number, base);
        if (s->file_off && s->file_len && s->file_off + s->file_len <= g_size) memcpy(w16->mem + base, g_file + s->file_off, s->file_len);
        if (is_dgroup) g_dgroup_end = (uint16_t)(size > 0xFFF0u ? 0xFFF0u : size);
    }
    for (uint16_t i = 0; i < g_nseg; i++) {
        const madeline_ne_seg_t *s = &madeline_ne_segs[i];
        if (!(s->flags & 0x0100u) || !s->file_off) continue;
        uint32_t at = s->file_off + s->file_len, n = rd16(at);
        uint8_t *img = w16->mem + g_seg_base[s->number];
        /* The chains of non-additive fixups run through the file's own bytes,
         * so they are followed in the original and written in the image. */
        const uint8_t *orig = g_file + s->file_off;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t r = at + 2 + 8 * k;
            uint8_t type = g_file[r], flags = g_file[r + 1];
            uint16_t off = rd16(r + 2), sel, target;
            if ((flags & 3) != 0) { ignored++; continue; }   /* imports (lifted as calls), OSFIXUPs (x87, kept as it is) */
            sel = g_file[r + 4], target = rd16(r + 6);
            if (sel == 0xFF && !entry_point(target, &sel, &target)) { ignored++; continue; }
            if (sel < 1 || sel > g_nseg) { ignored++; continue; }
            int additive = (flags & 4) != 0;
            uint32_t pos = off, guard = 0;
            for (;;) {
                if (pos + 2 > s->file_len) break;
                uint16_t next = (uint16_t)(orig[pos] | orig[pos + 1] << 8);
                reloc_put(img, s->file_len, pos, type, sel, target, additive);
                applied++;
                if (additive || next == 0xFFFF || ++guard > 0x8000) break;
                pos = next;
            }
        }
    }
    if (getenv("MADELINE_TRACE") || getenv("MADELINE_GFXTRACE"))
        fprintf(stderr, "[ne] %u segments loaded from the EXE, %u relocations applied (%u imports and OS fixups left to the lift)\n", g_nseg, applied, ignored);
    return 1;
}
uint16_t w16_ne_dgroup_end(void) { return g_dgroup_end; }

/* ---- resources ---- */
const uint8_t *w16_ne_resource(uint16_t type, uint16_t id, uint32_t *size) {
    uint32_t at = g_ne + rd16(g_ne + 0x24), end = g_ne + rd16(g_ne + 0x26);
    uint16_t shift = rd16(at);
    at += 2;
    while (at + 8 <= end) {
        uint16_t t = rd16(at), count = rd16(at + 2);
        if (!t) break;
        at += 8;
        for (uint16_t i = 0; i < count; i++, at += 12) {
            if (t != (0x8000u | type) || rd16(at + 6) != (0x8000u | id)) continue;
            uint32_t off = (uint32_t)rd16(at) << shift, len = (uint32_t)rd16(at + 2) << shift;
            if (off + len > g_size) return NULL;
            if (size) *size = len;
            return g_file + off;
        }
    }
    return NULL;
}
/* String tables: block id/16 + 1 holds 16 counted strings. */
int w16_ne_string(uint16_t id, char *out, size_t n) {
    uint32_t size;
    const uint8_t *p = w16_ne_resource(6, (uint16_t)((id >> 4) + 1), &size), *end;
    if (!p || !n) return 0;
    end = p + size;
    for (int i = 0; i < (id & 15); i++) { if (p >= end) return 0; p += 1 + *p; }
    if (p >= end) return 0;
    size_t len = *p++;
    if (p + len > end) return 0;
    if (len >= n) len = n - 1;
    memcpy(out, p, len);
    out[len] = 0;
    return (int)len;
}
/* A cursor group (RT_GROUP_CURSOR 12) names its images (RT_CURSOR 1); the
 * 32x32 one is a hot spot, a BITMAPINFOHEADER (height doubled), two colours,
 * then the XOR and AND masks, bottom-up. */
int w16_ne_cursor(uint16_t group_id, madeline_cursor_t *out) {
    uint32_t gsize, csize;
    const uint8_t *g = w16_ne_resource(12, group_id, &gsize);
    if (!g || gsize < 6) return 0;
    uint16_t n = (uint16_t)(g[4] | g[5] << 8);
    for (uint16_t i = 0; i < n && 6u + 14u * (i + 1u) <= gsize; i++) {
        const uint8_t *e = g + 6 + 14 * i;
        uint16_t w = (uint16_t)(e[0] | e[1] << 8), h = (uint16_t)(e[2] | e[3] << 8), cid = (uint16_t)(e[12] | e[13] << 8);
        if (w != 32 || (h != 64 && h != 32)) continue;
        const uint8_t *c = w16_ne_resource(1, cid, &csize);
        if (!c || csize < 4 + 40 + 8 + 256) continue;
        const uint8_t *bih = c + 4;
        if (bih[14] != 1 || (bih[4] | bih[5] << 8) != 32) continue;
        out->hot_x = c[0] | c[1] << 8, out->hot_y = c[2] | c[3] << 8;
        const uint8_t *xor_bits = bih + 40 + 8, *and_bits = xor_bits + 128;
        for (int row = 0; row < 32; row++) {
            memcpy(out->xor_mask + row * 4, xor_bits + (31 - row) * 4, 4);
            memcpy(out->and_mask + row * 4, and_bits + (31 - row) * 4, 4);
        }
        return 1;
    }
    return 0;
}
