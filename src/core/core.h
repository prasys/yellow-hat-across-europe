/*
 * core.h - what the host has that is not about any one runtime: the screen
 * as a 256-colour palette device, sound, settings, the data folders, the
 * printer's PDF, the pad, the keyboard on the screen and the test script.
 *
 * Nothing in src/core/ includes win32hle.h or touches guest memory. A runtime
 * (src/runtime/win32 for a PE32 game; a Win16 one for an NE game) answers the
 * game's calls and hands the core plain C values; the core reaches back into
 * the runtime only through madeline_runtime_ops_t. The one part of pcrecomp
 * the core uses directly is the SDL presenter (win32hle's screen.o: the
 * window, its pump and hooks), which has no guest CPU or memory in it; its
 * declarations are repeated below so that this header stands alone.
 */
#ifndef MADELINE_CORE_H
#define MADELINE_CORE_H
#include <stddef.h>
#include <stdint.h>

/* ---- the game being run ---- */
typedef struct {
    const char *id;                 /* games/catalog.json's id: "european-adventures" */
    const char *title;              /* the window's title */
    const char *exe_relpath;        /* the program, from the disc's root: "MADEURO.EXE" */
    const char *legacy_dir_mac_win; /* its data folder before there were several games (NULL: none) */
    const char *legacy_dir_linux;
} madeline_game_t;
extern const madeline_game_t *madeline_game;    /* the one running (set by the runtime's main) */

/* ---- the runtime, as the core sees it ---- */
typedef struct {
    int hot_x, hot_y;
    uint8_t and_mask[128], xor_mask[128];       /* 32x32, one bit a pixel */
} madeline_cursor_t;

/* Where the keyboard on the screen (osk.c) is wanted: not at all; a tab that
 * opens it; open by itself; or only when the player asks (the screen has keys
 * of its own to press). */
typedef enum { OSK_NONE, OSK_TAB, OSK_AUTO, OSK_ON_REQUEST } madeline_osk_mode_t;

typedef struct {
    /* input, as the game will see it: 640x480 screen coordinates */
    void (*input_mouse)(uint32_t msg, int x, int y);            /* WM_MOUSEMOVE, WM_LBUTTONDOWN, ... */
    void (*input_key)(int down, uint32_t vk, uint32_t scan);
    void (*input_position)(int *x, int *y);
    void (*type_key)(uint32_t vk, int shifted);                 /* a key pressed for the player, Shift held as needed */
    /* the game's pointer */
    int (*cursor_shown)(void);
    uint32_t (*current_cursor)(void);
    int (*cursor_image)(uint32_t handle, madeline_cursor_t *out);   /* 1 if found; 0: draw the plain arrow */
    /* the window and the game */
    void (*post_close)(void);                                   /* the window's close button */
    void (*post_message)(uint32_t hwnd, uint32_t msg, uint32_t wparam, uint32_t lparam);
    uint32_t (*peek_u32)(uint32_t addr);                        /* the test script's `peek` */
    void (*debug_win_info)(void);                               /* the test script's `win` */
    void (*exit_guest)(int code);
    void (*block_begin)(void);                                  /* the game's thread waits on the host (a dialog) */
    void (*block_end)(void);
    /* the picture the presenter shows: 32 bpp, or a 16 bpp stand-in under the compose hook */
    void (*present_surface)(uint8_t *px, int w, int h, int pitch, int bpp);
    void (*present_touched)(void);                              /* drawn into: show it */
    /* the game's state, for the keyboard on the screen */
    madeline_osk_mode_t (*osk_mode_query)(void);                /* what the screen showing wants */
    uint32_t (*screen_id)(void);                                /* changes when the screen does */
    int (*input_ready)(void);                                   /* the game takes input now (no movie, no speech) */
} madeline_runtime_ops_t;
extern const madeline_runtime_ops_t *madeline_ops;
void madeline_core_set_ops(const madeline_runtime_ops_t *ops);   /* core.c */
/* Everything that moves while the game waits (sound, the test script, the
 * pad, the keyboard on the screen, the pointer): from the runtime's idle tick.
 * runtime_tick (may be NULL) runs after the script and before the pad. */
void madeline_core_tick(uint32_t now_ms, void (*runtime_tick)(uint32_t now_ms));

/* ---- config.c: settings, the clock, message boxes ---- */
extern int  madeline_headless;                  /* no window: message boxes answer themselves */
extern char madeline_soundfont[1024];           /* soundfont= in madeline.ini: FluidSynth's sound bank (Linux) */
void madeline_config_init(const char *game_dir);   /* <game_dir>/madeline.ini over <global>/settings.ini */
int  madeline_ini_get(const char *key, char *out, size_t n);   /* 1 if set */
int  madeline_ini_flag(const char *key, int fallback);
void madeline_ini_set(const char *key, const char *value);     /* remember a setting (F8, F10, F11, F12) */
int  madeline_file_cksum(const char *path, uint32_t *crc, uint32_t *size);   /* POSIX cksum */
uint64_t madeline_clock_ns(void);               /* the game's clock: never 0, MADELINE_SPEED times the wall's */
double   madeline_speed(void);                  /* 1, or MADELINE_SPEED for tests */
/* A message box: type is MB_OK 0, MB_OKCANCEL 1, MB_YESNOCANCEL 3, MB_YESNO 4,
 * MB_RETRYCANCEL 5. Returns IDOK 1, IDCANCEL 2, IDRETRY 4, IDYES 6, IDNO 7;
 * headless, the first of Yes, Retry, OK. */
uint32_t madeline_msgbox(const char *caption, const char *text, uint32_t type);

/* ---- platform.c ---- */
void madeline_global_data_dir(char *out, size_t n);     /* the app's own folder, shared by its games */
void madeline_game_data_dir(const madeline_game_t *game, char *out, size_t n);   /* one game's settings, saves, screenshots */
void madeline_make_dirs(const char *path);              /* mkdir -p */

/* ---- display.c: the 640x480, 256-colour screen ---- */
#define MADELINE_SCR_W 640
#define MADELINE_SCR_H 480
void madeline_display_init(void);               /* after the runtime's ops are set */
/* Copy w x h palette indices to dx,dy. src is the rectangle's top row; the
 * next row is pitch bytes on (topdown) or back (a bottom-up DIB). The caller
 * has clipped to its source; the screen's edges are clipped here. */
void madeline_display_blit_indexed(int dx, int dy, int w, int h, const uint8_t *src, int pitch, int topdown);
uint8_t *madeline_display_indices(void);        /* the screen to draw into directly, then madeline_display_damage */
void madeline_display_damage(int x0, int y0, int x1, int y1);   /* those indices changed: re-colour them */
void madeline_display_redraw(int x0, int y0, int x1, int y1);   /* the host's drawing over them changed (osk.c) */
/* The hardware palette, 0x00RRGGBB. set: loaded, nothing re-coloured (what is
 * on the screen keeps its colours until drawn again); animate: at once, under
 * pixels already there; realize: animate, and from now on the palette is the
 * game's (madeline_display_palette_realized). */
void madeline_display_palette_get(uint32_t out[256]);
void madeline_display_palette_set(const uint32_t *c, int start, int n);
void madeline_display_palette_animate(const uint32_t *c, int start, int n);
void madeline_display_palette_realize(const uint32_t *c, int n);
int  madeline_display_palette_realized(void);
uint8_t madeline_display_nearest(uint32_t rgb); /* the index whose colour is nearest */
int  madeline_display_smooth(int on);           /* melt the dithering (1), raw pixels (0), ask (-1); returns the state */
int  madeline_display_upscale(int on);          /* show the picture doubled by xBR (1), as it is (0), ask (-1) */
void madeline_display_plain_pointer(int on);    /* pointer=plain: one arrow instead of the game's cursor shapes */
void madeline_display_pointer(void);            /* while idle: redraw the mouse pointer if it moved or changed */
const uint32_t *madeline_frame(int *w, int *h); /* the picture now (pointer included), XRGB */
/* xbr.c */
void madeline_xbr2x(const uint32_t *src, int w, int h, uint32_t *dst, int x0, int y0, int x1, int y1);

/* ---- mixer.c: interleaved s16 streams on one SDL audio device ---- */
int  madeline_mixer_open(int rate, int channels);       /* an id, or -1 with no audio */
void madeline_mixer_push(int id, const int16_t *samples, int frames);
int  madeline_mixer_queued(int id);                     /* frames pushed and not yet played */
void madeline_mixer_close(int id);

/* ---- audio_core.c: a wave-out device and a MIDI sequencer ---- */
/* One wave-out device at a time. A buffer is retired (done(tag)) when its
 * last sample has been played, not when it was taken: the game times its
 * animation by that. */
typedef void (*madeline_wave_done_fn)(uint32_t tag, void *user);
int  madeline_wave_open(int rate, int channels, int bits, madeline_wave_done_fn done, void *user);   /* 0, or 4 MMSYSERR_ALLOCATED */
int  madeline_wave_is_open(void);
void madeline_wave_write(const uint8_t *data, uint32_t bytes, uint32_t tag);   /* data NULL: silence */
void madeline_wave_service(void);              /* feed the mixer, retire what has been heard */
void madeline_wave_reset(void);                /* everything queued is over, now */
void madeline_wave_close(void);
/* The sequencer: one MIDI file. finished() is called once at its end. */
typedef void (*madeline_mci_done_fn)(void *user);
void madeline_mci_open(const char *host_path);
void madeline_mci_play(int from_ms, madeline_mci_done_fn finished, void *user);   /* from < 0: where it is */
void madeline_mci_resume(void);
void madeline_mci_stop(void);
void madeline_mci_seek(int ms);
void madeline_mci_close(void);
int  madeline_mci_is_open(void);
int  madeline_mci_playing(void);
void madeline_audio_tick(void);                /* madeline_core_tick: wave service, the end of the tune */
int  madeline_audio_trace(void);               /* MADELINE_AUDIOTRACE: 0, 1, 2 */

/* ---- midi.c (src/win/midi_win.c on Windows): one MIDI file at a time ---- */
int  madeline_midi_open(const char *host_path); /* 1 if it can be played */
void madeline_midi_close(void);
void madeline_midi_seek(int position);
void madeline_midi_play(int from);              /* from < 0: where it is */
void madeline_midi_stop(void);
int  madeline_midi_finished(void);

/* ---- print_core.c: the printed page, as a PDF ---- */
#define MADELINE_PRINT_DPI    300
#define MADELINE_PRINT_PAGE_W 3000              /* 10 by 7.5 inches */
#define MADELINE_PRINT_PAGE_H 2250
void madeline_print_init(const char *save_root);        /* pages go to <save_root>/prints */
void madeline_print_begin_doc(const char *title);
/* A picture (w x h, RGB, rows from the top) placed at x,y and dw x dh on the
 * page. The pixels are copied. 0 if the page is full. */
int  madeline_print_add_piece_rgb(int w, int h, const uint8_t *rgb, int x, int y, int dw, int dh);
int  madeline_print_end_doc(void);              /* 1 printed (or nothing to print), 0 the PDF could not be written */
void madeline_print_abort_doc(void);
int  madeline_print_trace(void);                /* MADELINE_GFXTRACE */
/* Give a finished PDF to the system: its print dialog (macOS, src/mac), or
 * whatever opens PDFs (platform.c, src/win). Returns when the player is done
 * with a dialog, or at once; 0 if nothing could be started. */
int  madeline_print_hand_over(const char *pdf, const char *title);

/* ---- pad.c: a game controller as the mouse, and which input the player is using ---- */
enum { DEV_DESK, DEV_TOUCH, DEV_PAD };          /* a mouse and keys; a touch screen; a controller */
extern int madeline_input_device;
void madeline_pad_init(int on);                 /* after the window is open; gamepad=0 in madeline.ini is off */
void madeline_pad_tick(uint32_t now_ms);
void madeline_pad_script(const char *args, uint32_t now_ms);    /* the test script's `pad` */

/* ---- osk.c: a keyboard drawn on the screen where the game wants typing ---- */
void madeline_osk_tick(uint32_t now_ms);
void madeline_osk_paint(uint32_t *px, int x0, int y0, int x1, int y1);   /* display.c: over the picture, inside this rectangle */
int  madeline_osk_message(uint32_t msg, int x, int y);          /* a mouse message: 1 if the keyboard took it */
int  madeline_osk_open(void);
int  madeline_osk_step(int dx, int dy);         /* the pad's cross: to the next key */
void madeline_osk_toggle(void);
void madeline_osk_shift(void);

/* ---- debug.c: screenshots and the test script ---- */
void madeline_screenshots_init(const char *save_root);   /* F9 / SIGUSR1 -> <save_root>/screenshots */
void madeline_debug_tick(uint32_t now_ms);      /* MADELINE_SCRIPT */

/* Mouse messages the core makes and reads. */
#define MADELINE_WM_MOUSEMOVE     0x0200u
#define MADELINE_WM_LBUTTONDOWN   0x0201u
#define MADELINE_WM_LBUTTONUP     0x0202u
#define MADELINE_WM_LBUTTONDBLCLK 0x0203u

/* ---- win32hle's SDL presenter (screen.o), as declared in win32hle.h ---- */
struct SDL_Window;
int  hle_screen_open(const char *title, int fullscreen, int headless);
void hle_screen_pump(void);
extern int (*hle_screen_key_hook)(int sdl_scancode, int down);
extern void (*hle_screen_poll_hook)(void);
extern int (*hle_screen_compose_hook)(const uint8_t *px16, int pitch, int w, int h, uint32_t *out);
extern void (*hle_screen_settings_hook)(const char *scale, int bars, int fullscreen);
struct SDL_Window *hle_screen_sdl_window(void);
int  hle_screen_scale(const char *name);
void hle_screen_bars(int blur);
void hle_screen_fullscreen(int on);
void hle_screen_confine(int on);
const char *hle_screen_settings(int *bars, int *fullscreen);

#endif
