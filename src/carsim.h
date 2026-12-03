/* carsim: a model of the parts of the car the recorded drive does not
 * carry: locks, windows, battery and charging, climate, tyres, odometer.
 * It is an ECU on the bus like any other: it reads the drive's speed and
 * the commands sent to it, and sends its state every 100 ms as frames of
 * carside_body.dbc. It refuses any command while the car moves. */
#ifndef CS_CARSIM_H
#define CS_CARSIM_H

#include <stdbool.h>

#include "frame.h"
#include "profile.h"

enum { CS_FL = 0, CS_FR, CS_RL, CS_RR };

typedef struct {
    /* the body's state */
    bool lock[4], lock_trunk, trunk_open, low_beam;
    double win[4], win_target[4];       /* percent open */
    double soc, charge_limit;           /* percent */
    bool plugged, charging;
    bool ac, defrost;
    double set_temp, cabin_temp, outside_temp; /* celsius */
    double tyre[4], leak[4];            /* kPa, kPa an hour */
    double odo_m, service_km, lv_voltage;
    /* what it reads from the bus */
    double speed;
    double speed_seen; /* when a speed last came; a quiet bus is a car at rest */
    /* its frames */
    const cs_profile *p;
    int bus;
    const cs_dbc_message *m_state, *m_battery, *m_climate, *m_tyres, *m_odo, *m_cmd, *m_ack;
    int speed_sig; /* the profile's Vehicle.Speed, or -1 */
    double last_step, last_send;
    /* an answer to send */
    bool ack_due;
    int ack_seq, ack_result;
    unsigned long commands;
} cs_carsim;

/* 0, or -1 when the profile has no body bus or carside_body.dbc. */
int cs_carsim_init(cs_carsim *s, const cs_profile *p);
/* A frame seen on the body's bus. */
void cs_carsim_frame(cs_carsim *s, const cs_frame *f, double now);
/* Moves the model to car time `now`; the frames it sends now (at most
 * `max`, 8 is enough). */
int cs_carsim_step(cs_carsim *s, double now, cs_frame *out, int max);
/* Sets part of the state by name (a scenario's [body] and [at] lines):
 * lock, lock.FL … lock.RR, lock_trunk, trunk_open, low_beam, window,
 * window.FL … window.RR, soc, charge_limit, plugged, charging, ac,
 * defrost, set_temp, cabin_temp, outside_temp, tyre.FL … tyre.RR,
 * leak.FL … leak.RR, odo_km, service_km, lv_voltage. False if the name or
 * value is not one of these. */
bool cs_carsim_set(cs_carsim *s, const char *key, const char *value);
/* Whether the model believes the car moves. */
bool cs_carsim_moving(const cs_carsim *s, double now);

#endif
