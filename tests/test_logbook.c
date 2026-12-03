#include <stdlib.h>

#include "../src/logbook.h"
#include "t.h"

static void car(cs_store *st) {
    memset(st, 0, sizeof *st);
    cs_store_add(st, "Vehicle.Powertrain.Transmission.SelectedGear", CS_NUM, "");
    cs_store_add(st, "Vehicle.Speed", CS_NUM, "km/h");
    cs_store_add(st, "Vehicle.Powertrain.TractionBattery.StateOfCharge.Displayed", CS_NUM, "percent");
    cs_store_add(st, "Vehicle.Powertrain.TractionBattery.Charging.IsCharging", CS_BOOL, "");
}

#define T0 1796371200.0 /* 2026-12-04T08:00:00Z */

void test_logbook_trips_and_charging(void) {
    cs_store st;
    car(&st);
    cs_logbook *lb = malloc(sizeof *lb);
    T_INT(cs_logbook_open(lb, &st, NULL), 0);
    cs_store_set(&st, 0, cs_num(126), 0);
    cs_store_set(&st, 2, cs_num(80), 0);
    cs_logbook_step(lb, &st, 0, T0);
    /* drive: 36 km/h for 100 s is 1 km */
    cs_store_set(&st, 0, cs_num(127), 10);
    for (int t = 10; t <= 110; t++) {
        cs_store_set(&st, 1, cs_num(t == 50 ? 60 : 36), t);
        cs_logbook_step(lb, &st, t, T0 + t);
    }
    cs_store_set(&st, 1, cs_num(0), 111);
    cs_store_set(&st, 2, cs_num(79.5), 111);
    cs_store_set(&st, 0, cs_num(126), 111);
    cs_logbook_step(lb, &st, 111, T0 + 111);
    T_INT(cs_logbook_count(lb, "trip", 0), 0); /* not until it has been parked a minute */
    cs_logbook_step(lb, &st, 171, T0 + 171);
    T_INT(cs_logbook_count(lb, "trip", 0), 1);
    cs_buf b = {0};
    cs_logbook_read(lb, "trip", 0, 10, &b);
    T_HAS(cs_buf_str(&b), "\"kind\":\"trip\"");
    T_HAS(cs_buf_str(&b), "\"start\":\"2026-12-04T08:00:10Z\",\"end\":\"2026-12-04T08:01:51Z\"");
    T_HAS(cs_buf_str(&b), "\"top_kmh\":60");
    T_HAS(cs_buf_str(&b), "\"charge_used\":0.5");
    /* about 1 km (the one second at 60 adds a little) */
    T_HAS(cs_buf_str(&b), "\"km\":1.0");
    cs_buf_free(&b);
    /* a charging session */
    cs_store_set(&st, 3, cs_bool(true), 200);
    cs_logbook_step(lb, &st, 200, T0 + 200);
    cs_store_set(&st, 2, cs_num(80), 900);
    cs_store_set(&st, 3, cs_bool(false), 900);
    cs_logbook_step(lb, &st, 900, T0 + 900);
    b = (cs_buf){0};
    cs_logbook_read(lb, "", 0, 10, &b);
    /* newest first */
    T_HAS(cs_buf_str(&b), "[{\"wall\":1796371400,\"kind\":\"charging\"");
    T_HAS(cs_buf_str(&b), "\"from\":79.5,\"to\":80");
    cs_buf_free(&b);
    cs_logbook_close(lb);
    free(lb);
    cs_store_free(&st);
}

void test_logbook_keeps_its_file_and_reads_it_back(void) {
    cs_store st;
    car(&st);
    const char *path = "build/test-logbook.jsonl";
    remove(path);
    cs_logbook *lb = malloc(sizeof *lb);
    T_INT(cs_logbook_open(lb, &st, path), 0);
    cs_event e = {0};
    e.id = 7;
    e.wall = T0;
    snprintf(e.order, sizeof e.order, "tyre");
    snprintf(e.say, sizeof e.say, "Rear left tyre at 210 kPa, \"low\".");
    snprintf(e.values, sizeof e.values, "Vehicle.Chassis.Axle.Row2.Wheel.Left.Tire.Pressure=210");
    cs_logbook_event(lb, &e);
    cs_logbook_command(lb, T0 + 5, "lock", "{}", "done", "harness");
    cs_logbook_close(lb);
    T_INT(cs_logbook_open(lb, &st, path), 0);
    T_INT(cs_logbook_count(lb, "", 0), 2);
    T_INT(cs_logbook_count(lb, "event", 0), 1);
    T_INT(cs_logbook_count(lb, "", T0 + 1), 1);
    cs_buf b = {0};
    cs_logbook_read(lb, "event", 0, 5, &b);
    T_HAS(cs_buf_str(&b), "\"say\":\"Rear left tyre at 210 kPa, \\\"low\\\".\"");
    cs_buf_free(&b);
    cs_logbook_close(lb);
    free(lb);
    remove(path);
    cs_store_free(&st);
}
