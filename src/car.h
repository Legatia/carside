/* The car's side in one place: the profile, the store and its decoder,
 * the standing orders, the logbook, the actuator, and (off a real car)
 * the body model and the scenario. Off QNX one program holds it all; on
 * QNX carsided holds this without the model, the actuator and the
 * scenario, which are programs of their own. Not thread-safe: whoever
 * holds a cs_car locks around it. */
#ifndef CS_CAR_H
#define CS_CAR_H

#include <stdbool.h>
#include <stdint.h>

#include "act.h"
#include "carsim.h"
#include "decode.h"
#include "logbook.h"
#include "orders.h"
#include "profile.h"
#include "scenario.h"
#include "store.h"

#define CS_TX_MAX 16

typedef struct cs_car {
    cs_profile p;
    cs_store st;
    cs_decoder dec;
    cs_orders *orders;
    cs_logbook *lb;
    bool has_act, has_sim, has_scenario;
    cs_act act;
    cs_carsim sim;
    cs_scenario sc;
    double now;        /* car time */
    double wall0;      /* wall time at car time 0 */
    char state_dir[256];
    /* frames waiting to go on the bus (the actuator's) */
    cs_frame tx[CS_TX_MAX];
    int tx_bus[CS_TX_MAX];
    int ntx;
    /* a frame on the bus goes to everyone on it, as on a real bus */
    void (*on_event)(void *ctx, const cs_event *e);
    void *ctx;
} cs_car;

typedef struct {
    const char *profile;
    const char *scenario; /* NULL: frames come from outside (a bus) */
    const char *state_dir;/* orders and logbook files; NULL: memory only */
    bool act;             /* hold the actuator (off QNX) */
    bool sim;             /* hold the body model (off QNX) */
} cs_car_opts;

int cs_car_open(cs_car *c, const cs_car_opts *o, cs_diag *d);
void cs_car_close(cs_car *c);
double cs_car_wall(const cs_car *c);

/* A frame on the bus at car time `now`. */
void cs_car_frame(cs_car *c, int bus, const cs_frame *f, double now);
/* Moves to car time `now`: the scenario's and the model's frames, the
 * actuator's, the orders and the logbook. */
void cs_car_advance(cs_car *c, double now);
/* How fast car time runs now (the scenario's phase); 1 without one. */
double cs_car_speed(const cs_car *c);

/* For people and for the MCP tools: text, and the values as JSON. */
void cs_car_status(cs_car *c, cs_buf *text, cs_buf *json);
void cs_car_signals(cs_car *c, const char *match, cs_buf *text, cs_buf *json);
void cs_car_orders_text(cs_car *c, cs_buf *text, cs_buf *json);
int cs_car_order_add(cs_car *c, const char *name, const char *when, const char *say, double quiet_s, bool once, char *why, size_t cap);
bool cs_car_order_remove(cs_car *c, const char *name);
/* Events after number `after` (0: the last `limit`), oldest first. */
void cs_car_events(cs_car *c, uint64_t after, int limit, cs_buf *text, cs_buf *json);
uint64_t cs_car_last_event(const cs_car *c);
void cs_car_logbook(cs_car *c, const char *kind, double since, int limit, cs_buf *text, cs_buf *json);

/* An act: checks the gate and puts the command on the bus. 0, or -1 with
 * `why`. Its answer comes with later frames: cs_car_act_result. */
int cs_car_act(cs_car *c, cs_act_kind kind, bool on, double value, char *why, size_t cap);
int cs_car_act_result(const cs_car *c);
void cs_car_act_done(cs_car *c, const char *act, const char *args, const char *result, const char *by);

#endif
