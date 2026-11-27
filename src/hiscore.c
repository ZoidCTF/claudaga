#include "hiscore.h"

#include <stdio.h>
#include <string.h>

#include <SDL.h>

const char HISCORE_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";

static HiScore s_best;
static char    s_path[512];
static bool    s_loaded = false;
static bool    s_write  = true;

static void clean_name(char *out, const char *in)
{
    int n = 0;
    for (; *in && n < HISCORE_NAME_LEN; ++in) {
        char c = *in;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (!strchr(HISCORE_CHARS, c)) continue;
        if (c == ' ' && n == 0) continue;
        out[n++] = c;
    }
    while (n > 0 && out[n - 1] == ' ') --n;
    out[n] = 0;
}

static void read_file(void)
{
    s_best.score   = 0;
    s_best.name[0] = 0;
    if (!s_path[0]) return;

    FILE *f = fopen(s_path, "r");
    if (!f) return;

    char line[64];
    int  v = 0;
    if (fgets(line, sizeof line, f) && sscanf(line, "%d", &v) == 1 && v > 0) {
        s_best.score = v;
        if (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            clean_name(s_best.name, line);
        }
    }
    fclose(f);
}

void hiscore_load(void)
{
    if (s_loaded) return;
    s_loaded = true;

    char *pref = SDL_GetPrefPath("Claudaga", "Claudaga");
    if (pref) {
        snprintf(s_path, sizeof s_path, "%shighscore", pref);
        SDL_free(pref);
    }
    read_file();
}

const HiScore *hiscore_get(void)
{
    return &s_best;
}

void hiscore_set(int score, const char *name)
{
    s_best.score = score;
    clean_name(s_best.name, name ? name : "");
    if (!s_write || !s_path[0]) return;

    FILE *f = fopen(s_path, "w");
    if (!f) return;
    fprintf(f, "%d\n%s\n", s_best.score, s_best.name);
    fclose(f);
}

void hiscore_keep_off_disk(void)
{
    s_write = false;
}

void hiscore_use_file(const char *path)
{
    snprintf(s_path, sizeof s_path, "%s", path);
    s_loaded = true;
    s_write  = true;
    read_file();
}
