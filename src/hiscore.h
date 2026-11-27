#ifndef CLAUDAGA_HISCORE_H
#define CLAUDAGA_HISCORE_H

#include <stdbool.h>

/* The ten best scores this machine has seen and who set them. One table for
 * the whole process, not one per seat: two seats each keeping a copy meant the
 * second to finish wrote its stale one over what the first had just set.
 *
 * The file is a score on one line and its name on the next, ten times over.
 * Files from before the table - one score, with or without a name under it -
 * are the same thing with one entry. Every failure is silent: a game that
 * will not start because it could not read its scores is worse than one that
 * forgets them. */

#define HISCORE_NAME_LEN 8
#define HISCORE_COUNT    10

/* What a name may be made of, in the order a controller steps through it.
   Anything else is dropped on the way in, from the keyboard or from a file. */
extern const char HISCORE_CHARS[];

typedef struct {
    int  score;
    char name[HISCORE_NAME_LEN + 1];   /* empty when nobody signed it */

    /* Which game this process put it there, or 0 for one read from the file.
       A place is no way to refer to an entry - the next score in moves it. */
    int  id;
} HiScore;

/* Reads the table from where SDL keeps user data. Does nothing after the
   first call, so every seat may ask. */
void hiscore_load(void);

int            hiscore_count(void);
const HiScore *hiscore_entry(int place);     /* 0 is the best; NULL past the end */
int            hiscore_best(void);           /* the top score, or 0 */

/* The place `score` would take, or -1 when it would not make the table. A
   tie goes below the score already there. */
int hiscore_place(int score);

/* Puts a score in the table, unsigned, and writes the file. Returns the id to
   sign it with, or 0 when it did not place. */
int hiscore_add(int score);

/* Names an entry and writes the file. The name is cleaned first: upper case,
   legal characters only, no spaces at either end, eight at most. False when
   the entry has since been pushed off the bottom. */
bool hiscore_sign(int id, const char *name);

int hiscore_place_of(int id);                /* -1 when it is not there */

/* A run nobody is playing may read the table but not replace the file. */
void hiscore_keep_off_disk(void);

/* Points the table at another file and reads it. */
void hiscore_use_file(const char *path);

#endif /* CLAUDAGA_HISCORE_H */
