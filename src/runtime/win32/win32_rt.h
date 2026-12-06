/*
 * win32_rt.h - the Win32 (PE32) runtime: what host32.c, gdi32_shim.c,
 * winmm32_shim.c and a game's own file (src/games/euro/euro.c) share.
 *
 * pcrecomp's win32hle runs the lifted game and answers most of its Win32
 * calls; the shims here answer the ones this host does itself, on the core
 * (src/core/), and host32.c gives the core its view of the runtime
 * (madeline_runtime_ops_t). A game adds its own few shims and watchers
 * through madeline_win32_hooks_t.
 */
#ifndef MADELINE_WIN32_RT_H
#define MADELINE_WIN32_RT_H
#include <stdint.h>
#include "win32hle.h"
#include "core.h"

typedef struct {
    const win32hle_shim *shims;     /* the game's own answers, registered before everything else (may be NULL) */
    const char *command_line;       /* GetCommandLine: "D:\\MADEURO.EXE" */
    /* Before the game starts: its data folder (the C: drive) is known and
     * madeline.ini is readable. skip_intro: asked for on the command line,
     * by MADELINE_SKIP_INTRO or in madeline.ini. */
    void (*prepare)(const char *data_dir, int skip_intro);
    void (*tick)(uint32_t now_ms);  /* while the game waits (may be NULL) */
    /* the keyboard on the screen (may be NULL: never wanted) */
    madeline_osk_mode_t (*osk_mode)(void);
    uint32_t (*screen_id)(void);
    int (*input_ready)(void);
} madeline_win32_hooks_t;

/* The program: the options, the disc (D:), the data folder (C:), settings, the
 * window, then the game. Returns the process's exit code. */
int madeline_win32_main(const madeline_game_t *game, const madeline_win32_hooks_t *hooks, int argc, char **argv);

void madeline_type(uint32_t vk, int shifted);   /* press a key for the player; shifted: a capital (host32.c) */

extern const win32hle_shim madeline_win32_host_shims[];   /* host32.c: the window, messages, the clock, cursors, message boxes */
extern const win32hle_shim madeline_gdi32_shims[];        /* gdi32_shim.c: GDI and WinG on the core's screen */
extern const win32hle_shim madeline_print32_shims[];      /* gdi32_shim.c: WIN.INI's default printer, CreateDCA, StartDoc ... EndDoc */
extern const win32hle_shim madeline_winmm32_shims[];      /* winmm32_shim.c: waveOut and MCI */
void madeline_gdi32_init(void);                           /* after recomp_host_init */

#endif
