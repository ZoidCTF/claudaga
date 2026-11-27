#ifndef CLAUDAGA_HISCORE_H
#define CLAUDAGA_HISCORE_H

#include <stdbool.h>

/* The best score this machine has seen and who set it. One record for the
 * whole process, not one per seat: two seats each keeping a copy meant the
 * second to finish wrote its stale one over a record the first had just set.
 *
 * The file is the score on one line and the name on the next. A file from
 * before there were names is just the first line, and loads as a score nobody
 * signed. Every failure is silent - a game that will not start because it
 * could not read a high score is worse than one that forgets. */

#define HISCORE_NAME_LEN 8

/* What a name may be made of, in the order a controller steps through it.
   Anything else is dropped on the way in, from the keyboard or from a file. */
extern const char HISCORE_CHARS[];

typedef struct {
    int  score;
    char name[HISCORE_NAME_LEN + 1];   /* empty when nobody signed it */
} HiScore;

/* Reads the record from where SDL keeps user data. Does nothing after the
   first call, so every seat may ask. */
void hiscore_load(void);

const HiScore *hiscore_get(void);

/* Replaces the record and writes it out. The name is cleaned first: upper
   case, legal characters only, no spaces at either end, eight at most. */
void hiscore_set(int score, const char *name);

/* A run nobody is playing may read the record but not replace the file. */
void hiscore_keep_off_disk(void);

/* Points the record at another file and reads it, for the self test. */
void hiscore_use_file(const char *path);

#endif /* CLAUDAGA_HISCORE_H */
