#include <stdlib.h>

#include "../src/cond.h"
#include "../src/orders.h"
#include "../src/store.h"
#include "t.h"

static void car(cs_store *st) {
    memset(st, 0, sizeof *st);
    cs_store_add(st, "Vehicle.Speed", CS_NUM, "km/h");
    cs_store_add(st, "Vehicle.IsMoving", CS_BOOL, "");
    cs_store_add(st, "Vehicle.Powertrain.Transmission.SelectedGear", CS_NUM, "");
    cs_store_add(st, "Vehicle.Cabin.Door.Row1.DriverSide.IsLocked", CS_BOOL, "");
    cs_store_add(st, "Vehicle.Body.Windshield.Front.Wiping.Mode", CS_STR, "");
}

#define SPEED 0
#define MOVING 1
#define GEAR 2
#define LOCKED 3
#define WIPERS 4

void test_cond_compares_joins_and_says_what_is_wrong(void) {
    cs_store st;
    car(&st);
    cs_cond c;
    char why[200];
    T_INT(cs_cond_parse(&c, "Vehicle.Speed > 30 and not (Vehicle.IsMoving == false)", &st, why, sizeof why), 0);
    T_CHECK(!cs_cond_eval(&c, &st)); /* no values yet: false */
    cs_store_set(&st, SPEED, cs_num(44.8), 1);
    cs_store_set(&st, MOVING, cs_bool(true), 1);
    T_CHECK(cs_cond_eval(&c, &st));
    T_CHECK(cs_cond_uses(&c, SPEED) && cs_cond_uses(&c, MOVING) && !cs_cond_uses(&c, GEAR));
    T_INT(cs_cond_parse(&c, "Vehicle.Powertrain.Transmission.SelectedGear == Park or Vehicle.Speed<1", &st, why, sizeof why), 0);
    T_CHECK(!cs_cond_eval(&c, &st));
    cs_store_set(&st, GEAR, cs_num(126), 2);
    T_CHECK(cs_cond_eval(&c, &st));
    T_INT(cs_cond_parse(&c, "Vehicle.Body.Windshield.Front.Wiping.Mode != \"OFF\"", &st, why, sizeof why), 0);
    cs_store_set(&st, WIPERS, cs_str("SLOW"), 2);
    T_CHECK(cs_cond_eval(&c, &st));
    T_INT(cs_cond_parse(&c, "Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == false for 10m", &st, why, sizeof why), 0);
    T_NEAR(c.hold_s, 600, 1e-9);
    double dd;
    T_CHECK(cs_duration("2h10m", 5, &dd) && dd == 7800);
    T_CHECK(cs_duration("90", 2, &dd) && dd == 90);
    T_CHECK(cs_duration("1d", 2, &dd) && dd == 86400);
    T_CHECK(!cs_duration("10x", 3, &dd) && !cs_duration("m", 1, &dd) && !cs_duration("-5m", 3, &dd));
    /* what is wrong, said plainly */
    T_INT(cs_cond_parse(&c, "Vehicle.Altitude > 3", &st, why, sizeof why), -1);
    T_STR(why, "no signal Vehicle.Altitude on this car");
    T_INT(cs_cond_parse(&c, "Vehicle.IsMoving == 3", &st, why, sizeof why), -1);
    T_STR(why, "Vehicle.IsMoving is a boolean, and 3 is not one");
    T_INT(cs_cond_parse(&c, "Vehicle.IsMoving > false", &st, why, sizeof why), -1);
    T_HAS(why, "only with == or !=");
    T_INT(cs_cond_parse(&c, "(Vehicle.Speed > 3", &st, why, sizeof why), -1);
    T_HAS(why, "without its )");
    T_INT(cs_cond_parse(&c, "Vehicle.Speed > 3 junk", &st, why, sizeof why), -1);
    T_HAS(why, "unexpected text");
    /* at most 32 parts */
    char big[2000] = "Vehicle.Speed > 1";
    for (int i = 0; i < 20; i++) strcat(big, " and Vehicle.Speed > 1");
    T_INT(cs_cond_parse(&c, big, &st, why, sizeof why), -1);
    T_HAS(why, "at most 32");
    cs_store_free(&st);
}

typedef struct {
    int n;
    char last[64];
} seen;

static void note(void *ctx, const cs_event *e) {
    seen *s = ctx;
    s->n++;
    snprintf(s->last, sizeof s->last, "%s", e->order);
}

void test_orders_fire_on_becoming_true_then_keep_quiet(void) {
    cs_store st;
    car(&st);
    cs_orders *os = malloc(sizeof *os);
    cs_orders_init(os);
    seen s = {0};
    os->on_event = note;
    os->ctx = &s;
    char why[200];
    T_INT(cs_orders_add(os, &st, "fast", "Vehicle.Speed > 100", "Over 100.", 3600, false, why, sizeof why), 0);
    cs_store_set(&st, SPEED, cs_num(50), 0);
    T_INT(cs_orders_check(os, &st, 0, 0), 0);
    cs_store_set(&st, SPEED, cs_num(110), 10);
    T_INT(cs_orders_check(os, &st, 10, 0), 1);
    T_INT(s.n, 1);
    T_STR(s.last, "fast");
    const cs_event *e = cs_orders_event(os, 1);
    T_CHECK(e != NULL);
    T_STR(e->values, "Vehicle.Speed=110");
    /* still true: not again */
    cs_store_set(&st, SPEED, cs_num(120), 20);
    T_INT(cs_orders_check(os, &st, 20, 0), 0);
    /* false, then true within the quiet time: kept quiet */
    cs_store_set(&st, SPEED, cs_num(90), 30);
    cs_orders_check(os, &st, 30, 0);
    cs_store_set(&st, SPEED, cs_num(105), 40);
    T_INT(cs_orders_check(os, &st, 40, 0), 0);
    /* and after it: fires */
    cs_store_set(&st, SPEED, cs_num(90), 4000);
    cs_orders_check(os, &st, 4000, 0);
    cs_store_set(&st, SPEED, cs_num(105), 4001);
    T_INT(cs_orders_check(os, &st, 4001, 0), 1);
    T_INT(s.n, 2);
    free(os);
    cs_store_free(&st);
}

void test_orders_for_waits_and_once_is_once(void) {
    cs_store st;
    car(&st);
    cs_orders *os = malloc(sizeof *os);
    cs_orders_init(os);
    char why[200];
    T_INT(cs_orders_add(os, &st, "unlocked", "Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == false for 10m",
                        "Unlocked for 10 minutes.", 0, true, why, sizeof why), 0);
    cs_store_set(&st, LOCKED, cs_bool(false), 0);
    T_INT(cs_orders_check(os, &st, 0, 0), 0);
    T_INT(cs_orders_check(os, &st, 599, 0), 0); /* no change, but a `for` is pending */
    T_INT(cs_orders_check(os, &st, 600, 0), 1);
    T_INT(cs_orders_check(os, &st, 700, 0), 0);
    /* locked before the 10 minutes: nothing */
    cs_store_set(&st, LOCKED, cs_bool(true), 800);
    cs_orders_check(os, &st, 800, 0);
    cs_store_set(&st, LOCKED, cs_bool(false), 900);
    cs_orders_check(os, &st, 900, 0);
    T_INT(cs_orders_check(os, &st, 2000, 0), 0); /* once: never again */
    T_INT(os->next_id, 2);
    /* removing, and the limits */
    T_CHECK(cs_orders_remove(os, "unlocked"));
    T_CHECK(!cs_orders_remove(os, "unlocked"));
    T_INT(cs_orders_add(os, &st, "bad name!", "Vehicle.Speed > 1", "x", 0, false, why, sizeof why), -1);
    T_INT(cs_orders_add(os, &st, "nosay", "Vehicle.Speed > 1", "", 0, false, why, sizeof why), -1);
    for (int i = 0; i < CS_ORDERS_MAX; i++) {
        char n[16];
        snprintf(n, sizeof n, "o%d", i);
        T_INT(cs_orders_add(os, &st, n, "Vehicle.Speed > 1", "x", 0, false, why, sizeof why), 0);
    }
    T_INT(cs_orders_add(os, &st, "one-more", "Vehicle.Speed > 1", "x", 0, false, why, sizeof why), -1);
    T_HAS(why, "at most 64");
    /* the same name replaces */
    T_INT(cs_orders_add(os, &st, "o3", "Vehicle.Speed > 2", "y", 0, false, why, sizeof why), 0);
    T_INT(os->n, CS_ORDERS_MAX);
    free(os);
    cs_store_free(&st);
}

void test_orders_are_saved_and_read_back(void) {
    cs_store st;
    car(&st);
    cs_orders *os = malloc(sizeof *os), *back = malloc(sizeof *back);
    cs_orders_init(os);
    cs_orders_init(back);
    char why[200];
    T_INT(cs_orders_add(os, &st, "parked-open", "Vehicle.Speed < 1 and Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == false for 5m",
                        "Parked and not locked.", 1800, false, why, sizeof why), 0);
    T_INT(cs_orders_add(os, &st, "first-drive", "Vehicle.IsMoving == true", "It moved.", 0, true, why, sizeof why), 0);
    cs_buf b = {0};
    cs_orders_save_text(os, &b);
    const char *text = cs_buf_str(&b);
    /* plus a line naming a signal this car has not */
    char more[1200];
    snprintf(more, sizeof more, "%sgone\t0\trepeat\tVehicle.Altitude > 3\tHigh.\n", text);
    int skipped = 0;
    T_INT(cs_orders_load_text(back, &st, more, strlen(more), &skipped), 0);
    T_INT(skipped, 1);
    T_INT(back->n, 2);
    const cs_order *o = cs_orders_find(back, "parked-open");
    T_CHECK(o != NULL);
    T_NEAR(o->quiet_s, 1800, 1e-9);
    T_NEAR(o->cond.hold_s, 300, 1e-9);
    T_CHECK(cs_orders_find(back, "first-drive")->once);
    cs_buf_free(&b);
    free(os);
    free(back);
    cs_store_free(&st);
}
