/* The logbook, kept on the car: trips, charging sessions, standing
 * orders' events and the commands the car was given. One JSON object a
 * line, each beginning {"wall":SECONDS,"kind":"KIND", so it reads back
 * without a JSON parser. The last CS_LOG_KEEP lines are in memory. */
#ifndef CS_LOGBOOK_H
#define CS_LOGBOOK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "orders.h"
#include "store.h"

#define CS_LOG_KEEP 512

typedef struct {
    double wall;
    char kind[12];
    char *json;
} cs_log_entry;

typedef struct {
    cs_log_entry keep[CS_LOG_KEEP];
    size_t total; /* lines ever added (and read back) */
    FILE *f;
    /* signals it follows: store indexes, -1 when the car has none */
    int gear, speed, soc, odo, charging;
    /* the trip under way */
    bool in_trip;
    double trip_wall, trip_t, last_t, park_since, km, top, soc0, odo0;
    /* charging under way */
    bool in_charge;
    double charge_wall, charge_soc0;
} cs_logbook;

/* `path` may be NULL (memory only). An existing file's last lines are
 * read back. 0, or -1 when the file can't be opened for appending. */
int cs_logbook_open(cs_logbook *lb, const cs_store *st, const char *path);
void cs_logbook_close(cs_logbook *lb);
/* Follows the signals: starts and ends trips and charging sessions. */
void cs_logbook_step(cs_logbook *lb, const cs_store *st, double now, double wall);
void cs_logbook_event(cs_logbook *lb, const cs_event *e);
void cs_logbook_command(cs_logbook *lb, double wall, const char *act, const char *args, const char *result, const char *by);
/* Newest first: entries of `kind` ("" for all) from `since` (seconds
 * since 1970, 0 for any), at most `limit`; as a JSON array. */
void cs_logbook_read(const cs_logbook *lb, const char *kind, double since, int limit, cs_buf *out);
/* How many entries the same would give. */
int cs_logbook_count(const cs_logbook *lb, const char *kind, double since);

/* A JSON string with quotes, for whoever writes JSON by hand. */
void cs_json_str(cs_buf *b, const char *s);

#endif
