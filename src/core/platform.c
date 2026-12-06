/*
 * platform.c - the few things that differ between the systems this runs on:
 * where the player's files are kept, and making a folder.
 *
 * The app's own folder, shared by every game it plays (settings.ini, the
 * settings they share; games/<id> for a game that has no folder of its own):
 *
 *   macOS    ~/Library/Application Support/TheLittleGirlInTheYellowHat
 *   Linux    $XDG_DATA_HOME/the-little-girl-in-the-yellow-hat  (~/.local/share/...)
 *   Windows  %APPDATA%\TheLittleGirlInTheYellowHat
 *
 * A game that was played before there were several keeps its old folder
 * (European Adventures: MadelineEuropeanAdventures, on Linux
 * madeline-european-adventures), so its saves stay where they are.
 * MADELINE_SAVE_DIR overrides all of it (the tests use it).
 *
 * And, for a system with neither a print dialog of ours (src/mac) nor
 * ShellExecute (src/win): opening a printed page's PDF.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "core.h"

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#define make_dir(p) mkdir(p, 0755)
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

/* The folder for the app (dir: its name on macOS and Windows; linux: on Linux),
 * or a game's legacy one, under the system's place for such things. */
static void system_dir(char *out, size_t n, const char *dir, const char *linux_dir) {
#if defined(_WIN32)
    const char *base = getenv("APPDATA");
    (void)linux_dir;
    snprintf(out, n, "%s\\%s", base && *base ? base : ".", dir);
#elif defined(__APPLE__)
    const char *home = getenv("HOME");
    (void)linux_dir;
    snprintf(out, n, "%s/Library/Application Support/%s", home && *home ? home : ".", dir);
#else
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    (void)dir;
    if (xdg && *xdg) snprintf(out, n, "%s/%s", xdg, linux_dir);
    else snprintf(out, n, "%s/.local/share/%s", home && *home ? home : ".", linux_dir);
#endif
}

void madeline_global_data_dir(char *out, size_t n) {
    system_dir(out, n, "TheLittleGirlInTheYellowHat", "the-little-girl-in-the-yellow-hat");
}

void madeline_game_data_dir(const madeline_game_t *game, char *out, size_t n) {
    const char *over = getenv("MADELINE_SAVE_DIR");
    if (over && *over) { snprintf(out, n, "%s", over); return; }
#if defined(_WIN32) || defined(__APPLE__)
    const char *legacy = game ? game->legacy_dir_mac_win : NULL;
#else
    const char *legacy = game ? game->legacy_dir_linux : NULL;
#endif
    if (legacy && *legacy) { system_dir(out, n, legacy, legacy); return; }
    char root[1024];
    madeline_global_data_dir(root, sizeof root);
    snprintf(out, n, "%s/games/%s", root, game && game->id ? game->id : "unknown");
}

/* Make a folder and any missing ones above it. */
void madeline_make_dirs(const char *path) {
    char tmp[2048];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/' && *p != '\\') continue;
        char c = *p;
        *p = 0;
        make_dir(tmp);
        *p = c;
    }
    make_dir(tmp);
}

/* A printed page (print.c) on Linux and the like: the desktop's PDF viewer,
 * which has the print dialog. Not yet run anywhere (docs/briefs/04). */
#if !defined(_WIN32) && !defined(__APPLE__)
int madeline_print_hand_over(const char *pdf, const char *title) {
    char *const argv[] = { "xdg-open", (char *)pdf, NULL };
    pid_t pid;
    int status = 0;
    (void)title;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) return 0;
    return waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;   /* it returns once the viewer is started */
}
#endif
