#include "decode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int route_cmp(const void *a, const void *b) {
    uint32_t x = ((const cs_route *)a)->key, y = ((const cs_route *)b)->key;
    return x < y ? -1 : x > y;
}

int cs_decoder_init(cs_decoder *d, const cs_profile *p, cs_store *st) {
    memset(d, 0, sizeof *d);
    d->p = p;
    d->st = st;
    d->nbus = p->nbuses;
    d->bus = calloc(p->nbuses ? p->nbuses : 1, sizeof *d->bus);
    if (!d->bus) return -1;
    for (size_t i = 0; i < p->nsignals; i++) {
        const cs_psignal *s = &p->signals[i];
        cs_bus_routes *br = &d->bus[s->bus];
        cs_route *r = NULL;
        for (size_t k = 0; k < br->n; k++)
            if (br->routes[k].m == s->m) r = &br->routes[k];
        if (!r) {
            r = cs_grow(&br->routes, &br->n, &br->cap, sizeof *r);
            if (!r) return -1;
            r->key = s->m->key;
            r->m = s->m;
        }
        int *slot = cs_grow(&r->sig, &r->n, &r->cap, sizeof *slot);
        if (!slot) return -1;
        *slot = (int)i;
    }
    for (size_t b = 0; b < d->nbus; b++) qsort(d->bus[b].routes, d->bus[b].n, sizeof(cs_route), route_cmp);
    return 0;
}

void cs_decoder_free(cs_decoder *d) {
    for (size_t b = 0; b < d->nbus; b++) {
        for (size_t k = 0; k < d->bus[b].n; k++) free(d->bus[b].routes[k].sig);
        free(d->bus[b].routes);
    }
    free(d->bus);
    memset(d, 0, sizeof *d);
}

bool cs_decode_value(const cs_psignal *s, const uint8_t *data, size_t len, cs_value *out) {
    if (!cs_dbc_present(s->m, s->s, data, len)) return false;
    uint64_t raw;
    if (!cs_dbc_raw(s->s, data, len, &raw)) return false;
    if (s->nmaps > 0) {
        const char *label = cs_dbc_label(s->s, raw);
        int64_t n = cs_dbc_int(s->s, raw);
        for (size_t i = 0; i < s->nmaps; i++) {
            const cs_vmap *m = &s->maps[i];
            if (label && strcmp(m->from, label) == 0) {
                *out = m->to;
                return true;
            }
            double f;
            if (cs_parse_double(m->from, strlen(m->from), &f) && f == (double)n) {
                *out = m->to;
                return true;
            }
        }
        return false; /* a value the profile does not name: not usable */
    }
    switch (s->type) {
    case CS_NUM:
        *out = cs_num(cs_dbc_physical(s->s, raw));
        return true;
    case CS_BOOL:
        *out = cs_bool(cs_dbc_physical(s->s, raw) != 0);
        return true;
    case CS_STR: {
        const char *label = cs_dbc_label(s->s, raw);
        if (label) {
            *out = cs_str(label);
        } else {
            char t[32];
            snprintf(t, sizeof t, "%lld", (long long)cs_dbc_int(s->s, raw));
            *out = cs_str(t);
        }
        return true;
    }
    default:
        return false;
    }
}

int cs_decoder_frame(cs_decoder *d, int bus, const cs_frame *f, double now) {
    if (bus < 0 || (size_t)bus >= d->nbus) return 0;
    cs_bus_routes *br = &d->bus[bus];
    br->frames++;
    br->last_frame = now;
    size_t lo = 0, hi = br->n;
    const cs_route *r = NULL;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (br->routes[mid].key == f->id) {
            r = &br->routes[mid];
            break;
        }
        if (br->routes[mid].key < f->id) lo = mid + 1;
        else hi = mid;
    }
    if (!r) {
        br->unread++;
        return 0;
    }
    int changed = 0;
    for (size_t i = 0; i < r->n; i++) {
        const cs_psignal *s = &d->p->signals[r->sig[i]];
        cs_value v;
        if (!cs_decode_value(s, f->data, f->len, &v)) continue;
        if (cs_store_set(d->st, r->sig[i], v, now)) changed++;
    }
    return changed;
}

bool cs_decoder_awake(const cs_decoder *d, int bus, double now) {
    if (bus < 0 || (size_t)bus >= d->nbus) return false;
    return d->bus[bus].frames > 0 && now - d->bus[bus].last_frame <= d->p->silent_s;
}
