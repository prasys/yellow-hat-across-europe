/*
 * launcher.c - the Windows Master Launcher: the games in games/catalog.json,
 * and for the one chosen its disc, saved games and settings. The same window
 * as the SwiftUI launcher (the .swift files in ..), on plain Win32 so it
 * builds with the compiler the engine already needs and depends on nothing
 * else.
 *
 * All drawing here is the launcher's own (a yellow hat made of two shapes);
 * nothing is taken from any game.
 *
 *   The Little Girl in the Yellow Hat [--snapshot FILE.bmp] [--game ID] [disc image or folder]
 *
 * The engine (src/core/config.c, src/core/platform.c) is the authority on
 * paths and settings:
 *
 *   %APPDATA%\TheLittleGirlInTheYellowHat\settings.ini       shared settings
 *   <game folder>\madeline.ini                                disc and options
 *
 * European Adventures keeps its old folder (%APPDATA%\MadelineEuropeanAdventures);
 * a game with no old folder lives in <app folder>\games\<id>. A game started
 * with MADELINE_SAVE_DIR set is given that game's folder and the shared
 * settings.ini, so a test touches nothing outside it.
 *
 * A release (the zip of scripts/package/windows.sh) carries no engine: the
 * kit beside this program (kit\madeline_kit.py, MADELINE_KIT to name another)
 * builds it into the game's folder. Without a kit (a build from a checkout)
 * MSYS2's make builds it through source-root.txt.
 */
#include <windows.h>      /* built with -municode: the wide API throughout */
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#define TITLE L"The Little Girl in the Yellow Hat"
#define MAX_GAMES 8

/* ---- the catalog, read as UTF-8 JSON into ASCII fields ------------------ */

typedef struct {
    char id[64], title[200], subtitle[200], group[64], runtime[32], exe[160];
    char engine[64], legacy_engine[64], save_format[32], features[256];
    char legacy_windows[96];
    int year;
} Game;

typedef enum { BADGE_READY, BADGE_BUILD, BADGE_ADD, BADGE_CHECKING } GameBadge;

static Game g_games[MAX_GAMES];
static int g_ngames;

static void copy_str(char *dst, size_t n, const char *src) {
    if (!n) return;
    strncpy(dst, src, n - 1);
    dst[n - 1] = 0;
}
static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}
static const char *json_string(const char *p, char *out, size_t n) {
    size_t i = 0;
    if (*p != '"') { if (n) out[0] = 0; return p; }
    for (p++; *p && *p != '"'; p++) {
        char c = *p;
        if (c == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'u': {
                unsigned v = 0;
                for (int k = 1; k <= 4 && p[k]; k++) {
                    char h = p[k];
                    v = v * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : (tolower(h) - 'a' + 10));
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
    if (n) out[i] = 0;
    return *p == '"' ? p + 1 : p;
}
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
    if (n) out[0] = 0;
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
        if (!strcmp(key, "windows")) copy_str(g->legacy_windows, sizeof g->legacy_windows, value);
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
        if (!strcmp(key, "id")) copy_str(g->id, sizeof g->id, value);
        else if (!strcmp(key, "title")) copy_str(g->title, sizeof g->title, value);
        else if (!strcmp(key, "subtitle")) copy_str(g->subtitle, sizeof g->subtitle, value);
        else if (!strcmp(key, "group")) copy_str(g->group, sizeof g->group, value);
        else if (!strcmp(key, "runtime")) copy_str(g->runtime, sizeof g->runtime, value);
        else if (!strcmp(key, "exe")) copy_str(g->exe, sizeof g->exe, value);
        else if (!strcmp(key, "engine")) copy_str(g->engine, sizeof g->engine, value);
        else if (!strcmp(key, "legacy_engine")) copy_str(g->legacy_engine, sizeof g->legacy_engine, value);
        else if (!strcmp(key, "save_format")) copy_str(g->save_format, sizeof g->save_format, value);
        else if (!strcmp(key, "year")) g->year = atoi(value);
    }
}
static void fallback_catalog(void) {
    memset(g_games, 0, sizeof g_games);
    copy_str(g_games[0].id, sizeof g_games[0].id, "european-adventures");
    copy_str(g_games[0].title, sizeof g_games[0].title, "Madeline: European Adventures");
    copy_str(g_games[0].subtitle, sizeof g_games[0].subtitle, "Across Europe");
    copy_str(g_games[0].group, sizeof g_games[0].group, "Adventures");
    copy_str(g_games[0].runtime, sizeof g_games[0].runtime, "win32-pe");
    copy_str(g_games[0].exe, sizeof g_games[0].exe, "MADEURO.EXE");
    copy_str(g_games[0].engine, sizeof g_games[0].engine, "madeline-euro");
    copy_str(g_games[0].legacy_engine, sizeof g_games[0].legacy_engine, "madeline");
    copy_str(g_games[0].save_format, sizeof g_games[0].save_format, "euro_sav10");
    copy_str(g_games[0].legacy_windows, sizeof g_games[0].legacy_windows, "MadelineEuropeanAdventures");
    copy_str(g_games[0].features, sizeof g_games[0].features, "skip_intro,remember_name,game_pointers,printing,osk");
    g_games[0].year = 1996;
    copy_str(g_games[1].id, sizeof g_games[1].id, "puppet-show");
    copy_str(g_games[1].title, sizeof g_games[1].title, "Madeline and the Magnificent Puppet Show");
    copy_str(g_games[1].subtitle, sizeof g_games[1].subtitle, "The Magnificent Puppet Show");
    copy_str(g_games[1].group, sizeof g_games[1].group, "Adventures");
    copy_str(g_games[1].runtime, sizeof g_games[1].runtime, "win16-ne");
    copy_str(g_games[1].exe, sizeof g_games[1].exe, "MATE/MATE.EXE");
    copy_str(g_games[1].engine, sizeof g_games[1].engine, "madeline-mate");
    copy_str(g_games[1].save_format, sizeof g_games[1].save_format, "mate_sav5");
    copy_str(g_games[1].features, sizeof g_games[1].features, "game_pointers");
    g_games[1].year = 1995;
    g_ngames = 2;
}

/* ---- paths -------------------------------------------------------------- */

static wchar_t g_override[MAX_PATH];
static int g_have_override;
static wchar_t g_data_root[MAX_PATH], g_global_ini[MAX_PATH];
static wchar_t g_game_dir[MAX_GAMES][MAX_PATH], g_game_ini[MAX_GAMES][MAX_PATH];
static wchar_t g_discs[MAX_GAMES][MAX_PATH];
static wchar_t g_here[MAX_PATH], g_root[MAX_PATH], g_msys[MAX_PATH], g_kit[MAX_PATH], g_cwd[MAX_PATH];
static int g_selected;
static int g_engine_ok[MAX_GAMES];      /* -1 unknown, 0 needs building, 1 built for this disc */
static int g_busy, g_building, g_playing, g_selecting, g_then_build;

static int file_exists(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static int dir_exists(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static void path_join(wchar_t *out, size_t n, const wchar_t *a, const wchar_t *b) {
    if (a[0]) swprintf(out, n, L"%ls\\%ls", a, b);
    else swprintf(out, n, L"%ls", b);
}
static void utf8_to_wide(const char *in, wchar_t *out, int n) {
    MultiByteToWideChar(CP_UTF8, 0, in, -1, out, n);
    out[n - 1] = 0;
}
static void ansi_to_wide(const char *in, wchar_t *out, int n) {
    MultiByteToWideChar(CP_ACP, 0, in, -1, out, n);
    out[n - 1] = 0;
}
static const char *engine_name(int i) {
    return g_games[i].legacy_engine[0] ? g_games[i].legacy_engine : g_games[i].engine;
}
static void engine_file(int i, wchar_t *out, size_t n) {
    wchar_t base[128];
    utf8_to_wide(engine_name(i), base, 128);
    swprintf(out, n, L"%ls.exe", base);
}
/* "A/B/C" below dir, each part matched without case. */
static int find_relative(const wchar_t *dir, const char *rel, wchar_t *out, size_t n) {
    wchar_t here[MAX_PATH];
    char copy[260];
    lstrcpynW(here, dir, MAX_PATH);
    copy_str(copy, sizeof copy, rel);
    for (char *part = strtok(copy, "/"); part; part = strtok(NULL, "/")) {
        wchar_t want[128], pattern[MAX_PATH + 4];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int found = 0;
        utf8_to_wide(part, want, 128);
        swprintf(pattern, MAX_PATH + 4, L"%ls\\*", here);
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) return 0;
        do {
            if (!_wcsicmp(fd.cFileName, want)) {
                path_join(here, MAX_PATH, here, fd.cFileName);
                found = 1;
                break;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (!found) return 0;
    }
    if (!file_exists(here)) return 0;
    if (out) lstrcpynW(out, here, (int)n);
    return 1;
}
static int disc_valid(int i) {
    return g_discs[i][0] && find_relative(g_discs[i], g_games[i].exe, NULL, 0);
}
static int engine_path(int i, wchar_t *out, size_t n) {
    wchar_t name[128], rel[MAX_PATH];
    engine_file(i, name, 128);
    if (GetEnvironmentVariableW(L"MADELINE_ENGINE", out, (DWORD)n) && out[0] && file_exists(out)) return 1;
    if (g_kit[0]) { swprintf(out, n, L"%ls\\engine\\%ls", g_game_dir[i], name); return file_exists(out); }
    path_join(out, n, g_here, name);
    if (file_exists(out)) return 1;
    if (g_root[0]) {
        swprintf(rel, MAX_PATH, L"%ls\\build\\%ls", g_root, !strcmp(g_games[i].id, "puppet-show") ? L"mate\\madeline-mate.exe" : L"madeline.exe");
        if (file_exists(rel)) { lstrcpynW(out, rel, (int)n); return 1; }
    }
    swprintf(rel, MAX_PATH, L"%ls\\build\\%ls", g_cwd, !strcmp(g_games[i].id, "puppet-show") ? L"mate\\madeline-mate.exe" : L"madeline.exe");
    if (file_exists(rel)) { lstrcpynW(out, rel, (int)n); return 1; }
    return 0;
}
static int game_has(int i, const char *feature) {
    const char *p = g_games[i].features;
    size_t want = strlen(feature);
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len == want && !strncmp(p, feature, want)) return 1;
        if (!comma) break;
        p = comma + 1;
    }
    return 0;
}

/* ---- ini files ---------------------------------------------------------- */

#define INI_LINES 256
typedef struct { char (*lines)[1024]; int n; } Ini;

static void ini_load(Ini *ini, const wchar_t *path) {
    FILE *f = path && path[0] ? _wfopen(path, L"rb") : NULL;
    ini->lines = calloc(INI_LINES, 1024);
    ini->n = 0;
    if (!f) return;
    while (ini->n < INI_LINES && fgets(ini->lines[ini->n], 1024, f)) {
        ini->lines[ini->n][strcspn(ini->lines[ini->n], "\r\n")] = 0;
        ini->n++;
    }
    fclose(f);
}
static void ini_free(Ini *ini) { free(ini->lines); ini->lines = NULL; ini->n = 0; }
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
static int ini_get(Ini *ini, const char *key, char *out, size_t n) {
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
    return atoi(v) != 0 || !_stricmp(v, "yes") || !_stricmp(v, "true") || !_stricmp(v, "on");
}
static void ini_set(Ini *ini, const char *key, const char *value) {
    char v[1024];
    int at = -1, n = 0;
    for (int i = 0; i < ini->n; i++) {
        if (ini_line_value(ini->lines[i], key, v, sizeof v)) {
            if (at >= 0) continue;                              /* a second line for the key: drop it */
            at = n;
        }
        if (n != i) memcpy(ini->lines[n], ini->lines[i], 1024);
        n++;
    }
    ini->n = n;
    if (at < 0 && ini->n < INI_LINES) at = ini->n++;
    if (at >= 0) snprintf(ini->lines[at], 1024, "%s=%s", key, value);
}
static int ini_write(Ini *ini, const wchar_t *path) {
    wchar_t tmp[MAX_PATH + 8], dir[MAX_PATH];
    FILE *f;
    lstrcpynW(dir, path, MAX_PATH);
    if (wcsrchr(dir, L'\\')) *wcsrchr(dir, L'\\') = 0;
    SHCreateDirectoryExW(NULL, dir, NULL);
    swprintf(tmp, MAX_PATH + 8, L"%ls.new", path);
    if (!(f = _wfopen(tmp, L"wb"))) return 0;
    for (int i = 0; i < ini->n; i++) fprintf(f, "%s\n", ini->lines[i]);
    if (fclose(f) != 0) return 0;
    return MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
}
static int shared_get(Ini *game, Ini *global, Ini *seed, const char *key, char *out, size_t n) {
    if (ini_get(game, key, out, n)) return 1;
    if (ini_get(global, key, out, n)) return 1;
    return seed && ini_get(seed, key, out, n);
}
static int shared_flag(Ini *game, Ini *global, Ini *seed, const char *key, int fallback) {
    char v[1024];
    if (!shared_get(game, global, seed, key, v, sizeof v)) return fallback;
    return atoi(v) != 0 || !_stricmp(v, "yes") || !_stricmp(v, "true") || !_stricmp(v, "on");
}
static void load_seed(int i, Ini *seed, int *ok) {
    wchar_t legacy[MAX_PATH], ini[MAX_PATH];
    *ok = 0;
    if (!g_games[i].legacy_windows[0] || g_have_override || file_exists(g_global_ini)) return;
    {
        wchar_t appdata[MAX_PATH] = L".";
        wchar_t name[128];
        GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
        utf8_to_wide(g_games[i].legacy_windows, name, 128);
        path_join(legacy, MAX_PATH, appdata, name);
        path_join(ini, MAX_PATH, legacy, L"madeline.ini");
    }
    if (file_exists(ini)) { ini_load(seed, ini); *ok = 1; }
}

/* ---- window ------------------------------------------------------------- */

enum {
    ID_PLAY = 1,
    ID_CHOOSE = 100, ID_BUILD, ID_OPEN, ID_SKIP, ID_NAME, ID_FULL, ID_PAD, ID_PTR, ID_SMOOTH, ID_XBR, ID_SCALE, ID_BARS,
    ID_SAVES, ID_LIBRARY, ID_ADD,
    ID_DISC_STATUS = 200, ID_ENGINE_STATUS, ID_STATUS,
    ID_HINT = 300, ID_TEXT = 400,
    IDM_IMAGE = 500, IDM_FOLDER,
};
enum { WM_UNPACKED = WM_APP + 1, WM_CHECKED, WM_BUILT, WM_PLAYED };
enum { TIMER_SNAPSHOT = 1 };

#define INK      RGB(26, 31, 56)
#define COAT     RGB(41, 77, 158)
#define HAT      RGB(250, 204, 41)
#define PAPER_T  RGB(255, 230, 133)
#define PAPER_B  RGB(255, 245, 204)
#define GREY     RGB(110, 110, 110)
#define GREEN    RGB(30, 130, 60)
#define ORANGE   RGB(190, 100, 0)
#define SIDE     RGB(244, 244, 246)
#define FOOT_Y   480
#define SIDEBAR  230

static const wchar_t *const SCALE_KEYS[] = { L"smooth", L"sharp", L"crt", L"nearest", L"integer" };
static const wchar_t *const SCALE_LABELS[] = { L"Smooth", L"Sharp", L"CRT monitor", L"Blocky pixels", L"Whole multiples only" };
#define KEYS_HINT L"F8 xBR  \u00B7  F9 screenshot  \u00B7  F10 smoothing  \u00B7  F11 full screen  \u00B7  F12 scaling"

static HWND g_wnd, g_library, g_add, g_disc_status, g_disc_path, g_engine_status,
            g_engine_hint, g_choose, g_build, g_open, g_skip, g_name, g_full, g_pad, g_ptr, g_smooth, g_xbr,
            g_scale, g_bars, g_saves, g_status, g_play;
static HFONT g_font, g_bold, g_title, g_gamefont, g_yearfont, g_small, g_playfont;
static HBRUSH g_white, g_side;
static int g_dpi = 96;
static int g_header_width;
static HBITMAP g_header;

static char g_footer[1024];
static wchar_t g_snapshot[MAX_PATH];

static int S(int v) { return MulDiv(v, g_dpi, 96); }
static int checked(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void check(HWND h, int on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
static int combo_selected(HWND h) { return (int)SendMessageW(h, CB_GETCURSEL, 0, 0); }
static void say(const wchar_t *text) { WideCharToMultiByte(CP_UTF8, 0, text, -1, g_footer, sizeof g_footer, NULL, NULL); }
static Game *game_now(void) { return &g_games[g_selected]; }
static int game_index(const char *id) {
    for (int i = 0; i < g_ngames; i++) if (!strcmp(g_games[i].id, id)) return i;
    return -1;
}
static GameBadge badge_for(int i) {
    if (!disc_valid(i)) return BADGE_ADD;
    if (g_engine_ok[i] > 0) return BADGE_READY;
    if (g_engine_ok[i] == 0) return BADGE_BUILD;
    return BADGE_CHECKING;
}

static void load_settings(int first);
static void load_saves(void);
static void update(void);
static void check_engine(int i, int then_build);
static void build_engine(int i);
static void select_game(int i);

static void save_settings(void) {
    Ini game, global;
    int i = g_selected;
    char cd[MAX_PATH * 2], scale[32];
    ini_load(&game, g_game_ini[i]);
    ini_load(&global, g_global_ini);
    WideCharToMultiByte(CP_ACP, 0, g_discs[i], -1, cd, sizeof cd, NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, SCALE_KEYS[combo_selected(g_scale) < 0 ? 0 : combo_selected(g_scale)], -1, scale, sizeof scale, NULL, NULL);
    ini_set(&game, "cd", cd);
    if (game_has(i, "skip_intro")) ini_set(&game, "skip_intro", checked(g_skip) ? "1" : "0");
    if (game_has(i, "remember_name")) ini_set(&game, "remember_name", checked(g_name) ? "1" : "0");
    {
        struct { const char *key, *value; } shared[] = {
            { "fullscreen", checked(g_full) ? "1" : "0" },
            { "smooth", checked(g_smooth) ? "1" : "0" },
            { "upscale", checked(g_xbr) ? "xbr" : "off" },
            { "gamepad", checked(g_pad) ? "1" : "0" },
            { "pointer", checked(g_ptr) ? "game" : "plain" },
            { "scale", scale },
            { "bars", combo_selected(g_bars) == 1 ? "black" : "blur" },
        };
        for (size_t k = 0; k < sizeof shared / sizeof *shared; k++) {
            int over = ini_has(&game, shared[k].key);
            ini_set(&global, shared[k].key, shared[k].value);
            if (over) ini_set(&game, shared[k].key, shared[k].value);
        }
    }
    if (!ini_write(&game, g_game_ini[i]) || !ini_write(&global, g_global_ini)) say(L"Could not save the settings.");
    ini_free(&game);
    ini_free(&global);
}
static void load_settings(int first) {
    Ini game, global, seed;
    int seed_ok = 0, i = g_selected;
    char v[1024];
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
    int s = 0;
    if (shared_get(&game, &global, seed_ok ? &seed : NULL, "scale", v, sizeof v))
        for (int k = 0; k < 5; k++) { char key[32]; WideCharToMultiByte(CP_ACP, 0, SCALE_KEYS[k], -1, key, sizeof key, NULL, NULL); if (!strcmp(v, key)) s = k; }
    SendMessageW(g_scale, CB_SETCURSEL, s, 0);
    SendMessageW(g_bars, CB_SETCURSEL, shared_get(&game, &global, seed_ok ? &seed : NULL, "bars", v, sizeof v) && !strcmp(v, "black") ? 1 : 0, 0);
    ShowWindow(g_skip, game_has(i, "skip_intro") ? SW_SHOW : SW_HIDE);
    ShowWindow(g_name, game_has(i, "remember_name") ? SW_SHOW : SW_HIDE);
    (void)first;
    ini_free(&game);
    ini_free(&global);
    if (seed_ok) ini_free(&seed);
}

/* ---- the saved games ---------------------------------------------------- */

typedef struct { wchar_t name[64]; FILETIME when; } Save;
static int newer_first(const void *a, const void *b) { return CompareFileTime(&((const Save *)b)->when, &((const Save *)a)->when); }

static int euro_saves(Save *saves, int max) {
    int n = 0;
    for (int slot = 0; slot < 10 && n < max; slot++) {
        wchar_t path[MAX_PATH + 40];
        unsigned char head[0xF2];
        DWORD got = 0;
        HANDLE f;
        swprintf(path, MAX_PATH + 40, L"%ls\\CWONDERS\\MADEURO\\%d.sav", g_game_dir[g_selected], slot);
        f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        if (ReadFile(f, head, sizeof head, &got, NULL) && got == sizeof head && !head[0xF0] && !head[0xF1] && head[0]) {
            char name[16];
            memcpy(name, head, 15); name[15] = 0;
            MultiByteToWideChar(1252, 0, name, -1, saves[n].name, 64);
            GetFileTime(f, NULL, NULL, &saves[n].when);
            n++;
        }
        CloseHandle(f);
    }
    return n;
}
/* The Puppet Show: five slots. A slot with the disc's blank state block still
 * is an untouched seed, not a save (docs/NOTES-MATE.md). */
static int mate_saves(Save *saves, int max) {
    int n = 0;
    for (int slot = 1; slot <= 5 && n < max; slot++) {
        wchar_t path[MAX_PATH], seedpath[MAX_PATH];
        unsigned char state[0x5BB], blank[0x5BB];
        DWORD got = 0, seed_got = 0;
        HANDLE f, s;
        WIN32_FILE_ATTRIBUTE_DATA attr;
        {
            char rel8[64];
            snprintf(rel8, sizeof rel8, "MATE/MAD320/MAD%02d.SAV", slot);
            if (!find_relative(g_game_dir[g_selected], rel8, path, MAX_PATH)) continue;
        }
        if (!GetFileAttributesExW(path, GetFileExInfoStandard, &attr)) continue;
        if ((attr.nFileSizeHigh != 0) || (attr.nFileSizeLow != 634701)) continue;
        if (!file_exists(path)) continue;
        f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        ReadFile(f, state, sizeof state, &got, NULL);
        CloseHandle(f);
        if (got != sizeof state) continue;
        {
            char rel8[64];
            snprintf(rel8, sizeof rel8, "MATE/MAD320/MAD%02d.SAV", slot);
            if (g_discs[g_selected][0] && find_relative(g_discs[g_selected], rel8, seedpath, MAX_PATH)
                && (s = CreateFileW(seedpath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL)) != INVALID_HANDLE_VALUE) {
                ReadFile(s, blank, sizeof blank, &seed_got, NULL);
                CloseHandle(s);
                if (seed_got == sizeof blank && !memcmp(state, blank, sizeof state)) continue;
            } else {
                int nonzero = 0;
                for (size_t k = 0; k < sizeof state; k++) if (state[k]) nonzero++;
                if (nonzero <= 64) continue;
            }
        }
        swprintf(saves[n].name, 64, L"Slot %d", slot);
        saves[n].when = attr.ftLastWriteTime;
        n++;
    }
    return n;
}
static void load_saves(void) {
    Save saves[10];
    int n = !strcmp(game_now()->save_format, "mate_sav5") ? mate_saves(saves, 10) : euro_saves(saves, 10);
    qsort(saves, n, sizeof saves[0], newer_first);
    SendMessageW(g_saves, LVM_DELETEALLITEMS, 0, 0);
    for (int i = 0; i < n; i++) {
        SYSTEMTIME utc, local;
        wchar_t date[64], time[64], when[140];
        LVITEMW it = { .mask = LVIF_TEXT, .iItem = i, .pszText = saves[i].name };
        SendMessageW(g_saves, LVM_INSERTITEMW, 0, (LPARAM)&it);
        FileTimeToSystemTime(&saves[i].when, &utc);
        SystemTimeToTzSpecificLocalTime(NULL, &utc, &local);
        GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, &local, NULL, date, 64);
        GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &local, NULL, time, 64);
        swprintf(when, 140, L"%ls, %ls", date, time);
        it.iSubItem = 1; it.pszText = when;
        SendMessageW(g_saves, LVM_SETITEMW, 0, (LPARAM)&it);
    }
    if (!n) {
        LVITEMW it = { .mask = LVIF_TEXT, .pszText = !strcmp(game_now()->save_format, "mate_sav5")
            ? L"None yet. The Puppet Show saves a slot when you exit from the theatre."
            : L"None yet. In the game, MENU then QUIT saves." };
        SendMessageW(g_saves, LVM_INSERTITEMW, 0, (LPARAM)&it);
    }
}

/* ---- what the window shows ---------------------------------------------- */

static int can_build(void) { return ((g_root[0] && g_msys[0]) || g_kit[0]) && disc_valid(g_selected) && !g_busy && !g_building && !g_playing; }
static int can_play(void) {
    wchar_t engine[MAX_PATH];
    return disc_valid(g_selected) && g_engine_ok[g_selected] == 1 && !g_busy && !g_building && !g_playing && engine_path(g_selected, engine, MAX_PATH);
}

static void update(void) {
    int i = g_selected, valid = disc_valid(i);
    SetWindowTextW(g_disc_status, g_busy ? L"Unpacking the disc image\u2026" : valid ? L"\u2713  Disc found" : L"No disc chosen yet");
    SetWindowTextW(g_disc_path, g_discs[i][0] ? g_discs[i] : g_kit[0]
        ? L"Choose your own disc image (.iso, or the .zip it came in) or a folder with the disc's files."
        : L"Choose your own disc image (.iso) or a folder with the disc's files.");
    SetWindowTextW(g_engine_status, g_building ? L"Recompiling the game from your disc\u2026"
                       : g_engine_ok[i] == 1 ? L"\u2713  Engine built for this disc"
                       : g_engine_ok[i] == 0 ? L"This disc needs its engine built" : L"Checking the engine\u2026");
    ShowWindow(g_engine_status, valid ? SW_SHOW : SW_HIDE);
    ShowWindow(g_engine_hint, valid ? SW_SHOW : SW_HIDE);
    ShowWindow(g_build, valid && g_engine_ok[i] == 0 && !g_building ? SW_SHOW : SW_HIDE);
    EnableWindow(g_build, can_build());
    EnableWindow(g_choose, !g_busy && !g_building && !g_playing);
    EnableWindow(g_play, can_play());
    SetWindowTextW(g_play, g_playing ? L"Playing" : L"\u25B6  Play");
    if (g_footer[0]) {
        wchar_t w[1024];
        utf8_to_wide(g_footer, w, 1024);
        SetWindowTextW(g_status, w);
    } else SetWindowTextW(g_status, KEYS_HINT);
    InvalidateRect(g_library, NULL, TRUE);
}

/* ---- other programs ----------------------------------------------------- */

typedef struct { wchar_t cmd[4096], cwd[MAX_PATH], log[MAX_PATH]; UINT msg; int game; int save_game; } Job;

/* The environment for a child that must use a test folder: this game's data
 * folder and the shared settings.ini, just as the launcher does. */
static wchar_t *child_environment(int save_game) {
    wchar_t *block, *cur = GetEnvironmentStringsW();
    size_t len = 0, used = 0, add;
    wchar_t extra[MAX_PATH * 2 + 64];
    for (wchar_t *p = cur; *p; p += wcslen(p) + 1) len += wcslen(p) + 1;
    add = 2 * MAX_PATH + 128;
    block = malloc((len + add) * sizeof(wchar_t));
    if (!block) { FreeEnvironmentStringsW(cur); return NULL; }
    for (wchar_t *p = cur; *p; p += wcslen(p) + 1) {
        if (!_wcsnicmp(p, L"MADELINE_SAVE_DIR=", 18) || !_wcsnicmp(p, L"MADELINE_GLOBAL_INI=", 20)) continue;
        size_t n = wcslen(p) + 1;
        memcpy(block + used, p, n * sizeof(wchar_t));
        used += n;
    }
    FreeEnvironmentStringsW(cur);
    _snwprintf(extra, MAX_PATH * 2 + 64, L"MADELINE_SAVE_DIR=%ls", g_game_dir[save_game]);
    wcscpy(block + used, extra); used += wcslen(extra) + 1;
    _snwprintf(extra, MAX_PATH * 2 + 64, L"MADELINE_GLOBAL_INI=%ls", g_global_ini);
    wcscpy(block + used, extra); used += wcslen(extra) + 1;
    block[used] = 0;
    return block;
}
static DWORD WINAPI job_thread(void *arg) {
    Job *job = arg;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES };
    PROCESS_INFORMATION pi;
    DWORD code = (DWORD)-1;
    wchar_t *env = job->save_game >= 0 && g_have_override ? child_environment(job->save_game) : NULL;
    wchar_t *cmd = _wcsdup(job->cmd);
    HANDLE out = CreateFileW(job->log[0] ? job->log : L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, 0, NULL);
    HANDLE in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    si.hStdInput = in; si.hStdOutput = out; si.hStdError = out;
    if (cmd && CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, env, job->cwd[0] ? job->cwd : NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }
    free(cmd);
    free(env);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    PostMessageW(g_wnd, job->msg, code, (LPARAM)(job->game + 1));
    free(job);
    return 0;
}
static Job *new_job(UINT msg, int game) { Job *j = calloc(1, sizeof *j); j->msg = msg; j->game = game; j->save_game = -1; return j; }
static void start_job(Job *job) { HANDLE t = CreateThread(NULL, 0, job_thread, job, 0, NULL); if (t) CloseHandle(t); }

/* C:\a\b as MSYS2's make wants it: /c/a/b. */
static void msys_path(const wchar_t *in, wchar_t *out, size_t n) {
    if (in[0] && in[1] == L':') swprintf(out, n, L"/%lc%ls", towlower(in[0]), in + 2);
    else swprintf(out, n, L"%ls", in);
    for (wchar_t *p = out; *p; p++) if (*p == L'\\') *p = L'/';
}
static const wchar_t *arg(const wchar_t *path, wchar_t *out) {
    size_t n = wcslen(path), tail = 0;
    while (tail < n && path[n - 1 - tail] == L'\\') tail++;
    swprintf(out, 2 * MAX_PATH, L"\"%ls%.*ls\"", path, (int)tail, path + n - tail);
    return out;
}
static void kit_cmd(Job *job, const wchar_t *args) {
    swprintf(job->cmd, 4096, L"\"%ls\\python\\python.exe\" -IB \"%ls\\madeline_kit.py\" %ls", g_kit, g_kit, args);
}
static void build_log(int i, wchar_t *out) {
    if (g_kit[0]) swprintf(out, MAX_PATH, L"%ls\\engine-build.log", g_game_dir[i]);
    else swprintf(out, MAX_PATH, L"%ls\\build\\launcher-build.log", g_root);
}
static void built(int code, int i) {
    g_building = 0;
    if (i < 0 || i >= g_ngames) return;
    if (code == 0) {
        say(L"Engine built for this disc.");
        check_engine(i, 0);
    } else {
        wchar_t log[MAX_PATH], message[512];
        g_engine_ok[i] = 0;
        build_log(i, log);
        swprintf(message, 512, L"The build failed. See %ls", log);
        say(message);
        update();
    }
}
static void build_engine(int i) {
    wchar_t a[2 * MAX_PATH], b[2 * MAX_PATH], args[3 * MAX_PATH], engine_dir[MAX_PATH];
    Job *job;
    g_building = 1;
    update();
    if (g_kit[0]) {
        job = new_job(WM_BUILT, i);
        swprintf(engine_dir, MAX_PATH, L"%ls\\engine", g_game_dir[i]);
        swprintf(args, 3 * MAX_PATH, L"build --game %ls %ls %ls", g_games[i].id, arg(g_discs[i], a), arg(engine_dir, b));
        kit_cmd(job, args);
        build_log(i, job->log);
        SHCreateDirectoryExW(NULL, g_game_dir[i], NULL);
        say(L"Recompiling the game from your disc\u2026 (one to three minutes the first time)");
        update();
        start_job(job);
        return;
    }
    if (!g_root[0] || !g_msys[0]) {
        g_building = 0;
        say(L"This disc needs its own engine, and this program does not know where its source is. Run: make app CD=<disc folder>");
        update();
        return;
    }
    job = new_job(WM_BUILT, i);
    {
        wchar_t root[MAX_PATH], mdisc[MAX_PATH];
        msys_path(g_root, root, MAX_PATH);
        msys_path(g_discs[i], mdisc, MAX_PATH);
        swprintf(job->cmd, 4096, L"\"%ls\\usr\\bin\\bash.exe\" -lc \"make -C '%ls' engine-into-app GAME=%ls CD='%ls'\"",
                 g_msys, root, !strcmp(g_games[i].id, "puppet-show") ? L"mate" : L"euro", mdisc);
    }
    build_log(i, job->log);
    say(L"Recompiling the game from your disc\u2026");
    update();
    start_job(job);
}
static void engine_checked(int code, int i) {
    if (i < 0 || i >= g_ngames) return;
    g_engine_ok[i] = code == 0;
    update();
    if (!g_engine_ok[i] && g_then_build == i + 1) build_engine(i);
    if (g_then_build == i + 1) g_then_build = 0;
}
static void check_engine(int i, int then_build) {
    if (then_build) g_then_build = i + 1;
    if (!disc_valid(i)) { g_engine_ok[i] = -1; update(); return; }
    g_engine_ok[i] = -1;
    if (g_kit[0]) {
        Job *job = new_job(WM_CHECKED, i);
        wchar_t a[2 * MAX_PATH], b[2 * MAX_PATH], args[3 * MAX_PATH], engine_dir[MAX_PATH];
        swprintf(engine_dir, MAX_PATH, L"%ls\\engine", g_game_dir[i]);
        swprintf(args, 3 * MAX_PATH, L"check --game %ls %ls %ls", g_games[i].id, arg(g_discs[i], a), arg(engine_dir, b));
        kit_cmd(job, args);
        job->save_game = i;
        update();
        start_job(job);
        return;
    }
    {
        wchar_t engine[MAX_PATH], a[2 * MAX_PATH];
        if (!engine_path(i, engine, MAX_PATH)) {
            g_engine_ok[i] = 0;
            update();
            if (then_build) build_engine(i);
            return;
        }
        Job *job = new_job(WM_CHECKED, i);
        swprintf(job->cmd, 4096, L"\"%ls\" --check %ls", engine, arg(g_discs[i], a));
        job->save_game = i;
        update();
        start_job(job);
    }
}
static void play(void) {
    wchar_t engine[MAX_PATH], a[2 * MAX_PATH];
    if (!can_play() || !engine_path(g_selected, engine, MAX_PATH)) return;
    Job *job = new_job(WM_PLAYED, g_selected);
    swprintf(job->cmd, 4096, L"\"%ls\" %ls", engine, arg(g_discs[g_selected], a));
    lstrcpynW(job->cwd, g_discs[g_selected], MAX_PATH);
    swprintf(job->log, MAX_PATH, L"%ls\\last-run.log", g_game_dir[g_selected]);
    job->save_game = g_selected;
    g_playing = 1;
    say(L"Playing\u2026");
    update();
    start_job(job);
}
static void played(int code) {
    g_playing = 0;
    load_settings(0);
    load_saves();
    if (code == 0) say(L"");
    else {
        wchar_t message[512];
        swprintf(message, 512, L"The game stopped unexpectedly (code %d). See %ls\\last-run.log", code, g_game_dir[g_selected]);
        say(message);
    }
    update();
}

/* ---- choosing and unpacking --------------------------------------------- */

static int detect_folder(const wchar_t *dir) {
    for (int i = 0; i < g_ngames; i++) if (find_relative(dir, g_games[i].exe, NULL, 0)) return i;
    return -1;
}
static int choose_target(const int *ids, int n) {
    for (int k = 0; k < n; k++) if (ids[k] == g_selected) return g_selected;
    for (int k = 0; k < n; k++) if (ids[k] >= 0 && ids[k] < g_ngames) return ids[k];
    return -1;
}
/* What a program printed, for the kit's `identify --json`. */
static int run_capture(const wchar_t *cmdline, char *out, size_t n) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES };
    PROCESS_INFORMATION pi;
    HANDLE rd, wr;
    wchar_t *cmd;
    DWORD got = 0, status = (DWORD)-1;
    size_t used = 0;
    if (n) out[0] = 0;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    si.hStdOutput = wr; si.hStdError = wr;
    cmd = _wcsdup(cmdline);
    if (cmd && CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(wr);
        while (used + 1 < n && ReadFile(rd, out + used, (DWORD)(n - 1 - used), &got, NULL) && got) used += got;
        out[used] = 0;
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &status);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    } else {
        CloseHandle(wr);
    }
    free(cmd);
    CloseHandle(rd);
    return status == 0 ? 0 : -1;
}
static int detect_image(const wchar_t *path, int *ids, int max) {
    int n = 0;
    if (g_kit[0]) {
        wchar_t a[2 * MAX_PATH], cmd[4096];
        char out[8192];
        swprintf(cmd, 4096, L"\"%ls\\python\\python.exe\" -IB \"%ls\\madeline_kit.py\" identify --json %ls", g_kit, g_kit, arg(path, a));
        if (run_capture(cmd, out, sizeof out) == 0) {
            const char *p = strstr(out, "\"games\"");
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
        }
        return n;
    }
    /* A checkout's image is unpacked first; `unpacked` then spots the game. */
    (void)path;
    return 0;
}
static void set_disc(int i, const wchar_t *path) {
    lstrcpynW(g_discs[i], path, MAX_PATH);
    if (i != g_selected) select_game(i);
    save_settings();
    check_engine(i, 1);
    update();
}
static void use_folder(const wchar_t *path) {
    int ids[MAX_GAMES], n = 0;
    for (int i = 0; i < g_ngames; i++) if (find_relative(path, g_games[i].exe, NULL, 0)) ids[n++] = i;
    int target = choose_target(ids, n);
    if (target < 0) { say(L"That folder is not a disc this launcher knows."); update(); return; }
    set_disc(target, path);
    say(n > 1 ? L"Disc folder set. (This folder holds more than one of the games.)" : L"Disc folder set.");
}
static void unpacked(int code, int target) {
    wchar_t dest[MAX_PATH];
    g_busy = 0;
    if (target < 0 || target >= g_ngames) { update(); return; }
    swprintf(dest, MAX_PATH, L"%ls\\disc", g_game_dir[target]);
    if (code != 0) {
        say(code == (g_kit[0] ? 65 : 3) ? L"That image is not a disc this launcher knows."
            : g_kit[0] ? L"Could not unpack that disc image. Is it a .iso, or a .zip with one inside?"
                       : L"Could not read that disc image.");
        update();
        return;
    }
    {
        /* A compilation holds both games; keep the one the player chose. */
        int found = find_relative(dest, g_games[target].exe, NULL, 0) ? target : detect_folder(dest);
        if (found >= 0) target = found;
    }
    set_disc(target, dest);
    say(L"Disc unpacked.");
}
static void use_image(const wchar_t *iso) {
    int ids[MAX_GAMES], n = detect_image(iso, ids, MAX_GAMES);
    int target = choose_target(ids, n);
    wchar_t dest[MAX_PATH];
    if (target < 0) target = g_selected;
    swprintf(dest, MAX_PATH, L"%ls\\disc", g_game_dir[target]);
    g_busy = 1;
    say(L"Unpacking the disc image\u2026");
    update();
    if (g_kit[0]) {
        Job *job = new_job(WM_UNPACKED, target);
        wchar_t a[2 * MAX_PATH], b[2 * MAX_PATH], args[3 * MAX_PATH];
        swprintf(args, 3 * MAX_PATH, L"extract --game %ls --replace %ls %ls", g_games[target].id, arg(iso, a), arg(dest, b));
        kit_cmd(job, args);
        SHCreateDirectoryExW(NULL, g_game_dir[target], NULL);
        start_job(job);
        return;
    }
    {
        Job *job = new_job(WM_UNPACKED, target);
        SHCreateDirectoryExW(NULL, dest, NULL);
        SetEnvironmentVariableW(L"MADELINE_ISO", iso);
        SetEnvironmentVariableW(L"MADELINE_DEST", dest);
        lstrcpyW(job->cmd, L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \""
            L"$ErrorActionPreference='Stop'; $i = Mount-DiskImage -ImagePath $env:MADELINE_ISO -PassThru; "
            L"try { $d = ($i | Get-Volume).DriveLetter; if (-not $d) { exit 2 }; "
            L"robocopy ([string]$d + ':\\') $env:MADELINE_DEST /MIR /A-:RSH /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null; "
            L"$rc = $LASTEXITCODE; attrib -R -S -H $env:MADELINE_DEST | Out-Null; if ($rc -ge 8) { exit 3 } } "
            L"finally { Dismount-DiskImage -ImagePath $env:MADELINE_ISO | Out-Null }; exit 0\"");
        start_job(job);
    }
}
static void choose_image(void) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW of = { .lStructSize = sizeof of, .hwndOwner = g_wnd, .lpstrFile = file, .nMaxFile = MAX_PATH,
        .lpstrFilter = L"Disc images (*.iso, *.zip)\0*.iso;*.zip\0All files\0*.*\0",
        .lpstrTitle = L"Add a disc image", .Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR };
    if (GetOpenFileNameW(&of)) use_image(file);
}
static void choose_folder(void) {
    wchar_t path[MAX_PATH];
    BROWSEINFOW bi = { .hwndOwner = g_wnd, .lpszTitle = L"Add a folder that holds a disc's files.",
        .ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON };
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
    if (!id) return;
    if (SHGetPathFromIDListW(id, path)) use_folder(path);
    CoTaskMemFree(id);
}

/* ---- drawing ------------------------------------------------------------ */

static void gradient(HDC dc, int x0, int y0, int x1, int y1, COLORREF top, COLORREF bottom) {
    TRIVERTEX v[2] = {
        { x0, y0, GetRValue(top) << 8, GetGValue(top) << 8, GetBValue(top) << 8, 0 },
        { x1, y1, GetRValue(bottom) << 8, GetGValue(bottom) << 8, GetBValue(bottom) << 8, 0 } };
    GRADIENT_RECT r = { 0, 1 };
    GradientFill(dc, v, 2, &r, 1, GRADIENT_FILL_RECT_V);
}
/* A straw boater seen from the side. GDI has no smooth edges, so it is drawn
 * four times the size and shrunk. */
static void draw_hat(HDC dc, int x, int y, int w, int h, COLORREF top, COLORREF bottom) {
    int W = w * 4, H = h * 4;
    HDC m = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, W, H), old = SelectObject(m, bmp);
    HPEN ribbon = CreatePen(PS_SOLID, W * 55 / 1000, INK), line = CreatePen(PS_SOLID, W * 30 / 1000, INK);
    HBRUSH straw = CreateSolidBrush(HAT), ink = CreateSolidBrush(INK);
    gradient(m, 0, 0, W, H, top, bottom);
    SelectObject(m, ribbon);
    MoveToEx(m, W * 70 / 100, H * 50 / 100, NULL); LineTo(m, W * 93 / 100, H * 80 / 100);
    MoveToEx(m, W * 66 / 100, H * 52 / 100, NULL); LineTo(m, W * 80 / 100, H * 90 / 100);
    SelectObject(m, line); SelectObject(m, straw);
    Ellipse(m, W * 4 / 100, H * 46 / 100, W * 96 / 100, H * 70 / 100);
    RoundRect(m, W * 27 / 100, H * 20 / 100, W * 73 / 100, H * 58 / 100, W * 20 / 100, W * 20 / 100);
    SelectObject(m, ink);
    Rectangle(m, W * 27 / 100, H * 44 / 100, W * 73 / 100, H * 53 / 100);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    StretchBlt(dc, x, y, w, h, m, 0, 0, W, H, SRCCOPY);
    SelectObject(m, old);
    DeleteObject(bmp); DeleteObject(ribbon); DeleteObject(line); DeleteObject(straw); DeleteObject(ink);
    DeleteDC(m);
}
static HICON hat_icon(int size) {
    HDC screen = GetDC(NULL), m = CreateCompatibleDC(screen);
    HBITMAP colour = CreateCompatibleBitmap(screen, size, size), mask = CreateBitmap(size, size, 1, 1, NULL);
    HBITMAP old = SelectObject(m, colour);
    ICONINFO info = { TRUE, 0, 0, mask, colour };
    HICON icon;
    draw_hat(m, 0, 0, size, size, PAPER_T, PAPER_B);
    SelectObject(m, mask);
    PatBlt(m, 0, 0, size, size, BLACKNESS);
    SelectObject(m, old);
    icon = CreateIconIndirect(&info);
    DeleteObject(colour); DeleteObject(mask);
    DeleteDC(m);
    ReleaseDC(NULL, screen);
    return icon;
}
static void text_at(HDC dc, HFONT font, COLORREF colour, int x, int y, const wchar_t *text) {
    SelectObject(dc, font);
    SetTextColor(dc, colour);
    TextOutW(dc, x, y, text, lstrlenW(text));
}
static void draw_header(HDC dc, int width) {
    wchar_t title[256], line[300];
    gradient(dc, 0, 0, width, S(92), PAPER_T, PAPER_B);
    draw_hat(dc, S(22), S(15), S(76), S(62), RGB(255, 232, 142), RGB(255, 243, 196));
    SetBkMode(dc, TRANSPARENT);
    text_at(dc, g_title, INK, S(112), S(4), L"The Little Girl in the Yellow Hat");
    utf8_to_wide(g_games[g_selected].title, title, 256);
    text_at(dc, g_gamefont, COAT, S(113), S(34), title);
    utf8_to_wide(g_games[g_selected].subtitle[0] ? g_games[g_selected].subtitle : g_games[g_selected].title, line, 256);
    swprintf(line, 300, L"%d \u00B7 %ls", g_games[g_selected].year, line);
    text_at(dc, g_yearfont, RGB(80, 84, 100), S(113), S(62), line);
}
static void make_header(void) {
    RECT rc;
    HDC wdc, m;
    HBITMAP old;
    GetClientRect(g_wnd, &rc);
    g_header_width = rc.right - S(SIDEBAR);
    if (g_header_width < S(200)) g_header_width = S(200);
    wdc = GetDC(g_wnd);
    m = CreateCompatibleDC(wdc);
    if (g_header) DeleteObject(g_header);
    g_header = CreateCompatibleBitmap(wdc, g_header_width, S(92));
    old = SelectObject(m, g_header);
    draw_header(m, g_header_width);
    GdiFlush();
    SelectObject(m, old);
    DeleteDC(m);
    ReleaseDC(g_wnd, wdc);
}
static void paint(HDC dc) {
    RECT rc;
    int state = SaveDC(dc);
    HDC m = CreateCompatibleDC(dc);
    HBITMAP old = SelectObject(m, g_header);
    HPEN rule = CreatePen(PS_SOLID, 1, RGB(222, 222, 222));
    HBRUSH side = CreateSolidBrush(SIDE);
    GetClientRect(g_wnd, &rc);
    FillRect(dc, &rc, g_white);
    {
        RECT sb = { 0, 0, S(SIDEBAR), rc.bottom };
        FillRect(dc, &sb, side);
    }
    BitBlt(dc, S(SIDEBAR), 0, g_header_width, S(92), m, 0, 0, SRCCOPY);
    SelectObject(m, old);
    DeleteDC(m);
    SelectObject(dc, rule);
    MoveToEx(dc, S(SIDEBAR), 0, NULL); LineTo(dc, S(SIDEBAR), rc.bottom);
    MoveToEx(dc, S(SIDEBAR), S(92), NULL); LineTo(dc, rc.right, S(92));
    MoveToEx(dc, 0, S(FOOT_Y), NULL); LineTo(dc, rc.right, S(FOOT_Y));
    SelectObject(dc, g_bold);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, INK);
    TextOutW(dc, S(16), S(14), L"Library", 7);
    SelectObject(dc, g_small);
    SetTextColor(dc, RGB(100, 104, 118));
    TextOutW(dc, S(16), S(42), L"ADVENTURES", 10);
    RestoreDC(dc, state);
    DeleteObject(rule);
    DeleteObject(side);
}
static void draw_badge(HDC dc, int i, int x, int y) {
    GameBadge b = badge_for(i);
    const wchar_t *text = b == BADGE_READY ? L"Ready" : b == BADGE_BUILD ? L"Build" : b == BADGE_ADD ? L"Add disc" : L"Checking";
    COLORREF colour = b == BADGE_READY ? GREEN : b == BADGE_BUILD ? ORANGE : RGB(110, 112, 122);
    COLORREF fill = b == BADGE_READY ? RGB(226, 244, 231) : b == BADGE_BUILD ? RGB(250, 236, 218) : RGB(234, 234, 238);
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ ob = SelectObject(dc, brush), op = SelectObject(dc, pen);
    RECT r = { x, y, x + S(50), y + S(18) };
    SetBkMode(dc, TRANSPARENT);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(9), S(9));
    SelectObject(dc, g_small);
    SetTextColor(dc, colour);
    DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(brush); DeleteObject(pen);
}
static void draw_library(const DRAWITEMSTRUCT *d) {
    int i = d->itemID == (UINT)-1 ? -1 : (int)SendMessageW(g_library, LB_GETITEMDATA, d->itemID, 0);
    RECT r = d->rcItem, text;
    HBRUSH fill;
    wchar_t title[256], year[16];
    if (i < 0 || i >= g_ngames) return;
    fill = CreateSolidBrush((d->itemState & ODS_SELECTED) ? RGB(226, 232, 246) : SIDE);
    FillRect(d->hDC, &r, fill);
    DeleteObject(fill);
    SetBkMode(d->hDC, TRANSPARENT);
    text = r; text.left += S(10); text.right -= S(60); text.top += S(3);
    SelectObject(d->hDC, g_font);
    SetTextColor(d->hDC, INK);
    utf8_to_wide(g_games[i].title, title, 256);
    DrawTextW(d->hDC, title, -1, &text, DT_WORDBREAK | DT_END_ELLIPSIS);
    swprintf(year, 16, L"%d", g_games[i].year);
    SelectObject(d->hDC, g_small);
    SetTextColor(d->hDC, RGB(110, 112, 122));
    TextOutW(d->hDC, r.left + S(10), r.bottom - S(19), year, lstrlenW(year));
    draw_badge(d->hDC, i, r.right - S(58), r.top + S(7));
}
static void draw_play(const DRAWITEMSTRUCT *d) {
    RECT r = d->rcItem;
    wchar_t text[32];
    int off = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED;
    HBRUSH fill = CreateSolidBrush(off ? RGB(236, 236, 236) : down ? RGB(232, 184, 20) : HAT);
    HPEN edge = CreatePen(PS_SOLID, S(1), off ? RGB(200, 200, 200) : INK);
    HGDIOBJ b = SelectObject(d->hDC, fill), p = SelectObject(d->hDC, edge);
    FillRect(d->hDC, &r, g_white);
    RoundRect(d->hDC, r.left, r.top, r.right, r.bottom, S(10), S(10));
    GetWindowTextW(d->hwndItem, text, 32);
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, off ? RGB(150, 150, 150) : INK);
    SelectObject(d->hDC, g_playfont);
    DrawTextW(d->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (d->itemState & ODS_FOCUS && !(d->itemState & ODS_NOFOCUSRECT)) { InflateRect(&r, -S(4), -S(4)); DrawFocusRect(d->hDC, &r); }
    SelectObject(d->hDC, b); SelectObject(d->hDC, p);
    DeleteObject(fill); DeleteObject(edge);
}

static void snapshot(const wchar_t *file) {
    RECT rc;
    int w, h, stride;
    HDC wdc, m;
    HBITMAP bmp, old;
    BITMAPINFO bi = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biPlanes = 1, .biBitCount = 24, .biCompression = BI_RGB } };
    BITMAPFILEHEADER fh = { 0x4D42, 0, 0, 0, 0 };
    unsigned char *px;
    FILE *f;
    GetClientRect(g_wnd, &rc);
    w = rc.right; h = rc.bottom; stride = (w * 3 + 3) & ~3;
    wdc = GetDC(g_wnd); m = CreateCompatibleDC(wdc);
    bmp = CreateCompatibleBitmap(wdc, w, h); old = SelectObject(m, bmp);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;
    fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader;
    fh.bfSize = fh.bfOffBits + (DWORD)stride * h;
    px = malloc((size_t)stride * h);
    PrintWindow(g_wnd, m, PW_CLIENTONLY | 2 /* PW_RENDERFULLCONTENT */);
    SelectObject(m, old);
    GetDIBits(m, bmp, 0, h, px, &bi, DIB_RGB_COLORS);
    if ((f = _wfopen(file, L"wb"))) {
        fwrite(&fh, sizeof fh, 1, f); fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f); fwrite(px, 1, (size_t)stride * h, f);
        fclose(f);
    }
    free(px);
    DeleteObject(bmp); DeleteDC(m); ReleaseDC(g_wnd, wdc);
}

/* ---- the window --------------------------------------------------------- */

static HWND control(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id, HFONT font) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, 0);
    return c;
}
static HWND label(const wchar_t *text, int x, int y, int w, int h, int id, HFONT font) { return control(L"STATIC", text, SS_NOPREFIX, x, y, w, h, id, font); }
static HWND checkbox(const wchar_t *text, int x, int y, int w, int id) { return control(L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, w, 22, id, g_font); }
static HWND dropdown(int x, int y, int w, int id) { return control(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, x, y, w, 200, id, g_font); }

/* A library on the left, and for the chosen game its disc, saves and
 * settings on the right. */
static void create(void) {
    const int L = 254, LB = L + 276, R = 638, RD = R + 196, RW = 374;
    int i;
    g_library = control(WC_LISTBOXW, L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
                        8, 64, SIDEBAR - 16, 354, ID_LIBRARY, g_font);
    g_add = control(L"BUTTON", L"Add Disc\u2026", BS_PUSHBUTTON | WS_TABSTOP, 8, 430, SIDEBAR - 16, 30, ID_ADD, g_font);
    for (i = 0; i < g_ngames; i++) {
        LRESULT at = SendMessageW(g_library, LB_ADDSTRING, 0, (LPARAM)L"");
        SendMessageW(g_library, LB_SETITEMDATA, (WPARAM)at, (LPARAM)i);
    }

    label(L"Game disc", L, 108, 280, 18, ID_TEXT, g_bold);
    g_disc_status = label(L"", L, 130, 306, 18, ID_DISC_STATUS, g_font);
    g_disc_path = control(L"STATIC", L"", SS_NOPREFIX | SS_PATHELLIPSIS, L, 149, 306, 18, ID_HINT, g_font);
    g_choose = control(L"BUTTON", L"Choose\u2026", BS_PUSHBUTTON | WS_TABSTOP, LB, 130, 90, 28, ID_CHOOSE, g_font);
    g_engine_status = label(L"", L, 180, 306, 18, ID_ENGINE_STATUS, g_font);
    g_engine_hint = label(L"The game's program is translated to native code from your disc, on this PC.", L, 199, 306, 32, ID_HINT, g_font);
    g_build = control(L"BUTTON", L"Build", BS_PUSHBUTTON | WS_TABSTOP, LB, 180, 90, 28, ID_BUILD, g_font);

    label(L"Saved games", L, 244, 280, 18, ID_TEXT, g_bold);
    g_open = control(L"BUTTON", L"Open folder", BS_PUSHBUTTON | WS_TABSTOP, LB, 238, 90, 26, ID_OPEN, g_font);
    g_saves = control(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, L, 270, 366, 150, ID_SAVES, g_font);
    SendMessageW(g_saves, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    {
        LVCOLUMNW col = { .mask = LVCF_TEXT | LVCF_WIDTH, .cx = S(160), .pszText = L"Name" };
        SendMessageW(g_saves, LVM_INSERTCOLUMNW, 0, (LPARAM)&col);
        col.cx = S(176); col.pszText = L"Saved";
        SendMessageW(g_saves, LVM_INSERTCOLUMNW, 1, (LPARAM)&col);
    }
    label(L"Each name signed into the book has its own game: sign in with it again and choose \u201Cold game\u201D.", L, 426, 366, 34, ID_HINT, g_font);

    label(L"Starting up", R, 108, 280, 18, ID_TEXT, g_bold);
    g_skip = checkbox(L"Skip the opening movies", R, 130, RW, ID_SKIP);
    g_name = checkbox(L"Fill in my name on the sign-in book", R, 156, RW, ID_NAME);
    g_full = checkbox(L"Start in full screen", R, 182, RW, ID_FULL);
    g_pad = checkbox(L"Play with a game controller", R, 208, RW, ID_PAD);
    g_ptr = checkbox(L"Use the game's own mouse pointers", R, 234, RW, ID_PTR);

    label(L"Picture", R, 270, 280, 18, ID_TEXT, g_bold);
    g_smooth = checkbox(L"Smooth the painting", R, 292, RW, ID_SMOOTH);
    g_xbr = checkbox(L"Redraw edges at twice the size (xBR)", R, 318, RW, ID_XBR);
    label(L"Scaling", R, 349, 180, 18, ID_TEXT, g_font);
    g_scale = dropdown(RD, 345, 160, ID_SCALE);
    label(L"Beside the picture", R, 379, 180, 18, ID_TEXT, g_font);
    g_bars = dropdown(RD, 375, 160, ID_BARS);
    for (i = 0; i < 5; i++) SendMessageW(g_scale, CB_ADDSTRING, 0, (LPARAM)SCALE_LABELS[i]);
    SendMessageW(g_bars, CB_ADDSTRING, 0, (LPARAM)L"Soft blur");
    SendMessageW(g_bars, CB_ADDSTRING, 0, (LPARAM)L"Black");
    label(L"Smoothing melts the 256-colour speckle into washes of paint; xBR takes the stair-steps out of slanted lines. These settings are shared.", R, 414, RW, 34, ID_HINT, g_font);

    g_status = label(L"", 24, FOOT_Y + 12, 850, 34, ID_HINT, g_font);
    g_play = control(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 896, FOOT_Y + 10, 120, 36, ID_PLAY, g_playfont);
}
static void select_game(int i) {
    if (i < 0 || i >= g_ngames || i == g_selected) return;
    g_selected = i;
    g_selecting = 1;
    SendMessageW(g_library, LB_SETCURSEL, (WPARAM)i, 0);
    g_selecting = 0;
    load_settings(1);
    load_saves();
    make_header();
    InvalidateRect(g_wnd, NULL, TRUE);
    update();
}
static LRESULT CALLBACK wndproc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PLAY: play(); return 0;
        case ID_CHOOSE:
        case ID_ADD: {
            RECT r;
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, IDM_IMAGE, L"Disc image (.iso or .zip)\u2026");
            AppendMenuW(menu, MF_STRING, IDM_FOLDER, L"Folder with the disc's files\u2026");
            GetWindowRect(LOWORD(wp) == ID_ADD ? g_add : g_choose, &r);
            TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, wnd, NULL);
            DestroyMenu(menu);
            return 0;
        }
        case IDM_IMAGE: choose_image(); return 0;
        case IDM_FOLDER: choose_folder(); return 0;
        case ID_BUILD: build_engine(g_selected); return 0;
        case ID_OPEN: {
            wchar_t dir[MAX_PATH];
            if (!strcmp(game_now()->save_format, "mate_sav5")) swprintf(dir, MAX_PATH, L"%ls\\MATE\\MAD320", g_game_dir[g_selected]);
            else swprintf(dir, MAX_PATH, L"%ls\\CWONDERS\\MADEURO", g_game_dir[g_selected]);
            if (!dir_exists(dir)) lstrcpynW(dir, g_game_dir[g_selected], MAX_PATH);
            SHCreateDirectoryExW(NULL, g_game_dir[g_selected], NULL);
            ShellExecuteW(wnd, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
            return 0;
        }
        case ID_LIBRARY:
            if (HIWORD(wp) == LBN_SELCHANGE && !g_selecting) {
                int i = (int)SendMessageW(g_library, LB_GETCURSEL, 0, 0);
                if (i != LB_ERR) {
                    select_game(i);
                    if (disc_valid(i) && g_engine_ok[i] < 0) check_engine(i, 0);
                }
            }
            return 0;
        case ID_SKIP: case ID_NAME: case ID_FULL: case ID_PAD: case ID_PTR: case ID_SMOOTH: case ID_XBR:
            if (HIWORD(wp) == BN_CLICKED) { save_settings(); update(); }
            return 0;
        case ID_SCALE: case ID_BARS:
            if (HIWORD(wp) == CBN_SELCHANGE) { save_settings(); update(); }
            return 0;
        }
        break;
    case WM_UNPACKED:
        unpacked((int)wp, (int)lp - 1);
        return 0;
    case WM_CHECKED:
        engine_checked((int)wp, (int)lp - 1);
        return 0;
    case WM_BUILT:
        built((int)wp, (int)lp - 1);
        return 0;
    case WM_PLAYED:
        played((int)wp);
        return 0;
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *m = (MEASUREITEMSTRUCT *)lp;
        if (m->CtlID == ID_LIBRARY) { m->itemHeight = S(50); return TRUE; }
        break;
    }
    case WM_DRAWITEM:
        if (wp == ID_PLAY) { draw_play((const DRAWITEMSTRUCT *)lp); return TRUE; }
        if (wp == ID_LIBRARY) { draw_library((const DRAWITEMSTRUCT *)lp); return TRUE; }
        break;
    case WM_TIMER:
        if (wp == TIMER_SNAPSHOT) {
            int checking = 0;
            for (int i = 0; i < g_ngames; i++) if (disc_valid(i) && g_engine_ok[i] < 0) checking = 1;
            if (!g_busy && !g_building && !checking) {
                KillTimer(wnd, TIMER_SNAPSHOT);
                RedrawWindow(wnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
                GdiFlush();
                snapshot(g_snapshot);
                DestroyWindow(wnd);
            }
        }
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        int id = GetDlgCtrlID((HWND)lp);
        SetBkColor(dc, RGB(255, 255, 255));
        SetTextColor(dc, id == ID_HINT ? GREY
                       : id == ID_DISC_STATUS ? (disc_valid(g_selected) && !g_busy ? GREEN : RGB(0, 0, 0))
                       : id == ID_ENGINE_STATUS ? (g_building ? RGB(0, 0, 0) : g_engine_ok[g_selected] == 1 ? GREEN : g_engine_ok[g_selected] == 0 ? ORANGE : GREY)
                       : RGB(0, 0, 0));
        return (LRESULT)g_white;
    }
    case WM_CTLCOLORLISTBOX:
        SetBkColor((HDC)wp, SIDE);
        return (LRESULT)g_side;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        paint(BeginPaint(wnd, &ps));
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: paint((HDC)wp); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

static HFONT font(const wchar_t *face, int px, int weight, int italic) {
    return CreateFontW(-S(px), 0, 0, 0, weight, italic, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}
static void read_note(const wchar_t *dir, const wchar_t *name, wchar_t *out) {
    wchar_t path[MAX_PATH + 32];
    char line[MAX_PATH * 2] = "";
    FILE *f;
    swprintf(path, MAX_PATH + 32, L"%ls\\%ls", dir, name);
    out[0] = 0;
    if (!(f = _wfopen(path, L"rb"))) return;
    if (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        MultiByteToWideChar(CP_UTF8, 0, line, -1, out, MAX_PATH);
        for (wchar_t *p = out; *p; p++) if (*p == L'/') *p = L'\\';
    }
    fclose(f);
}

/* The catalog beside the launcher, in its kit, or in a checkout. */
static void load_catalog(void) {
    wchar_t paths[5][MAX_PATH];
    path_join(paths[0], MAX_PATH, g_here, L"catalog.json");
    path_join(paths[1], MAX_PATH, g_kit, L"catalog.json");
    path_join(paths[2], MAX_PATH, g_root, L"games\\catalog.json");
    path_join(paths[3], MAX_PATH, g_cwd, L"games\\catalog.json");
    paths[4][0] = 0;
    for (int k = 0; k < 4; k++) {
        FILE *f;
        long size;
        char *text;
        const char *p;
        if (!paths[k][0] || !(f = _wfopen(paths[k], L"rb"))) continue;
        fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
        if (size <= 0) { fclose(f); continue; }
        text = malloc((size_t)size + 1);
        if (!text) { fclose(f); continue; }
        size = (long)fread(text, 1, (size_t)size, f);
        fclose(f);
        text[size] = 0;
        p = strstr(text, "\"games\"");
        if (p && (p = strchr(p, '['))) {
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
        }
        free(text);
        if (g_ngames > 0) return;
    }
    fallback_catalog();
}
static void set_up_paths(void) {
    wchar_t appdata[MAX_PATH] = L".", legacy[MAX_PATH], name[128];
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (!GetEnvironmentVariableW(L"MADELINE_SAVE_DIR", g_override, MAX_PATH) || !g_override[0]) g_have_override = 0;
    else g_have_override = 1;
    if (g_have_override) lstrcpynW(g_data_root, g_override, MAX_PATH);
    else path_join(g_data_root, MAX_PATH, appdata, L"TheLittleGirlInTheYellowHat");
    path_join(g_global_ini, MAX_PATH, g_data_root, L"settings.ini");
    for (int i = 0; i < g_ngames; i++) {
        if (g_have_override) {
            utf8_to_wide(g_games[i].id, name, 128);
            swprintf(g_game_dir[i], MAX_PATH, L"%ls\\games\\%ls", g_data_root, name);
        } else if (g_games[i].legacy_windows[0]) {
            utf8_to_wide(g_games[i].legacy_windows, name, 128);
            path_join(legacy, MAX_PATH, appdata, name);
            lstrcpynW(g_game_dir[i], legacy, MAX_PATH);
        } else {
            utf8_to_wide(g_games[i].id, name, 128);
            swprintf(g_game_dir[i], MAX_PATH, L"%ls\\games\\%ls", g_data_root, name);
        }
        path_join(g_game_ini[i], MAX_PATH, g_game_dir[i], L"madeline.ini");
        g_discs[i][0] = 0;
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show) {
    wchar_t given[MAX_PATH] = L"", given_id[64] = L"", kit_json[MAX_PATH + 16];
    int select = -1;
    int argc = 0;
    wchar_t **argv;
    (void)prev; (void)cmdline;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; i++) {
        if (!wcscmp(argv[i], L"--snapshot") && i + 1 < argc) lstrcpynW(g_snapshot, argv[++i], MAX_PATH);
        else if (!wcscmp(argv[i], L"--game") && i + 1 < argc) lstrcpynW(given_id, argv[++i], 64);
        else if (argv[i][0] != L'-') GetFullPathNameW(argv[i], MAX_PATH, given, NULL);
    }

    GetModuleFileNameW(NULL, g_here, MAX_PATH);
    if (wcsrchr(g_here, L'\\')) *wcsrchr(g_here, L'\\') = 0;
    GetCurrentDirectoryW(MAX_PATH, g_cwd);
    read_note(g_here, L"source-root.txt", g_root);
    read_note(g_here, L"msys-root.txt", g_msys);
    {
        wchar_t makefile[MAX_PATH + 16];
        swprintf(makefile, MAX_PATH + 16, L"%ls\\Makefile", g_root);
        if (!file_exists(makefile)) g_root[0] = 0;
    }
    if (!GetEnvironmentVariableW(L"MADELINE_KIT", g_kit, MAX_PATH) || !g_kit[0]) path_join(g_kit, MAX_PATH, g_here, L"kit");
    swprintf(kit_json, MAX_PATH + 16, L"%ls\\kit.json", g_kit);
    if (!file_exists(kit_json)) g_kit[0] = 0;

    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);     /* the folder chooser needs it */
    HDC screen = GetDC(NULL);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(NULL, screen);
    g_font = font(L"Segoe UI", 12, FW_NORMAL, 0);
    g_bold = font(L"Segoe UI", 13, FW_SEMIBOLD, 0);
    g_title = font(L"Georgia", 23, FW_BOLD, 0);
    g_gamefont = font(L"Georgia", 16, FW_BOLD, 0);
    g_yearfont = font(L"Segoe UI", 11, FW_NORMAL, 0);
    g_small = font(L"Segoe UI", 9, FW_SEMIBOLD, 0);
    g_playfont = font(L"Segoe UI", 15, FW_SEMIBOLD, 0);
    g_white = CreateSolidBrush(RGB(255, 255, 255));
    g_side = CreateSolidBrush(SIDE);

    load_catalog();
    set_up_paths();
    for (int i = 0; i < g_ngames; i++) g_engine_ok[i] = -1;
    if (given_id[0]) {
        char id[64];
        WideCharToMultiByte(CP_UTF8, 0, given_id, -1, id, sizeof id, NULL, NULL);
        select = game_index(id);
    }
    g_selected = select >= 0 ? select : 0;
    for (int i = 0; i < g_ngames; i++) {
        Ini ini;
        char cd[MAX_PATH * 2];
        ini_load(&ini, g_game_ini[i]);
        if (ini_get(&ini, "cd", cd, sizeof cd)) ansi_to_wide(cd, g_discs[i], MAX_PATH);
        for (wchar_t *p = g_discs[i]; *p; p++) if (*p == L'/') *p = L'\\';
        ini_free(&ini);
    }

    WNDCLASSEXW wc = { .cbSize = sizeof wc, .lpfnWndProc = wndproc, .hInstance = inst, .hCursor = LoadCursorW(NULL, IDC_ARROW),
        .hbrBackground = g_white, .lpszClassName = L"YellowHatLauncher",
        .hIcon = hat_icon(GetSystemMetrics(SM_CXICON)), .hIconSm = hat_icon(GetSystemMetrics(SM_CXSMICON)) };
    RegisterClassExW(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r = { 0, 0, S(1040), S(FOOT_Y + 62) }, work;
    AdjustWindowRectEx(&r, style, FALSE, 0);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, TITLE, style,
        work.left + (work.right - work.left - (r.right - r.left)) / 2, work.top + (work.bottom - work.top - (r.bottom - r.top)) / 2,
        r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    make_header();
    create();
    SendMessageW(g_library, LB_SETCURSEL, (WPARAM)g_selected, 0);
    load_settings(1);
    load_saves();
    update();
    if (given[0]) {
        if (dir_exists(given)) use_folder(given); else use_image(given);
    } else {
        for (int i = 0; i < g_ngames; i++) if (disc_valid(i)) check_engine(i, 0);
    }
    ShowWindow(g_wnd, g_snapshot[0] ? SW_SHOWNOACTIVATE : show);
    UpdateWindow(g_wnd);
    SetFocus(g_play);
    if (g_snapshot[0]) SetTimer(g_wnd, TIMER_SNAPSHOT, 700, NULL);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(g_wnd, &m)) continue;      /* Tab between the controls, Enter for Play */
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
