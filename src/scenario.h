/* A scenario: what happens to the car, for trying carside without one.
 *
 *   [scenario]
 *   name = A winter morning
 *   start = 2026-12-04T05:30:00Z   ; the car's clock when it begins
 *
 *   [log model3]                   ; a recorded drive (candump)
 *   file = /opt/cansim/data/model3.log
 *   map = can0:party               ; its interface : the profile's bus
 *
 *   [park]                         ; what a parked car sends, once a second,
 *   bus = party                    ; in the recorded car's own messages
 *   DI_systemStatus.DI_gear = DI_GEAR_P
 *   DI_speed.DI_vehicleSpeed = 0
 *
 *   [body]                         ; the body model at the start
 *   soc = 46
 *   leak.RL = 3
 *
 *   [phase night]                  ; phases run in order
 *   park = 90m
 *   speed = 120                    ; car time runs 120 times faster
 *
 *   [phase commute]
 *   drive = model3
 *   times = 2
 *
 *   [at 20m]                       ; body changes at a car time
 *   window.FR = 30
 *
 * After the last phase the car stays parked. */
#ifndef CS_SCENARIO_H
#define CS_SCENARIO_H

#include <stddef.h>

#include "carsim.h"
#include "frame.h"
#include "profile.h"

#define CS_SC_LOGS 4
#define CS_SC_PHASES 16
#define CS_SC_SETS 64
#define CS_SC_PARK 16

typedef struct {
    char name[32];
    unsigned char *bus; /* the profile bus of each frame */
    cs_frame *f;        /* times from 0 */
    size_t n;
    double dur;
} cs_sc_log;

typedef struct {
    char name[32];
    int drive;    /* a log's index, or -1 for parked */
    double dur;   /* parked: how long */
    int times;
    double speed;
} cs_sc_phase;

typedef struct {
    double at;
    char key[32];
    char value[32];
} cs_sc_set;

typedef struct {
    int bus;
    const cs_dbc_message *m;
    const cs_dbc_signal *s;
    bool raw_given;
    uint64_t raw;
    double value;
} cs_sc_park;

typedef struct {
    char name[96];
    double start_wall;
    cs_sc_log logs[CS_SC_LOGS];
    int nlogs;
    cs_sc_phase phases[CS_SC_PHASES];
    int nphases;
    cs_sc_set sets[CS_SC_SETS];
    int nsets;
    cs_sc_park park[CS_SC_PARK];
    int npark;
    /* the run */
    int phase;        /* nphases when over */
    double phase_at;  /* car time the phase began */
    int loop;
    size_t idx;
    double last_park;
    int next_set;
} cs_scenario;

int cs_scenario_load(cs_scenario *sc, const char *path, const cs_profile *p, cs_diag *d);
void cs_scenario_free(cs_scenario *sc);
/* Moves to car time `now`: the body changes due go to `sim` (may be NULL),
 * the frames due to `emit`. The number of frames. */
int cs_scenario_step(cs_scenario *sc, double now, cs_carsim *sim, void (*emit)(void *ctx, int bus, const cs_frame *f), void *ctx);
/* How fast car time runs now. */
double cs_scenario_speed(const cs_scenario *sc);
/* What is happening, for a person: "phase night (parked, 90 min)". */
void cs_scenario_where(const cs_scenario *sc, char *out, size_t cap);
/* Seconds since 1970 for an ISO time "2026-12-04T05:30:00Z". */
bool cs_parse_iso(const char *s, double *out);

#endif
