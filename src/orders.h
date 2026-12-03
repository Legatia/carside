/* Standing orders: conditions the car checks itself, each firing an event
 * once when it becomes true (and has held for its `for`), then not again
 * for its quiet time, or never again if `once`. Events are kept in a
 * ring; whoever owns the orders is told of each through `on_event`. */
#ifndef CS_ORDERS_H
#define CS_ORDERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cond.h"
#include "store.h"

#define CS_ORDERS_MAX 64
#define CS_EVENTS_MAX 256
#define CS_NAME_MAX 48
#define CS_WHEN_MAX 400
#define CS_SAY_MAX 300

typedef struct {
    char name[CS_NAME_MAX];
    char when[CS_WHEN_MAX];
    char say[CS_SAY_MAX];
    double quiet_s;
    bool once;
    cs_cond cond;
    /* state */
    bool was_true, handled;  /* true now; this stretch was already answered */
    double true_since;
    double last_fired;       /* -1: never */
    int fired;
} cs_order;

typedef struct {
    uint64_t id;
    double t;          /* car time */
    double wall;       /* seconds since 1970 */
    char order[CS_NAME_MAX];
    char say[CS_SAY_MAX];
    char values[CS_WHEN_MAX]; /* the values the condition named, as text */
} cs_event;

typedef struct cs_orders {
    cs_order o[CS_ORDERS_MAX];
    int n;
    cs_event ev[CS_EVENTS_MAX];
    uint64_t next_id; /* the next event's number; events 1 … next_id-1 exist (the last 256 kept) */
    uint64_t seen_version;
    void (*on_event)(void *ctx, const cs_event *e);
    void *ctx;
} cs_orders;

void cs_orders_init(cs_orders *os);
/* 0, or -1 with `why`. A name already there is replaced. */
int cs_orders_add(cs_orders *os, const cs_store *st, const char *name, const char *when, const char *say, double quiet_s,
                  bool once, char *why, size_t why_cap);
bool cs_orders_remove(cs_orders *os, const char *name);
const cs_order *cs_orders_find(const cs_orders *os, const char *name);
/* Checks every order against the store at car time `now`; the number of
 * events fired. Cheap when nothing changed and no `for` is pending. */
int cs_orders_check(cs_orders *os, const cs_store *st, double now, double wall);
/* The event with number `id`, if it is still kept. */
const cs_event *cs_orders_event(const cs_orders *os, uint64_t id);

/* Orders as lines of a file (name, quiet, once, when, say, by tabs). */
void cs_orders_save_text(const cs_orders *os, cs_buf *out);
/* Reads them back; lines that no longer read (a signal gone) are skipped
 * and counted in *skipped. */
int cs_orders_load_text(cs_orders *os, const cs_store *st, const char *text, size_t len, int *skipped);

#endif
