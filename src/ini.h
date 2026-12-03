/* INI files as carside's profiles and scenarios write them: `[kind name]`
 * sections, `key = value` lines, comments after `;` or `#` (at the start
 * of a line, or after a space). A key may come more than once. */
#ifndef CS_INI_H
#define CS_INI_H

#include <stddef.h>

#include "util.h"

typedef struct {
    char *kind;  /* "bus" in [bus party]; the whole header when it has no space */
    char *name;  /* "party"; "" when the header is one word */
    char *key;   /* "" for a section's own line */
    char *value;
    int line;
} cs_ini_entry;

typedef struct {
    cs_ini_entry *e;
    size_t n, cap;
    char *path;
} cs_ini;

int cs_ini_parse(cs_ini *ini, const char *text, size_t len, const char *path, cs_diag *d);
int cs_ini_load(cs_ini *ini, const char *path, cs_diag *d);
void cs_ini_free(cs_ini *ini);

/* `rel` taken relative to the directory of the file `base` (unless it is
 * absolute), into out. */
void cs_path_near(const char *base, const char *rel, char *out, size_t cap);

#endif
