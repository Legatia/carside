/* DBC files: messages, their signals and value tables; a frame's bytes to
 * a signal's value and back. Enough of the format for opendbc's files:
 * BO_, SG_ (Intel and Motorola byte order, signed, simple multiplexing),
 * VAL_, and opendbc's `CM_ "IMPORT other.dbc";`. Other lines (comments,
 * attributes, nodes) are skipped. */
#ifndef CS_DBC_H
#define CS_DBC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util.h"

typedef struct {
    int64_t raw;
    char *label;
} cs_dbc_value;

enum { CS_MUX_PLAIN = 0, CS_MUX_MULTIPLEXER, CS_MUX_MUXED };

typedef struct {
    char *name;
    /* Intel: the least significant bit; Motorola: the most significant,
     * both in DBC numbering (byte * 8 + bit, bit 0 the lowest). */
    uint16_t start, len;
    bool intel, is_signed;
    double factor, offset, min, max;
    char *unit;
    int mux;
    uint32_t mux_value;
    cs_dbc_value *values;
    size_t nvalues, cap_values;
} cs_dbc_signal;

typedef struct {
    uint32_t key; /* the id, with CS_EXT_FLAG for 29 bits */
    char *name;
    uint16_t size;
    cs_dbc_signal *signals;
    size_t nsignals, cap_signals;
} cs_dbc_message;

typedef struct {
    cs_dbc_message *messages; /* sorted by key once read */
    size_t nmessages, cap_messages;
} cs_dbc;

/* Reads a DBC file and the files it IMPORTs (from its own directory).
 * 0, or -1 with d set. */
int cs_dbc_load(cs_dbc *db, const char *path, cs_diag *d);
/* Parses DBC text; an IMPORT is refused when `path` is NULL. */
int cs_dbc_parse(cs_dbc *db, const char *text, size_t len, const char *path, cs_diag *d);
void cs_dbc_free(cs_dbc *db);

const cs_dbc_message *cs_dbc_by_key(const cs_dbc *db, uint32_t key);
const cs_dbc_message *cs_dbc_by_name(const cs_dbc *db, const char *name);
const cs_dbc_signal *cs_dbc_signal_named(const cs_dbc_message *m, const char *name);
size_t cs_dbc_signal_count(const cs_dbc *db);

/* The signal's bits as an unsigned number; false when the frame is too
 * short. */
bool cs_dbc_raw(const cs_dbc_signal *s, const uint8_t *data, size_t len, uint64_t *out);
/* The raw bits as a signed number when the signal is signed. */
int64_t cs_dbc_int(const cs_dbc_signal *s, uint64_t raw);
double cs_dbc_physical(const cs_dbc_signal *s, uint64_t raw);
/* The value table's name for a raw value, or NULL. */
const char *cs_dbc_label(const cs_dbc_signal *s, uint64_t raw);
/* The raw value a label stands for; false if it has none. */
bool cs_dbc_label_raw(const cs_dbc_signal *s, const char *label, int64_t *out);
/* Whether `s` is in this frame: a multiplexed signal only when the
 * multiplexer holds its number. */
bool cs_dbc_present(const cs_dbc_message *m, const cs_dbc_signal *s, const uint8_t *data, size_t len);

/* Writes raw bits into the frame; false when the frame is too short. */
bool cs_dbc_put(const cs_dbc_signal *s, uint8_t *data, size_t len, uint64_t raw);
/* Writes a physical value (rounded, kept within what the bits hold). */
bool cs_dbc_encode(const cs_dbc_signal *s, uint8_t *data, size_t len, double physical);

#endif
