/* The acts and their gate. The actuator keeps its own view of the bus
 * (its own decoder and store, fed every frame), so "parked" is what it
 * reads itself, not what another program says. An act is a CS_command
 * frame; its answer is the body's CS_commandAck with the same number. */
#ifndef CS_ACT_H
#define CS_ACT_H

#include <stdbool.h>

#include "decode.h"
#include "frame.h"
#include "profile.h"
#include "store.h"

#define CS_ACT_WAIT_S 2.0

typedef enum {
    CS_ACT_LOCK = 1,
    CS_ACT_UNLOCK,
    CS_ACT_CLOSE_WINDOWS,
    CS_ACT_CLIMATE,
    CS_ACT_CHARGING,
    CS_ACT_CHARGE_LIMIT,
} cs_act_kind;

typedef struct {
    const cs_profile *p;
    cs_store st;
    cs_decoder dec;
    const cs_dbc_message *m_cmd, *m_ack;
    int gear, speed, brake;
    int seq;
    bool waiting;
    int wait_seq;
    int result; /* -1: no answer yet; 0 done, 1 refused, 2 not possible */
    double sent_at;
    double done_at[64]; /* car times of acts in the last hour */
    int ndone;
} cs_act;

int cs_act_init(cs_act *a, const cs_profile *p);
void cs_act_free(cs_act *a);
/* Every frame of the bus goes here too. */
void cs_act_frame(cs_act *a, int bus, const cs_frame *f, double now);
/* Whether the car is parked, by the actuator's own reading; `why` says
 * what is missing when it is not. */
bool cs_act_parked(const cs_act *a, char *why, size_t why_cap);
/* Checks the gate and the limits and makes the command frame. 0 with *out
 * to put on the bus, or -1 with `why`. */
int cs_act_begin(cs_act *a, cs_act_kind kind, bool on, double value, double now, cs_frame *out, char *why, size_t why_cap);
/* After cs_act_begin: -1 while no answer has come, else the result. */
int cs_act_result(const cs_act *a);
/* Gives up waiting (the answer did not come in time). */
void cs_act_give_up(cs_act *a);
const char *cs_act_result_text(int result);

#endif
