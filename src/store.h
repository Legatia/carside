/* The car's signals by VSS name: their values now, when each changed, and
 * a counter that moves on every change. The store knows nothing of buses
 * or time: whoever sets a value says when. */
#ifndef CS_STORE_H
#define CS_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util.h"

typedef enum { CS_NONE = 0, CS_NUM, CS_BOOL, CS_STR } cs_type;

#define CS_STR_MAX 32

typedef struct {
    cs_type type;
    double num; /* a number, or 0/1 for a boolean */
    char str[CS_STR_MAX];
} cs_value;

cs_value cs_num(double v);
cs_value cs_bool(bool v);
cs_value cs_str(const char *s);
bool cs_value_eq(const cs_value *a, const cs_value *b);
/* The value as text: "44.8", "true", "Park"; "(none)" when it has none. */
void cs_value_text(const cs_value *v, char *out, size_t cap);
/* The value as JSON (a number, true/false, a string, or null). */
void cs_value_json(cs_buf *b, const cs_value *v);
/* Text as a value of `type` ("true", "12.5", "Park"); false if it is not
 * one. With CS_NONE: a number if it reads as one, a boolean for
 * true/false, else a string. */
bool cs_value_parse(const char *s, size_t n, cs_type type, cs_value *out);
const char *cs_type_name(cs_type t);

typedef struct {
    char *name;
    char *unit;
    cs_type type;
    cs_value v;
    bool has;          /* a value has been set */
    double changed_at; /* when the value last changed */
    double seen_at;    /* when it was last set, changed or not */
    uint64_t changes;
} cs_sig;

typedef struct {
    cs_sig *sigs;
    size_t n, cap;
    uint64_t version; /* moves on every change of any signal */
} cs_store;

void cs_store_free(cs_store *st);
/* The signal's index, adding it when it is not there yet; -1 when out of
 * memory. */
int cs_store_add(cs_store *st, const char *name, cs_type type, const char *unit);
int cs_store_find(const cs_store *st, const char *name);
/* Sets a value; true when it changed. A value of another type than the
 * signal's is not set. */
bool cs_store_set(cs_store *st, int i, cs_value v, double now);
/* The value, or NULL when the signal is unknown or has none yet. */
const cs_value *cs_store_get(const cs_store *st, const char *name);

#endif
