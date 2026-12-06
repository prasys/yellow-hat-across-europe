/*
 * kernel16.c - KERNEL for a Win16 game: memory, files, DOS, strings, the task.
 *
 * Memory. The guest's memory is one flat array (cpu.h); a selector is an
 * index into a table of bases. A global block gets a selector of its own,
 * and a block over 64 KB gets one for each 64 KB "tile", consecutively, so
 * that huge-pointer arithmetic (the selector stepped by __AHINCR, 1 in this
 * model: the lift writes __AHSHIFT as 0) walks through it; the tiles' memory
 * is contiguous too, so the host may read across them. Freed memory and
 * selectors are used again: Borland's start-up allocates and frees small
 * blocks in a loop to find out how much there is (MATE.EXE's 4:17AC wants
 * GlobalCompact/GetFreeSpace to say at least 5,000,000 bytes, then takes two
 * 300 KB screens). The local heap lives in DGROUP, past the stack.
 *
 * Files. The game finds its data through the current drive and folder
 * (docs/NOTES-MATE.md, "Current directory as the path model"): it sets them
 * with INT 21h (0Eh, 3Bh) to the paths it read from the registry, then opens
 * names relative to them with _lopen and mmioOpen. D: is the disc (read
 * only), C: the game's data folder; a name is matched whatever its case, as
 * on a FAT disk. A handle is a DOS handle: _lopen and INT 21h share them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <unistd.h>
#include <sys/stat.h>
#include "win16_rt.h"

#ifndef O_BINARY
#define O_BINARY 0
#endif

/* ------------------------------------------------------------ flat memory */
#define MAX_BLOCKS 16384
typedef struct { uint32_t base, size; } range_t;
static range_t g_free[MAX_BLOCKS], g_used[MAX_BLOCKS];
static int g_nfree, g_nused;
static uint32_t g_heap_lo;

void w16_mem_init(uint32_t bytes) {
    w16->mem = (uint8_t *)calloc(1, bytes);
    w16->mem_size = bytes;
    w16->sel_base = (uint32_t *)malloc(65536u * sizeof(uint32_t));
    if (!w16->mem || !w16->sel_base) { fprintf(stderr, "madeline: no memory for the guest\n"); exit(71); }
    for (uint32_t s = 0; s < 65536u; s++) w16->sel_base[s] = RECOMP_GUARD_BASE;
    /* The guard (where unmapped selectors point; the lifted code knows it by
     * its base) is 64 KB from the lift's own RECOMP_GUARD_BASE; the heap is
     * everything above it. */
    g_heap_lo = (RECOMP_GUARD_BASE + 0x10000u + 0xFFFFu) & ~0xFFFFu;
    if (g_heap_lo < 0x10000u) g_heap_lo = 0x10000u;
    g_free[0].base = g_heap_lo, g_free[0].size = bytes - g_heap_lo, g_nfree = 1;
}
uint32_t w16_flat_alloc(uint32_t bytes) {
    bytes = (bytes + 15u) & ~15u;
    if (!bytes) bytes = 16;
    for (int i = 0; i < g_nfree; i++) {
        if (g_free[i].size < bytes) continue;
        uint32_t base = g_free[i].base;
        g_free[i].base += bytes, g_free[i].size -= bytes;
        if (!g_free[i].size) { memmove(&g_free[i], &g_free[i + 1], (size_t)(g_nfree - i - 1) * sizeof *g_free); g_nfree--; }
        if (g_nused == MAX_BLOCKS) return 0;
        g_used[g_nused].base = base, g_used[g_nused++].size = bytes;
        memset(w16->mem + base, 0, bytes);
        return base;
    }
    return 0;
}
static uint32_t flat_size(uint32_t base) {
    for (int i = 0; i < g_nused; i++) if (g_used[i].base == base) return g_used[i].size;
    return 0;
}
void w16_flat_free(uint32_t base) {
    int u = -1;
    for (int i = 0; i < g_nused; i++) if (g_used[i].base == base) { u = i; break; }
    if (u < 0) return;
    uint32_t size = g_used[u].size;
    g_used[u] = g_used[--g_nused];
    int i = 0;
    while (i < g_nfree && g_free[i].base < base) i++;
    if (g_nfree == MAX_BLOCKS) return;
    memmove(&g_free[i + 1], &g_free[i], (size_t)(g_nfree - i) * sizeof *g_free);
    g_free[i].base = base, g_free[i].size = size, g_nfree++;
    if (i + 1 < g_nfree && g_free[i].base + g_free[i].size == g_free[i + 1].base) {   /* join the next */
        g_free[i].size += g_free[i + 1].size;
        memmove(&g_free[i + 1], &g_free[i + 2], (size_t)(g_nfree - i - 2) * sizeof *g_free);
        g_nfree--;
    }
    if (i > 0 && g_free[i - 1].base + g_free[i - 1].size == g_free[i].base) {         /* and the one before */
        g_free[i - 1].size += g_free[i].size;
        memmove(&g_free[i], &g_free[i + 1], (size_t)(g_nfree - i - 1) * sizeof *g_free);
        g_nfree--;
    }
}
uint32_t w16_free_bytes(void) {
    uint32_t n = 0;
    for (int i = 0; i < g_nfree; i++) n += g_free[i].size;
    return n;
}
static uint32_t largest_free(void) {
    uint32_t n = 0;
    for (int i = 0; i < g_nfree; i++) if (g_free[i].size > n) n = g_free[i].size;
    return n;
}

/* ------------------------------------------------------------ selectors */
/* Windows' own layout: an LDT selector is 8k+7, and a huge block's 64 KB
 * tiles are 8 apart (__AHINCR 8, __AHSHIFT 3). The lift is made the same way
 * (scripts/lift_mate.sh: --selector-step 8), and must be: MATE.EXE's movie
 * player also works out the distance between two huge pointers with a literal
 * shift of the selectors by 3 (docs/NOTES-MATE.md, "Huge pointers"). So the
 * selectors come in slots of 8, one slot a tile, and all 8 of a slot reach it. */
#define SLOT_FIRST 0x0200u                  /* selector 0x1007: well clear of the NE segments' 1..n */
#define SLOT_LAST  0x1FFEu
#define SEL_OF(slot) ((uint16_t)((slot) * 8u + 7u))
#define SLOT_OF(sel) ((uint32_t)(sel) >> 3)
static uint8_t  g_slot_used[0x2000];
static uint16_t g_sel_tiles[65536];         /* at a block's selector: how many tiles */
static uint32_t g_slot_next = SLOT_FIRST;

static int slots_free(uint32_t j, uint32_t n) {
    if (j + n > SLOT_LAST) return 0;
    for (uint32_t k = 0; k < n; k++) if (g_slot_used[j + k]) return 0;
    return 1;
}
static void sel_map(uint16_t s, uint32_t base, uint32_t n) {
    uint32_t j = SLOT_OF(s);
    for (uint32_t k = 0; k < n; k++) {
        g_slot_used[j + k] = 1;
        for (uint32_t i = 0; i < 8; i++) w16->sel_base[(j + k) * 8 + i] = base + k * 0x10000u;
    }
    g_sel_tiles[s] = (uint16_t)n;
}
uint16_t w16_sel_alloc(uint32_t base, uint32_t bytes) {
    uint32_t n = bytes > 0x10000u ? (bytes + 0xFFFFu) >> 16 : 1;
    for (int pass = 0; pass < 2; pass++) {
        for (uint32_t j = pass ? SLOT_FIRST : g_slot_next; j + n <= SLOT_LAST; j++) {
            if (!slots_free(j, n)) continue;
            sel_map(SEL_OF(j), base, n);
            g_slot_next = j + n < SLOT_LAST ? j + n : SLOT_FIRST;
            return SEL_OF(j);
        }
    }
    return 0;
}
static void sel_free(uint16_t s) {
    uint32_t n = g_sel_tiles[s] ? g_sel_tiles[s] : 1, j = SLOT_OF(s);
    if (j < SLOT_FIRST) return;
    for (uint32_t k = 0; k < n && j + k < SLOT_LAST; k++) {
        g_slot_used[j + k] = 0;
        for (uint32_t i = 0; i < 8; i++) w16->sel_base[(j + k) * 8 + i] = RECOMP_GUARD_BASE;
    }
    g_sel_tiles[s] = 0;
}
void w16_sel_reserve(uint16_t sel, uint32_t base) { w16->sel_base[sel] = base; }

/* ------------------------------------------------------------ global heap */
#define GMEM_MOVEABLE 0x0002u
#define GMEM_ZEROINIT 0x0040u
#define GMEM_MODIFY   0x0080u
static uint32_t g_gsize[65536];             /* at a global block's selector: its size (0: not a block) */
static uint8_t  g_glock[65536];
static int g_mem_trace;

uint16_t w16_global_alloc(uint32_t bytes) {
    uint32_t base = w16_flat_alloc(bytes ? bytes : 16);
    if (!base) return 0;
    uint16_t sel = w16_sel_alloc(base, bytes);
    if (!sel) { w16_flat_free(base); return 0; }
    g_gsize[sel] = bytes ? bytes : 16, g_glock[sel] = 0;
    return sel;
}
static uint16_t block_of(uint16_t h) {      /* a handle, or a selector of one of its tiles: the block's own selector */
    if (g_gsize[h]) return h;
    uint32_t j = SLOT_OF(h);
    for (uint32_t d = 0; d < 256 && j >= SLOT_FIRST + d; d++) {
        uint16_t s = SEL_OF(j - d);
        if (g_gsize[s]) return j - d + g_sel_tiles[s] > j ? s : 0;
    }
    return 0;
}
static void global_free(uint16_t h) {
    w16_flat_free(w16->sel_base[h]);
    sel_free(h);
    g_gsize[h] = 0;
}
void w16_global_free(uint16_t sel) { uint16_t b = block_of(sel); if (b) global_free(b); }

void KERNEL_GLOBALALLOC(CPU *cpu) {         /* (flags, DWORD bytes) -> handle */
    ARGS(6);
    uint16_t flags = W(); uint32_t bytes = L();
    uint16_t h = bytes <= 0x00FFFFFFu ? w16_global_alloc(bytes) : 0;
    if (g_mem_trace) fprintf(stderr, "[mem] GlobalAlloc(0x%X, %u) = %04X\n", flags, bytes, h);
    RET(h);
}
void KERNEL_GLOBALREALLOC(CPU *cpu) {       /* (handle, DWORD bytes, flags) -> handle */
    ARGS(8);
    uint16_t h = W(); uint32_t bytes = L(); uint16_t flags = W();
    uint16_t b = block_of(h);
    if (!b) RET(0);
    if (flags & GMEM_MODIFY) RET(h);
    uint32_t old = g_gsize[b], base = w16->sel_base[b], cap = flat_size(base);
    uint32_t tiles = bytes > 0x10000u ? (bytes + 0xFFFFu) >> 16 : 1;
    if (bytes <= cap && tiles <= g_sel_tiles[b]) {          /* it fits where it is */
        if (bytes > old) memset(w16->mem + base + old, 0, bytes - old);
        g_gsize[b] = bytes ? bytes : 16;
        RET(b);
    }
    uint32_t nb = w16_flat_alloc(bytes);
    if (!nb) RET(0);
    memcpy(w16->mem + nb, w16->mem + base, old < bytes ? old : bytes);
    w16_flat_free(base);
    uint32_t have = g_sel_tiles[b];
    if (tiles <= have || slots_free(SLOT_OF(b) + have, tiles - have)) {   /* the same handle, more tiles if need be */
        sel_map(b, nb, tiles > have ? tiles : have);
        g_gsize[b] = bytes;
        RET(b);
    }
    sel_free(b);
    g_gsize[b] = 0;
    uint16_t s = w16_sel_alloc(nb, bytes);
    if (!s) { w16_flat_free(nb); RET(0); }
    g_gsize[s] = bytes;
    RET(s);
}
void KERNEL_GLOBALFREE(CPU *cpu) {          /* (handle) -> 0 on success */
    ARGS(2);
    uint16_t h = W(), b = block_of(h);
    if (g_mem_trace) fprintf(stderr, "[mem] GlobalFree(%04X)\n", h);
    if (!b) RET(h);
    global_free(b);
    RET(0);
}
void KERNEL_GLOBALLOCK(CPU *cpu) {          /* (handle) -> far pointer */
    ARGS(2);
    uint16_t h = W(), b = block_of(h);
    if (!b) RET(0);
    if (g_glock[b] < 255) g_glock[b]++;
    RET((uint32_t)b << 16);
}
void KERNEL_GLOBALUNLOCK(CPU *cpu) {
    ARGS(2);
    uint16_t b = block_of(W());
    if (b && g_glock[b]) g_glock[b]--;
    RET(b ? g_glock[b] : 0);
}
void KERNEL_GLOBALSIZE(CPU *cpu) { ARGS(2); uint16_t b = block_of(W()); RET(b ? g_gsize[b] : 0); }
void KERNEL_GLOBALHANDLE(CPU *cpu) {        /* (selector) -> DX selector, AX handle */
    ARGS(2);
    uint16_t s = W(), b = block_of(s);
    RET(b ? (uint32_t)b << 16 | b : 0);
}
void KERNEL_GLOBALCOMPACT(CPU *cpu) { ARGS(4); (void)L(); RET(largest_free()); }
void KERNEL_GETFREESPACE(CPU *cpu) {
    ARGS(2);
    (void)W();
    uint32_t n = w16_free_bytes();
    RET(n > 0x04000000u ? 0x04000000u : n);
}

/* ------------------------------------------------------------ local heap (DGROUP) */
#define MAX_LOCAL 1024
static struct { uint16_t off, size; } g_local[MAX_LOCAL];
static int g_nlocal;
static uint16_t g_local_lo, g_local_hi;
void w16_local_init(uint16_t dgroup, uint16_t start, uint16_t end) {
    (void)dgroup;
    g_local_lo = (uint16_t)((start + 15u) & ~15u), g_local_hi = end;
}
static uint16_t local_alloc(uint16_t bytes) {
    uint32_t want = ((uint32_t)bytes + 3u) & ~3u, at = g_local_lo;
    if (!want) want = 4;
    for (;;) {                                           /* first fit, in address order */
        int clash = -1;
        for (int i = 0; i < g_nlocal; i++)
            if (at < (uint32_t)g_local[i].off + g_local[i].size && g_local[i].off < at + want) { clash = i; break; }
        if (clash < 0) break;
        at = ((uint32_t)g_local[clash].off + g_local[clash].size + 3u) & ~3u;
    }
    if (at + want > g_local_hi || g_nlocal == MAX_LOCAL) return 0;
    g_local[g_nlocal].off = (uint16_t)at, g_local[g_nlocal++].size = (uint16_t)want;
    memset(w16_ptr2(madeline_ne_dgroup, (uint16_t)at), 0, want);
    return (uint16_t)at;
}
void KERNEL_LOCALALLOC(CPU *cpu) { ARGS(4); (void)W(); uint16_t n = W(); RET(local_alloc(n)); }
void KERNEL_LOCALFREE(CPU *cpu) {
    ARGS(2);
    uint16_t h = W();
    for (int i = 0; i < g_nlocal; i++) if (g_local[i].off == h) { g_local[i] = g_local[--g_nlocal]; RET(0); }
    RET(h);
}
void KERNEL_LOCALLOCK(CPU *cpu) { ARGS(2); RET(W()); }
void KERNEL_LOCALUNLOCK(CPU *cpu) { ARGS(2); (void)W(); RET(0); }

/* ------------------------------------------------------------ strings and copies */
void KERNEL_HMEMCPY(CPU *cpu) {             /* (void huge *dst, const void huge *src, long n) */
    ARGS(12);
    uint32_t d = L(), s = L(), n = L();
    uint8_t *pd = w16_ptr(d), *ps = w16_ptr(s);
    if (g_mem_trace) fprintf(stderr, "[mem] hmemcpy %04X:%04X <- %04X:%04X, %u (flat %06lX <- %06lX)\n", d >> 16, d & 0xFFFF, s >> 16, s & 0xFFFF, n, pd ? (long)(pd - w16->mem) : -1L, ps ? (long)(ps - w16->mem) : -1L);
    if (pd && ps && n < w16->mem_size) memmove(pd, ps, n);
    RET(0);
}
void KERNEL_LSTRCPY(CPU *cpu) {
    ARGS(8);
    uint32_t d = L(), s = L();
    if (w16_ptr(d) && w16_ptr(s)) memmove(w16_ptr(d), w16_ptr(s), strlen(w16_str(s)) + 1);
    RET(d);
}
void KERNEL_LSTRCAT(CPU *cpu) {
    ARGS(8);
    uint32_t d = L(), s = L();
    if (w16_ptr(d) && w16_ptr(s)) { char *e = (char *)w16_ptr(d) + strlen(w16_str(d)); memmove(e, w16_ptr(s), strlen(w16_str(s)) + 1); }
    RET(d);
}
void KERNEL_LSTRCPYN(CPU *cpu) {            /* (dst, src, n): at most n - 1 characters and the NUL */
    ARGS(10);
    uint32_t d = L(), s = L(); int16_t n = SW();
    char *pd = (char *)w16_ptr(d);
    const char *ps = w16_str(s);
    if (pd && ps && n > 0) {
        size_t k = 0;
        while (k + 1 < (size_t)n && ps[k]) k++;
        memmove(pd, ps, k);
        pd[k] = 0;
    }
    RET(d);
}

/* ------------------------------------------------------------ the task */
static uint16_t g_psp, g_env;
static const char k_exe[] = "C:\\MATE\\MATE.EXE";
static void task_blocks(void) {
    if (g_psp) return;
    /* The PSP: an empty command tail at 80h; the environment's selector at 2Ch. */
    g_psp = w16_global_alloc(256);
    g_env = w16_global_alloc(256);
    uint8_t *p = w16_ptr2(g_psp, 0), *e = w16_ptr2(g_env, 0);
    p[0] = 0xCD, p[1] = 0x20;                            /* INT 20h, as DOS puts there */
    p[0x2C] = (uint8_t)g_env, p[0x2D] = (uint8_t)(g_env >> 8);
    p[0x80] = 0, p[0x81] = 0x0D;
    /* The environment: strings, an empty one, then the program's own path. */
    static const char env[] = "PATH=C:\\WINDOWS\0TEMP=C:\\\0";
    memcpy(e, env, sizeof env);                          /* ends in two NULs */
    e[sizeof env] = 1;
    memcpy(e + sizeof env + 2, k_exe, sizeof k_exe);
}
uint16_t w16_task_psp(void) { task_blocks(); return g_psp; }

/* InitTask: registers in, registers out (purge 0). AX 1 = done; BX the
 * command tail's offset in the PSP (ES); CX the stack's size; DI the
 * instance (DGROUP); SI the previous one (none); DX nCmdShow. DGROUP's first
 * words describe the stack (pStackTop, pStackMin, pStackBottom). */
void KERNEL_INITTASK(CPU *cpu) {
    ARGS(0);
    uint16_t top = (uint16_t)(madeline_ne_entry_sp - madeline_ne_stack_size);
    task_blocks();
    mem_write16(cpu, madeline_ne_dgroup, 0x0A, top);
    mem_write16(cpu, madeline_ne_dgroup, 0x0C, top);
    mem_write16(cpu, madeline_ne_dgroup, 0x0E, madeline_ne_entry_sp);
    cpu->es = g_psp;
    cpu->bx = 0x81, cpu->cx = madeline_ne_stack_size, cpu->di = madeline_ne_dgroup, cpu->si = 0, cpu->dx = 1 /* SW_SHOWNORMAL */;
    cpu->ax = 1;
    cpu->sp = (uint16_t)(cpu->sp + 4 + purge_);
}
void KERNEL_WAITEVENT(CPU *cpu) { ARGS(2); (void)W(); RET(0); }
void KERNEL_GETCURRENTTASK(CPU *cpu) { ARGS(0); RET(W16_HTASK); }
void KERNEL_GETDOSENVIRONMENT(CPU *cpu) { ARGS(0); task_blocks(); RET((uint32_t)g_env << 16); }
void KERNEL_GETMODULEFILENAME(CPU *cpu) {   /* (hinst, buffer, size) -> length */
    ARGS(8);
    (void)W(); uint32_t buf = L(); int16_t n = SW();
    char *b = (char *)w16_ptr(buf);
    if (!b || n <= 0) RET(0);
    snprintf(b, (size_t)n, "%s", k_exe);
    RET(strlen(b));
}
void KERNEL_GETMODULEUSAGE(CPU *cpu) { ARGS(2); (void)W(); RET(1); }
/* WF_PMODE | WF_CPU486 | WF_ENHANCED | WF_80x87: a 486 with an FPU in 386 enhanced mode */
void KERNEL_GETWINFLAGS(CPU *cpu) { ARGS(0); RET(0x0001u | 0x0008u | 0x0020u | 0x0400u); }
/* Borland's start-up loads WIN87EM for its floating point; the x87 code is
 * lifted as it is, so the library is only a handle. */
void KERNEL_LOADLIBRARY(CPU *cpu) { ARGS(4); uint32_t n = L(); W16_TRACE("LoadLibrary(%s)\n", w16_str(n) ? w16_str(n) : ""); RET(0x0F30u); }
/* The window and timer procedures are Borland "smart callbacks" (mov ax, ss):
 * they find DGROUP for themselves, so the thunk is the procedure. */
void KERNEL_MAKEPROCINSTANCE(CPU *cpu) { ARGS(6); uint32_t fn = L(); (void)W(); RET(fn); }
void KERNEL_FREEPROCINSTANCE(CPU *cpu) { ARGS(4); (void)L(); RET(0); }
void KERNEL_SETERRORMODE(CPU *cpu) { ARGS(2); (void)W(); RET(0); }
void KERNEL_SETHANDLECOUNT(CPU *cpu) { ARGS(2); uint16_t n = W(); RET(n > 255 ? 255 : n); }
/* An absolute value (the lift has it, 0, in the code): never called. */
void KERNEL___AHSHIFT(CPU *cpu) { (void)cpu; fprintf(stderr, "[win16] __AHSHIFT called, but it is an absolute value\n"); }

/* ------------------------------------------------------------ the drives */
static char g_root[26][PATH_MAX];           /* each drive's folder here ("" none) */
static char g_cwd[26][260];                 /* each drive's current folder, "" for its root, else "\\A\\B" */
static int  g_drive = 2;                    /* C: */
static int  g_file_trace;

void w16_files_init(const char *disc_root, const char *data_root) {
    snprintf(g_root[3], sizeof g_root[3], "%s", disc_root);
    snprintf(g_root[2], sizeof g_root[2], "%s", data_root);
    g_file_trace = getenv("HLE_FILETRACE") ? atoi(getenv("HLE_FILETRACE")) : 0;
    g_mem_trace = getenv("MADELINE_MEMTRACE") != NULL;
}

/* The name in folder dir that is name whatever its case: 1 and out filled. */
static int find_name(const char *dir, const char *name, char *out, size_t n) {
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d)) != NULL)
        if (!strcasecmp(e->d_name, name)) { snprintf(out, n, "%s", e->d_name); closedir(d); return 1; }
    closedir(d);
    return 0;
}
/* A DOS path to its drive and its folders from the root (normalised, '\\'
 * between, no leading one). 0 if it names no drive this machine has. */
static int dos_split(const char *dos, int *drive, char *rel, size_t n) {
    char tmp[600];
    int dr = g_drive;
    if (dos[0] && dos[1] == ':') dr = toupper((unsigned char)dos[0]) - 'A', dos += 2;
    if (dr < 0 || dr >= 26 || !g_root[dr][0]) return 0;
    if (dos[0] == '\\' || dos[0] == '/') snprintf(tmp, sizeof tmp, "%s", dos);
    else snprintf(tmp, sizeof tmp, "%s\\%s", g_cwd[dr], dos);
    /* . and .. */
    char *parts[64];
    int np = 0;
    for (char *t = strtok(tmp, "\\/"); t; t = strtok(NULL, "\\/")) {
        if (!strcmp(t, ".")) continue;
        if (!strcmp(t, "..")) { if (np) np--; continue; }
        if (np < 64) parts[np++] = t;
    }
    rel[0] = 0;
    for (int i = 0; i < np; i++) {
        size_t l = strlen(rel);
        snprintf(rel + l, n - l, "%s%s", i ? "\\" : "", parts[i]);
    }
    *drive = dr;
    return 1;
}
int w16_host_path(const char *dos, char *out, size_t n, int for_writing) {
    char rel[600], name[256];
    int dr;
    if (!dos || !dos_split(dos, &dr, rel, sizeof rel)) return 0;
    if (for_writing && dr == 3) return 0;                /* the disc */
    snprintf(out, n, "%s", g_root[dr]);
    char *s = rel;
    while (*s) {
        char *e = strchr(s, '\\');
        if (e) *e = 0;
        size_t l = strlen(out);
        if (find_name(out, s, name, sizeof name)) snprintf(out + l, n - l, "/%s", name);
        else if (!e && for_writing) snprintf(out + l, n - l, "/%s", s);   /* a new file */
        else return 0;
        if (!e) break;
        s = e + 1;
    }
    return 1;
}
static int dos_chdir(const char *dos) {
    char rel[600], host[PATH_MAX + 64];
    int dr;
    struct stat st;
    if (!dos_split(dos, &dr, rel, sizeof rel) || !w16_host_path(dos, host, sizeof host, 0)
        || stat(host, &st) != 0 || !S_ISDIR(st.st_mode)) return 0;
    snprintf(g_cwd[dr], sizeof g_cwd[dr], "%s%s", rel[0] ? "\\" : "", rel);
    return 1;
}

/* ------------------------------------------------------------ files */
#define MAX_FILES 256
static int g_fd[MAX_FILES];
static int g_fd_ready;
static int file_slot(int fd) {
    if (!g_fd_ready) { for (int i = 0; i < MAX_FILES; i++) g_fd[i] = -1; g_fd_ready = 1; }
    for (int i = 5; i < MAX_FILES - 1; i++) if (g_fd[i] < 0) { g_fd[i] = fd; return i; }
    close(fd);
    return -1;
}
static int file_fd(uint16_t h) { return g_fd_ready && h < MAX_FILES ? g_fd[h] : -1; }
/* Open a DOS name: mode 0 read, 1 write, 2 both; create: make it empty.
 * Returns a DOS handle, or -errno-ish DOS error (2 not found, 5 denied). */
static int file_open(const char *dos, int mode, int create) {
    char host[PATH_MAX + 64];
    int writing = create || (mode & 3) != 0, fd;
    if (!dos) return -2;
    if (!w16_host_path(dos, host, sizeof host, writing)) {
        /* Something on the disc opened for writing and reading too: read only. */
        if (!create && (mode & 3) == 2 && w16_host_path(dos, host, sizeof host, 0)) mode = 0;
        else { if (g_file_trace) fprintf(stderr, "[file] open %s: not found\n", dos); return writing ? -5 : -2; }
    }
    if (create) fd = open(host, O_RDWR | O_CREAT | O_TRUNC | O_BINARY, 0644);
    else fd = open(host, ((mode & 3) == 2 ? O_RDWR : (mode & 3) == 1 ? O_WRONLY : O_RDONLY) | O_BINARY);
    if (g_file_trace) fprintf(stderr, "[file] %s %s -> %s%s\n", create ? "create" : "open", dos, host, fd < 0 ? " (failed)" : "");
    if (fd < 0) return errno == ENOENT ? -2 : -5;
    int h = file_slot(fd);
    return h < 0 ? -4 : h;
}
static int32_t file_read(uint16_t h, uint8_t *p, uint32_t n) {
    int fd = file_fd(h);
    if (g_file_trace > 1) fprintf(stderr, "[file] read %u: %u bytes at %ld to flat %06lX\n", h, n, fd >= 0 ? (long)lseek(fd, 0, SEEK_CUR) : -1L, p ? (long)(p - w16->mem) : -1L);
    if (fd < 0 || (!p && n)) return -1;
    uint32_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, p + got, n - got);
        if (r < 0) return -1;
        if (r == 0) break;
        got += (uint32_t)r;
    }
    return (int32_t)got;
}
static int32_t file_write(uint16_t h, const uint8_t *p, uint32_t n) {
    int fd = file_fd(h);
    if (fd < 0) return -1;
    if (n == 0) {                                        /* DOS: a write of nothing truncates here */
        off_t at = lseek(fd, 0, SEEK_CUR);
        return at >= 0 && ftruncate(fd, at) == 0 ? 0 : -1;
    }
    if (!p) return -1;
    ssize_t w = write(fd, p, n);
    return w < 0 ? -1 : (int32_t)w;
}
static int32_t file_seek(uint16_t h, int32_t off, int whence) {
    int fd = file_fd(h);
    if (fd < 0 || whence < 0 || whence > 2) return -1;
    off_t r = lseek(fd, off, whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : SEEK_END);
    return r < 0 ? -1 : (int32_t)r;
}
static int file_close(uint16_t h) {
    int fd = file_fd(h);
    if (fd < 0) return -1;
    close(fd);
    g_fd[h] = -1;
    return 0;
}
/* For mmio (mmsys16.c): the same handles. */
int w16_file_open(const char *dos, int mode) { return file_open(dos, mode, 0); }
int32_t w16_file_read(uint16_t h, uint8_t *p, uint32_t n) { return file_read(h, p, n); }
int32_t w16_file_seek(uint16_t h, int32_t off, int whence) { return file_seek(h, off, whence); }
int w16_file_close(uint16_t h) { return file_close(h); }

#define HFILE_ERROR 0xFFFFu
void KERNEL__LOPEN(CPU *cpu) { ARGS(6); uint32_t name = L(); uint16_t mode = W(); int h = file_open(w16_str(name), mode, 0); RET(h < 0 ? HFILE_ERROR : (uint32_t)h); }
void KERNEL__LCREAT(CPU *cpu) { ARGS(6); uint32_t name = L(); (void)W(); int h = file_open(w16_str(name), 2, 1); RET(h < 0 ? HFILE_ERROR : (uint32_t)h); }
void KERNEL__LCLOSE(CPU *cpu) { ARGS(2); RET(file_close(W()) < 0 ? HFILE_ERROR : 0); }
void KERNEL__LREAD(CPU *cpu) { ARGS(8); uint16_t h = W(); uint32_t buf = L(); uint16_t n = W(); int32_t r = file_read(h, w16_ptr(buf), n); RET(r < 0 ? HFILE_ERROR : (uint32_t)r); }
void KERNEL__LWRITE(CPU *cpu) { ARGS(8); uint16_t h = W(); uint32_t buf = L(); uint16_t n = W(); int32_t r = file_write(h, w16_ptr(buf), n); RET(r < 0 ? HFILE_ERROR : (uint32_t)r); }
void KERNEL__HREAD(CPU *cpu) { ARGS(10); uint16_t h = W(); uint32_t buf = L(), n = L(); RET((uint32_t)file_read(h, w16_ptr(buf), n)); }
void KERNEL__HWRITE(CPU *cpu) { ARGS(10); uint16_t h = W(); uint32_t buf = L(), n = L(); RET((uint32_t)file_write(h, w16_ptr(buf), n)); }
void KERNEL__LLSEEK(CPU *cpu) { ARGS(8); uint16_t h = W(); int32_t off = (int32_t)L(); int16_t whence = SW(); RET((uint32_t)file_seek(h, off, whence)); }

/* ------------------------------------------------------------ INT 21h */
static void cf_set(CPU *cpu, uint16_t err) { cpu->flags |= FLAG_CF; cpu->ax = err; }
static void cf_clear(CPU *cpu) { cpu->flags &= (uint16_t)~FLAG_CF; }
static const char *ds_dx(CPU *cpu) { return (const char *)w16_ptr2(cpu->ds, cpu->dx); }

void dos_int21(CPU *cpu) {
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    int r;
    cf_clear(cpu);
    switch (cpu->ah) {
    case 0x0E:                                           /* select drive DL; AL = how many there are */
        if (cpu->dl < 26 && g_root[cpu->dl][0]) g_drive = cpu->dl;
        cpu->al = 26;
        break;
    case 0x19: cpu->al = (uint8_t)g_drive; break;        /* the current drive */
    case 0x2A:                                           /* the date: CX year, DH month, DL day, AL weekday */
        cpu->cx = (uint16_t)(lt->tm_year + 1900), cpu->dh = (uint8_t)(lt->tm_mon + 1), cpu->dl = (uint8_t)lt->tm_mday, cpu->al = (uint8_t)lt->tm_wday;
        break;
    case 0x2C:                                           /* the time: CH:CL:DH.DL */
        cpu->ch = (uint8_t)lt->tm_hour, cpu->cl = (uint8_t)lt->tm_min, cpu->dh = (uint8_t)lt->tm_sec, cpu->dl = 0;
        break;
    case 0x2B: case 0x2D: cpu->al = 0; break;            /* set the date / time: no */
    case 0x30: cpu->ax = 0x0005, cpu->bx = 0; cpu->cx = 0; break;   /* DOS 5.0 */
    case 0x33: cpu->dl = 0; break;                       /* Ctrl+Break checking: off */
    case 0x35: cpu->es = 0, cpu->bx = 0; break;          /* an interrupt vector: none */
    case 0x25: break;                                    /* set one: kept nowhere */
    case 0x36:                                           /* free space: plenty, in 32 KB clusters */
        cpu->ax = 64, cpu->bx = 0x7FFF, cpu->cx = 512, cpu->dx = 0xFFFF;
        break;
    case 0x39: {                                         /* mkdir */
        char host[PATH_MAX + 64];
        if (!w16_host_path(ds_dx(cpu), host, sizeof host, 1) || mkdir(host, 0755) != 0) cf_set(cpu, 5);
        break;
    }
    case 0x3B:                                           /* chdir */
        if (g_file_trace) fprintf(stderr, "[file] chdir %s\n", ds_dx(cpu) ? ds_dx(cpu) : "");
        if (!ds_dx(cpu) || !dos_chdir(ds_dx(cpu))) cf_set(cpu, 3);
        break;
    case 0x3C:                                           /* create */
        r = file_open(ds_dx(cpu), 2, 1);
        if (r < 0) cf_set(cpu, (uint16_t)-r); else cpu->ax = (uint16_t)r;
        break;
    case 0x3D:                                           /* open, AL the mode */
        r = file_open(ds_dx(cpu), cpu->al & 3, 0);
        if (r < 0) cf_set(cpu, (uint16_t)-r); else cpu->ax = (uint16_t)r;
        break;
    case 0x3E: if (file_close(cpu->bx) < 0) cf_set(cpu, 6); break;
    case 0x3F:                                           /* read BX, CX bytes to DS:DX */
        if (cpu->bx <= 2) { cpu->ax = 0; break; }        /* stdin: nothing */
        r = file_read(cpu->bx, w16_ptr2(cpu->ds, cpu->dx), cpu->cx);
        if (r < 0) cf_set(cpu, 6); else cpu->ax = (uint16_t)r;
        break;
    case 0x40:                                           /* write */
        if (cpu->bx >= 1 && cpu->bx <= 2) { fwrite(w16_ptr2(cpu->ds, cpu->dx), 1, cpu->cx, stderr); cpu->ax = cpu->cx; break; }
        r = file_write(cpu->bx, w16_ptr2(cpu->ds, cpu->dx), cpu->cx);
        if (r < 0) cf_set(cpu, 6); else cpu->ax = (uint16_t)r;
        break;
    case 0x41: {                                         /* delete (the data folder only) */
        char host[PATH_MAX + 64];
        if (!w16_host_path(ds_dx(cpu), host, sizeof host, 1) || unlink(host) != 0) cf_set(cpu, 2);
        break;
    }
    case 0x42: {                                         /* seek BX to CX:DX from AL; DX:AX the new place */
        int32_t p = file_seek(cpu->bx, (int32_t)((uint32_t)cpu->cx << 16 | cpu->dx), cpu->al);
        if (p < 0) cf_set(cpu, 6); else cpu->ax = (uint16_t)p, cpu->dx = (uint16_t)((uint32_t)p >> 16);
        break;
    }
    case 0x43: {                                         /* attributes: AL 0 get (CX), 1 set */
        char host[PATH_MAX + 64];
        struct stat st;
        if (!w16_host_path(ds_dx(cpu), host, sizeof host, 0) || stat(host, &st) != 0) { cf_set(cpu, 2); break; }
        if (cpu->al == 0) cpu->cx = S_ISDIR(st.st_mode) ? 0x10 : 0x20;
        break;
    }
    case 0x44:                                           /* IOCTL: AL 0, device information */
        if (cpu->al == 0) cpu->dx = cpu->bx <= 4 ? 0x80D3u : file_fd(cpu->bx) >= 0 ? 0x0002u : 0;
        else cpu->ax = 0;
        if (cpu->al == 0 && cpu->bx > 4 && file_fd(cpu->bx) < 0) cf_set(cpu, 6);
        break;
    case 0x47: {                                         /* the current folder of drive DL (0 = current) to DS:SI */
        int dr = cpu->dl ? cpu->dl - 1 : g_drive;
        char *out = (char *)w16_ptr2(cpu->ds, cpu->si);
        if (dr < 0 || dr >= 26 || !g_root[dr][0] || !out) { cf_set(cpu, 15); break; }
        snprintf(out, 64, "%s", g_cwd[dr][0] ? g_cwd[dr] + 1 : "");
        break;
    }
    case 0x4C:                                           /* the end */
        if (g_file_trace) fprintf(stderr, "[win16] exit %u\n", cpu->al);
        w16_exit(cpu->al);
        break;
    case 0x57: {                                         /* a file's time: AL 0 get (CX time, DX date), 1 set */
        struct stat st;
        int fd = file_fd(cpu->bx);
        if (fd < 0 || fstat(fd, &st) != 0) { cf_set(cpu, 6); break; }
        if (cpu->al == 0) {
            time_t m = st.st_mtime;
            struct tm *ft = localtime(&m);
            cpu->cx = (uint16_t)(ft->tm_hour << 11 | ft->tm_min << 5 | ft->tm_sec / 2);
            cpu->dx = (uint16_t)((ft->tm_year - 80) << 9 | (ft->tm_mon + 1) << 5 | ft->tm_mday);
        }
        break;
    }
    case 0x62: cpu->bx = w16_task_psp(); break;          /* the PSP */
    case 0x1A: break;                                    /* the DTA */
    case 0x4E: case 0x4F: cf_set(cpu, 18); break;        /* find files: none */
    default:
        fprintf(stderr, "[win16] INT 21h AH=%02Xh not answered\n", cpu->ah);
        cf_set(cpu, 1);
        break;
    }
}

/* INT 31h, DPMI: only what Borland's RTL asks. It reads its code segment's
 * descriptor (0Bh), marks it 32-bit and writes it back (0Ch); in this model a
 * selector is only its base, so that is answered from the table. */
static void dpmi(CPU *cpu) {
    cf_clear(cpu);
    switch (cpu->ax) {
    case 0x0000: {                                       /* allocate CX descriptors */
        uint16_t s = w16_sel_alloc(RECOMP_GUARD_BASE, (uint32_t)(cpu->cx ? cpu->cx : 1) << 16);
        if (!s) cf_set(cpu, 0x8011); else cpu->ax = s;
        break;
    }
    case 0x0001: sel_free(cpu->bx); break;
    case 0x0003: cpu->ax = 8; break;                     /* the selector increment */
    case 0x0006: { uint32_t b = w16->sel_base[cpu->bx]; cpu->cx = (uint16_t)(b >> 16), cpu->dx = (uint16_t)b; break; }
    case 0x0007: w16->sel_base[cpu->bx] = (uint32_t)cpu->cx << 16 | cpu->dx; break;
    case 0x0008: case 0x0009: break;                     /* limit, rights */
    case 0x000A: {                                       /* an alias of BX */
        uint16_t s = w16_sel_alloc(w16->sel_base[cpu->bx], 0x10000u);
        if (!s) cf_set(cpu, 0x8011); else cpu->ax = s;
        break;
    }
    case 0x000B: {                                       /* descriptor of BX to ES:DI */
        uint8_t *d = w16_ptr2(cpu->es, cpu->di);
        uint32_t b = w16->sel_base[cpu->bx];
        if (!d) { cf_set(cpu, 0x8022); break; }
        d[0] = 0xFF, d[1] = 0xFF, d[2] = (uint8_t)b, d[3] = (uint8_t)(b >> 8), d[4] = (uint8_t)(b >> 16);
        d[5] = 0xF3, d[6] = 0x00, d[7] = (uint8_t)(b >> 24);
        break;
    }
    case 0x000C: {                                       /* and back */
        const uint8_t *d = w16_ptr2(cpu->es, cpu->di);
        if (!d) { cf_set(cpu, 0x8022); break; }
        uint32_t b = (uint32_t)d[2] | (uint32_t)d[3] << 8 | (uint32_t)d[4] << 16 | (uint32_t)d[7] << 24;
        if (b < w16->mem_size) w16->sel_base[cpu->bx] = b;
        break;
    }
    case 0x0200: cpu->cx = 0, cpu->dx = 0; break;        /* real-mode vector */
    case 0x0201: break;
    case 0x0204: cpu->cx = 0, cpu->dx = 0; break;        /* protected-mode vector */
    case 0x0205: break;
    case 0x0400: cpu->ax = 0x005A, cpu->bx = 0x0005, cpu->cl = 4, cpu->dx = 0x0870; break;   /* DPMI 0.9 on a 486 */
    default:
        fprintf(stderr, "[win16] INT 31h AX=%04Xh not answered\n", cpu->ax);
        cf_set(cpu, 0x8001);
        break;
    }
}
void int_handler(CPU *cpu, int int_num) {
    switch (int_num) {
    case 0x21: dos_int21(cpu); break;
    case 0x31: dpmi(cpu); break;
    case 0x23: break;                                    /* Ctrl+C: nothing to do */
    default: fprintf(stderr, "[win16] INT %02Xh not answered\n", (unsigned)int_num); break;
    }
}
void bios_int10(CPU *cpu) { int_handler(cpu, 0x10); }
void bios_int16(CPU *cpu) { int_handler(cpu, 0x16); }
