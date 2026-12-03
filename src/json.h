/* A small JSON reader for MCP requests: objects, arrays, strings with
 * escapes (\uXXXX to UTF-8), numbers, true, false, null. The whole text
 * is parsed into one block of nodes; nothing is copied after. */
#ifndef CS_JSON_H
#define CS_JSON_H

#include <stdbool.h>
#include <stddef.h>

typedef enum { CS_J_NULL, CS_J_BOOL, CS_J_NUM, CS_J_STR, CS_J_ARR, CS_J_OBJ } cs_jtype;

typedef struct cs_jnode {
    cs_jtype type;
    double num;           /* number; 0/1 for a boolean */
    char *str;            /* string (in the block) */
    char *key;            /* the key, for a member of an object */
    struct cs_jnode *kid; /* first member or element */
    struct cs_jnode *next;
} cs_jnode;

typedef struct {
    cs_jnode *root;
    void *block;
} cs_json;

/* 0, or -1 when the text is not JSON (or nests deeper than 64). */
int cs_json_parse(cs_json *j, const char *text, size_t len);
void cs_json_free(cs_json *j);

const cs_jnode *cs_json_get(const cs_jnode *obj, const char *key);
/* Typed reads of a member; false when it is missing or of another type. */
bool cs_json_str_of(const cs_jnode *obj, const char *key, const char **out);
bool cs_json_num_of(const cs_jnode *obj, const char *key, double *out);
bool cs_json_bool_of(const cs_jnode *obj, const char *key, bool *out);

#endif
