/*
 * mate.c - Madeline and the Magnificent Puppet Show (Creative Wonders /
 * Vortex Media Arts, 1995).
 *
 * The game's own code (MATE.EXE, a 185 KB Borland C++ Win16 NE) is lifted to
 * C by pcrecomp's tools/ne (scripts/lift_mate.sh) and run by the Win16
 * runtime (src/runtime/win16). This file is what is particular to this game
 * (docs/NOTES-MATE.md): what its installer left in the registry, and the
 * files it copied to the hard disk, which the game expects to find there.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <limits.h>
#include <sys/stat.h>
#include "win16_rt.h"

static const madeline_game_t k_game = {
    .id = "puppet-show",
    .title = "Madeline and the Magnificent Puppet Show",
    .exe_relpath = "MATE/MATE.EXE",
    .legacy_dir_mac_win = NULL,
    .legacy_dir_linux = NULL,
};

/* The registry, as INSTALL.W16 left it: HKEY_CLASSES_ROOT\Madeline\<name>,
 * each a key's default value. CDPATH and HDPATH are where the game looks for
 * the disc's files and its own (music, saves, the pictures being painted);
 * C:\MATE is in the data folder. They are short on purpose: the game reads
 * them into buffers 128 bytes apart, and a longer path overwrites the next.
 * Processor 586 is "Pentium (larger movies)"; the other three are literals
 * the installer always writes. The game reads them without checking, so all
 * must be there. */
static const struct { const char *key, *value; } k_registry[] = {
    { "Madeline\\CDPATH", "D:\\MATE" },
    { "Madeline\\HDPATH", "C:\\MATE" },
    { "Madeline\\Processor", "586" },
    { "Madeline\\rdSize", "330" },
    { "Madeline\\rdTime", "120" },
    { "Madeline\\CBuffer", "3500000" },
};
static int registry(const char *key, char *out, size_t n) {
    for (size_t i = 0; i < sizeof k_registry / sizeof *k_registry; i++)
        if (!strcasecmp(key, k_registry[i].key)) { snprintf(out, n, "%s", k_registry[i].value); return 1; }
    return 0;
}

/* What the installer copies to HDPATH (INSTALL.INF): the four tunes, the six
 * pictures the painting screens start from, and five blank saved games. They
 * come from the player's own disc, into the data folder, the first time only:
 * a file that is there (a saved game) is never replaced. */
static const char *const k_seed[] = {
    "MAD010\\MAD1.MID", "MAD010\\MAD2.MID", "MAD010\\MAD3.MID", "MAD010\\MAD5.MID",
    "MAD260\\SCRN261.BMP", "MAD260\\SCRN262.BMP", "MAD260\\SCRN263.BMP",
    "MAD260\\SCRN264.BMP", "MAD260\\SCRN265.BMP", "MAD260\\SCRN266.BMP",
    "MAD320\\MAD01.SAV", "MAD320\\MAD02.SAV", "MAD320\\MAD03.SAV", "MAD320\\MAD04.SAV", "MAD320\\MAD05.SAV",
};
static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb"), *out;
    char buf[65536];
    size_t n;
    int ok = 1;
    if (!in) return 0;
    out = fopen(to, "wb");
    if (!out) { fclose(in); return 0; }
    for (;;) {
        n = fread(buf, 1, sizeof buf, in);
        if (n && fwrite(buf, 1, n, out) != n) { ok = 0; break; }
        if (n < sizeof buf) { if (ferror(in)) ok = 0; break; }
    }
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    if (!ok) remove(to);
    return ok;
}
static void seed(const char *data_dir) {
    int copied = 0;
    for (size_t i = 0; i < sizeof k_seed / sizeof *k_seed; i++) {
        char dos[64], from[PATH_MAX + 64], to[PATH_MAX + 64], dir[PATH_MAX + 64];
        struct stat st;
        snprintf(dos, sizeof dos, "C:\\MATE\\%s", k_seed[i]);
        if (w16_host_path(dos, to, sizeof to, 0) && stat(to, &st) == 0) continue;     /* there already, in any case */
        snprintf(dos, sizeof dos, "D:\\MATE\\%s", k_seed[i]);
        if (!w16_host_path(dos, from, sizeof from, 0)) { fprintf(stderr, "madeline: %s is not on the disc\n", dos); continue; }
        snprintf(to, sizeof to, "%s/MATE/%s", data_dir, k_seed[i]);
        for (char *c = to + strlen(data_dir); *c; c++) if (*c == '\\') *c = '/';
        snprintf(dir, sizeof dir, "%s", to);
        *strrchr(dir, '/') = 0;
        madeline_make_dirs(dir);
        if (copy_file(from, to)) copied++;
        else fprintf(stderr, "madeline: could not copy %s to %s\n", from, to);
    }
    if (copied) fprintf(stderr, "madeline: %d files from the disc copied to %s/MATE, as the installer would\n", copied, data_dir);
}

static void prepare(const char *data_dir, const char *disc, int skip_intro) {
    (void)disc; (void)skip_intro;
    char mate[PATH_MAX + 64];
    snprintf(mate, sizeof mate, "%s/MATE", data_dir);
    madeline_make_dirs(mate);
    seed(data_dir);
}

static const madeline_win16_hooks_t k_hooks = {
    .registry = registry,
    .prepare = prepare,
};

int main(int argc, char **argv) {
    return madeline_win16_main(&k_game, &k_hooks, argc, argv);
}
