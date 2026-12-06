/*
 * launcher.c - the Linux Master Launcher: the games in games/catalog.json,
 * and for the one chosen its disc, saved games and settings. The same window
 * as the macOS (the .swift files in ..) and Windows (../win/launcher.c)
 * launchers, on plain GTK 4. File choosers go through the desktop portal, so
 * on KDE they are KDE's.
 *
 * All drawing here is the launcher's own (a yellow hat made of a few shapes);
 * nothing is taken from any game.
 *
 *   the-little-girl-in-the-yellow-hat [--snapshot FILE.png] [--game ID] [disc image or folder]
 *
 * The engine (src/core/config.c, src/core/platform.c) is the authority on
 * paths and settings. The launcher keeps the same contract:
 *
 *   <app folder>/settings.ini       settings every game shares
 *   <game folder>/madeline.ini      the game's disc and its own options
 *
 * European Adventures keeps its old folder (madeline-european-adventures);
 * a game with no old folder lives in <app folder>/games/<id>. A game started
 * with MADELINE_SAVE_DIR set is given that game's folder and the shared
 * settings.ini, so a test touches nothing outside it.
 *
 * A release (the AppImage, scripts/package/linux.sh) carries no engine: the
 * kit (MADELINE_KIT, else ../lib/the-little-girl-in-the-yellow-hat/kit)
 * builds it into <game folder>/engine. Without a kit (a build from a
 * checkout) make, through source-root.txt, builds it beside this program.
 * MADELINE_ENGINE_LIBS (set by the AppImage) is the engine's
 * LD_LIBRARY_PATH, given to the engine alone.
 */
#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "soundfonts.h"

/* The desktop entry (`make desktop`) and the icon have this name, and the
 * engine's window is given it too, so a Wayland desktop puts both windows
 * under the one entry and its hat. */
#define APP_ID "io.github.prasys.YellowHat"
#define TITLE "The Little Girl in the Yellow Hat"
#define KEYS_HINT "F8 xBR  ·  F9 screenshot  ·  F10 smoothing  ·  F11 full screen  ·  F12 scaling"

static const char *const SCALE_KEYS[] = { "smooth", "sharp", "crt", "nearest", "integer", NULL };
static const char *const SCALE_LABELS[] = { "Smooth", "Sharp", "CRT monitor", "Blocky pixels", "Whole multiples only", NULL };
static const char *const BARS_LABELS[] = { "Soft blur", "Black", NULL };

/* ---- the catalog -------------------------------------------------------- */

typedef struct {
    char id[64], title[200], subtitle[200], group[64], runtime[32], exe[160];
    char engine[64], legacy_engine[64], save_format[32], features[256];
    char legacy_linux[96];
    int year;
} Game;

#define MAX_GAMES 8
typedef enum { BADGE_READY, BADGE_BUILD, BADGE_ADD, BADGE_CHECKING } GameBadgeState;

static Game g_games[MAX_GAMES];
static int g_ngames;
static char g_app_name[128];

static const char *g_override;
static char g_data_root[PATH_MAX], g_global_ini[PATH_MAX + 16];
static char g_game_dir[MAX_GAMES][PATH_MAX], g_game_ini[MAX_GAMES][PATH_MAX];
static char g_discs[MAX_GAMES][PATH_MAX];
static char g_here[PATH_MAX], g_cwd[PATH_MAX], g_root[PATH_MAX], g_kit[PATH_MAX];
static char g_kit_python[PATH_MAX + 96], g_kit_tool[PATH_MAX + 96];
static int g_selected;
static int g_engine_ok[MAX_GAMES];      /* -1 unknown, 0 needs building, 1 built for this disc */
static int g_busy, g_building, g_playing, g_loading, g_selecting;
static int g_then_build;

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}
/* A JSON string, its escapes decoded for the few that matter here. */
static const char *json_string(const char *p, char *out, size_t n) {
    size_t i = 0;
    if (*p != '"') { out[0] = 0; return p; }
    for (p++; *p && *p != '"'; p++) {
        char c = *p;
        if (c == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'u': {                     /* the catalog is ASCII; keep the low byte */
                unsigned v = 0;
                for (int k = 1; k <= 4 && p[k]; k++) {
                    char h = p[k];
                    v = v * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : (g_ascii_tolower(h) - 'a' + 10));
                }
                p += 4;
                c = (char)v;
                break;
            }
            default: c = *p; break;
            }
        }
        if (i + 1 < n) out[i++] = c;
    }
    out[i] = 0;
    return *p == '"' ? p + 1 : p;
}
/* Past one value of any shape (for the keys this launcher does not use). */
static const char *json_skip(const char *p) {
    p = skip_ws(p);
    if (*p == '"') { char junk[8]; return json_string(p, junk, sizeof junk); }
    if (*p == '{' || *p == '[') {
        char close = *p == '{' ? '}' : ']';
        int depth = 0;
        while (*p) {
            if (*p == '"') { char junk[8]; p = json_string(p, junk, sizeof junk); continue; }
            if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') { depth--; if (depth == 0 && *p == close) return p + 1; }
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}
static const char *json_array_strings(const char *p, char *out, size_t n) {
    size_t used = 0;
    p = skip_ws(p);
    if (*p != '[') return json_skip(p);
    p++;
    out[0] = 0;
    for (;;) {
        char item[96];
        p = skip_ws(p);
        if (*p == ']') return p + 1;
        if (*p == ',') { p++; continue; }
        if (*p == '"') {
            p = json_string(p, item, sizeof item);
            size_t len = strlen(item) + (used ? 1 : 0);
            if (used + len + 1 < n) {
                if (used) out[used++] = ',';
                memcpy(out + used, item, strlen(item) + 1);
                used += strlen(item);
            }
        } else p = json_skip(p);
    }
}
/* legacy_data_dir: keep this system's folder name. */
static const char *json_legacy(const char *p, Game *g) {
    p = skip_ws(p);
    if (*p != '{') return json_skip(p);
    p++;
    for (;;) {
        char key[64], value[96];
        p = skip_ws(p);
        if (*p == '}' || !*p) return *p ? p + 1 : p;
        if (*p == ',') { p++; continue; }
        p = json_string(p, key, sizeof key);
        p = skip_ws(p);
        if (*p == ':') p++;
        p = skip_ws(p);
        if (*p == '"') p = json_string(p, value, sizeof value); else { p = json_skip(p); continue; }
        if (!strcmp(key, "linux")) g_strlcpy(g->legacy_linux, value, sizeof g->legacy_linux);
    }
}
static const char *json_game(const char *p, Game *g) {
    p = skip_ws(p);
    if (*p != '{') return json_skip(p);
    p++;
    for (;;) {
        char key[64], value[200];
        p = skip_ws(p);
        if (*p == '}' || !*p) return *p ? p + 1 : p;
        if (*p == ',') { p++; continue; }
        p = json_string(p, key, sizeof key);
        p = skip_ws(p);
        if (*p == ':') p++;
        p = skip_ws(p);
        if (!strcmp(key, "features")) { p = json_array_strings(p, g->features, sizeof g->features); continue; }
        if (!strcmp(key, "legacy_data_dir")) { p = json_legacy(p, g); continue; }
        if (*p == '"') p = json_string(p, value, sizeof value);
        else if (*p == '{' || *p == '[') { p = json_skip(p); continue; }
        else {
            char *end = NULL;
            long v = strtol(p, &end, 10);
            value[0] = 0;
            if (end != p) { snprintf(value, sizeof value, "%ld", v); p = end; }
            else p = json_skip(p);
        }
        if (!strcmp(key, "id")) g_strlcpy(g->id, value, sizeof g->id);
        else if (!strcmp(key, "title")) g_strlcpy(g->title, value, sizeof g->title);
        else if (!strcmp(key, "subtitle")) g_strlcpy(g->subtitle, value, sizeof g->subtitle);
        else if (!strcmp(key, "group")) g_strlcpy(g->group, value, sizeof g->group);
        else if (!strcmp(key, "runtime")) g_strlcpy(g->runtime, value, sizeof g->runtime);
        else if (!strcmp(key, "exe")) g_strlcpy(g->exe, value, sizeof g->exe);
        else if (!strcmp(key, "engine")) g_strlcpy(g->engine, value, sizeof g->engine);
        else if (!strcmp(key, "legacy_engine")) g_strlcpy(g->legacy_engine, value, sizeof g->legacy_engine);
        else if (!strcmp(key, "save_format")) g_strlcpy(g->save_format, value, sizeof g->save_format);
        else if (!strcmp(key, "year")) g->year = atoi(value);
    }
}
static void fallback_catalog(void) {
    memset(g_games, 0, sizeof g_games);
    g_strlcpy(g_app_name, "The Little Girl in the Yellow Hat", sizeof g_app_name);
    g_strlcpy(g_games[0].id, "european-adventures", sizeof g_games[0].id);
    g_strlcpy(g_games[0].title, "Madeline: European Adventures", sizeof g_games[0].title);
    g_strlcpy(g_games[0].subtitle, "Across Europe", sizeof g_games[0].subtitle);
    g_strlcpy(g_games[0].group, "Adventures", sizeof g_games[0].group);
    g_strlcpy(g_games[0].runtime, "win32-pe", sizeof g_games[0].runtime);
    g_strlcpy(g_games[0].exe, "MADEURO.EXE", sizeof g_games[0].exe);
    g_strlcpy(g_games[0].engine, "madeline-euro", sizeof g_games[0].engine);
    g_strlcpy(g_games[0].legacy_engine, "madeline", sizeof g_games[0].legacy_engine);
    g_strlcpy(g_games[0].save_format, "euro_sav10", sizeof g_games[0].save_format);
    g_strlcpy(g_games[0].legacy_linux, "madeline-european-adventures", sizeof g_games[0].legacy_linux);
    g_strlcpy(g_games[0].features, "skip_intro,remember_name,game_pointers,printing,osk", sizeof g_games[0].features);
    g_games[0].year = 1996;
    g_strlcpy(g_games[1].id, "puppet-show", sizeof g_games[1].id);
    g_strlcpy(g_games[1].title, "Madeline and the Magnificent Puppet Show", sizeof g_games[1].title);
    g_strlcpy(g_games[1].subtitle, "The Magnificent Puppet Show", sizeof g_games[1].subtitle);
    g_strlcpy(g_games[1].group, "Adventures", sizeof g_games[1].group);
    g_strlcpy(g_games[1].runtime, "win16-ne", sizeof g_games[1].runtime);
    g_strlcpy(g_games[1].exe, "MATE/MATE.EXE", sizeof g_games[1].exe);
    g_strlcpy(g_games[1].engine, "madeline-mate", sizeof g_games[1].engine);
    g_strlcpy(g_games[1].save_format, "mate_sav5", sizeof g_games[1].save_format);
    g_strlcpy(g_games[1].features, "game_pointers", sizeof g_games[1].features);
    g_games[1].year = 1995;
    g_ngames = 2;
}
static void load_catalog(const char *here) {
    const char *paths[6];
    char in_here[PATH_MAX + 32], in_lib[PATH_MAX + 64], in_kit[PATH_MAX + 64], in_cwd[PATH_MAX + 32], in_root[PATH_MAX + 64];
    snprintf(in_here, sizeof in_here, "%s/catalog.json", here);
    snprintf(in_lib, sizeof in_lib, "%s/../share/the-little-girl-in-the-yellow-hat/catalog.json", here);
    snprintf(in_kit, sizeof in_kit, "%s/catalog.json", g_kit);
    snprintf(in_cwd, sizeof in_cwd, "%s/games/catalog.json", g_cwd);
    snprintf(in_root, sizeof in_root, "%s/games/catalog.json", g_root);
    paths[0] = in_here; paths[1] = in_kit; paths[2] = in_cwd; paths[3] = in_root; paths[4] = in_lib; paths[5] = NULL;
    for (int i = 0; paths[i]; i++) {
        char *text = NULL;
        if (!paths[i][0] || !g_file_get_contents(paths[i], &text, NULL, NULL)) continue;
        const char *p = strstr(text, "\"games\"");
        char app[128] = "";
        const char *appkey = strstr(text, "\"app_name\"");
        if (appkey) {
            const char *q = strchr(appkey, ':');
            if (q) json_string(skip_ws(q + 1), app, sizeof app);
        }
        if (!p) { g_free(text); continue; }
        p = strchr(p, '[');
        if (!p) { g_free(text); continue; }
        g_ngames = 0;
        p++;
        for (;;) {
            p = skip_ws(p);
            if (*p == ']' || !*p) break;
            if (*p == ',') { p++; continue; }
            if (*p != '{') break;
            if (g_ngames < MAX_GAMES) {
                memset(&g_games[g_ngames], 0, sizeof g_games[0]);
                p = json_game(p, &g_games[g_ngames]);
                if (g_games[g_ngames].id[0]) g_ngames++;
            } else p = json_skip(p);
        }
        if (app[0]) g_strlcpy(g_app_name, app, sizeof g_app_name);
        g_free(text);
        if (g_ngames > 0) return;
    }
    fallback_catalog();
}

static int game_has(int i, const char *feature) {
    char *copy = g_strdup(g_games[i].features), *save = NULL;
    int found = 0;
    for (char *t = strtok_r(copy, ",", &save); t; t = strtok_r(NULL, ",", &save))
        if (!strcmp(t, feature)) { found = 1; break; }
    g_free(copy);
    return found;
}
static const char *engine_name(int i) {
    return g_games[i].legacy_engine[0] ? g_games[i].legacy_engine : g_games[i].engine;
}

/* ---- where the files are ------------------------------------------------ */

static int file_exists(const char *p) { return p && *p && g_file_test(p, G_FILE_TEST_IS_REGULAR); }
static int dir_exists(const char *p) { return p && *p && g_file_test(p, G_FILE_TEST_IS_DIR); }
static int readable(const char *p) { return p && *p && access(p, R_OK) == 0; }

static void base_dir(char *out, size_t n, const char *name) {
    const char *xdg = getenv("XDG_DATA_HOME"), *home = g_get_home_dir();
    if (xdg && *xdg) snprintf(out, n, "%s/%s", xdg, name);
    else snprintf(out, n, "%s/.local/share/%s", home, name);
}
static void set_up_paths(void) {
    for (int i = 0; i < g_ngames; i++) {
        if (g_override && *g_override) snprintf(g_game_dir[i], sizeof g_game_dir[i], "%s/games/%s", g_data_root, g_games[i].id);
        else if (g_games[i].legacy_linux[0]) base_dir(g_game_dir[i], sizeof g_game_dir[i], g_games[i].legacy_linux);
        else snprintf(g_game_dir[i], sizeof g_game_dir[i], "%s/games/%s", g_data_root, g_games[i].id);
        snprintf(g_game_ini[i], sizeof g_game_ini[i], "%s/madeline.ini", g_game_dir[i]);
        g_discs[i][0] = 0;
    }
}

/* "A/B/C" below dir, each part matched without case. 1 and the path if there. */
static int find_relative(const char *dir, const char *rel, char *out, size_t n) {
    char here[PATH_MAX];
    g_strlcpy(here, dir, sizeof here);
    char *copy = g_strdup(rel), *save = NULL;
    for (char *part = strtok_r(copy, "/", &save); part; part = strtok_r(NULL, "/", &save)) {
        GDir *d = g_dir_open(here, 0, NULL);
        const char *name, *found = NULL;
        if (!d) { g_free(copy); return 0; }
        while ((name = g_dir_read_name(d))) if (!g_ascii_strcasecmp(name, part)) { found = name; break; }
        if (found) {
            char next[PATH_MAX];
            snprintf(next, sizeof next, "%s/%s", here, found);
            g_strlcpy(here, next, sizeof here);
        }
        g_dir_close(d);
        if (!found) { g_free(copy); return 0; }
    }
    g_free(copy);
    if (!file_exists(here)) return 0;
    if (out) g_strlcpy(out, here, n);
    return 1;
}
static int disc_valid(int i) {
    return g_discs[i][0] && find_relative(g_discs[i], g_games[i].exe, NULL, 0);
}
static int engine_path(int i, char *out, size_t n) {
    const char *env = getenv("MADELINE_ENGINE");
    if (env && *env) { g_strlcpy(out, env, n); return file_exists(out); }
    if (g_kit[0]) { snprintf(out, n, "%s/engine/%s", g_game_dir[i], engine_name(i)); return file_exists(out); }
    snprintf(out, n, "%s/%s", g_here, engine_name(i));
    if (file_exists(out)) return 1;
    const char *rel = !strcmp(g_games[i].id, "puppet-show") ? "build/mate/madeline-mate" : "build/madeline";
    if (g_root[0]) { snprintf(out, n, "%s/%s", g_root, rel); if (file_exists(out)) return 1; }
    snprintf(out, n, "%s/%s", g_cwd, rel);
    return file_exists(out);
}

/* ---- ini files ---------------------------------------------------------- */

#define INI_LINES 256
typedef struct { char (*lines)[1024]; int n; } Ini;

static void ini_load(Ini *ini, const char *path) {
    FILE *f = path && *path ? fopen(path, "r") : NULL;
    ini->lines = g_malloc0((gsize)INI_LINES * 1024);
    ini->n = 0;
    if (!f) return;
    while (ini->n < INI_LINES && fgets(ini->lines[ini->n], 1024, f)) {
        ini->lines[ini->n][strcspn(ini->lines[ini->n], "\r\n")] = 0;
        ini->n++;
    }
    fclose(f);
}
static void ini_free(Ini *ini) { g_free(ini->lines); ini->lines = NULL; ini->n = 0; }
/* The value of a "key = value  # comment" line, or NULL if the line is not that key's. */
static const char *ini_line_value(const char *line, const char *key, char *out, size_t n) {
    size_t k = strlen(key);
    const char *p = line + strspn(line, " \t");
    if (strncmp(p, key, k)) return NULL;
    p += k; p += strspn(p, " \t");
    if (*p != '=') return NULL;
    p++; p += strspn(p, " \t");
    snprintf(out, n, "%s", p);
    out[strcspn(out, "#")] = 0;
    for (size_t len = strlen(out); len && (out[len - 1] == ' ' || out[len - 1] == '\t'); ) out[--len] = 0;
    return out;
}
static int ini_get(Ini *ini, const char *key, char *out, size_t n) {       /* the last one wins, as in the engine */
    int found = 0;
    char v[1024];
    for (int i = 0; i < ini->n; i++)
        if (ini_line_value(ini->lines[i], key, v, sizeof v)) { snprintf(out, n, "%s", v); found = 1; }
    return found;
}
static int ini_has(Ini *ini, const char *key) { char v[8]; return ini_get(ini, key, v, sizeof v); }
static int ini_flag(Ini *ini, const char *key, int fallback) {
    char v[1024];
    if (!ini_get(ini, key, v, sizeof v)) return fallback;
    return atoi(v) != 0 || !g_ascii_strcasecmp(v, "yes") || !g_ascii_strcasecmp(v, "true") || !g_ascii_strcasecmp(v, "on");
}
static void ini_set(Ini *ini, const char *key, const char *value) {
    char v[1024];
    int at = -1, n = 0;
    for (int i = 0; i < ini->n; i++) {
        if (ini_line_value(ini->lines[i], key, v, sizeof v)) {
            if (at >= 0) continue;                              /* a second line for the key: drop it */
            at = n;
        }
        if (n != i) memcpy(ini->lines[n], ini->lines[i], sizeof ini->lines[0]);
        n++;
    }
    ini->n = n;
    if (at < 0 && ini->n < INI_LINES) at = ini->n++;
    if (at >= 0) snprintf(ini->lines[at], sizeof ini->lines[0], "%s=%s", key, value);
}
static int ini_write(Ini *ini, const char *path) {
    char tmp[PATH_MAX + 32], dir[PATH_MAX];
    FILE *f;
    g_strlcpy(dir, path, sizeof dir);
    *strrchr(dir, '/') = 0;
    g_mkdir_with_parents(dir, 0755);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    if (!(f = fopen(tmp, "w"))) return 0;
    for (int i = 0; i < ini->n; i++) fprintf(f, "%s\n", ini->lines[i]);
    if (fclose(f) != 0) return 0;
    return rename(tmp, path) == 0;
}

/* A shared setting: the game's own line wins, then settings.ini, then (before
 * settings.ini exists) the old madeline.ini of a v01 player. */
static int shared_get(Ini *game, Ini *global, Ini *seed, const char *key, char *out, size_t n) {
    if (ini_get(game, key, out, n)) return 1;
    if (ini_get(global, key, out, n)) return 1;
    return seed && ini_get(seed, key, out, n);
}
static int shared_flag(Ini *game, Ini *global, Ini *seed, const char *key, int fallback) {
    char v[1024];
    if (!shared_get(game, global, seed, key, v, sizeof v)) return fallback;
    return atoi(v) != 0 || !g_ascii_strcasecmp(v, "yes") || !g_ascii_strcasecmp(v, "true") || !g_ascii_strcasecmp(v, "on");
}
static void load_seed(int i, Ini *seed, int *ok) {
    char path[PATH_MAX + 16];
    *ok = 0;
    if (!g_games[i].legacy_linux[0] || (g_override && *g_override)) return;
    if (file_exists(g_global_ini)) return;
    base_dir(path, sizeof path, g_games[i].legacy_linux);
    g_strlcat(path, "/madeline.ini", sizeof path);
    if (file_exists(path)) { ini_load(seed, path); *ok = 1; }
}

/* ---- the window's state ------------------------------------------------- */

static GtkWindow *g_win;
static GtkWidget *g_library, *g_badges[MAX_GAMES];
static GtkWidget *g_game_title, *g_game_subtitle, *g_disc_status, *g_disc_path, *g_choose, *g_engine_status,
                 *g_engine_hint, *g_build, *g_skip, *g_name, *g_full, *g_pad, *g_ptr, *g_smooth, *g_xbr, *g_scale,
                 *g_bars, *g_saves, *g_open, *g_sf_status, *g_sf_reset, *g_status, *g_play;
static char g_soundfont[PATH_MAX];
static char g_footer[PATH_MAX + 256];
static char g_snapshot[PATH_MAX];

static int checked(GtkWidget *w) { return gtk_check_button_get_active(GTK_CHECK_BUTTON(w)); }
static void check(GtkWidget *w, int on) { gtk_check_button_set_active(GTK_CHECK_BUTTON(w), on ? 1 : 0); }
static int selected(GtkWidget *w) { guint s = gtk_drop_down_get_selected(GTK_DROP_DOWN(w)); return s == GTK_INVALID_LIST_POSITION ? 0 : (int)s; }
static void say(const char *text) { g_strlcpy(g_footer, text, sizeof g_footer); }
static Game *game_now(void) { return &g_games[g_selected]; }

static void load_settings(int first);
static void load_saves(void);
static void update(void);
static void check_engine(int i, int then_build);
static void select_game(int i);
static void use_folder(const char *path);
static void use_image(const char *path);
static void open_saves(GtkButton *b, gpointer u);

static void save_settings(void) {
    if (g_loading) return;
    Ini game, global;
    int i = g_selected;
    ini_load(&game, g_game_ini[i]);
    ini_load(&global, g_global_ini);
    ini_set(&game, "cd", g_discs[i]);
    if (game_has(i, "skip_intro")) ini_set(&game, "skip_intro", checked(g_skip) ? "1" : "0");
    if (game_has(i, "remember_name")) ini_set(&game, "remember_name", checked(g_name) ? "1" : "0");
    struct { const char *key, *value; } shared[] = {
        { "fullscreen", checked(g_full) ? "1" : "0" },
        { "smooth", checked(g_smooth) ? "1" : "0" },
        { "upscale", checked(g_xbr) ? "xbr" : "off" },
        { "gamepad", checked(g_pad) ? "1" : "0" },
        { "pointer", checked(g_ptr) ? "game" : "plain" },
        { "scale", SCALE_KEYS[selected(g_scale)] },
        { "bars", selected(g_bars) == 1 ? "black" : "blur" },
        { "soundfont", g_soundfont },
    };
    for (size_t k = 0; k < G_N_ELEMENTS(shared); k++) {
        int over = ini_has(&game, shared[k].key);   /* a game line would beat settings.ini in the engine */
        ini_set(&global, shared[k].key, shared[k].value);
        if (over) ini_set(&game, shared[k].key, shared[k].value);
    }
    if (!ini_write(&game, g_game_ini[i]) || !ini_write(&global, g_global_ini)) say("Could not save the settings.");
    ini_free(&game);
    ini_free(&global);
}
static void load_settings(int first) {
    Ini game, global, seed;
    int seed_ok = 0;
    char v[1024];
    int i = g_selected;
    g_loading = 1;
    ini_load(&game, g_game_ini[i]);
    ini_load(&global, g_global_ini);
    load_seed(i, &seed, &seed_ok);
    check(g_full, shared_flag(&game, &global, seed_ok ? &seed : NULL, "fullscreen", 0));
    check(g_smooth, shared_flag(&game, &global, seed_ok ? &seed : NULL, "smooth", 1));
    check(g_xbr, shared_get(&game, &global, seed_ok ? &seed : NULL, "upscale", v, sizeof v) && !strcmp(v, "xbr"));
    check(g_pad, shared_flag(&game, &global, seed_ok ? &seed : NULL, "gamepad", 1));
    check(g_ptr, shared_get(&game, &global, seed_ok ? &seed : NULL, "pointer", v, sizeof v) && !strcmp(v, "game"));
    check(g_skip, ini_flag(&game, "skip_intro", 0));
    check(g_name, ini_flag(&game, "remember_name", 1));
    guint s = 0;
    if (shared_get(&game, &global, seed_ok ? &seed : NULL, "scale", v, sizeof v))
        for (guint k = 0; SCALE_KEYS[k]; k++) if (!strcmp(v, SCALE_KEYS[k])) s = k;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(g_scale), s);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(g_bars),
        shared_get(&game, &global, seed_ok ? &seed : NULL, "bars", v, sizeof v) && !strcmp(v, "black") ? 1 : 0);
    g_soundfont[0] = 0;
    if (shared_get(&game, &global, seed_ok ? &seed : NULL, "soundfont", v, sizeof v)) g_strlcpy(g_soundfont, v, sizeof g_soundfont);
    gtk_widget_set_visible(g_skip, game_has(i, "skip_intro"));
    gtk_widget_set_visible(g_name, game_has(i, "remember_name"));
    if (first) gtk_label_set_text(GTK_LABEL(g_game_title), g_games[i].title);
    if (first) {
        char line[256];
        snprintf(line, sizeof line, "%d · %s", g_games[i].year, g_games[i].subtitle[0] ? g_games[i].subtitle : g_games[i].title);
        gtk_label_set_text(GTK_LABEL(g_game_subtitle), line);
    }
    ini_free(&game);
    ini_free(&global);
    if (seed_ok) ini_free(&seed);
    g_loading = 0;
}

/* ---- the saved games ---------------------------------------------------- */

typedef struct { char name[64]; gint64 when; } Save;
static int newer_first(const void *a, const void *b) {
    gint64 x = ((const Save *)a)->when, y = ((const Save *)b)->when;
    return x < y ? 1 : x > y ? -1 : 0;
}
static GtkWidget *label_with(const char *text, const char *css, float xalign);

/* European Adventures: a name in the first 15 bytes; a non-zero word at 0xF0
 * marks a file the game discards (docs/NOTES.md). */
static int euro_saves(Save *saves, int max) {
    int n = 0;
    for (int slot = 0; slot < 10 && n < max; slot++) {
        char path[PATH_MAX + 64];
        unsigned char head[0xF2];
        GStatBuf st;
        FILE *f;
        snprintf(path, sizeof path, "%s/CWONDERS/MADEURO/%d.sav", g_game_dir[g_selected], slot);
        if (!(f = fopen(path, "rb"))) continue;
        if (fread(head, 1, sizeof head, f) == sizeof head && !head[0xF0] && !head[0xF1] && head[0] && g_stat(path, &st) == 0) {
            char raw[16];
            memcpy(raw, head, 15); raw[15] = 0;
            char *utf8 = g_convert(raw, -1, "UTF-8", "CP1252", NULL, NULL, NULL);
            g_strlcpy(saves[n].name, utf8 ? utf8 : raw, sizeof saves[n].name);
            g_free(utf8);
            saves[n].when = st.st_mtime;
            n++;
        }
        fclose(f);
    }
    return n;
}
/* The Puppet Show: five slots. A slot with the disc's blank state block still
 * is an untouched seed, not a save (docs/NOTES-MATE.md). */
static int mate_saves(Save *saves, int max) {
    int n = 0;
    for (int slot = 1; slot <= 5 && n < max; slot++) {
        char rel[64], path[PATH_MAX], seedpath[PATH_MAX];
        unsigned char state[0x5BB], blank[0x5BB];
        GStatBuf st;
        FILE *f;
        snprintf(rel, sizeof rel, "MATE/MAD320/MAD%02d.SAV", slot);
        if (!find_relative(g_game_dir[g_selected], rel, path, sizeof path) || g_stat(path, &st) != 0 || st.st_size != 634701) continue;
        if (!(f = fopen(path, "rb"))) continue;
        size_t got = fread(state, 1, sizeof state, f);
        fclose(f);
        if (got != sizeof state) continue;
        if (g_discs[g_selected][0] && find_relative(g_discs[g_selected], rel, seedpath, sizeof seedpath)
            && (f = fopen(seedpath, "rb"))) {
            size_t seed_got = fread(blank, 1, sizeof blank, f);
            fclose(f);
            if (seed_got == sizeof blank && !memcmp(state, blank, sizeof state)) continue;
        } else {
            int nonzero = 0;
            for (size_t k = 0; k < sizeof state; k++) if (state[k]) nonzero++;
            if (nonzero <= 64) continue;
        }
        snprintf(saves[n].name, sizeof saves[n].name, "Slot %d", slot);
        saves[n].when = st.st_mtime;
        n++;
    }
    return n;
}
static void load_saves(void) {
    Save saves[10];
    int n = !strcmp(game_now()->save_format, "mate_sav5") ? mate_saves(saves, 10) : euro_saves(saves, 10);
    qsort(saves, n, sizeof saves[0], newer_first);
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(g_saves))) gtk_list_box_remove(GTK_LIST_BOX(g_saves), child);
    if (!n) {
        gtk_list_box_append(GTK_LIST_BOX(g_saves),
            label_with(!strcmp(game_now()->save_format, "mate_sav5")
                       ? "None yet. The Puppet Show saves a slot when you exit from the theatre."
                       : "None yet. In the game, MENU then QUIT saves.", "hint", 0));
        return;
    }
    for (int i = 0; i < n; i++) {
        GDateTime *dt = g_date_time_new_from_unix_local(saves[i].when);
        char *when = g_date_time_format(dt, "%A %e %B %Y, %H:%M");
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        GtkWidget *name = label_with(saves[i].name, "save-name", 0);
        gtk_widget_set_hexpand(name, TRUE);
        gtk_box_append(GTK_BOX(row), name);
        gtk_box_append(GTK_BOX(row), label_with(when, "hint", 1));
        gtk_list_box_append(GTK_LIST_BOX(g_saves), row);
        g_free(when);
        g_date_time_unref(dt);
    }
}

/* ---- what the window shows ---------------------------------------------- */

static const char *soundfont_in_use(void) {
    if (g_soundfont[0]) return readable(g_soundfont) ? g_soundfont : "";
    for (size_t i = 0; i < MADELINE_SOUNDFONT_COUNT; i++)
        if (readable(madeline_soundfont_paths[i])) return madeline_soundfont_paths[i];
    return "";
}
static void tone(GtkWidget *w, const char *css) {
    gtk_widget_remove_css_class(w, "ok");
    gtk_widget_remove_css_class(w, "warn");
    if (css) gtk_widget_add_css_class(w, css);
}
static GameBadgeState badge_for(int i) {
    if (!disc_valid(i)) return BADGE_ADD;
    if (g_engine_ok[i] > 0) return BADGE_READY;
    if (g_engine_ok[i] == 0) return BADGE_BUILD;
    return BADGE_CHECKING;
}
static void set_badge(int i) {
    GameBadgeState b = badge_for(i);
    GtkWidget *label = g_badges[i];
    if (!label) return;
    gtk_label_set_text(GTK_LABEL(label), b == BADGE_READY ? "Ready" : b == BADGE_BUILD ? "Build" : b == BADGE_ADD ? "Add disc" : "Checking");
    gtk_widget_remove_css_class(label, "badge-ready");
    gtk_widget_remove_css_class(label, "badge-build");
    gtk_widget_remove_css_class(label, "badge-add");
    gtk_widget_add_css_class(label, b == BADGE_READY ? "badge-ready" : b == BADGE_BUILD ? "badge-build" : "badge-add");
}
static int can_build(void) { return (g_root[0] || g_kit[0]) && disc_valid(g_selected) && !g_busy && !g_building && !g_playing; }
static int can_play(void) {
    char engine[PATH_MAX];
    return disc_valid(g_selected) && g_engine_ok[g_selected] == 1 && !g_busy && !g_building && !g_playing && engine_path(g_selected, engine, sizeof engine);
}

static void update(void) {
    int i = g_selected, valid = disc_valid(i);
    gtk_label_set_text(GTK_LABEL(g_disc_status), g_busy ? "Unpacking the disc image…" : valid ? "✓  Disc found" : "No disc chosen yet");
    tone(g_disc_status, valid && !g_busy ? "ok" : NULL);
    const char *home = g_get_home_dir();
    size_t hl = strlen(home);
    char shown[PATH_MAX + 2];
    if (hl > 1 && !strncmp(g_discs[i], home, hl) && g_discs[i][hl] == '/') snprintf(shown, sizeof shown, "~%s", g_discs[i] + hl);
    else g_strlcpy(shown, g_discs[i], sizeof shown);
    gtk_label_set_text(GTK_LABEL(g_disc_path), g_discs[i][0] ? shown
        : g_kit[0] ? "Choose your own disc image (.iso, or the .zip it came in) or a folder with the disc's files."
                   : "Choose your own disc image (.iso) or a folder with the disc's files.");
    gtk_label_set_text(GTK_LABEL(g_engine_status), g_building ? "Recompiling the game from your disc…"
                       : g_engine_ok[i] == 1 ? "✓  Engine built for this disc"
                       : g_engine_ok[i] == 0 ? "This disc needs its engine built" : "Checking the engine…");
    tone(g_engine_status, g_building ? NULL : g_engine_ok[i] == 1 ? "ok" : g_engine_ok[i] == 0 ? "warn" : NULL);
    gtk_widget_set_visible(g_engine_status, valid);
    gtk_widget_set_visible(g_engine_hint, valid);
    gtk_widget_set_visible(g_build, valid && g_engine_ok[i] == 0 && !g_building);
    gtk_widget_set_sensitive(g_build, can_build());
    gtk_widget_set_sensitive(g_choose, !g_busy && !g_building && !g_playing);
    gtk_widget_set_sensitive(g_play, can_play());
    gtk_button_set_label(GTK_BUTTON(g_play), g_playing ? "Playing" : "▶  Play");

    const char *sf = soundfont_in_use();
    char text[PATH_MAX + 64];
    if (g_soundfont[0] && !sf[0]) snprintf(text, sizeof text, "%s cannot be read: the music will be silent.", g_soundfont);
    else if (g_soundfont[0]) snprintf(text, sizeof text, "✓  %s", sf);
    else if (sf[0]) snprintf(text, sizeof text, "✓  The system's: %s", sf);
    else snprintf(text, sizeof text, "No SoundFont found: the music will be silent. Install soundfont-fluid (Arch) or fluid-soundfont-gm (Debian, Ubuntu), or choose a .sf2 file.");
    gtk_label_set_text(GTK_LABEL(g_sf_status), text);
    tone(g_sf_status, sf[0] ? "ok" : "warn");
    gtk_widget_set_visible(g_sf_reset, g_soundfont[0] != 0);

    gtk_label_set_text(GTK_LABEL(g_status), g_footer[0] ? g_footer : KEYS_HINT);
    for (int k = 0; k < g_ngames; k++) set_badge(k);
}

/* ---- other programs: the engine, the build, the unpacking ---------------- */

typedef void (*done_fn)(int code, gpointer data);
typedef struct { done_fn fn; gpointer data; } Completion;

static void job_done(GObject *src, GAsyncResult *res, gpointer p) {
    GSubprocess *sub = G_SUBPROCESS(src);
    Completion *c = p;
    int code = -1;
    if (g_subprocess_wait_finish(sub, res, NULL))
        code = g_subprocess_get_if_exited(sub) ? g_subprocess_get_exit_status(sub) : 128 + g_subprocess_get_term_sig(sub);
    c->fn(code, c->data);
    g_free(c);
    g_object_unref(sub);
}
/* Run a program, its output into `log` (or nowhere), and call `fn` with its exit
 * code (-1: it would not start). An engine is given the AppImage's libraries
 * and, with MADELINE_SAVE_DIR set, this game's folder and the shared ini. */
static void start_job(const char *const *argv, const char *cwd, const char *log, int save_game, done_fn fn, gpointer data) {
    GSubprocessLauncher *l = g_subprocess_launcher_new(log ? G_SUBPROCESS_FLAGS_STDERR_MERGE
                                                           : G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    GError *err = NULL;
    Completion *c = g_new0(Completion, 1);
    c->fn = fn;
    c->data = data;
    if (log) g_subprocess_launcher_set_stdout_file_path(l, log);
    if (cwd) g_subprocess_launcher_set_cwd(l, cwd);
    g_subprocess_launcher_setenv(l, "SDL_APP_ID", APP_ID, TRUE);
    g_subprocess_launcher_setenv(l, "SDL_VIDEO_WAYLAND_WMCLASS", APP_ID, TRUE);
    g_subprocess_launcher_setenv(l, "SDL_VIDEO_X11_WMCLASS", APP_ID, TRUE);
    const char *libs = getenv("MADELINE_ENGINE_LIBS");
    if (libs && *libs && save_game >= 0) g_subprocess_launcher_setenv(l, "LD_LIBRARY_PATH", libs, TRUE);
    if (g_override && *g_override && save_game >= 0) {
        g_subprocess_launcher_setenv(l, "MADELINE_SAVE_DIR", g_game_dir[save_game], TRUE);
        g_subprocess_launcher_setenv(l, "MADELINE_GLOBAL_INI", g_global_ini, TRUE);
    }
    GSubprocess *p = g_subprocess_launcher_spawnv(l, argv, &err);
    g_object_unref(l);
    if (!p) {
        g_clear_error(&err);
        fn(-1, data);
        g_free(c);
        return;
    }
    g_subprocess_wait_async(p, NULL, job_done, c);
}

static void kit_argv(const char *argv[9], const char *cmd, const char *game, const char *a, const char *b) {
    argv[0] = g_kit_python;
    argv[1] = "-IB";
    argv[2] = g_kit_tool;
    argv[3] = cmd;
    if (game) { argv[4] = "--game"; argv[5] = game; argv[6] = a; argv[7] = b; argv[8] = NULL; }
    else { argv[4] = a; argv[5] = b; argv[6] = NULL; }
}

static void build_log(int i, char *out, size_t n) {
    if (g_kit[0]) snprintf(out, n, "%s/engine-build.log", g_game_dir[i]);
    else snprintf(out, n, "%s/build/launcher-build.log", g_root);
}
static void built(int code, gpointer data) {
    int i = GPOINTER_TO_INT(data) - 1;
    g_building = 0;
    if (i < 0 || i >= g_ngames) return;
    if (code == 0) {
        say("Engine built for this disc.");
        check_engine(i, 0);
    } else {
        char log[PATH_MAX + 64];
        g_engine_ok[i] = 0;
        build_log(i, log, sizeof log);
        snprintf(g_footer, sizeof g_footer, "The build failed. See %s", log);
        update();
    }
}
/* The engine is the game's own code, lifted from one particular EXE: a disc
 * with a different build needs its own. `make engine-into-app` or the kit
 * lifts this disc's, compiles it and puts it beside the launcher (or in the
 * game's folder in a release). */
static void build_engine(int i) {
    char engine_dir[PATH_MAX], log[PATH_MAX + 64];
    build_log(i, log, sizeof log);
    g_building = 1;
    update();
    if (g_kit[0]) {
        const char *argv[9];
        snprintf(engine_dir, sizeof engine_dir, "%s/engine", g_game_dir[i]);
        kit_argv(argv, "build", g_games[i].id, g_discs[i], engine_dir);
        g_mkdir_with_parents(g_game_dir[i], 0755);
        snprintf(g_footer, sizeof g_footer, "Recompiling %s from your disc… (one to three minutes the first time)", g_games[i].title);
        update();
        start_job(argv, NULL, log, 0, built, GINT_TO_POINTER(i + 1));
        return;
    }
    if (!g_root[0]) {
        g_building = 0;
        say("This disc needs its own engine, and this program does not know where its source is. Run: make app CD=<disc folder>");
        update();
        return;
    }
    char cd[PATH_MAX + 8];
    snprintf(cd, sizeof cd, "CD=%s", g_discs[i]);
    const char *argv[] = { "make", "-C", g_root, "engine-into-app", g_games[i].id[0] && !strcmp(g_games[i].id, "puppet-show") ? "GAME=mate" : "GAME=euro", cd, NULL };
    snprintf(g_footer, sizeof g_footer, "Recompiling %s from your disc… (about a minute)", g_games[i].title);
    update();
    start_job(argv, NULL, log, 0, built, GINT_TO_POINTER(i + 1));
}
static void engine_checked(int code, gpointer data) {
    int i = GPOINTER_TO_INT(data) - 1;
    if (i < 0 || i >= g_ngames) return;
    g_engine_ok[i] = code == 0;
    update();
    if (!g_engine_ok[i] && g_then_build == i + 1) build_engine(i);
    if (g_then_build == i + 1) g_then_build = 0;
}
/* Ask the engine whether it was built for this disc (`--check`: 0 yes, 3 no);
 * with a kit, the kit, which also knows whether this version built it. */
static void check_engine(int i, int then_build) {
    if (then_build) g_then_build = i + 1;
    if (!disc_valid(i)) { g_engine_ok[i] = -1; update(); return; }
    g_engine_ok[i] = -1;
    if (g_kit[0]) {
        const char *argv[9];
        char engine_dir[PATH_MAX];
        snprintf(engine_dir, sizeof engine_dir, "%s/engine", g_game_dir[i]);
        kit_argv(argv, "check", g_games[i].id, g_discs[i], engine_dir);
        update();
        start_job(argv, NULL, NULL, i, engine_checked, GINT_TO_POINTER(i + 1));
        return;
    }
    char engine[PATH_MAX];
    if (!engine_path(i, engine, sizeof engine)) {
        g_engine_ok[i] = 0;
        update();
        if (then_build) build_engine(i);
        return;
    }
    const char *argv[] = { engine, "--check", g_discs[i], NULL };
    update();
    start_job(argv, NULL, NULL, i, engine_checked, GINT_TO_POINTER(i + 1));
}

static void played(int code, gpointer u) {
    (void)u;
    g_playing = 0;
    load_settings(0);
    load_saves();
    if (code == 0) say("");
    else snprintf(g_footer, sizeof g_footer, "The game stopped unexpectedly (code %d). See %s/last-run.log", code, g_game_dir[g_selected]);
    update();
}
static void play(void) {
    char log[PATH_MAX + 32], engine[PATH_MAX];
    if (!can_play() || !engine_path(g_selected, engine, sizeof engine)) return;
    snprintf(log, sizeof log, "%s/last-run.log", g_game_dir[g_selected]);
    const char *argv[] = { engine, g_discs[g_selected], NULL };
    g_playing = 1;
    say("Playing…");
    update();
    start_job(argv, g_discs[g_selected], log, g_selected, played, NULL);
}

/* ---- choosing and unpacking --------------------------------------------- */

static int detect_folder(const char *dir) {
    for (int i = 0; i < g_ngames; i++) if (find_relative(dir, g_games[i].exe, NULL, 0)) return i;
    return -1;
}
static int choose_target(const int *ids, int n) {
    for (int k = 0; k < n; k++) if (ids[k] == g_selected) return g_selected;
    for (int k = 0; k < n; k++) if (ids[k] >= 0 && ids[k] < g_ngames) return ids[k];
    return -1;
}
/* Which catalog games an image or folder holds. In a release the kit reads the
 * ISO; a checkout asks bsdtar (or 7z) for the names in it. */
static int detect_image(const char *path, int *ids, int max) {
    gchar *out = NULL, *err = NULL;
    gint status = 0;
    int n = 0;
    if (g_kit[0]) {
        const char *argv[] = { g_kit_python, "-IB", g_kit_tool, "identify", "--json", path, NULL };
        if (!g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &out, &err, &status, NULL)) return 0;
        const char *p = out ? strstr(out, "\"games\"") : NULL;
        if (p && (p = strchr(p, '['))) {
            p++;
            while (*p && n < max) {
                char id[64];
                p = skip_ws(p);
                if (*p == ']') break;
                if (*p == ',') { p++; continue; }
                if (*p != '"') break;
                p = json_string(p, id, sizeof id);
                for (int i = 0; i < g_ngames; i++) if (!strcmp(id, g_games[i].id)) ids[n++] = i;
            }
        }
        g_free(out); g_free(err);
        return n;
    }
    const char *argv[] = { "sh", "-c",
        "if command -v bsdtar >/dev/null 2>&1; then exec bsdtar -tf \"$1\"; "
        "elif command -v 7z >/dev/null 2>&1; then exec 7z l -ba \"$1\"; else exit 2; fi", "sh", path, NULL };
    if (!g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &out, &err, &status, NULL)) return 0;
    g_free(err);
    if (status == 0 && out) {
        char **lines = g_strsplit(out, "\n", -1);
        for (int i = 0; i < g_ngames; i++) {
            for (int k = 0; lines[k]; k++) {
                char *line = g_strstrip(lines[k]);
                size_t ll = strlen(line), el = strlen(g_games[i].exe);
                if (ll >= el && !g_ascii_strcasecmp(line + ll - el, g_games[i].exe)) { ids[n++] = i; break; }
            }
        }
        g_strfreev(lines);
    }
    g_free(out);
    return n;
}
static void set_disc(int i, const char *path) {
    g_strlcpy(g_discs[i], path, sizeof g_discs[i]);
    if (i != g_selected) select_game(i);
    save_settings();
    check_engine(i, 1);
    update();
}
static void use_folder(const char *path) {
    int ids[MAX_GAMES], n = 0;
    for (int i = 0; i < g_ngames; i++) if (find_relative(path, g_games[i].exe, NULL, 0)) ids[n++] = i;
    int target = choose_target(ids, n);
    if (target < 0) { say("That folder is not a disc this launcher knows."); update(); return; }
    set_disc(target, path);
    say(n > 1 ? "Disc folder set. (This folder holds more than one of the games.)" : "Disc folder set.");
}

static void unpacked(int code, gpointer data) {
    int target = GPOINTER_TO_INT(data) - 1;
    char dest[PATH_MAX];
    if (target < 0 || target >= g_ngames) { g_busy = 0; update(); return; }
    g_busy = 0;
    snprintf(dest, sizeof dest, "%s/disc", g_game_dir[target]);
    if (code != 0) {
        say(code == (g_kit[0] ? 65 : 3) ? "That image is not a disc this launcher knows."
            : g_kit[0] ? "Could not unpack that disc image. Is it a .iso, or a .zip with one inside?"
                       : "Could not unpack that disc image. It needs 7-Zip (7z) or bsdtar installed.");
        update();
        return;
    }
    /* Prefer the game whose disc this is: a compilation holds both, and the
     * one the player chose must not be swapped for the first in the catalog. */
    int found = find_relative(dest, g_games[target].exe, NULL, 0) ? target : detect_folder(dest);
    if (found >= 0) target = found;
    set_disc(target, dest);
    say("Disc unpacked.");
}
static void use_image(const char *path) {
    int ids[MAX_GAMES], n = detect_image(path, ids, MAX_GAMES);
    int target = choose_target(ids, n);
    char dest[PATH_MAX];
    if (target < 0) {
        if (n > 0 || g_kit[0]) { say("That image is not a disc this launcher knows."); update(); return; }
        target = g_selected;                        /* a checkout with no lister: try the chosen game */
    }
    snprintf(dest, sizeof dest, "%s/disc", g_game_dir[target]);
    g_busy = 1;
    say("Unpacking the disc image…");
    update();
    if (g_kit[0]) {
        const char *argv[] = { g_kit_python, "-IB", g_kit_tool, "extract", "--game", g_games[target].id, "--replace", path, dest, NULL };
        g_mkdir_with_parents(g_game_dir[target], 0755);
        start_job(argv, NULL, NULL, 0, unpacked, GINT_TO_POINTER(target + 1));
        return;
    }
    g_mkdir_with_parents(dest, 0755);
    const char *argv[] = { "sh", "-c",
        "command -v bsdtar >/dev/null || command -v 7z >/dev/null || exit 2; "
        "command -v bsdtar >/dev/null && bsdtar -xf \"$1\" -C \"$2\" 2>/dev/null; "
        "[ -f \"$2/MADEURO.EXE\" ] || [ -f \"$2/MATE/MATE.EXE\" ] || { command -v 7z >/dev/null && 7z x -y -o\"$2\" \"$1\" >/dev/null 2>&1; }; "
        "chmod -R u+rwX \"$2\"; [ -f \"$2/MADEURO.EXE\" ] || [ -f \"$2/MATE/MATE.EXE\" ] || exit 3",
        "sh", path, dest, NULL };
    start_job(argv, NULL, NULL, 0, unpacked, GINT_TO_POINTER(target + 1));
}

/* ---- choosing files ----------------------------------------------------- */

static GListModel *filters(const char *name, const char *const *patterns) {
    GListStore *list = g_list_store_new(GTK_TYPE_FILE_FILTER);
    GtkFileFilter *f = gtk_file_filter_new(), *all = gtk_file_filter_new();
    gtk_file_filter_set_name(f, name);
    for (int i = 0; patterns[i]; i++) gtk_file_filter_add_pattern(f, patterns[i]);
    gtk_file_filter_set_name(all, "All files");
    gtk_file_filter_add_pattern(all, "*");
    g_list_store_append(list, f);
    g_list_store_append(list, all);
    g_object_unref(f); g_object_unref(all);
    return G_LIST_MODEL(list);
}
static char *chosen_path(GObject *dialog, GAsyncResult *res, int folder) {
    GFile *f = folder ? gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(dialog), res, NULL)
                      : gtk_file_dialog_open_finish(GTK_FILE_DIALOG(dialog), res, NULL);
    char *path = f ? g_file_get_path(f) : NULL;
    if (f) g_object_unref(f);
    return path;
}
static void image_chosen(GObject *d, GAsyncResult *r, gpointer u) { (void)u; char *p = chosen_path(d, r, 0); if (p) use_image(p); g_free(p); }
static void folder_chosen(GObject *d, GAsyncResult *r, gpointer u) { (void)u; char *p = chosen_path(d, r, 1); if (p) use_folder(p); g_free(p); }
static void soundfont_chosen(GObject *d, GAsyncResult *r, gpointer u) {
    (void)u;
    char *p = chosen_path(d, r, 0);
    if (p) { g_strlcpy(g_soundfont, p, sizeof g_soundfont); save_settings(); say("The music will be played with that SoundFont."); update(); }
    g_free(p);
}
static void choose_image(GSimpleAction *a, GVariant *v, gpointer u) {
    (void)a; (void)v; (void)u;
    static const char *const iso_zip[] = { "*.iso", "*.ISO", "*.zip", "*.ZIP", NULL };
    GtkFileDialog *d = gtk_file_dialog_new();
    GListModel *f = filters("Disc images (.iso, .zip)", iso_zip);
    gtk_file_dialog_set_title(d, "Add a disc image");
    gtk_file_dialog_set_filters(d, f);
    gtk_file_dialog_open(d, g_win, NULL, image_chosen, NULL);
    g_object_unref(f); g_object_unref(d);
}
static void choose_folder(GSimpleAction *a, GVariant *v, gpointer u) {
    (void)a; (void)v; (void)u;
    GtkFileDialog *d = gtk_file_dialog_new();
    gtk_file_dialog_set_title(d, "Add a folder that holds a disc's files");
    gtk_file_dialog_select_folder(d, g_win, NULL, folder_chosen, NULL);
    g_object_unref(d);
}
static void choose_soundfont(GtkButton *b, gpointer u) {
    (void)b; (void)u;
    static const char *const sf[] = { "*.sf2", "*.SF2", "*.sf3", "*.SF3", NULL };
    GtkFileDialog *d = gtk_file_dialog_new();
    GListModel *f = filters("SoundFonts (.sf2, .sf3)", sf);
    gtk_file_dialog_set_title(d, "Choose a General MIDI SoundFont for the music");
    gtk_file_dialog_set_filters(d, f);
    gtk_file_dialog_open(d, g_win, NULL, soundfont_chosen, NULL);
    g_object_unref(f); g_object_unref(d);
}
static void system_soundfont(GtkButton *b, gpointer u) {
    (void)b; (void)u;
    g_soundfont[0] = 0;
    save_settings();
    say("");
    update();
}
static void open_saves(GtkButton *b, gpointer u) {
    (void)b; (void)u;
    char dir[PATH_MAX + 32];
    const char *rel = !strcmp(game_now()->save_format, "mate_sav5") ? "MATE/MAD320" : "CWONDERS/MADEURO";
    snprintf(dir, sizeof dir, "%s/%s", g_game_dir[g_selected], rel);
    if (!dir_exists(dir)) g_strlcpy(dir, g_game_dir[g_selected], sizeof dir);
    g_mkdir_with_parents(g_game_dir[g_selected], 0755);
    GFile *f = g_file_new_for_path(dir);
    GtkFileLauncher *l = gtk_file_launcher_new(f);
    gtk_file_launcher_launch(l, g_win, NULL, NULL, NULL);
    g_object_unref(l); g_object_unref(f);
}
static void on_play(GtkButton *b, gpointer u) { (void)b; (void)u; play(); }
static void on_build(GtkButton *b, gpointer u) { (void)b; (void)u; build_engine(g_selected); }
static void on_toggle(GtkCheckButton *b, gpointer u) { (void)b; (void)u; save_settings(); update(); }
static void on_select(GObject *o, GParamSpec *p, gpointer u) { (void)o; (void)p; (void)u; save_settings(); update(); }
static int row_game(GtkListBoxRow *row) {
    if (!row) return -1;
    gpointer p = g_object_get_data(G_OBJECT(row), "game");
    return p ? GPOINTER_TO_INT(p) - 1 : -1;
}
static void select_game(int i) {
    if (i < 0 || i >= g_ngames) return;
    g_selected = i;
    gtk_label_set_text(GTK_LABEL(g_game_title), g_games[i].title);
    char line[256];
    snprintf(line, sizeof line, "%d · %s", g_games[i].year, g_games[i].subtitle[0] ? g_games[i].subtitle : g_games[i].title);
    gtk_label_set_text(GTK_LABEL(g_game_subtitle), line);
    load_settings(1);
    load_saves();
    update();
}
static void on_library_selected(GtkListBox *box, GtkListBoxRow *row, gpointer u) {
    (void)box; (void)u;
    int i = row_game(row);
    if (g_selecting || i < 0 || i == g_selected) return;
    select_game(i);
    if (disc_valid(i) && g_engine_ok[i] < 0) check_engine(i, 0);
}

/* ---- drawing ------------------------------------------------------------ */

/* The hat of launcher/icon.svg (the same drawing as make_icon.swift): a
 * straw boater, a little tilted, with a dark band and two ribbon tails. */
static void ellipse(cairo_t *cr, double cx, double cy, double rx, double ry) {
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, rx, ry);
    cairo_arc(cr, 0, 0, 1, 0, 2 * G_PI);
    cairo_restore(cr);
}
static void rounded(cairo_t *cr, double x, double y, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
}
static void quad(cairo_t *cr, double x0, double y0, double cx, double cy, double x1, double y1) {
    cairo_move_to(cr, x0, y0);
    cairo_curve_to(cr, x0 + 2.0 / 3 * (cx - x0), y0 + 2.0 / 3 * (cy - y0), x1 + 2.0 / 3 * (cx - x1), y1 + 2.0 / 3 * (cy - y1), x1, y1);
}
static void draw_hat(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer u) {
    (void)area; (void)u;
    const double ink[] = { 0.10, 0.12, 0.22 }, straw[] = { 0.99, 0.82, 0.18 }, under[] = { 0.93, 0.66, 0.10 };
    double s = MIN(w / 680.0, h / 500.0);
    cairo_translate(cr, w / 2.0, h / 2.0);
    cairo_scale(cr, s, s);
    cairo_rotate(cr, -0.14);
    cairo_translate(cr, -512, -560);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_source_rgb(cr, ink[0], ink[1], ink[2]);
    cairo_set_line_width(cr, 40);
    quad(cr, 668, 560, 770, 610, 800, 742);
    quad(cr, 640, 575, 700, 660, 704, 782);
    cairo_stroke(cr);
    for (int front = 0; front < 2; front++) {
        cairo_save(cr);
        if (front) { cairo_rectangle(cr, 0, 588, 1024, 1024); cairo_clip(cr); }
        ellipse(cr, 512, 588, 316, 88);
        cairo_set_source_rgb(cr, straw[0], straw[1], straw[2]);
        cairo_fill_preserve(cr);
        cairo_save(cr);
        cairo_clip(cr);
        ellipse(cr, 512, 648, 316, 88);
        cairo_set_source_rgb(cr, under[0], under[1], under[2]);
        cairo_fill(cr);
        if (!front) { ellipse(cr, 512, 574, 306, 82); cairo_set_source_rgb(cr, straw[0], straw[1], straw[2]); cairo_fill(cr); }
        cairo_restore(cr);
        ellipse(cr, 512, 588, 316, 88);
        cairo_set_source_rgb(cr, ink[0], ink[1], ink[2]);
        cairo_set_line_width(cr, 22);
        cairo_stroke(cr);
        cairo_restore(cr);
        if (front) break;
        rounded(cr, 356, 336, 312, 250, 70);
        cairo_set_source_rgb(cr, straw[0], straw[1], straw[2]);
        cairo_fill_preserve(cr);
        cairo_save(cr);
        cairo_clip(cr);
        cairo_set_source_rgb(cr, ink[0], ink[1], ink[2]);
        cairo_rectangle(cr, 340, 498, 344, 60);
        cairo_fill(cr);
        ellipse(cr, 461, 387, 75, 35);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.28);
        cairo_fill(cr);
        cairo_restore(cr);
        rounded(cr, 356, 336, 312, 250, 70);
        cairo_set_source_rgb(cr, ink[0], ink[1], ink[2]);
        cairo_stroke(cr);
    }
}

static gboolean snapshot_when_settled(gpointer app) {
    static int ticks;
    int checking = 0;
    for (int i = 0; i < g_ngames; i++) if (disc_valid(i) && g_engine_ok[i] < 0) checking = 1;
    if (++ticks < 3 || g_busy || g_building || checking) return G_SOURCE_CONTINUE;
    GtkWidget *w = GTK_WIDGET(g_win);
    int W = gtk_widget_get_width(w), H = gtk_widget_get_height(w);
    GdkPaintable *paint = gtk_widget_paintable_new(w);
    GtkSnapshot *snap = gtk_snapshot_new();
    gdk_paintable_snapshot(paint, snap, W, H);
    GskRenderNode *node = gtk_snapshot_free_to_node(snap);
    if (node) {
        GdkTexture *t = gsk_renderer_render_texture(gtk_native_get_renderer(GTK_NATIVE(w)), node, &GRAPHENE_RECT_INIT(0, 0, W, H));
        if (!gdk_texture_save_to_png(t, g_snapshot)) fprintf(stderr, "launcher: could not write %s\n", g_snapshot);
        g_object_unref(t);
        gsk_render_node_unref(node);
    }
    g_object_unref(paint);
    g_application_quit(G_APPLICATION(app));
    return G_SOURCE_REMOVE;
}

/* ---- the window --------------------------------------------------------- */

static const char *CSS =
    ".header { background-image: linear-gradient(to bottom, #ffe685, #fff5cc); padding: 12px 24px 14px 20px; }\n"
    ".header .title { font-family: Georgia, 'DejaVu Serif', serif; font-size: 23px; font-weight: bold; color: #1a1f38; }\n"
    ".header .game { font-family: Georgia, 'DejaVu Serif', serif; font-size: 16px; font-weight: bold; color: #294d9e; }\n"
    ".header .tagline { color: #505464; }\n"
    ".sidebar { background: #f4f4f6; }\n"
    ".library { background: transparent; }\n"
    ".library row { padding: 5px 10px; border-radius: 7px; }\n"
    ".library row:selected { background: rgba(41,77,158,0.14); }\n"
    ".group { font-size: 10px; font-weight: bold; color: rgba(26,31,56,0.55); padding: 8px 14px 2px 14px; }\n"
    ".game-name { font-weight: 600; }\n"
    ".badge { font-size: 10px; font-weight: bold; padding: 1px 7px; border-radius: 9px; }\n"
    ".badge-ready { color: #2a9a4c; background: rgba(42,154,76,0.13); }\n"
    ".badge-build { color: #c87410; background: rgba(200,116,16,0.13); }\n"
    ".badge-add { color: rgba(26,31,56,0.55); background: rgba(26,31,56,0.08); }\n"
    ".section { font-weight: bold; margin-top: 6px; }\n"
    ".hint { opacity: 0.65; }\n"
    ".ok { color: #2a9a4c; }\n"
    ".warn { color: #c87410; }\n"
    ".save-name { font-weight: 600; }\n"
    "list.saves row { padding: 4px 10px; }\n"
    "button.play { background: #facc29; color: #1a1f38; font-size: 15px; font-weight: 600; border: 1px solid #1a1f38;"
    "  border-radius: 10px; padding: 6px 22px; box-shadow: none; }\n"
    "button.play:hover { background: #ffd84a; }\n"
    "button.play:active { background: #e8b814; }\n"
    "button.play:disabled { opacity: 0.45; }\n";

static GtkWidget *label_with(const char *text, const char *css, float xalign) {
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    if (css) gtk_widget_add_css_class(l, css);
    return l;
}
static GtkWidget *wrapping(GtkWidget *l) {
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 46);
    return l;
}
static GtkWidget *checkbox(GtkWidget *box, const char *text) {
    GtkWidget *c = gtk_check_button_new_with_label(text);
    gtk_box_append(GTK_BOX(box), c);
    g_signal_connect(c, "toggled", G_CALLBACK(on_toggle), NULL);
    return c;
}
static GtkWidget *vbox(int spacing) { return gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing); }
static GtkWidget *hbox(int spacing) { return gtk_box_new(GTK_ORIENTATION_HORIZONTAL, spacing); }
static GtkWidget *row_with_button(GtkWidget *left, GtkWidget *button) {
    GtkWidget *r = hbox(12);
    gtk_widget_set_hexpand(left, TRUE);
    gtk_widget_set_valign(button, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(r), left);
    gtk_box_append(GTK_BOX(r), button);
    return r;
}
static void on_add_image(GtkButton *b, gpointer u) { (void)b; (void)u; choose_image(NULL, NULL, NULL); }
static void on_add_folder(GtkButton *b, gpointer u) { (void)b; (void)u; choose_folder(NULL, NULL, NULL); }

static GtkWidget *sidebar(void) {
    GtkWidget *side = vbox(0), *heading = label_with("Library", "hint", 0), *scroll;
    gtk_widget_add_css_class(side, "sidebar");
    gtk_widget_set_size_request(side, 230, -1);
    gtk_widget_set_margin_start(heading, 16);
    gtk_widget_set_margin_end(heading, 16);
    gtk_widget_set_margin_top(heading, 14);
    gtk_widget_set_margin_bottom(heading, 4);
    gtk_box_append(GTK_BOX(side), heading);

    g_library = gtk_list_box_new();
    gtk_widget_add_css_class(g_library, "library");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_library), GTK_SELECTION_SINGLE);
    g_signal_connect(g_library, "row-selected", G_CALLBACK(on_library_selected), NULL);
    int last_group = 0;
    for (int i = 0; i < g_ngames; i++) {
        if (!last_group || strcmp(g_games[i].group, g_games[last_group - 1].group)) {
            GtkWidget *head = gtk_list_box_row_new();
            GtkWidget *label = label_with(g_games[i].group[0] ? g_games[i].group : "Games", "group", 0);
            gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(head), label);
            gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(head), FALSE);
            gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(head), FALSE);
            gtk_list_box_append(GTK_LIST_BOX(g_library), head);
            last_group = i + 1;
        }
        GtkWidget *row = gtk_list_box_row_new(), *box = hbox(6), *text = vbox(1);
        GtkWidget *name = label_with(g_games[i].title, "game-name", 0);
        gtk_label_set_wrap(GTK_LABEL(name), TRUE);
        gtk_label_set_wrap_mode(GTK_LABEL(name), PANGO_WRAP_WORD_CHAR);
        gtk_label_set_max_width_chars(GTK_LABEL(name), 16);
        char year[16];
        snprintf(year, sizeof year, "%d", g_games[i].year);
        gtk_box_append(GTK_BOX(text), name);
        gtk_box_append(GTK_BOX(text), label_with(year, "hint", 0));
        gtk_widget_set_hexpand(text, TRUE);
        g_badges[i] = label_with("", "badge", 0);
        gtk_box_append(GTK_BOX(box), text);
        gtk_box_append(GTK_BOX(box), g_badges[i]);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        g_object_set_data(G_OBJECT(row), "game", GINT_TO_POINTER(i + 1));
        gtk_list_box_append(GTK_LIST_BOX(g_library), row);
    }
    scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), g_library);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(side), scroll);

    GtkWidget *add = gtk_menu_button_new();
    GMenu *menu = g_menu_new();
    g_menu_append(menu, "Disc image (.iso or .zip)…", "app.add-image");
    g_menu_append(menu, "Folder with a disc's files…", "app.add-folder");
    gtk_menu_button_set_label(GTK_MENU_BUTTON(add), "Add Disc…");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(add), G_MENU_MODEL(menu));
    g_object_unref(menu);
    gtk_widget_set_margin_start(add, 10);
    gtk_widget_set_margin_end(add, 10);
    gtk_widget_set_margin_top(add, 8);
    gtk_widget_set_margin_bottom(add, 10);
    gtk_box_append(GTK_BOX(side), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(side), add);
    return side;
}

static GtkWidget *header(void) {
    GtkWidget *h = hbox(16), *hat = gtk_drawing_area_new(), *text = vbox(0);
    gtk_widget_add_css_class(h, "header");
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(hat), 72);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(hat), 60);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(hat), draw_hat, NULL, NULL);
    gtk_box_append(GTK_BOX(h), hat);
    gtk_box_append(GTK_BOX(text), label_with("The Little Girl in the Yellow Hat", "title", 0));
    g_game_title = label_with(g_ngames ? g_games[g_selected].title : "", "game", 0);
    g_game_subtitle = label_with("", "tagline", 0);
    gtk_box_append(GTK_BOX(text), g_game_title);
    gtk_box_append(GTK_BOX(text), g_game_subtitle);
    gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(h), text);
    gtk_widget_set_hexpand(text, TRUE);
    return h;
}

static void build_window(GtkApplication *app) {
    GtkWidget *win = gtk_application_window_new(app), *outer = vbox(0), *body = hbox(0), *cols, *left, *right, *b, *col;
    g_win = GTK_WINDOW(win);
    gtk_window_set_title(g_win, TITLE);
    gtk_window_set_icon_name(g_win, APP_ID);
    gtk_window_set_default_size(g_win, 1040, 760);
    gtk_window_set_resizable(g_win, FALSE);

    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, CSS);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    gtk_box_append(GTK_BOX(body), sidebar());
    gtk_box_append(GTK_BOX(body), gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    cols = vbox(0);
    gtk_widget_set_hexpand(cols, TRUE);
    gtk_box_append(GTK_BOX(body), cols);
    gtk_box_append(GTK_BOX(cols), header());
    gtk_box_append(GTK_BOX(cols), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    GtkWidget *panel = hbox(24);
    gtk_widget_set_margin_start(panel, 18); gtk_widget_set_margin_end(panel, 18);
    gtk_widget_set_margin_top(panel, 10); gtk_widget_set_margin_bottom(panel, 10);
    gtk_widget_set_vexpand(panel, TRUE);
    gtk_box_append(GTK_BOX(cols), panel);
    left = vbox(8);
    right = vbox(8);
    gtk_widget_set_size_request(left, 360, -1);
    gtk_widget_set_hexpand(right, TRUE);
    gtk_box_append(GTK_BOX(panel), left);
    gtk_box_append(GTK_BOX(panel), right);

    /* Game disc, and the engine made from it. */
    gtk_box_append(GTK_BOX(left), label_with("Game disc", "section", 0));
    b = vbox(2);
    gtk_box_append(GTK_BOX(b), g_disc_status = label_with("", NULL, 0));
    gtk_box_append(GTK_BOX(b), g_disc_path = label_with("", "hint", 0));
    gtk_label_set_ellipsize(GTK_LABEL(g_disc_path), PANGO_ELLIPSIZE_MIDDLE);
    GMenu *menu = g_menu_new();
    g_menu_append(menu, "Disc image (.iso or .zip)…", "app.add-image");
    g_menu_append(menu, "Folder with the disc's files…", "app.add-folder");
    g_choose = gtk_menu_button_new();
    gtk_menu_button_set_label(GTK_MENU_BUTTON(g_choose), "Choose…");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(g_choose), G_MENU_MODEL(menu));
    g_object_unref(menu);
    gtk_box_append(GTK_BOX(left), row_with_button(b, g_choose));
    b = vbox(2);
    gtk_box_append(GTK_BOX(b), g_engine_status = label_with("", NULL, 0));
    gtk_box_append(GTK_BOX(b), g_engine_hint = wrapping(label_with("The game's program is translated to native code from your disc, on this computer.", "hint", 0)));
    g_build = gtk_button_new_with_label("Build");
    g_signal_connect(g_build, "clicked", G_CALLBACK(on_build), NULL);
    gtk_box_append(GTK_BOX(left), row_with_button(b, g_build));

    /* The music's SoundFont: Linux has no General MIDI sound bank of its own. */
    gtk_box_append(GTK_BOX(left), label_with("Music", "section", 0));
    g_sf_status = wrapping(label_with("", NULL, 0));
    GtkWidget *sfb = hbox(6);
    g_sf_reset = gtk_button_new_with_label("Use the system's");
    GtkWidget *sf_choose = gtk_button_new_with_label("SoundFont…");
    g_signal_connect(g_sf_reset, "clicked", G_CALLBACK(system_soundfont), NULL);
    g_signal_connect(sf_choose, "clicked", G_CALLBACK(choose_soundfont), NULL);
    gtk_box_append(GTK_BOX(sfb), g_sf_reset);
    gtk_box_append(GTK_BOX(sfb), sf_choose);
    gtk_box_append(GTK_BOX(left), row_with_button(g_sf_status, sfb));

    /* The saved games. */
    g_open = gtk_button_new_with_label("Open folder");
    g_signal_connect(g_open, "clicked", G_CALLBACK(open_saves), NULL);
    gtk_box_append(GTK_BOX(left), row_with_button(label_with("Saved games", "section", 0), g_open));
    g_saves = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_saves), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(g_saves, "saves");
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), g_saves);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_widget_set_size_request(scroll, -1, 110);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_box_append(GTK_BOX(left), scroll);
    gtk_box_append(GTK_BOX(left), wrapping(label_with("Each name signed into the book has its own game: sign in with it again and choose “old game”.", "hint", 0)));

    /* How it starts, and how it looks. */
    gtk_box_append(GTK_BOX(right), label_with("Starting up", "section", 0));
    col = vbox(2);
    g_skip = checkbox(col, "Skip the opening movies");
    g_name = checkbox(col, "Fill in my name on the sign-in book");
    g_full = checkbox(col, "Start in full screen");
    g_pad = checkbox(col, "Play with a game controller");
    g_ptr = checkbox(col, "Use the game's own mouse pointers");
    gtk_box_append(GTK_BOX(right), col);
    gtk_box_append(GTK_BOX(right), label_with("Picture", "section", 0));
    col = vbox(2);
    g_smooth = checkbox(col, "Smooth the painting");
    g_xbr = checkbox(col, "Redraw edges at twice the size (xBR)");
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    g_scale = gtk_drop_down_new_from_strings(SCALE_LABELS);
    g_bars = gtk_drop_down_new_from_strings(BARS_LABELS);
    gtk_widget_set_hexpand(g_scale, TRUE);
    gtk_grid_attach(GTK_GRID(grid), label_with("Scaling", NULL, 0), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), g_scale, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), label_with("Beside the picture", NULL, 0), 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), g_bars, 1, 1, 1, 1);
    gtk_widget_set_margin_top(grid, 4);
    gtk_box_append(GTK_BOX(col), grid);
    gtk_box_append(GTK_BOX(right), col);
    gtk_box_append(GTK_BOX(right), wrapping(label_with("Smoothing melts the 256-colour speckle into washes of paint; xBR takes the stair-steps out of slanted lines. These settings are shared by every game.", "hint", 0)));

    gtk_box_append(GTK_BOX(cols), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget *foot = hbox(12);
    gtk_widget_set_margin_start(foot, 24); gtk_widget_set_margin_end(foot, 24);
    gtk_widget_set_margin_top(foot, 10); gtk_widget_set_margin_bottom(foot, 12);
    g_status = wrapping(label_with("", "hint", 0));
    gtk_widget_set_hexpand(g_status, TRUE);
    gtk_widget_set_valign(g_status, GTK_ALIGN_CENTER);
    g_play = gtk_button_new_with_label("▶  Play");
    gtk_widget_add_css_class(g_play, "play");
    g_signal_connect(g_play, "clicked", G_CALLBACK(on_play), NULL);
    gtk_box_append(GTK_BOX(foot), g_status);
    gtk_box_append(GTK_BOX(foot), g_play);
    gtk_box_append(GTK_BOX(cols), foot);

    gtk_box_append(GTK_BOX(outer), body);
    gtk_window_set_child(g_win, outer);
    gtk_window_set_default_widget(g_win, g_play);

    /* Put the chosen game's row in the list. */
    g_selecting = 1;
    for (GtkWidget *row = gtk_widget_get_first_child(g_library); row; row = gtk_widget_get_next_sibling(row)) {
        if (row_game(GTK_LIST_BOX_ROW(row)) == g_selected) {
            gtk_list_box_select_row(GTK_LIST_BOX(g_library), GTK_LIST_BOX_ROW(row));
            break;
        }
    }
    g_selecting = 0;
    load_settings(1);
    load_saves();
    g_signal_connect(g_scale, "notify::selected", G_CALLBACK(on_select), NULL);
    g_signal_connect(g_bars, "notify::selected", G_CALLBACK(on_select), NULL);
}

static char g_given[PATH_MAX];

static void activate(GtkApplication *app, gpointer u) {
    (void)u;
    if (g_win) { gtk_window_present(g_win); return; }
    build_window(app);
    update();
    if (g_given[0]) {
        if (dir_exists(g_given)) use_folder(g_given); else use_image(g_given);
    } else {
        for (int i = 0; i < g_ngames; i++) if (disc_valid(i)) check_engine(i, 0);
    }
    gtk_window_present(g_win);
    gtk_widget_grab_focus(g_play);
    if (g_snapshot[0]) g_timeout_add(400, snapshot_when_settled, app);
}

/* One line of a small text file beside this program (written by `make app`). */
static void read_note(const char *dir, const char *name, char *out, size_t n) {
    char path[PATH_MAX + 64], *text = NULL;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    out[0] = 0;
    if (!g_file_get_contents(path, &text, NULL, NULL)) return;
    text[strcspn(text, "\r\n")] = 0;
    g_strlcpy(out, text, n);
    g_free(text);
}
static int game_index(const char *id) {
    for (int i = 0; i < g_ngames; i++) if (!strcmp(g_games[i].id, id)) return i;
    return -1;
}

int main(int argc, char **argv) {
    char makefile[PATH_MAX + 16], kit_json[PATH_MAX + 16], given_id[64] = "";
    char *cwd = g_get_current_dir();
    g_strlcpy(g_cwd, cwd, sizeof g_cwd);
    g_free(cwd);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--snapshot") && i + 1 < argc) g_strlcpy(g_snapshot, argv[++i], sizeof g_snapshot);
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) g_strlcpy(given_id, argv[++i], sizeof given_id);
        else if (argv[i][0] != '-' && !realpath(argv[i], g_given)) g_given[0] = 0;
    }

    /* Where things are: the data folder is the engine's (src/core/platform.c). */
    g_override = getenv("MADELINE_SAVE_DIR");
    if (g_override && *g_override) g_strlcpy(g_data_root, g_override, sizeof g_data_root);
    else base_dir(g_data_root, sizeof g_data_root, "the-little-girl-in-the-yellow-hat");
    snprintf(g_global_ini, sizeof g_global_ini, "%s/settings.ini", g_data_root);

    ssize_t n = readlink("/proc/self/exe", g_here, sizeof g_here - 1);
    if (n <= 0) g_strlcpy(g_here, ".", sizeof g_here); else { g_here[n] = 0; *strrchr(g_here, '/') = 0; }
    read_note(g_here, "source-root.txt", g_root, sizeof g_root);
    snprintf(makefile, sizeof makefile, "%s/Makefile", g_root);
    if (!file_exists(makefile)) g_root[0] = 0;
    const char *kit = getenv("MADELINE_KIT");
    if (kit && *kit) g_strlcpy(g_kit, kit, sizeof g_kit);
    else snprintf(g_kit, sizeof g_kit, "%s/../lib/the-little-girl-in-the-yellow-hat/kit", g_here);
    snprintf(kit_json, sizeof kit_json, "%s/kit.json", g_kit);
    if (file_exists(kit_json)) {
        snprintf(g_kit_python, sizeof g_kit_python, "%s/python/bin/python3", g_kit);
        snprintf(g_kit_tool, sizeof g_kit_tool, "%s/madeline_kit.py", g_kit);
    } else g_kit[0] = 0;

    load_catalog(g_here);
    for (int i = 0; i < g_ngames; i++) g_engine_ok[i] = -1;
    set_up_paths();
    for (int i = 0; i < g_ngames; i++) {
        Ini ini;
        ini_load(&ini, g_game_ini[i]);
        if (ini_get(&ini, "cd", g_discs[i], sizeof g_discs[i])) { /* set */ } else g_discs[i][0] = 0;
        ini_free(&ini);
    }
    g_selected = game_index(given_id);
    if (g_selected < 0) g_selected = 0;

    /* A snapshot run is its own instance; otherwise a second start raises the first window. */
    GtkApplication *app = gtk_application_new(APP_ID, g_snapshot[0] ? G_APPLICATION_NON_UNIQUE : G_APPLICATION_DEFAULT_FLAGS);
    static const GActionEntry actions[] = {
        { .name = "add-image", .activate = choose_image },
        { .name = "add-folder", .activate = choose_folder },
    };
    g_action_map_add_action_entries(G_ACTION_MAP(app), actions, G_N_ELEMENTS(actions), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int rc = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    return rc;
}
