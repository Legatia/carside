#include "carsim.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "decode.h"

/* the model's numbers: a 75 kWh battery, 15 kWh/100 km, an 11 kW charger,
 * 2 kW for the climate; 5 km of range per percent */
#define SOC_PER_KM 0.2
#define SOC_PER_HOUR_CHARGING 14.7
#define SOC_PER_HOUR_CLIMATE 2.7
#define RANGE_KM_PER_SOC 5.0
#define LOW_TYRE_KPA 240.0
#define WINDOW_PER_S 35.0
/* a speed older than this means the bus is quiet: the car is at rest */
#define SPEED_STALE_S 2.0

enum { CMD_LOCK = 1, CMD_UNLOCK, CMD_CLOSE_WINDOWS, CMD_CLIMATE, CMD_CHARGING, CMD_CHARGE_LIMIT };
enum { ACK_DONE = 0, ACK_REFUSED = 1, ACK_NOT_POSSIBLE = 2 };

int cs_carsim_init(cs_carsim *s, const cs_profile *p) {
    memset(s, 0, sizeof *s);
    s->p = p;
    s->bus = p->body_bus;
    if (s->bus < 0) return -1;
    s->m_state = cs_profile_message(p, s->bus, "CS_bodyState");
    s->m_battery = cs_profile_message(p, s->bus, "CS_battery");
    s->m_climate = cs_profile_message(p, s->bus, "CS_climate");
    s->m_tyres = cs_profile_message(p, s->bus, "CS_tyres");
    s->m_odo = cs_profile_message(p, s->bus, "CS_odometer");
    s->m_cmd = cs_profile_message(p, s->bus, "CS_command");
    s->m_ack = cs_profile_message(p, s->bus, "CS_commandAck");
    if (!s->m_state || !s->m_battery || !s->m_climate || !s->m_tyres || !s->m_odo || !s->m_cmd || !s->m_ack) return -1;
    s->speed_sig = -1;
    for (size_t i = 0; i < p->nsignals; i++)
        if (strcmp(p->signals[i].name, "Vehicle.Speed") == 0) s->speed_sig = (int)i;
    /* a car as it might be found in the morning */
    for (int i = 0; i < 4; i++) {
        s->lock[i] = true;
        s->tyre[i] = 290;
    }
    s->lock_trunk = true;
    s->soc = 70;
    s->charge_limit = 80;
    s->set_temp = 21;
    s->cabin_temp = 12;
    s->outside_temp = 10;
    s->odo_m = 23456000;
    s->service_km = 4200;
    s->lv_voltage = 12.6;
    s->last_step = -1;
    s->last_send = -1;
    return 0;
}

bool cs_carsim_moving(const cs_carsim *s, double now) {
    return now - s->speed_seen <= SPEED_STALE_S && fabs(s->speed) > 0.5;
}

static double sig(const cs_dbc_message *m, const char *name, const cs_frame *f) {
    const cs_dbc_signal *x = cs_dbc_signal_named(m, name);
    uint64_t raw;
    if (!x || !cs_dbc_raw(x, f->data, f->len, &raw)) return 0;
    return cs_dbc_physical(x, raw);
}

static void command(cs_carsim *s, const cs_frame *f, double now) {
    int cmd = (int)sig(s->m_cmd, "CS_cmd", f);
    int seq = (int)sig(s->m_cmd, "CS_cmdSeq", f);
    bool on = sig(s->m_cmd, "CS_cmdOn", f) != 0;
    double value = sig(s->m_cmd, "CS_cmdValue", f);
    int result = ACK_DONE;
    s->commands++;
    if (cs_carsim_moving(s, now)) {
        result = ACK_REFUSED; /* the body's own rule: nothing while the car moves */
    } else {
        switch (cmd) {
        case CMD_LOCK:
            for (int i = 0; i < 4; i++) s->lock[i] = true;
            s->lock_trunk = true;
            break;
        case CMD_UNLOCK:
            for (int i = 0; i < 4; i++) s->lock[i] = false;
            s->lock_trunk = false;
            break;
        case CMD_CLOSE_WINDOWS:
            for (int i = 0; i < 4; i++) s->win_target[i] = 0;
            break;
        case CMD_CLIMATE:
            if (on && (value < 16 || value > 28)) {
                result = ACK_REFUSED;
                break;
            }
            s->ac = on;
            if (on) s->set_temp = value;
            s->defrost = on && s->outside_temp < 3;
            break;
        case CMD_CHARGING:
            if (on && !s->plugged) result = ACK_NOT_POSSIBLE;
            else s->charging = on && s->soc < s->charge_limit;
            break;
        case CMD_CHARGE_LIMIT:
            if (value < 50 || value > 100) result = ACK_REFUSED;
            else s->charge_limit = value;
            break;
        default:
            result = ACK_REFUSED;
        }
    }
    s->ack_due = true;
    s->ack_seq = seq;
    s->ack_result = result;
}

void cs_carsim_frame(cs_carsim *s, const cs_frame *f, double now) {
    if (f->id == s->m_cmd->key) {
        command(s, f, now);
        return;
    }
    if (s->speed_sig >= 0) {
        const cs_psignal *ps = &s->p->signals[s->speed_sig];
        if (ps->bus == s->bus && f->id == ps->m->key) {
            cs_value v;
            if (cs_decode_value(ps, f->data, f->len, &v)) {
                s->speed = v.num;
                s->speed_seen = now;
            }
        }
    }
}

static void put(const cs_dbc_message *m, cs_frame *f, const char *name, double v) {
    const cs_dbc_signal *x = cs_dbc_signal_named(m, name);
    if (x) cs_dbc_encode(x, f->data, f->len, v);
}

static cs_frame frame_of(const cs_dbc_message *m, double now) {
    cs_frame f;
    memset(&f, 0, sizeof f);
    f.id = m->key;
    f.len = m->size > CS_FRAME_MAX ? CS_FRAME_MAX : (uint8_t)m->size;
    f.t = now;
    return f;
}

static double toward(double v, double target, double step) {
    if (v < target) return v + step > target ? target : v + step;
    return v - step < target ? target : v - step;
}

static void advance(cs_carsim *s, double now, double dt) {
    if (dt <= 0) return;
    double speed = cs_carsim_moving(s, now) ? fabs(s->speed) : 0;
    double km = speed * dt / 3600.0;
    s->odo_m += km * 1000.0;
    s->service_km -= km;
    s->soc -= km * SOC_PER_KM;
    if (s->ac) s->soc -= SOC_PER_HOUR_CLIMATE * dt / 3600.0;
    if (s->charging) {
        if (!s->plugged || speed > 0) s->charging = false;
        else {
            s->soc += SOC_PER_HOUR_CHARGING * dt / 3600.0;
            if (s->soc >= s->charge_limit) {
                s->soc = s->charge_limit;
                s->charging = false;
            }
        }
    }
    if (s->soc < 0) s->soc = 0;
    if (s->soc > 100) s->soc = 100;
    /* the cabin: towards the set temperature with the climate on (a degree
     * a minute), else slowly towards the outside */
    if (s->ac) s->cabin_temp = toward(s->cabin_temp, s->set_temp, dt / 60.0);
    else s->cabin_temp = toward(s->cabin_temp, s->outside_temp, dt / 1200.0);
    if (s->defrost && s->outside_temp >= 3) s->defrost = false;
    for (int i = 0; i < 4; i++) {
        s->tyre[i] -= s->leak[i] * dt / 3600.0;
        if (s->tyre[i] < 0) s->tyre[i] = 0;
        s->win[i] = toward(s->win[i], s->win_target[i], WINDOW_PER_S * dt);
    }
}

int cs_carsim_step(cs_carsim *s, double now, cs_frame *out, int max) {
    if (s->last_step < 0) s->last_step = now;
    advance(s, now, now - s->last_step);
    s->last_step = now;
    int n = 0;
    if (s->ack_due && n < max) {
        cs_frame f = frame_of(s->m_ack, now);
        put(s->m_ack, &f, "CS_ackSeq", s->ack_seq);
        put(s->m_ack, &f, "CS_ackResult", s->ack_result);
        out[n++] = f;
        s->ack_due = false;
    }
    if (s->last_send >= 0 && now - s->last_send < 0.1) return n;
    s->last_send = now;
    if (n + 5 > max) return n;
    static const char *const corner[4] = {"FL", "FR", "RL", "RR"};
    char name[32];
    cs_frame f = frame_of(s->m_state, now);
    for (int i = 0; i < 4; i++) {
        snprintf(name, sizeof name, "CS_lock%s", corner[i]);
        put(s->m_state, &f, name, s->lock[i]);
        snprintf(name, sizeof name, "CS_win%s", corner[i]);
        put(s->m_state, &f, name, round(s->win[i]));
    }
    put(s->m_state, &f, "CS_lockTrunk", s->lock_trunk);
    put(s->m_state, &f, "CS_trunkOpen", s->trunk_open);
    put(s->m_state, &f, "CS_lowBeam", s->low_beam);
    out[n++] = f;
    f = frame_of(s->m_battery, now);
    put(s->m_battery, &f, "CS_soc", s->soc);
    put(s->m_battery, &f, "CS_range", s->soc * RANGE_KM_PER_SOC * 1000.0);
    put(s->m_battery, &f, "CS_charging", s->charging);
    put(s->m_battery, &f, "CS_plugged", s->plugged);
    put(s->m_battery, &f, "CS_chargeLimit", s->charge_limit);
    double ttc = s->charging ? (s->charge_limit - s->soc) / SOC_PER_HOUR_CHARGING * 3600.0 : 0;
    put(s->m_battery, &f, "CS_timeToComplete", ttc);
    put(s->m_battery, &f, "CS_lvVoltage", s->lv_voltage);
    out[n++] = f;
    f = frame_of(s->m_climate, now);
    put(s->m_climate, &f, "CS_acOn", s->ac);
    put(s->m_climate, &f, "CS_defrost", s->defrost);
    put(s->m_climate, &f, "CS_setTemp", s->set_temp);
    put(s->m_climate, &f, "CS_cabinTemp", s->cabin_temp);
    put(s->m_climate, &f, "CS_outsideTemp", s->outside_temp);
    out[n++] = f;
    f = frame_of(s->m_tyres, now);
    for (int i = 0; i < 4; i++) {
        snprintf(name, sizeof name, "CS_tyre%s", corner[i]);
        put(s->m_tyres, &f, name, s->tyre[i]);
        snprintf(name, sizeof name, "CS_tyreLow%s", corner[i]);
        put(s->m_tyres, &f, name, s->tyre[i] < LOW_TYRE_KPA);
    }
    out[n++] = f;
    f = frame_of(s->m_odo, now);
    put(s->m_odo, &f, "CS_odometer", round(s->odo_m));
    put(s->m_odo, &f, "CS_distToService", round(s->service_km));
    put(s->m_odo, &f, "CS_serviceDue", s->service_km <= 0);
    out[n++] = f;
    return n;
}

static bool corner_of(const char *key, const char *prefix, int *i) {
    size_t n = strlen(prefix);
    if (strncmp(key, prefix, n) != 0 || key[n] != '.') return false;
    const char *c = key + n + 1;
    static const char *const corner[4] = {"FL", "FR", "RL", "RR"};
    for (int k = 0; k < 4; k++)
        if (strcmp(c, corner[k]) == 0) {
            *i = k;
            return true;
        }
    return false;
}

bool cs_carsim_set(cs_carsim *s, const char *key, const char *value) {
    double v = 0;
    bool is_num = cs_parse_double(value, strlen(value), &v);
    bool is_bool = strcmp(value, "true") == 0 || strcmp(value, "false") == 0;
    bool b = strcmp(value, "true") == 0;
    int i;
#define FLAG(name, field) \
    if (strcmp(key, name) == 0) { if (!is_bool) return false; s->field = b; return true; }
#define NUM(name, field) \
    if (strcmp(key, name) == 0) { if (!is_num) return false; s->field = v; return true; }
    FLAG("lock_trunk", lock_trunk)
    FLAG("trunk_open", trunk_open)
    FLAG("low_beam", low_beam)
    FLAG("plugged", plugged)
    FLAG("charging", charging)
    FLAG("ac", ac)
    FLAG("defrost", defrost)
    NUM("soc", soc)
    NUM("charge_limit", charge_limit)
    NUM("set_temp", set_temp)
    NUM("cabin_temp", cabin_temp)
    NUM("outside_temp", outside_temp)
    NUM("service_km", service_km)
    NUM("lv_voltage", lv_voltage)
#undef FLAG
#undef NUM
    if (strcmp(key, "odo_km") == 0) {
        if (!is_num) return false;
        s->odo_m = v * 1000.0;
        return true;
    }
    if (strcmp(key, "lock") == 0) {
        if (!is_bool) return false;
        for (int k = 0; k < 4; k++) s->lock[k] = b;
        s->lock_trunk = b;
        return true;
    }
    if (strcmp(key, "window") == 0) {
        if (!is_num || v < 0 || v > 100) return false;
        for (int k = 0; k < 4; k++) s->win[k] = s->win_target[k] = v;
        return true;
    }
    if (corner_of(key, "lock", &i)) {
        if (!is_bool) return false;
        s->lock[i] = b;
        return true;
    }
    if (corner_of(key, "window", &i)) {
        if (!is_num || v < 0 || v > 100) return false;
        s->win[i] = s->win_target[i] = v;
        return true;
    }
    if (corner_of(key, "tyre", &i)) {
        if (!is_num) return false;
        s->tyre[i] = v;
        return true;
    }
    if (corner_of(key, "leak", &i)) {
        if (!is_num) return false;
        s->leak[i] = v;
        return true;
    }
    return false;
}
