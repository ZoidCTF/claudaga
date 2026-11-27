#include "hiscore.h"

#include <stdio.h>
#include <string.h>

#include <SDL.h>

const char HISCORE_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";

static HiScore s_table[HISCORE_COUNT];
static int     s_count;
static int     s_next_id = 1;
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

int hiscore_place(int score)
{
    if (score <= 0) return -1;
    int at = 0;
    while (at < s_count && s_table[at].score >= score) ++at;
    return at < HISCORE_COUNT ? at : -1;
}

/* Opens a gap at the score's place and returns the entry to fill, or NULL. */
static HiScore *make_room(int score)
{
    int at = hiscore_place(score);
    if (at < 0) return NULL;
    if (s_count < HISCORE_COUNT) ++s_count;
    for (int i = s_count - 1; i > at; --i) s_table[i] = s_table[i - 1];
    memset(&s_table[at], 0, sizeof s_table[at]);
    s_table[at].score = score;
    return &s_table[at];
}

/* Entries are placed one at a time rather than trusted to be in order, so a
   file somebody edited by hand still comes out sorted and capped. */
static void read_file(void)
{
    s_count = 0;
    if (!s_path[0]) return;

    FILE *f = fopen(s_path, "r");
    if (!f) return;

    char line[64];
    while (fgets(line, sizeof line, f)) {
        int  v = 0;
        bool scored = sscanf(line, "%d", &v) == 1;

        char name[HISCORE_NAME_LEN + 1] = "";
        if (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            clean_name(name, line);
        }
        HiScore *e = scored ? make_room(v) : NULL;
        if (e) memcpy(e->name, name, sizeof name);
    }
    fclose(f);
}

static void write_file(void)
{
    if (!s_write || !s_path[0]) return;

    FILE *f = fopen(s_path, "w");
    if (!f) return;
    for (int i = 0; i < s_count; ++i) {
        fprintf(f, "%d\n%s\n", s_table[i].score, s_table[i].name);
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

int hiscore_count(void)
{
    return s_count;
}

const HiScore *hiscore_entry(int place)
{
    return (place >= 0 && place < s_count) ? &s_table[place] : NULL;
}

int hiscore_best(void)
{
    return s_count > 0 ? s_table[0].score : 0;
}

int hiscore_add(int score)
{
    HiScore *e = make_room(score);
    if (!e) return 0;
    e->id = s_next_id++;
    write_file();
    return e->id;
}

int hiscore_place_of(int id)
{
    if (id == 0) return -1;
    for (int i = 0; i < s_count; ++i) {
        if (s_table[i].id == id) return i;
    }
    return -1;
}

bool hiscore_sign(int id, const char *name)
{
    int at = hiscore_place_of(id);
    if (at < 0) return false;
    clean_name(s_table[at].name, name ? name : "");
    write_file();
    return true;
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
