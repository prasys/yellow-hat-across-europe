/*
 * config.c - the settings, the game's clock, and message boxes.
 *
 * Settings are "key=value" lines ('#' starts a comment) in two files: the
 * app's settings.ini (in madeline_global_data_dir), which every game reads as
 * its defaults, and the game's own madeline.ini (in its data folder), which
 * wins. A setting changed while playing (F8, F10, F11, F12) is written back,
 * so the game comes up next time the way it was left: into the game's file
 * when the key is already there, or there is no settings.ini yet, or the
 * setting is not one the games share; otherwise into settings.ini.
 *
 * With MADELINE_SAVE_DIR set (the tests) only <MADELINE_SAVE_DIR>/madeline.ini
 * is read and written, so nothing outside that folder is touched, unless
 * MADELINE_GLOBAL_INI asks for settings.ini as well (a path to one, or any
 * other value for the usual place).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL.h>
#include "core.h"

int  madeline_headless;
char madeline_soundfont[1024];

static char g_game_ini[1200], g_global_ini[1200];

void madeline_config_init(const char *game_dir) {
    const char *over = getenv("MADELINE_SAVE_DIR"), *global = getenv("MADELINE_GLOBAL_INI");
    snprintf(g_game_ini, sizeof g_game_ini, "%s/madeline.ini", game_dir);
    g_global_ini[0] = 0;
    if (global && (strchr(global, '/') || strchr(global, '\\'))) snprintf(g_global_ini, sizeof g_global_ini, "%s", global);
    else if (!(over && *over) || (global && *global)) {
        char root[1024];
        madeline_global_data_dir(root, sizeof root);
        snprintf(g_global_ini, sizeof g_global_ini, "%s/settings.ini", root);
    }
}

/* The key's value in one file: the last line that sets it. */
static int file_get(const char *file, const char *key, char *out, size_t n) {
    FILE *f = file[0] ? fopen(file, "r") : NULL;
    char line[256];
    size_t k = strlen(key);
    int found = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        char *p = line + strspn(line, " \t");
        if (strncmp(p, key, k)) continue;
        p += k; p += strspn(p, " \t");
        if (*p != '=') continue;
        p++; p += strspn(p, " \t");
        p[strcspn(p, "#\r\n")] = 0;
        size_t len = strlen(p);
        while (len && (p[len - 1] == ' ' || p[len - 1] == '\t')) p[--len] = 0;
        snprintf(out, n, "%s", p);
        found = 1;
    }
    fclose(f);
    return found;
}
int madeline_ini_get(const char *key, char *out, size_t n) {
    if (file_get(g_game_ini, key, out, n)) return 1;
    return file_get(g_global_ini, key, out, n);
}
int madeline_ini_flag(const char *key, int fallback) {
    char v[64];
    if (!madeline_ini_get(key, v, sizeof v)) return fallback;
    return atoi(v) != 0 || !strcmp(v, "yes") || !strcmp(v, "true") || !strcmp(v, "on");
}

static void file_set(const char *file, const char *key, const char *value) {   /* replace the key's line, or add one; the rest is kept */
    char tmp[1300], line[256];
    size_t k = strlen(key);
    int done = 0;
    if (!file[0]) return;
    snprintf(tmp, sizeof tmp, "%s.new", file);
    FILE *in = fopen(file, "r"), *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return; }
    while (in && fgets(line, sizeof line, in)) {
        const char *p = line + strspn(line, " \t");
        if (!strncmp(p, key, k) && p[k + strspn(p + k, " \t")] == '=') {
            if (!done) fprintf(out, "%s=%s\n", key, value);
            done = 1;
        } else fputs(line, out);
    }
    if (!done) fprintf(out, "%s=%s\n", key, value);
    if (in) fclose(in);
    fclose(out);
    rename(tmp, file);
}
void madeline_ini_set(const char *key, const char *value) {
    static const char *const shared[] = { "scale", "bars", "fullscreen", "smooth", "upscale" };
    const char *over = getenv("MADELINE_SAVE_DIR");
    char have[256];
    FILE *g;
    int to_global = 0;
    if (g_global_ini[0] && !(over && *over) && !file_get(g_game_ini, key, have, sizeof have) && (g = fopen(g_global_ini, "r"))) {
        fclose(g);
        for (size_t i = 0; i < sizeof shared / sizeof *shared; i++) if (!strcmp(key, shared[i])) to_global = 1;
    }
    file_set(to_global ? g_global_ini : g_game_ini, key, value);
}

/* POSIX cksum of a file (what `cksum` prints), so the Makefile and this agree. */
int madeline_file_cksum(const char *path, uint32_t *crc_out, uint32_t *size_out) {
    FILE *f = fopen(path, "rb");
    uint32_t crc = 0, size = 0;
    int c;
    if (!f) return 0;
    while ((c = fgetc(f)) != EOF) {
        crc ^= (uint32_t)c << 24;
        for (int k = 0; k < 8; k++) crc = crc & 0x80000000u ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
        size++;
    }
    fclose(f);
    for (uint32_t n = size; n; n >>= 8) {
        crc ^= (n & 0xFFu) << 24;
        for (int k = 0; k < 8; k++) crc = crc & 0x80000000u ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
    }
    *crc_out = ~crc, *size_out = size;
    return 1;
}

/* The clock. MADELINE_SPEED=8 runs the game's clock eight times faster than
 * the wall's (and silently): for tests, which would otherwise sit through
 * the opening. */
static double g_speed;
double madeline_speed(void) {
    if (g_speed == 0) { const char *e = getenv("MADELINE_SPEED"); g_speed = e && atof(e) > 0 ? atof(e) : 1.0; }
    return g_speed;
}
uint64_t madeline_clock_ns(void) {
    static uint64_t t0;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t t = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    if (!t0) t0 = t - 1000000000ull;                     /* never 0: a clock of 0 reads as "not yet" */
    return (uint64_t)((double)(t - t0) * madeline_speed());
}

/* Message boxes. The pcrecomp runtimes print them and answer Yes/OK; this
 * game's are few and matter ("are you sure?"; "CD-ROM missing"), so they are
 * shown. */
uint32_t madeline_msgbox(const char *caption, const char *text, uint32_t type) {
    uint32_t answer;
    type &= 0xFu;
    fprintf(stderr, "[MessageBox] %s: %s\n", caption, text);
    answer = type == 4 || type == 3 ? 6u /* IDYES */ : type == 5 ? 4u /* IDRETRY */ : 1u /* IDOK */;
    if (!madeline_headless) {
        static const SDL_MessageBoxButtonData ok[] = { { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK" } };
        static const SDL_MessageBoxButtonData okcancel[] = { { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, "Cancel" }, { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "OK" } };
        static const SDL_MessageBoxButtonData yesno[] = { { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 7, "No" }, { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 6, "Yes" } };
        static const SDL_MessageBoxButtonData retry[] = { { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, "Cancel" }, { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 4, "Retry" } };
        SDL_MessageBoxData box = { SDL_MESSAGEBOX_INFORMATION, hle_screen_sdl_window(), caption, text, 1, ok, NULL };
        if (type == 1) box.numbuttons = 2, box.buttons = okcancel;
        else if (type == 3 || type == 4) box.numbuttons = 2, box.buttons = yesno;
        else if (type == 5) box.numbuttons = 2, box.buttons = retry;
        int hit = 0;
        if (madeline_ops) madeline_ops->block_begin();
        int rc = SDL_ShowMessageBox(&box, &hit);
        if (madeline_ops) madeline_ops->block_end();
        if (rc == 0 && hit > 0) answer = (uint32_t)hit;
    }
    return answer;
}
