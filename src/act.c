#include "act.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define GEAR_PARK 126

int cs_act_init(cs_act *a, const cs_profile *p) {
    memset(a, 0, sizeof *a);
    a->p = p;
    a->result = -1;
    if (p->body_bus < 0) return -1;
    a->m_cmd = cs_profile_message(p, p->body_bus, "CS_command");
    a->m_ack = cs_profile_message(p, p->body_bus, "CS_commandAck");
    if (!a->m_cmd || !a->m_ack) return -1;
    if (cs_profile_fill_store(p, &a->st) != 0 || cs_decoder_init(&a->dec, p, &a->st) != 0) return -1;
    a->gear = cs_store_find(&a->st, "Vehicle.Powertrain.Transmission.SelectedGear");
    a->speed = cs_store_find(&a->st, "Vehicle.Speed");
    a->brake = cs_store_find(&a->st, "Vehicle.Chassis.ParkingBrake.IsEngaged");
    return 0;
}

void cs_act_free(cs_act *a) {
    cs_decoder_free(&a->dec);
    cs_store_free(&a->st);
}

void cs_act_frame(cs_act *a, int bus, const cs_frame *f, double now) {
    cs_decoder_frame(&a->dec, bus, f, now);
    if (!a->waiting || bus != a->p->body_bus || f->id != a->m_ack->key) return;
    const cs_dbc_signal *seq = cs_dbc_signal_named(a->m_ack, "CS_ackSeq");
    const cs_dbc_signal *res = cs_dbc_signal_named(a->m_ack, "CS_ackResult");
    uint64_t s, r;
    if (!seq || !res || !cs_dbc_raw(seq, f->data, f->len, &s) || !cs_dbc_raw(res, f->data, f->len, &r)) return;
    if ((int)s != a->wait_seq) return;
    a->result = (int)r;
    a->waiting = false;
}

bool cs_act_parked(const cs_act *a, char *why, size_t why_cap) {
    const cs_sig *gear = a->gear >= 0 ? &a->st.sigs[a->gear] : NULL;
    const cs_sig *speed = a->speed >= 0 ? &a->st.sigs[a->speed] : NULL;
    const cs_sig *brake = a->brake >= 0 ? &a->st.sigs[a->brake] : NULL;
    if (!gear || !gear->has) {
        snprintf(why, why_cap, "the gear has not been seen on the bus");
        return false;
    }
    if (gear->v.num != GEAR_PARK) {
        snprintf(why, why_cap, "the car is not in Park");
        return false;
    }
    if (!speed || !speed->has || fabs(speed->v.num) >= 0.5) {
        snprintf(why, why_cap, "the car is not at a standstill");
        return false;
    }
    if (!brake || !brake->has || brake->v.num == 0) {
        snprintf(why, why_cap, "the parking brake is not on");
        return false;
    }
    return true;
}

static void put(const cs_dbc_message *m, cs_frame *f, const char *name, double v) {
    const cs_dbc_signal *x = cs_dbc_signal_named(m, name);
    if (x) cs_dbc_encode(x, f->data, f->len, v);
}

int cs_act_begin(cs_act *a, cs_act_kind kind, bool on, double value, double now, cs_frame *out, char *why, size_t why_cap) {
    if (a->waiting) {
        snprintf(why, why_cap, "another act is waiting for the car's answer");
        return -1;
    }
    if (kind == CS_ACT_UNLOCK && !a->p->unlock) {
        snprintf(why, why_cap, "unlocking is off in this car's profile");
        return -1;
    }
    char parked_why[120];
    if (!cs_act_parked(a, parked_why, sizeof parked_why)) {
        snprintf(why, why_cap, "refused: %s; nothing acts on a car that is not parked", parked_why);
        return -1;
    }
    /* the limit: acts in the last hour */
    int keep = 0;
    for (int i = 0; i < a->ndone; i++)
        if (now - a->done_at[i] < 3600) a->done_at[keep++] = a->done_at[i];
    a->ndone = keep;
    if (a->ndone >= a->p->acts_per_hour) {
        snprintf(why, why_cap, "refused: %d acts in the last hour, the most this car's profile allows", a->ndone);
        return -1;
    }
    memset(out, 0, sizeof *out);
    out->id = a->m_cmd->key;
    out->len = a->m_cmd->size > CS_FRAME_MAX ? CS_FRAME_MAX : (uint8_t)a->m_cmd->size;
    out->t = now;
    a->seq = (a->seq + 1) % 256;
    put(a->m_cmd, out, "CS_cmd", kind);
    put(a->m_cmd, out, "CS_cmdSeq", a->seq);
    put(a->m_cmd, out, "CS_cmdOn", on);
    put(a->m_cmd, out, "CS_cmdValue", value);
    if (a->ndone < (int)(sizeof a->done_at / sizeof a->done_at[0])) a->done_at[a->ndone++] = now;
    a->waiting = true;
    a->wait_seq = a->seq;
    a->result = -1;
    a->sent_at = now;
    return 0;
}

int cs_act_result(const cs_act *a) { return a->waiting ? -1 : a->result; }

void cs_act_give_up(cs_act *a) {
    a->waiting = false;
    a->result = -1;
}

const char *cs_act_result_text(int result) {
    switch (result) {
    case 0: return "done";
    case 1: return "refused by the car";
    case 2: return "not possible now";
    default: return "no answer from the car";
    }
}
