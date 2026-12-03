/* Frames to signals: for each bus, which messages the profile reads and
 * which store entries their signals set. */
#ifndef CS_DECODE_H
#define CS_DECODE_H

#include <stddef.h>
#include <stdint.h>

#include "frame.h"
#include "profile.h"
#include "store.h"

typedef struct {
    uint32_t key;
    const cs_dbc_message *m;
    int *sig; /* indexes into the profile's signals (= the store's) */
    size_t n, cap;
} cs_route;

typedef struct {
    cs_route *routes;
    size_t n, cap;
    double last_frame; /* when a frame last came, on this bus */
    uint64_t frames;
    uint64_t unread;   /* frames of messages no signal reads */
} cs_bus_routes;

typedef struct {
    const cs_profile *p;
    cs_store *st;
    cs_bus_routes *bus; /* one per profile bus */
    size_t nbus;
} cs_decoder;

/* The store must have been filled from the same profile. */
int cs_decoder_init(cs_decoder *d, const cs_profile *p, cs_store *st);
void cs_decoder_free(cs_decoder *d);
/* Decodes one frame of `bus`; the number of signals it changed. */
int cs_decoder_frame(cs_decoder *d, int bus, const cs_frame *f, double now);
/* Whether a bus had a frame within the profile's silent_s. */
bool cs_decoder_awake(const cs_decoder *d, int bus, double now);
/* What a DBC value becomes under a profile signal's mapping; false when
 * the signal holds nothing usable in this frame. */
bool cs_decode_value(const cs_psignal *s, const uint8_t *data, size_t len, cs_value *out);

#endif
