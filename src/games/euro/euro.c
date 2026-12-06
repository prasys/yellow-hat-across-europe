/*
 * euro.c - Madeline: European Adventures (Creative Wonders, 1996).
 *
 * The game's own code (MADEURO.EXE, a 148 KB Borland C++ PE32) is lifted to C
 * by pcrecomp and run by the Win32 runtime (src/runtime/win32). This file is
 * what is particular to this game: where the installer would have put it and
 * what it left in the registry, the disc's drive type, the addresses in this
 * build that the host watches (docs/NOTES.md, "Keys"), and the conveniences
 * built on them: skipping the opening movies, typing the last player's name
 * into the sign-in book, and where the keyboard on the screen is wanted.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "win32_rt.h"

static const madeline_game_t k_game = {
    .id = "european-adventures",
    .title = "Madeline: European Adventures",
    .exe_relpath = "MADEURO.EXE",
    .legacy_dir_mac_win = "MadelineEuropeanAdventures",
    .legacy_dir_linux = "madeline-european-adventures",
};

/* Where this build of MADEURO.EXE keeps what the host watches (docs/NOTES.md, "Keys"). */
#define G_SCREEN        0x0041E540u             /* word: MADnnn / 10 */
#define G_INPUT_ENABLED 0x00421C80u
#define G_MOVIE_PLAYING 0x00421D84u
#define G_INTRO_STEP    0x0041E1CCu             /* the start-up step: 0, then 1 and 2 as each opening movie starts */
#define G_PLAYER        0x00421D9Cu             /* the player record; it starts with the name */
#define SCREEN_14        14                     /* takes typing; not seen yet */
#define SCREEN_WORD_GAME 34
#define SCREEN_SIGN_IN   39

/* The game looks for its disc by asking every drive letter what it is and
 * taking the first CD-ROM that has \MAD000\SCRN000.PCX. D: is the disc. */
static void m_GetDriveTypeA(void) {
    const char *r = ASTR(0);
    char c = r && r[0] ? (char)(r[0] & ~0x20) : 'C';
    RET(c == 'D' ? 5u /* DRIVE_CDROM */ : c == 'C' ? 3u /* DRIVE_FIXED */ : 1u, 1);
}

/* The registry. SETUP.EXE leaves exactly one thing there: the folder it
 * installed into, as the default value of
 * HKEY_CLASSES_ROOT\CreativeWonders\MadelineEuropeanAdventures. The game opens
 * the two keys in turn and reads that value with the Win16-era RegQueryValueA
 * (hkey, subkey, buffer, &size), which win32hle does not have; these three are
 * all it calls, so they are answered together. C:\CWONDERS\MADEURO is in the
 * data folder (the C: drive): saves and scratch files go there, so the
 * disc's folder stays untouched. */
#define INSTALL_DIR "C:\\CWONDERS\\MADEURO"
static void m_RegOpenKeyA(void) {
    uint32_t out = A32(2);
    if (out) MEM32(out) = 0x00CE0001u;
    RET(0, 3);
}
static void m_RegQueryValueA(void) {
    uint32_t buf = A32(2), pcb = A32(3);
    const uint32_t need = sizeof INSTALL_DIR;
    if (buf && pcb && MEM32(pcb) < need) { MEM32(pcb) = need; RET(234u /* ERROR_MORE_DATA */, 4); }
    if (buf) memcpy(hle_ptr(buf), INSTALL_DIR, need);
    if (pcb) MEM32(pcb) = need;
    RET(0, 4);
}
static void m_RegCloseKey(void) { RET(0, 1); }

static const win32hle_shim k_shims[] = {
    { "RegOpenKeyA", m_RegOpenKeyA }, { "RegQueryValueA", m_RegQueryValueA }, { "RegCloseKey", m_RegCloseKey },
    { "GetDriveTypeA", m_GetDriveTypeA },
    { 0, 0 }
};

/* Skipping the opening. The game already lets a key stop the movie that is
 * playing (any key but Space, in its WM_CHAR handler), so the two opening
 * movies take two key presses. With skip_intro set the host makes them: while
 * the start-up sequence is still running and a movie is on, it presses Enter.
 * Nothing in the game is changed, and later movies are left alone.
 *
 * The addresses are this build's (docs/MADEURO.sha256). On another build the
 * option does nothing useful - check them. */
static int g_skip_intro;
static void skip_intro_tick(uint32_t now) {
    static uint32_t pressed_at;
    if (!g_skip_intro) return;
    if (!MEM32(G_MOVIE_PLAYING)) {
        if (MEM32(G_INTRO_STEP) >= 2) g_skip_intro = 0;           /* both are over: done for this run */
        return;
    }
    if (now - pressed_at < 150) return;                           /* one press, then let the game take it */
    pressed_at = now;
    hle_input_key(1, 0x0D, 0x1C);
    hle_input_key(0, 0x0D, 0x1C);
}

/* Remembering the player. The sign-in book only ever shows an empty NAME
 * line: the game finds a saved game by the exact name typed, and never lists
 * the names it has. So that carrying on does not depend on spelling a name
 * the same way twice, the host types the most recently saved name into the
 * book when it opens (once per run). It is ordinary typing: Backspace takes
 * it out again. remember_name=0 in madeline.ini turns this off.
 *
 * A save starts with the name (NUL-terminated, 16 bytes); a non-zero word at
 * 0xF0 marks one the game will discard. */
static int g_remember_name = 1;
static char g_save_dir[1100];                            /* host path of the folder the .sav files are in */
static int last_player(char *name, size_t n) {
    time_t newest = 0;
    name[0] = 0;
    for (int i = 0; i < 10; i++) {
        char path[1200];
        unsigned char head[0xF2];
        struct stat st;
        snprintf(path, sizeof path, "%s/%d.sav", g_save_dir, i);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        size_t got = fread(head, 1, sizeof head, f);
        fclose(f);
        if (got != sizeof head || stat(path, &st) != 0 || head[0xF0] || head[0xF1] || !head[0]) continue;
        if (st.st_mtime >= newest) { newest = st.st_mtime; head[15] = 0; snprintf(name, n, "%s", (const char *)head); }
    }
    return name[0] != 0;
}
/* One letter at a time, each checked against the game's own copy of the name
 * (the start of the player record G_PLAYER points at) before the next: a key
 * that arrives while the book is still asking "what's your name?" is dropped,
 * so a letter is pressed again if it has not shown after a few seconds. If what is there stops matching
 * (the player is typing), the host leaves it alone. */
static void remember_name_tick(uint32_t now) {
    static char want[16];
    static int have_name, typed = -1;
    static uint32_t ready_since, pressed_at;
    if (!g_remember_name) return;
    if ((MEM32(G_SCREEN) & 0xFFFFu) != SCREEN_SIGN_IN || !MEM32(G_INPUT_ENABLED) || MEM32(G_MOVIE_PLAYING) || !MEM32(G_PLAYER)) { ready_since = 0; return; }
    if (!ready_since) { ready_since = now ? now : 1; return; }
    if (now - ready_since < 400) return;                 /* the book is up */
    if (!have_name) {
        have_name = 1;
        if (!last_player(want, sizeof want)) { g_remember_name = 0; return; }
    }
    const char *got = (const char *)hle_ptr(MEM32(G_PLAYER));
    size_t n = strnlen(got, 11);
    if (n > strlen(want) || strncmp(got, want, n)) { g_remember_name = 0; return; }   /* not ours any more */
    if (!want[n]) { g_remember_name = 0; return; }                                      /* all there */
    /* A key is queued, and the book takes about a second over each (it says
     * the letter aloud), so a press is only repeated when it has plainly been lost. */
    if ((int)n == typed && now - pressed_at < 3000) return;
    char c = want[n];
    int upper = c >= 'A' && c <= 'Z';
    uint32_t vk = c >= 'a' && c <= 'z' ? (uint32_t)(c - 32) : upper || (c >= '0' && c <= '9') || c == ' ' ? (uint32_t)c : c == '.' ? 0xBEu : 0;
    if (!vk) { g_remember_name = 0; return; }
    madeline_type(vk, upper);
    typed = (int)n, pressed_at = now;
}

static void tick(uint32_t now) {
    skip_intro_tick(now);
    remember_name_tick(now);
}

static void prepare(const char *data_dir, int skip_intro) {
    const char *no_name = getenv("MADELINE_NO_NAME");
    snprintf(g_save_dir, sizeof g_save_dir, "%s/CWONDERS/MADEURO", data_dir);
    madeline_make_dirs(g_save_dir);
    g_skip_intro = skip_intro;
    g_remember_name = madeline_ini_flag("remember_name", 1) && !(no_name && *no_name);
}

/* The keyboard on the screen. The game wants typing in three places
 * (docs/NOTES.md, "Keys"): the sign-in book (screen 39), where there is
 * nothing to press but real keys, so it opens by itself; the Word Game (34),
 * which draws a keyboard of its own, so only when asked for; and screen 14,
 * not seen yet, which gets the tab. */
static uint32_t screen_id(void) { return MEM32(G_SCREEN) & 0xFFFFu; }
static madeline_osk_mode_t osk_mode(void) {
    switch (screen_id()) {
    case SCREEN_SIGN_IN:   return OSK_AUTO;
    case SCREEN_WORD_GAME: return OSK_ON_REQUEST;
    case SCREEN_14:        return OSK_TAB;
    }
    return OSK_NONE;
}
static int input_ready(void) { return MEM32(G_INPUT_ENABLED) && !MEM32(G_MOVIE_PLAYING); }

static const madeline_win32_hooks_t k_hooks = {
    .shims = k_shims,
    .command_line = "D:\\MADEURO.EXE",
    .prepare = prepare,
    .tick = tick,
    .osk_mode = osk_mode,
    .screen_id = screen_id,
    .input_ready = input_ready,
};

int main(int argc, char **argv) {
    return madeline_win32_main(&k_game, &k_hooks, argc, argv);
}
