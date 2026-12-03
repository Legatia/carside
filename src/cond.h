/* Conditions of standing orders:
 *
 *   Vehicle.Speed > 30
 *   Vehicle.Cabin.IsAnyDoorOpen == true and Vehicle.IsMoving == false
 *   not (Vehicle.Powertrain.Transmission.SelectedGear == Park) or ...
 *   Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == false for 10m
 *
 * Comparisons (== != < <= > >=) of a signal with a number, true/false or
 * a word; `and`, `or`, `not` and brackets; `for DURATION` at the end (30s,
 * 10m, 2h) asks that it hold that long. At most CS_COND_MAX parts. A
 * signal with no value yet makes its comparison false. */
#ifndef CS_COND_H
#define CS_COND_H

#include <stdbool.h>
#include <stddef.h>

#include "store.h"

#define CS_COND_MAX 32

typedef enum { CS_OP_EQ, CS_OP_NE, CS_OP_LT, CS_OP_LE, CS_OP_GT, CS_OP_GE } cs_op;
typedef enum { CS_N_CMP, CS_N_AND, CS_N_OR, CS_N_NOT } cs_node_kind;

typedef struct {
    cs_node_kind kind;
    int a, b;  /* children (and/or: both, not: a) */
    int sig;   /* comparison: the store index */
    cs_op op;
    cs_value v;
} cs_node;

typedef struct {
    cs_node n[CS_COND_MAX];
    int count;
    int root;
    double hold_s; /* `for`: 0 when absent */
} cs_cond;

/* Parses `text` against the signals of `st`. 0, or -1 with `why` set. */
int cs_cond_parse(cs_cond *c, const char *text, const cs_store *st, char *why, size_t why_cap);
bool cs_cond_eval(const cs_cond *c, const cs_store *st);
/* Whether the condition names store signal `sig`. */
bool cs_cond_uses(const cs_cond *c, int sig);
/* "30s", "10m", "2h", "1d" or a plain number of seconds. */
bool cs_duration(const char *s, size_t n, double *out);

#endif
