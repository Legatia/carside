#include <stdlib.h>

#include "../src/candump.h"
#include "../src/dbc.h"
#include "t.h"

static const char sample[] =
    "VERSION \"\"\n"
    "BU_: A B\n"
    "BO_ 599 DI_speed: 8 A\n"
    " SG_ DI_vehicleSpeed : 12|12@1+ (0.08,-40) [-40|285] \"kph\"  B\n"
    " SG_ DI_uiSpeed : 24|9@1+ (1,0) [0|510] \"\"  B\n"
    "BO_ 580 SPEED: 5 A\n"
    " SG_ speed : 31|16@0+ (0.01,0) [0|655.35] \"km/h\" B\n"
    " SG_ nibble : 3|12@0+ (1,0) [0|4095] \"\" B\n"
    " SG_ blink : 25|2@0+ (1,0) [0|3] \"\" B\n"
    "BO_ 300 MUXED: 8 A\n"
    " SG_ page M : 0|2@1+ (1,0) [0|3] \"\" B\n"
    " SG_ temp m1 : 8|8@1- (0.5,0) [-64|63.5] \"C\" B\n"
    " SG_ volts m2 : 8|16@1+ (0.001,0) [0|65.535] \"V\" B\n"
    "BO_ 2365583360 EXT: 8 A\n"
    " SG_ x : 0|8@1+ (1,0) [0|255] \"\" B\n"
    "BO_ 160 BIG: 32 A\n"
    " SG_ far : 200|12@1+ (1,0) [0|4095] \"\" B\n"
    "BO_ 3221225472 VECTOR__INDEPENDENT_SIG_MSG: 0 Vector__XXX\n"
    " SG_ orphan : 0|8@1+ (1,0) [0|255] \"\" B\n"
    "CM_ SG_ 599 DI_vehicleSpeed \"a comment\n"
    " that runs on\n"
    "BO_ 999 NOT_A_MESSAGE: 8 A\";\n"
    "BA_DEF_ BO_ \"GenMsgCycleTime\" INT 0 65535;\n"
    "VAL_ 580 blink 0 \"off\" 1 \"left\" 2 \"right\" ;\n"
    "VAL_ 300 page 1 \"temperature\" 2 \"voltage\" ;\n";

static int load(cs_dbc *db) {
    cs_diag d = {0};
    return cs_dbc_parse(db, sample, sizeof sample - 1, NULL, &d);
}

void test_dbc_messages_signals_comments_value_tables(void) {
    cs_dbc db;
    T_INT(load(&db), 0);
    T_INT(db.nmessages, 5);
    T_CHECK(cs_dbc_by_name(&db, "NOT_A_MESSAGE") == NULL);
    T_CHECK(cs_dbc_by_name(&db, "VECTOR__INDEPENDENT_SIG_MSG") == NULL);
    const cs_dbc_message *m = cs_dbc_by_name(&db, "DI_speed");
    T_CHECK(m != NULL);
    T_INT(m->key, 599);
    T_INT(m->nsignals, 2);
    T_CHECK(cs_dbc_by_key(&db, 599) == m);
    const cs_dbc_signal *s = cs_dbc_signal_named(m, "DI_vehicleSpeed");
    T_CHECK(s && s->intel && !s->is_signed);
    T_NEAR(s->factor, 0.08, 1e-12);
    T_NEAR(s->offset, -40, 1e-12);
    T_NEAR(s->max, 285, 1e-12);
    T_STR(s->unit, "kph");
    const cs_dbc_signal *blink = cs_dbc_signal_named(cs_dbc_by_name(&db, "SPEED"), "blink");
    T_STR(cs_dbc_label(blink, 2), "right");
    int64_t r;
    T_CHECK(cs_dbc_label_raw(blink, "left", &r) && r == 1);
    T_INT(cs_dbc_by_name(&db, "EXT")->key, 0x0CFFF000u | CS_EXT_FLAG);
    cs_dbc_free(&db);
}

void test_dbc_intel_low_bit_first_across_bytes(void) {
    cs_dbc db;
    T_INT(load(&db), 0);
    const cs_dbc_signal *s = cs_dbc_signal_named(cs_dbc_by_name(&db, "DI_speed"), "DI_vehicleSpeed");
    const uint8_t data[8] = {0x00, 0x00, 0x5A, 0, 0, 0, 0, 0};
    uint64_t raw = 0;
    T_CHECK(cs_dbc_raw(s, data, 8, &raw));
    T_INT(raw, 0x5A0);
    T_NEAR(cs_dbc_physical(s, raw), 75.2, 1e-9);
    const cs_dbc_signal *far = cs_dbc_signal_named(cs_dbc_by_name(&db, "BIG"), "far");
    uint8_t big[32] = {0};
    big[25] = 0xCD;
    big[26] = 0x0B;
    T_CHECK(cs_dbc_raw(far, big, 32, &raw));
    T_INT(raw, 0xBCD);
    T_CHECK(!cs_dbc_raw(far, big, 20, &raw));
    cs_dbc_free(&db);
}

void test_dbc_motorola_high_bit_first(void) {
    cs_dbc db;
    T_INT(load(&db), 0);
    const cs_dbc_message *m = cs_dbc_by_name(&db, "SPEED");
    const uint8_t data[5] = {0xAB, 0xCD, 0, 0x13, 0x88};
    uint64_t raw;
    T_CHECK(cs_dbc_raw(cs_dbc_signal_named(m, "speed"), data, 5, &raw));
    T_INT(raw, 5000);
    T_NEAR(cs_dbc_physical(cs_dbc_signal_named(m, "speed"), raw), 50, 1e-9);
    T_CHECK(cs_dbc_raw(cs_dbc_signal_named(m, "nibble"), data, 5, &raw));
    T_INT(raw, 0xBCD);
    const uint8_t blink[5] = {0, 0, 0, 2, 0};
    T_CHECK(cs_dbc_raw(cs_dbc_signal_named(m, "blink"), blink, 5, &raw));
    T_INT(raw, 2);
    cs_dbc_free(&db);
}

void test_dbc_signed_and_multiplexed(void) {
    cs_dbc db;
    T_INT(load(&db), 0);
    const cs_dbc_message *m = cs_dbc_by_name(&db, "MUXED");
    const cs_dbc_signal *temp = cs_dbc_signal_named(m, "temp"), *volts = cs_dbc_signal_named(m, "volts");
    const uint8_t page1[8] = {1, 0xFC, 0, 0, 0, 0, 0, 0};
    T_CHECK(cs_dbc_present(m, temp, page1, 8));
    T_CHECK(!cs_dbc_present(m, volts, page1, 8));
    uint64_t raw;
    T_CHECK(cs_dbc_raw(temp, page1, 8, &raw));
    T_NEAR(cs_dbc_physical(temp, raw), -2, 1e-9);
    const uint8_t page2[8] = {2, 0x10, 0x27, 0, 0, 0, 0, 0};
    T_CHECK(cs_dbc_present(m, volts, page2, 8));
    T_CHECK(cs_dbc_raw(volts, page2, 8, &raw));
    T_NEAR(cs_dbc_physical(volts, raw), 10, 1e-9);
    T_STR(cs_dbc_label(cs_dbc_signal_named(m, "page"), 2), "voltage");
    cs_dbc_free(&db);
}

void test_dbc_encode_round_trips_both_byte_orders(void) {
    cs_dbc db;
    T_INT(load(&db), 0);
    uint8_t f[8] = {0};
    const cs_dbc_signal *s = cs_dbc_signal_named(cs_dbc_by_name(&db, "DI_speed"), "DI_vehicleSpeed");
    T_CHECK(cs_dbc_encode(s, f, 8, 75.2));
    uint64_t raw;
    T_CHECK(cs_dbc_raw(s, f, 8, &raw));
    T_NEAR(cs_dbc_physical(s, raw), 75.2, 1e-9);
    /* the other signal's bits are left alone */
    const cs_dbc_signal *ui = cs_dbc_signal_named(cs_dbc_by_name(&db, "DI_speed"), "DI_uiSpeed");
    T_CHECK(cs_dbc_encode(ui, f, 8, 300));
    T_CHECK(cs_dbc_raw(s, f, 8, &raw));
    T_NEAR(cs_dbc_physical(s, raw), 75.2, 1e-9);
    const cs_dbc_message *m = cs_dbc_by_name(&db, "SPEED");
    uint8_t g[5] = {0};
    T_CHECK(cs_dbc_encode(cs_dbc_signal_named(m, "speed"), g, 5, 50));
    T_INT(g[3], 0x13);
    T_INT(g[4], 0x88);
    T_CHECK(cs_dbc_encode(cs_dbc_signal_named(m, "nibble"), g, 5, 0xBCD));
    T_INT(g[0] & 0x0F, 0x0B);
    T_INT(g[1], 0xCD);
    /* signed, and beyond what the bits hold: kept at the edge */
    const cs_dbc_signal *temp = cs_dbc_signal_named(cs_dbc_by_name(&db, "MUXED"), "temp");
    uint8_t h[8] = {0};
    T_CHECK(cs_dbc_encode(temp, h, 8, -2));
    T_INT(h[1], 0xFC);
    T_CHECK(cs_dbc_encode(temp, h, 8, 1000));
    T_CHECK(cs_dbc_raw(temp, h, 8, &raw));
    T_NEAR(cs_dbc_physical(temp, raw), 63.5, 1e-9);
    /* a frame too short is left as it was */
    uint8_t shortf[3] = {1, 2, 3};
    T_CHECK(!cs_dbc_encode(cs_dbc_signal_named(m, "speed"), shortf, 3, 50));
    T_INT(shortf[2], 3);
    cs_dbc_free(&db);
}

void test_dbc_a_broken_line_says_where(void) {
    cs_dbc db;
    cs_diag d = {0};
    const char *text = "BO_ 1 A: 8 X\n SG_ s : 0|8@2+ (1,0) [0|1] \"\" X\n";
    T_INT(cs_dbc_parse(&db, text, strlen(text), NULL, &d), -1);
    T_INT(d.line, 2);
    T_STR(d.what, "bad SG_ line");
    T_INT(db.nmessages, 0);
}

void test_candump_lines(void) {
    cs_candump c;
    const char *l1 = "(1216.673121) can0 257#EFC7320F04701901";
    T_CHECK(cs_candump_line(l1, strlen(l1), &c));
    T_STR(c.iface, "can0");
    T_INT(c.frame.id, 0x257);
    T_INT(c.frame.len, 8);
    T_INT(c.frame.data[0], 0xEF);
    T_INT(c.frame.fd, 0);
    T_NEAR(c.frame.t, 1216.673121, 1e-9);
    const char *l2 = "(1609.652959) can1 1AA##04B7FE740705000000028008000000000";
    T_CHECK(cs_candump_line(l2, strlen(l2), &c));
    T_INT(c.frame.fd, 1);
    T_INT(c.frame.len, 16);
    T_INT(c.frame.data[0], 0x4B);
    const char *l3 = "(1.0) can0 18FF1234#01\r";
    T_CHECK(cs_candump_line(l3, strlen(l3), &c));
    T_INT(c.frame.id, 0x18FF1234u | CS_EXT_FLAG);
    T_CHECK(!cs_candump_line("(1.0) can0 123#R", 16, &c));
    T_CHECK(!cs_candump_line("not a log line", 14, &c));
    T_CHECK(!cs_candump_line("(1.0) can0 123#ABC", 18, &c));
}
