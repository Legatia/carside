/* The whole car's side, off QNX: the Model 3 profile, a short scenario
 * with a drive made here, the body model, orders, logbook and acts. */
#include <stdlib.h>

#include "../src/car.h"
#include "t.h"

static void put(const cs_profile *p, cs_frame *f, const char *msg, const char *sig, const char *label, double v) {
    const cs_dbc_message *m = cs_profile_message(p, 0, msg);
    const cs_dbc_signal *s = cs_dbc_signal_named(m, sig);
    f->id = m->key;
    f->len = (uint8_t)m->size;
    int64_t raw;
    if (label && cs_dbc_label_raw(s, label, &raw)) cs_dbc_put(s, f->data, f->len, (uint64_t)raw);
    else cs_dbc_encode(s, f->data, f->len, v);
}

static void line(FILE *out, double t, const cs_frame *f) {
    fprintf(out, "(%.3f) can0 %03X#", t, f->id);
    for (int i = 0; i < f->len; i++) fprintf(out, "%02X", f->data[i]);
    fprintf(out, "\n");
}

/* 20 s at 36 km/h in Drive, the parking brake off */
static int write_drive(const cs_profile *p, const char *path) {
    FILE *out = fopen(path, "wb");
    if (!out) return -1;
    for (int k = 0; k < 200; k++) {
        double t = 1000 + k * 0.1;
        cs_frame f = {0};
        put(p, &f, "DI_systemStatus", "DI_gear", "DI_GEAR_D", 0);
        line(out, t, &f);
        memset(&f, 0, sizeof f);
        put(p, &f, "DI_speed", "DI_vehicleSpeed", NULL, 36);
        line(out, t, &f);
        memset(&f, 0, sizeof f);
        put(p, &f, "DI_state", "DI_parkBrakeState", "RELEASED", 0);
        line(out, t, &f);
        memset(&f, 0, sizeof f);
        put(p, &f, "ESP_B", "ESP_vehicleStandstillSts", "NOT_STANDSTILL", 0);
        line(out, t, &f);
    }
    fclose(out);
    return 0;
}

static const char scenario[] =
    "[scenario]\n"
    "name = a test morning\n"
    "start = 2026-12-04T06:00:00Z\n"
    "[log drive]\n"
    "file = test-drive.log\n"
    "map = can0:party\n"
    "[park]\n"
    "bus = party\n"
    "DI_systemStatus.DI_gear = DI_GEAR_P\n"
    "DI_speed.DI_vehicleSpeed = 0\n"
    "DI_state.DI_parkBrakeState = APPLIED\n"
    "ESP_B.ESP_vehicleStandstillSts = STANDSTILL\n"
    "[body]\n"
    "soc = 50\n"
    "plugged = true\n"
    "tyre.RL = 245\n"
    "leak.RL = 300\n"
    "window.FR = 30\n"
    "[phase home]\n"
    "park = 120s\n"
    "speed = 50\n"
    "[phase go]\n"
    "drive = drive\n"
    "[at 30s]\n"
    "outside_temp = -2\n";

static void run_to(cs_car *c, double until) {
    for (double t = c->now; t <= until; t += 0.1) cs_car_advance(c, t);
}

void test_car_a_morning_end_to_end(void) {
    cs_car *c = malloc(sizeof *c);
    cs_diag d = {0};
    /* the profile, to write the drive in its own messages */
    cs_profile p;
    T_INT(cs_profile_load(&p, "profiles/model3.ini", &d), 0);
    T_INT(write_drive(&p, "build/test-drive.log"), 0);
    cs_profile_free(&p);
    FILE *f = fopen("build/test-scenario.ini", "wb");
    fputs(scenario, f);
    fclose(f);
    cs_car_opts o = {"profiles/model3.ini", "build/test-scenario.ini", NULL, true, true};
    if (cs_car_open(c, &o, &d) != 0) T_FAIL("%s:%d %s", d.path, d.line, d.what);
    T_STR(c->sc.name, "a test morning");
    run_to(c, 10);
    cs_buf t = {0}, j = {0};
    cs_car_status(c, &t, &j);
    T_HAS(cs_buf_str(&t), "at 2026-12-04T06:00:10Z");
    T_HAS(cs_buf_str(&t), "Parked (in Park, parking brake on).");
    T_HAS(cs_buf_str(&t), "Locked: all doors and the trunk.");
    T_HAS(cs_buf_str(&t), "Open: front passenger window 30 %.");
    T_HAS(cs_buf_str(&t), "Charge 50 % (about 250 km), plugged in, limit 80 %.");
    T_HAS(cs_buf_str(&j), "\"Vehicle.Powertrain.Transmission.SelectedGear\":126");
    cs_buf_free(&t);
    cs_buf_free(&j);
    /* a standing order the butler leaves: the tyre */
    char why[200];
    T_INT(cs_car_order_add(c, "tyre-rl", "Vehicle.Chassis.Axle.Row2.Wheel.Left.Tire.IsPressureLow == true",
                           "The rear left tyre is losing pressure.", 3600, false, why, sizeof why), 0);
    T_INT(cs_car_last_event(c), 0);
    /* acts while parked: closing the windows and charging */
    T_INT(cs_car_act(c, CS_ACT_CLOSE_WINDOWS, true, 0, why, sizeof why), 0);
    T_INT(cs_car_act_result(c), -1);
    run_to(c, 10.5);
    T_INT(cs_car_act_result(c), 0);
    T_INT(cs_car_act(c, CS_ACT_CHARGING, true, 0, why, sizeof why), 0);
    run_to(c, 11);
    T_INT(cs_car_act_result(c), 0);
    run_to(c, 15);
    t = (cs_buf){0};
    j = (cs_buf){0};
    cs_car_status(c, &t, &j);
    T_HAS(cs_buf_str(&t), "Windows: closed.");
    T_HAS(cs_buf_str(&t), ", charging (done in about");
    cs_buf_free(&t);
    cs_buf_free(&j);
    /* unlocking is off in this profile */
    T_INT(cs_car_act(c, CS_ACT_UNLOCK, true, 0, why, sizeof why), -1);
    T_STR(why, "unlocking is off in this car's profile");
    /* the tyre: 245 kPa losing 300 an hour is under 240 after a minute */
    run_to(c, 90);
    T_INT(cs_car_last_event(c), 1);
    t = (cs_buf){0};
    j = (cs_buf){0};
    cs_car_events(c, 0, 10, &t, &j);
    T_HAS(cs_buf_str(&t), "#1 2026-12-04T06:01:");
    T_HAS(cs_buf_str(&t), "(tyre-rl): The rear left tyre is losing pressure.");
    cs_buf_free(&t);
    cs_buf_free(&j);
    /* the drive: from 120 s to 140 s; an act is refused */
    run_to(c, 125);
    T_INT(cs_car_act(c, CS_ACT_LOCK, true, 0, why, sizeof why), -1);
    T_STR(why, "refused: the car is not in Park; nothing acts on a car that is not parked");
    t = (cs_buf){0};
    j = (cs_buf){0};
    cs_car_status(c, &t, &j);
    T_HAS(cs_buf_str(&t), "Driving: 36 km/h in Drive.");
    cs_buf_free(&t);
    cs_buf_free(&j);
    /* parked again, and a minute later the trip is in the logbook */
    run_to(c, 210);
    t = (cs_buf){0};
    j = (cs_buf){0};
    cs_car_logbook(c, "trip", 0, 10, &t, &j);
    T_HAS(cs_buf_str(&t), "1 entry in the logbook of kind trip.");
    T_HAS(cs_buf_str(&j), "\"top_kmh\":36");
    T_HAS(cs_buf_str(&j), "\"start\":\"2026-12-04T06:02:00Z\"");
    cs_buf_free(&t);
    cs_buf_free(&j);
    /* charging stopped when the car drove off */
    t = (cs_buf){0};
    j = (cs_buf){0};
    cs_car_logbook(c, "charging", 0, 10, &t, &j);
    T_HAS(cs_buf_str(&t), "1 entry");
    cs_buf_free(&t);
    cs_buf_free(&j);
    cs_car_close(c);
    free(c);
}
