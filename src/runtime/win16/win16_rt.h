/*
 * win16_rt.h - the Win16 (NE) runtime: what its files (host16.c, ne_loader.c,
 * kernel16.c, user16.c, gdi16.c, mmsys16.c, screen16.c) and a game's own file
 * (src/games/mate/mate.c) share.
 *
 * A Win16 game is lifted by pcrecomp's tools/ne into C that runs on
 * runtime/win16/cpu.h: a 16-bit x86 with its memory as one flat array and a
 * table from selector to base. This runtime is the rest of Windows 3.1 for
 * it, written here on the core (src/core) and SDL rather than on Win32 (the
 * Win16 host pcrecomp has is "Win16 on Win32" and needs <windows.h>):
 *
 *   ne_loader.c  the NE file itself: its segments into memory, relocated;
 *                its resources (strings, cursors)
 *   kernel16.c   memory (global and local heaps, huge blocks), files on a
 *                DOS-like disc (D:) and data folder (C:), INT 21h, strings
 *   user16.c     the window, its messages, the mouse, keys, the clock, the
 *                cursor, the caret, message boxes
 *   gdi16.c      device contexts, bitmaps, palettes, WinG, lines, fills, text
 *   mmsys16.c    waveOut, MCI, the multimedia timer, mmio
 *   host16.c     start-up, the guest's indirect calls and interrupts, calls
 *                into the guest, the registry, the core's view of us
 *   screen16.c   what win32hle's SDL presenter (screen.o) asks of a runtime
 *
 * Every Win16 import the game calls is a `void MODULE_NAME(CPU *cpu)` in one
 * of these files, found by name by pcrecomp's gen_win16_stubs.py (so it
 * writes no stub for it). The lifted code makes a far call to one as
 * `push cs; push ip; MODULE_NAME(cpu)`: the arguments are above the far
 * return address, PASCAL order (the last argument nearest), and the shim pops
 * the return address and its arguments ("purge") itself before it returns;
 * a WORD comes back in AX, a DWORD or far pointer in DX:AX.
 *
 * None of these files includes anything of the lift: what they need of it
 * is linked (gen/lift_id.c, gen/win16_entry.c, recomp_dispatch_lookup), so
 * they can be built once and linked with a lift made on a player's machine.
 */
#ifndef MADELINE_WIN16_RT_H
#define MADELINE_WIN16_RT_H
#include <stdint.h>
#include <stddef.h>
#include "cpu.h"          /* pcrecomp's runtime/win16/cpu.h (with this folder's mem_layout.h) */
#include "core.h"

/* ---- the game, as its own file describes it ---- */
typedef struct {
    /* HKEY_CLASSES_ROOT values (Win16's registry has one value a key, the
     * default): key is the path below HKCR, "Madeline\\CDPATH". 1 if known. */
    int (*registry)(const char *key, char *out, size_t n);
    /* Before the game starts: its data folder (the C: drive) is known and
     * madeline.ini is readable; disc is the CD's folder. */
    void (*prepare)(const char *data_dir, const char *disc, int skip_intro);
    void (*tick)(uint32_t now_ms);                  /* while the game waits (may be NULL) */
    uint32_t (*screen_id)(void);                    /* may be NULL */
    int (*input_ready)(void);                       /* may be NULL */
} madeline_win16_hooks_t;

/* The program: options, the disc (D:), the data folder (C:), settings, the
 * window, then the game. Returns the process's exit code. */
int madeline_win16_main(const madeline_game_t *game, const madeline_win16_hooks_t *hooks, int argc, char **argv);

/* ---- what the lift gives the host (gen/lift_id.c, gen/win16_entry.c) ---- */
typedef struct {
    uint16_t number;          /* the NE segment number, 1-based: its selector too */
    uint16_t flags;           /* the segment table's flags (0x0001 data, 0x0100 relocations) */
    uint32_t file_off, file_len, min_alloc;   /* bytes; 0 length or allocation means 64 KB */
} madeline_ne_seg_t;
extern const uint32_t madeline_lift_cksum, madeline_lift_size;
extern const madeline_ne_seg_t madeline_ne_segs[];
extern const uint32_t madeline_ne_seg_count;
extern const uint16_t madeline_ne_entry_cs, madeline_ne_entry_ip, madeline_ne_dgroup, madeline_ne_entry_sp;
extern const uint16_t madeline_ne_heap_size, madeline_ne_stack_size;
/* gen/src/_dispatch.c: run the lifted function at seg:off (1), or 0 if none */
int recomp_dispatch_lookup(CPU *cpu, uint16_t seg, uint16_t off);

/* ---- the machine (host16.c) ---- */
extern CPU *w16;                                    /* the one guest CPU */
extern const madeline_win16_hooks_t *w16_hooks;
extern int w16_trace;                               /* MADELINE_TRACE: every import, as it is called */
#define W16_TRACE(...) do { if (w16_trace) fprintf(stderr, "[win16] " __VA_ARGS__); } while (0)
/* Call the guest's far function sel:off, PASCAL: words[0] is pushed first.
 * Registers are kept as they were; the function's DX:AX is returned. */
uint32_t w16_call_far(uint16_t sel, uint16_t off, const uint16_t *words, int n);
void w16_exit(int code);                            /* leave, once */

/* Arguments. A shim names its purge once (ARGS), reads its arguments in the
 * order the API lists them (the first is the deepest on the stack), and
 * returns with RET, which pops the far return address and the purge. */
typedef struct { CPU *cpu; uint16_t at; } w16_args_t;
static inline uint16_t w16_word(w16_args_t *a) { a->at = (uint16_t)(a->at - 2); return mem_read16(a->cpu, a->cpu->ss, a->at); }
static inline uint32_t w16_long(w16_args_t *a) { a->at = (uint16_t)(a->at - 4); return mem_read32(a->cpu, a->cpu->ss, a->at); }
static inline void w16_ret(CPU *cpu, uint32_t v, int purge) { cpu->ax = (uint16_t)v; cpu->dx = (uint16_t)(v >> 16); cpu->sp = (uint16_t)(cpu->sp + 4 + purge); }
#define ARGS(n) const int purge_ = (n); w16_args_t a_ __attribute__((unused)) = { cpu, (uint16_t)(cpu->sp + 4 + (n)) }
#define W()  w16_word(&a_)
#define L()  w16_long(&a_)
#define SW() ((int16_t)w16_word(&a_))
#define RET(v) do { w16_ret(cpu, (uint32_t)(v), purge_); return; } while (0)

/* ---- memory (kernel16.c) ---- */
/* A far pointer (selector in the high word) as a host pointer; NULL for a
 * null selector. The memory of a huge block's tiles is contiguous, so it
 * may be read past 64 KB. */
static inline uint8_t *w16_ptr(uint32_t fp) { uint16_t s = (uint16_t)(fp >> 16); return s ? w16->mem + w16->sel_base[s] + (fp & 0xFFFFu) : NULL; }
static inline uint8_t *w16_ptr2(uint16_t sel, uint16_t off) { return sel ? w16->mem + w16->sel_base[sel] + off : NULL; }
static inline const char *w16_str(uint32_t fp) { return (const char *)w16_ptr(fp); }
void     w16_mem_init(uint32_t bytes);
uint32_t w16_flat_alloc(uint32_t bytes);            /* flat memory, zeroed; 0 if none */
void     w16_flat_free(uint32_t base);
uint16_t w16_sel_alloc(uint32_t base, uint32_t bytes);   /* consecutive selectors for 64 KB tiles; 0 if none */
void     w16_sel_reserve(uint16_t sel, uint32_t base);   /* an NE segment's own selector */
uint16_t w16_global_alloc(uint32_t bytes);          /* a block and its selector(s); 0 if none */
void     w16_global_free(uint16_t sel);
uint32_t w16_free_bytes(void);
void     w16_local_init(uint16_t dgroup, uint16_t start, uint16_t end);
void     w16_files_init(const char *disc_root, const char *data_root);
/* A DOS path the game gave (relative to its current drive and folder) as a
 * file on this machine: D: is the disc, C: the data folder; each name found
 * whatever its case. create: the last name may not exist yet (it is kept as
 * given). 0: no such place (or the disc, for writing). */
int w16_host_path(const char *dos, char *out, size_t n, int for_writing);
/* DOS handles, as _lopen and INT 21h use them (mmio shares them): mode 0
 * read, 1 write, 2 both. A handle, or a negative DOS error. */
int     w16_file_open(const char *dos, int mode);
int32_t w16_file_read(uint16_t h, uint8_t *p, uint32_t n);
int32_t w16_file_seek(uint16_t h, int32_t off, int whence);
int     w16_file_close(uint16_t h);
uint16_t w16_task_psp(void);                        /* the PSP (and environment), made on first use */

/* ---- the NE file (ne_loader.c) ---- */
int  w16_ne_open(const char *exe_path);             /* read it: 0 if it is not the NE the lift was made from */
int  w16_ne_load(void);                             /* its segments into memory, relocated */
uint16_t w16_ne_dgroup_end(void);                   /* where DGROUP's statics, heap and stack end */
/* A resource: type and id are numbers (RT_STRING 6, RT_GROUP_CURSOR 12 ...).
 * Returns its bytes (in the host's copy of the file) and size, or NULL. */
const uint8_t *w16_ne_resource(uint16_t type, uint16_t id, uint32_t *size);
int  w16_ne_string(uint16_t id, char *out, size_t n);   /* LoadString; the length, 0 if none */
int  w16_ne_cursor(uint16_t group_id, madeline_cursor_t *out);   /* the 32x32 cursor of a group; 1 if found */

/* ---- the window and its messages (user16.c) ---- */
#define W16_HWND        0x0F10u                     /* the game's one window */
#define W16_HTASK       0x0F20u
#define HWND_BROADCAST  0xFFFFu
#define WM_DESTROY      0x0002u
#define WM_SETFOCUS     0x0007u
#define WM_PAINT        0x000Fu
#define WM_CLOSE        0x0010u
#define WM_QUIT         0x0012u
#define WM_KEYDOWN      0x0100u
#define WM_KEYUP        0x0101u
#define WM_CHAR         0x0102u
#define WM_SYSCOMMAND   0x0112u
#define WM_MOUSEMOVE    0x0200u
#define WM_LBUTTONDOWN  0x0201u
#define WM_LBUTTONUP    0x0202u
#define WM_RBUTTONDOWN  0x0204u
#define WM_RBUTTONUP    0x0205u
#define MM_MCINOTIFY    0x03B9u
void w16_post(uint16_t hwnd, uint16_t msg, uint16_t wparam, uint32_t lparam);
uint32_t w16_send(uint16_t hwnd, uint16_t msg, uint16_t wparam, uint32_t lparam);
uint32_t w16_idle(void);                            /* the game waits: pump, timers, sound, script; the clock in ms */
uint32_t w16_now(void);                             /* the game's clock, ms */
void w16_input_mouse(uint32_t msg, int x, int y);
void w16_input_key(int down, uint32_t vk, uint32_t scan);
void w16_input_position(int *x, int *y);
int  w16_cursor_shown(void);
uint32_t w16_current_cursor(void);
int  w16_cursor_image(uint32_t handle, madeline_cursor_t *out);
void w16_type_key(uint32_t vk, int shifted);
void w16_caret_overwritten(int x0, int y0, int x1, int y1);   /* the screen was drawn there */

/* ---- the screen (gdi16.c, screen16.c) ---- */
void w16_gdi_init(void);
void w16_present_surface(uint8_t *px, int w, int h, int pitch, int bpp);
void w16_present_touched(void);

/* ---- sound and time (mmsys16.c) ---- */
void w16_timers_run(uint32_t now);                  /* the multimedia timer's callbacks that are due */
int  w16_timers_active(void);

#endif
