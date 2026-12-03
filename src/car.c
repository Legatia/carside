#include "car.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vss.h"

static void on_event(void *ctx, const cs_event *e) {
    cs_car *c = ctx;
    cs_logbook_event(c->lb, e);
    if (c->on_event) c->on_event(c->ctx, e);
}

static void orders_path(const cs_car *c, char *out, size_t cap) { snprintf(out, cap, "%s/orders.txt", c->state_dir); }

static void save_orders(cs_car *c) {
    if (!c->state_dir[0]) return;
    char path[300], tmp[310];
    orders_path(c, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    cs_buf b = {0};
    cs_orders_save_text(c->orders, &b);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        cs_buf_free(&b);
        return;
    }
    fwrite(cs_buf_str(&b), 1, b.n, f);
    bool ok = fflush(f) == 0;
    fclose(f);
    if (ok) {
        remove(path);
        rename(tmp, path);
    }
    cs_buf_free(&b);
}

int cs_car_open(cs_car *c, const cs_car_opts *o, cs_diag *d) {
    memset(c, 0, sizeof *c);
    if (cs_profile_load(&c->p, o->profile, d) != 0) return -1;
    c->orders = malloc(sizeof *c->orders);
    c->lb = malloc(sizeof *c->lb);
    if (!c->orders || !c->lb || cs_profile_fill_store(&c->p, &c->st) != 0 || cs_decoder_init(&c->dec, &c->p, &c->st) != 0) {
        cs_diag_set(d, o->profile, 0, "out of memory");
        return -1;
    }
    cs_orders_init(c->orders);
    c->orders->on_event = on_event;
    c->orders->ctx = c;
    if (o->state_dir) snprintf(c->state_dir, sizeof c->state_dir, "%s", o->state_dir);
    char lbpath[300];
    snprintf(lbpath, sizeof lbpath, "%s/logbook.jsonl", c->state_dir);
    if (cs_logbook_open(c->lb, &c->st, c->state_dir[0] ? lbpath : NULL) != 0) {
        cs_diag_set(d, lbpath, 0, "can't be opened for writing");
        return -1;
    }
    if (c->state_dir[0]) {
        char path[300];
        orders_path(c, path, sizeof path);
        size_t len;
        char *text = cs_read_file(path, &len);
        if (text) {
            int skipped;
            cs_orders_load_text(c->orders, &c->st, text, len, &skipped);
            free(text);
        }
    }
    if (o->act) {
        if (cs_act_init(&c->act, &c->p) != 0) {
            cs_diag_set(d, o->profile, 0, "the profile has no bus with body = yes and carside_body.dbc: nothing can act");
            return -1;
        }
        c->has_act = true;
    }
    if (o->sim) {
        if (cs_carsim_init(&c->sim, &c->p) != 0) {
            cs_diag_set(d, o->profile, 0, "the profile has no bus with body = yes and carside_body.dbc: no body model");
            return -1;
        }
        c->has_sim = true;
    }
    c->wall0 = cs_wall();
    if (o->scenario) {
        if (cs_scenario_load(&c->sc, o->scenario, &c->p, d) != 0) return -1;
        c->has_scenario = true;
        c->wall0 = c->sc.start_wall;
    }
    return 0;
}

void cs_car_close(cs_car *c) {
    if (c->has_scenario) cs_scenario_free(&c->sc);
    if (c->has_act) cs_act_free(&c->act);
    if (c->lb) {
        cs_logbook_close(c->lb);
        free(c->lb);
    }
    free(c->orders);
    cs_decoder_free(&c->dec);
    cs_store_free(&c->st);
    cs_profile_free(&c->p);
    memset(c, 0, sizeof *c);
}

double cs_car_wall(const cs_car *c) { return c->wall0 + c->now; }

void cs_car_frame(cs_car *c, int bus, const cs_frame *f, double now) {
    if (now > c->now) c->now = now;
    cs_decoder_frame(&c->dec, bus, f, now);
    if (c->has_sim && bus == c->sim.bus) cs_carsim_frame(&c->sim, f, now);
    if (c->has_act) cs_act_frame(&c->act, bus, f, now);
}

static void emit(void *ctx, int bus, const cs_frame *f) {
    cs_car *c = ctx;
    cs_car_frame(c, bus, f, f->t);
}

void cs_car_advance(cs_car *c, double now) {
    if (now > c->now) c->now = now;
    if (c->has_scenario) cs_scenario_step(&c->sc, now, c->has_sim ? &c->sim : NULL, emit, c);
    /* the actuator's frames, then the model's answers to them */
    for (int i = 0; i < c->ntx; i++) cs_car_frame(c, c->tx_bus[i], &c->tx[i], now);
    c->ntx = 0;
    if (c->has_sim) {
        cs_frame out[8];
        int n = cs_carsim_step(&c->sim, now, out, 8);
        for (int i = 0; i < n; i++) cs_car_frame(c, c->sim.bus, &out[i], now);
    }
    double wall = cs_car_wall(c);
    cs_logbook_step(c->lb, &c->st, now, wall);
    cs_orders_check(c->orders, &c->st, now, wall);
}

double cs_car_speed(const cs_car *c) { return c->has_scenario ? cs_scenario_speed(&c->sc) : 1; }

/* ---- reading the store for people ---- */

static const cs_value *get(const cs_car *c, const char *name) { return cs_store_get(&c->st, name); }

static bool flag(const cs_car *c, const char *name, bool *out) {
    const cs_value *v = get(c, name);
    if (!v || v->type != CS_BOOL) return false;
    *out = v->num != 0;
    return true;
}

static bool number(const cs_car *c, const char *name, double *out) {
    const cs_value *v = get(c, name);
    if (!v || v->type != CS_NUM) return false;
    *out = v->num;
    return true;
}

static const char *const door_names[4] = {"Row1.DriverSide", "Row1.PassengerSide", "Row2.DriverSide", "Row2.PassengerSide"};
static const char *const door_words[4] = {"driver's door", "front passenger door", "rear left door", "rear right door"};
static const char *const wheel_names[4] = {"Row1.Wheel.Left", "Row1.Wheel.Right", "Row2.Wheel.Left", "Row2.Wheel.Right"};
static const char *const wheel_words[4] = {"front left", "front right", "rear left", "rear right"};

static void list_add(cs_buf *b, int *n, const char *word) {
    cs_buf_printf(b, "%s%s", *n ? ", " : "", word);
    (*n)++;
}

void cs_car_status(cs_car *c, cs_buf *t, cs_buf *j) {
    char iso[32];
    cs_iso_time(cs_car_wall(c), iso, sizeof iso);
    cs_buf_printf(t, "%s, at %s.\n", c->p.car_name, iso);
    double gear = 0, speed = 0;
    bool brake = false, has_gear = number(c, "Vehicle.Powertrain.Transmission.SelectedGear", &gear);
    number(c, "Vehicle.Speed", &speed);
    flag(c, "Vehicle.Chassis.ParkingBrake.IsEngaged", &brake);
    bool awake = false;
    for (size_t b = 0; b < c->dec.nbus; b++)
        if (cs_decoder_awake(&c->dec, (int)b, c->now)) awake = true;
    if (!has_gear) cs_buf_puts(t, "Gear: not seen yet.\n");
    else if (gear == 126) cs_buf_printf(t, "Parked (in Park%s).\n", brake ? ", parking brake on" : ", parking brake off");
    else {
        cs_value g = cs_num(gear);
        const char *w = cs_vss_word("Vehicle.Powertrain.Transmission.SelectedGear", &g);
        cs_buf_printf(t, "Driving: %.0f km/h in %s.\n", fabs(speed), w ? w : "gear");
    }
    if (!awake) cs_buf_puts(t, "The bus is quiet: what follows is as last seen.\n");
    /* locks */
    cs_buf open = {0};
    int nopen = 0, nknown = 0;
    for (int i = 0; i < 4; i++) {
        char name[96];
        bool locked;
        snprintf(name, sizeof name, "Vehicle.Cabin.Door.%s.IsLocked", door_names[i]);
        if (!flag(c, name, &locked)) continue;
        nknown++;
        if (!locked) list_add(&open, &nopen, door_words[i]);
    }
    bool trunk_locked;
    if (flag(c, "Vehicle.Body.Trunk.Rear.IsLocked", &trunk_locked)) {
        nknown++;
        if (!trunk_locked) list_add(&open, &nopen, "trunk");
    }
    if (nknown) {
        if (nopen == 0) cs_buf_puts(t, "Locked: all doors and the trunk.\n");
        else cs_buf_printf(t, "Not locked: %s.\n", cs_buf_str(&open));
    }
    cs_buf_free(&open);
    /* doors and windows */
    bool any_open;
    if (flag(c, "Vehicle.Cabin.IsAnyDoorOpen", &any_open)) cs_buf_puts(t, any_open ? "A door is open.\n" : "Doors: closed.\n");
    bool trunk_open;
    if (flag(c, "Vehicle.Body.Trunk.Rear.IsOpen", &trunk_open) && trunk_open) cs_buf_puts(t, "The trunk is open.\n");
    cs_buf wins = {0};
    int nwin = 0, nwknown = 0;
    for (int i = 0; i < 4; i++) {
        char name[96];
        double pos;
        snprintf(name, sizeof name, "Vehicle.Cabin.Door.%s.Window.Position", door_names[i]);
        if (!number(c, name, &pos)) continue;
        nwknown++;
        if (pos > 0) {
            char w[64];
            snprintf(w, sizeof w, "%s window %.0f %%", door_words[i], pos);
            /* "driver's door window" reads badly: say the window */
            char *dw = strstr(w, " door");
            if (dw) memmove(dw, dw + 5, strlen(dw + 5) + 1);
            list_add(&wins, &nwin, w);
        }
    }
    if (nwknown) {
        if (nwin == 0) cs_buf_puts(t, "Windows: closed.\n");
        else cs_buf_printf(t, "Open: %s.\n", cs_buf_str(&wins));
    }
    cs_buf_free(&wins);
    bool low;
    if (flag(c, "Vehicle.Body.Lights.Beam.Low.IsOn", &low) && low) cs_buf_puts(t, "The headlights are on.\n");
    /* battery */
    double soc, range, limit, ttc;
    bool plugged = false, charging = false;
    if (number(c, "Vehicle.Powertrain.TractionBattery.StateOfCharge.Displayed", &soc)) {
        cs_buf_printf(t, "Charge %.0f %%", soc);
        if (number(c, "Vehicle.Powertrain.Range", &range)) cs_buf_printf(t, " (about %.0f km)", range / 1000);
        flag(c, "Vehicle.Powertrain.TractionBattery.Charging.ChargingPort.AnyPosition.IsChargingCableConnected", &plugged);
        flag(c, "Vehicle.Powertrain.TractionBattery.Charging.IsCharging", &charging);
        cs_buf_puts(t, plugged ? ", plugged in" : ", not plugged in");
        if (charging) {
            cs_buf_puts(t, ", charging");
            if (number(c, "Vehicle.Powertrain.TractionBattery.Charging.TimeToComplete", &ttc) && ttc > 0)
                cs_buf_printf(t, " (done in about %.0f min)", ttc / 60);
        }
        if (number(c, "Vehicle.Powertrain.TractionBattery.Charging.ChargeLimit", &limit)) cs_buf_printf(t, ", limit %.0f %%", limit);
        cs_buf_puts(t, ".\n");
    }
    /* climate */
    bool ac;
    double cabin, outside, set;
    if (flag(c, "Vehicle.Cabin.HVAC.IsAirConditioningActive", &ac)) {
        if (ac && number(c, "Vehicle.Cabin.HVAC.Station.Row1.Driver.Temperature", &set)) cs_buf_printf(t, "Climate on, set to %.1f °C", set);
        else cs_buf_puts(t, "Climate off");
        if (number(c, "Vehicle.Cabin.HVAC.AmbientAirTemperature", &cabin)) cs_buf_printf(t, "; cabin %.1f °C", cabin);
        if (number(c, "Vehicle.Exterior.AirTemperature", &outside)) cs_buf_printf(t, ", outside %.1f °C", outside);
        cs_buf_puts(t, ".\n");
    }
    /* tyres */
    cs_buf lows = {0};
    int nlow = 0, ntyre = 0;
    double p[4];
    for (int i = 0; i < 4; i++) {
        char name[120];
        snprintf(name, sizeof name, "Vehicle.Chassis.Axle.%s.Tire.Pressure", wheel_names[i]);
        if (number(c, name, &p[i])) ntyre++;
        bool l;
        snprintf(name, sizeof name, "Vehicle.Chassis.Axle.%s.Tire.IsPressureLow", wheel_names[i]);
        if (flag(c, name, &l) && l) list_add(&lows, &nlow, wheel_words[i]);
    }
    if (ntyre == 4) {
        cs_buf_printf(t, "Tyres: %.0f, %.0f, %.0f, %.0f kPa (front left, front right, rear left, rear right)", p[0], p[1], p[2], p[3]);
        if (nlow) cs_buf_printf(t, "; low: %s", cs_buf_str(&lows));
        cs_buf_puts(t, ".\n");
    }
    cs_buf_free(&lows);
    double odo, service;
    bool due;
    if (number(c, "Vehicle.TraveledDistance", &odo)) {
        cs_buf_printf(t, "Odometer %.0f km", odo / 1000);
        if (flag(c, "Vehicle.Service.IsServiceDue", &due) && due) cs_buf_puts(t, "; service is due");
        else if (number(c, "Vehicle.Service.DistanceToService", &service)) cs_buf_printf(t, "; service in %.0f km", service);
        cs_buf_puts(t, ".\n");
    }
    double lv;
    if (number(c, "Vehicle.LowVoltageBattery.CurrentVoltage", &lv)) cs_buf_printf(t, "12 V battery %.1f V.\n", lv);
    cs_buf_printf(t, "Standing orders: %d", c->orders->n);
    uint64_t last = cs_car_last_event(c);
    const cs_event *e = last ? cs_orders_event(c->orders, last) : NULL;
    if (e) {
        char when[32];
        cs_iso_time(e->wall, when, sizeof when);
        cs_buf_printf(t, "; last report #%llu at %s: %s", (unsigned long long)e->id, when, e->say);
    }
    cs_buf_puts(t, ".\n");
    /* the values */
    cs_buf_puts(j, "{\"time\":");
    cs_json_str(j, iso);
    cs_buf_printf(j, ",\"bus_awake\":%s,\"signals\":{", awake ? "true" : "false");
    bool first = true;
    for (size_t i = 0; i < c->st.n; i++) {
        const cs_sig *s = &c->st.sigs[i];
        if (!s->has) continue;
        cs_buf_printf(j, "%s", first ? "" : ",");
        cs_json_str(j, s->name);
        cs_buf_puts(j, ":");
        cs_value_json(j, &s->v);
        first = false;
    }
    cs_buf_puts(j, "}}");
}

void cs_car_signals(cs_car *c, const char *match, cs_buf *t, cs_buf *j) {
    int n = 0;
    cs_buf_puts(j, "[");
    for (size_t i = 0; i < c->st.n; i++) {
        const cs_sig *s = &c->st.sigs[i];
        if (match && match[0] && !cs_icontains(s->name, match)) continue;
        char v[64] = "(not seen yet)";
        if (s->has) cs_value_text(&s->v, v, sizeof v);
        const char *word = s->has ? cs_vss_word(s->name, &s->v) : NULL;
        cs_buf_printf(t, "%s: %s%s%s%s%s", s->name, v, s->unit[0] && s->has && s->type == CS_NUM ? " " : "",
                      s->has && s->type == CS_NUM ? s->unit : "", word ? " (" : "", word ? word : "");
        if (word) cs_buf_puts(t, ")");
        if (s->has) cs_buf_printf(t, ", %.0f s ago", c->now - s->seen_at);
        cs_buf_puts(t, "\n");
        cs_buf_printf(j, "%s{\"name\":", n ? "," : "");
        cs_json_str(j, s->name);
        cs_buf_puts(j, ",\"value\":");
        if (s->has) cs_value_json(j, &s->v);
        else cs_buf_puts(j, "null");
        cs_buf_puts(j, ",\"unit\":");
        cs_json_str(j, s->unit);
        cs_buf_printf(j, ",\"type\":\"%s\"", cs_type_name(s->type));
        if (s->has) {
            cs_buf_puts(j, ",\"age_s\":");
            cs_buf_number(j, round(c->now - s->seen_at));
        }
        cs_buf_puts(j, "}");
        n++;
    }
    cs_buf_puts(j, "]");
    if (n == 0) cs_buf_printf(t, "No signal of this car has \"%s\" in its name.\n", match ? match : "");
}

void cs_car_orders_text(cs_car *c, cs_buf *t, cs_buf *j) {
    cs_buf_puts(j, "[");
    if (c->orders->n == 0) cs_buf_puts(t, "No standing orders.\n");
    for (int i = 0; i < c->orders->n; i++) {
        const cs_order *o = &c->orders->o[i];
        cs_buf_printf(t, "%s: when %s, say \"%s\"", o->name, o->when, o->say);
        if (o->once) cs_buf_puts(t, " (once)");
        else if (o->quiet_s > 0) cs_buf_printf(t, " (then quiet for %.0f min)", o->quiet_s / 60);
        if (o->fired) cs_buf_printf(t, "; reported %d time%s", o->fired, o->fired == 1 ? "" : "s");
        if (o->was_true) cs_buf_puts(t, "; holds now");
        cs_buf_puts(t, "\n");
        cs_buf_printf(j, "%s{\"name\":", i ? "," : "");
        cs_json_str(j, o->name);
        cs_buf_puts(j, ",\"when\":");
        cs_json_str(j, o->when);
        cs_buf_puts(j, ",\"say\":");
        cs_json_str(j, o->say);
        cs_buf_printf(j, ",\"quiet_s\":%.0f,\"once\":%s,\"fired\":%d,\"holds\":%s}", o->quiet_s, o->once ? "true" : "false", o->fired,
                      o->was_true ? "true" : "false");
    }
    cs_buf_puts(j, "]");
}

int cs_car_order_add(cs_car *c, const char *name, const char *when, const char *say, double quiet_s, bool once, char *why, size_t cap) {
    if (cs_orders_add(c->orders, &c->st, name, when, say, quiet_s, once, why, cap) != 0) return -1;
    save_orders(c);
    /* a condition already true is answered now, not at the next change */
    cs_orders_check(c->orders, &c->st, c->now, cs_car_wall(c));
    return 0;
}

bool cs_car_order_remove(cs_car *c, const char *name) {
    bool r = cs_orders_remove(c->orders, name);
    if (r) save_orders(c);
    return r;
}

uint64_t cs_car_last_event(const cs_car *c) { return c->orders->next_id - 1; }

void cs_car_events(cs_car *c, uint64_t after, int limit, cs_buf *t, cs_buf *j) {
    uint64_t last = cs_car_last_event(c);
    uint64_t from = after + 1;
    if (after == 0) from = last >= (uint64_t)limit ? last - (uint64_t)limit + 1 : 1;
    int n = 0;
    cs_buf_puts(j, "[");
    for (uint64_t id = from; id <= last && n < limit; id++) {
        const cs_event *e = cs_orders_event(c->orders, id);
        if (!e) continue;
        char when[32];
        cs_iso_time(e->wall, when, sizeof when);
        cs_buf_printf(t, "#%llu %s (%s): %s [%s]\n", (unsigned long long)e->id, when, e->order, e->say, e->values);
        cs_buf_printf(j, "%s{\"id\":%llu,\"time\":", n ? "," : "", (unsigned long long)e->id);
        cs_json_str(j, when);
        cs_buf_puts(j, ",\"order\":");
        cs_json_str(j, e->order);
        cs_buf_puts(j, ",\"say\":");
        cs_json_str(j, e->say);
        cs_buf_puts(j, ",\"values\":");
        cs_json_str(j, e->values);
        cs_buf_puts(j, "}");
        n++;
    }
    cs_buf_puts(j, "]");
    if (n == 0) cs_buf_puts(t, after ? "Nothing new.\n" : "No reports yet.\n");
}

void cs_car_logbook(cs_car *c, const char *kind, double since, int limit, cs_buf *t, cs_buf *j) {
    cs_logbook_read(c->lb, kind, since, limit, j);
    int n = cs_logbook_count(c->lb, kind, since);
    if (n == 0) cs_buf_puts(t, "Nothing in the logbook");
    else cs_buf_printf(t, "%d entr%s in the logbook", n, n == 1 ? "y" : "ies");
    if (kind && kind[0]) cs_buf_printf(t, " of kind %s", kind);
    cs_buf_puts(t, n > limit ? "; the newest follow" : "");
    cs_buf_puts(t, ".\n");
}

int cs_car_act(cs_car *c, cs_act_kind kind, bool on, double value, char *why, size_t cap) {
    if (!c->has_act) {
        snprintf(why, cap, "this program holds no actuator");
        return -1;
    }
    if (c->ntx >= CS_TX_MAX) {
        snprintf(why, cap, "the bus is busy");
        return -1;
    }
    cs_frame f;
    if (cs_act_begin(&c->act, kind, on, value, c->now, &f, why, cap) != 0) return -1;
    c->tx[c->ntx] = f;
    c->tx_bus[c->ntx] = c->p.body_bus;
    c->ntx++;
    return 0;
}

int cs_car_act_result(const cs_car *c) { return c->has_act ? cs_act_result(&c->act) : -1; }

void cs_car_act_done(cs_car *c, const char *act, const char *args, const char *result, const char *by) {
    cs_logbook_command(c->lb, cs_car_wall(c), act, args, result, by);
}
