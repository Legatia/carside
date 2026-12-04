#include "dbc.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame.h"

/* ---- reading a line ---- */

typedef struct {
    const char *s;
    size_t n, i;
} cursor;

static bool delim(char c) {
    switch (c) {
    case ' ': case '\t': case ':': case '|': case '@': case '(': case ')':
    case ',': case '[': case ']': case '"': case ';':
        return true;
    default:
        return false;
    }
}

static void ws(cursor *c) {
    while (c->i < c->n && (c->s[c->i] == ' ' || c->s[c->i] == '\t')) c->i++;
}

static char peek(cursor *c) { return c->i < c->n ? c->s[c->i] : 0; }

static bool word(cursor *c, const char **w, size_t *wn) {
    ws(c);
    size_t b = c->i;
    while (c->i < c->n && !delim(c->s[c->i])) c->i++;
    *w = c->s + b;
    *wn = c->i - b;
    return *wn > 0;
}

static bool expect(cursor *c, char ch) {
    ws(c);
    if (peek(c) != ch) return false;
    c->i++;
    return true;
}

static bool until(cursor *c, char ch, const char **w, size_t *wn) {
    size_t b = c->i;
    while (c->i < c->n && c->s[c->i] != ch) c->i++;
    if (c->i >= c->n) return false;
    *w = c->s + b;
    *wn = c->i - b;
    c->i++;
    return true;
}

static bool quoted(cursor *c, const char **w, size_t *wn) {
    if (!expect(c, '"')) return false;
    return until(c, '"', w, wn);
}

/* ---- the parser ---- */

typedef struct {
    uint32_t key;
    char *signal;
    cs_dbc_value *values;
    size_t n, cap;
} pending_vals;

typedef struct {
    cs_dbc *db;
    cs_diag *d;
    long current; /* index of the message SG_ lines belong to, or -1 */
    pending_vals *vals;
    size_t nvals, capvals;
} parser;

static uint32_t key_of(uint64_t id) {
    if (id & 0x80000000u) return (uint32_t)(id & CS_ID_MASK) | CS_EXT_FLAG;
    return (uint32_t)(id & CS_ID_MASK);
}

static int bad(parser *p, const char *path, int line, const char *what) {
    cs_diag_set(p->d, path, line, "%s", what);
    return -1;
}

/* 0 ok, 1 skipped (a placeholder), -1 bad, -2 out of memory */
static int message(parser *p, cursor *c) {
    const char *w;
    size_t wn;
    uint64_t id, size;
    word(c, &w, &wn); /* BO_ */
    if (!word(c, &w, &wn) || !cs_parse_u64(w, wn, 10, &id)) return -1;
    const char *name;
    size_t name_n;
    if (!word(c, &name, &name_n) || !expect(c, ':')) return -1;
    if (!word(c, &w, &wn) || !cs_parse_u64(w, wn, 10, &size) || size > 0xffff) return -1;
    /* opendbc's and Vector's placeholder for signals without a message */
    if (id == 0xC0000000u) {
        p->current = -1;
        return 1;
    }
    cs_dbc_message *m = cs_grow(&p->db->messages, &p->db->nmessages, &p->db->cap_messages, sizeof *m);
    if (!m) return -2;
    m->key = key_of(id);
    m->name = cs_strndup(name, name_n);
    m->size = (uint16_t)size;
    if (!m->name) return -2;
    p->current = (long)(p->db->nmessages - 1);
    return 0;
}

static int parse_signal(parser *p, cursor *c) {
    const char *w, *name;
    size_t wn, name_n;
    word(c, &w, &wn); /* SG_ */
    if (!word(c, &name, &name_n)) return -1;
    int mux = CS_MUX_PLAIN;
    uint32_t mux_value = 0;
    ws(c);
    if (peek(c) != ':') {
        if (!word(c, &w, &wn)) return -1;
        if (wn == 1 && w[0] == 'M') {
            mux = CS_MUX_MULTIPLEXER;
        } else if (wn >= 2 && w[0] == 'm') {
            size_t dn = wn - 1;
            while (dn > 0 && w[dn] == 'M') dn--; /* "m1M": muxed and a multiplexer itself */
            uint64_t v;
            if (!cs_parse_u64(w + 1, dn, 10, &v) || v > 0xffffffffu) return -1;
            mux = CS_MUX_MUXED;
            mux_value = (uint32_t)v;
        } else {
            return -1;
        }
    }
    if (!expect(c, ':')) return -1;
    uint64_t start, len;
    if (!word(c, &w, &wn) || !cs_parse_u64(w, wn, 10, &start) || start > 511) return -1;
    if (!expect(c, '|')) return -1;
    if (!word(c, &w, &wn) || !cs_parse_u64(w, wn, 10, &len) || len == 0 || len > 64) return -1;
    if (!expect(c, '@')) return -1;
    if (!word(c, &w, &wn) || wn != 2 || (w[0] != '0' && w[0] != '1') || (w[1] != '+' && w[1] != '-')) return -1;
    bool intel = w[0] == '1', is_signed = w[1] == '-';
    double factor, offset, min = 0, max = 0;
    if (!expect(c, '(')) return -1;
    if (!word(c, &w, &wn) || !cs_parse_double(w, wn, &factor)) return -1;
    if (!expect(c, ',')) return -1;
    if (!word(c, &w, &wn) || !cs_parse_double(w, wn, &offset)) return -1;
    if (!expect(c, ')') || !expect(c, '[')) return -1;
    if (word(c, &w, &wn)) cs_parse_double(w, wn, &min);
    if (expect(c, '|') && word(c, &w, &wn)) cs_parse_double(w, wn, &max);
    if (!expect(c, ']')) return -1;
    const char *unit = "";
    size_t unit_n = 0;
    quoted(c, &unit, &unit_n);

    cs_dbc_message *m = &p->db->messages[p->current];
    cs_dbc_signal *s = cs_grow(&m->signals, &m->nsignals, &m->cap_signals, sizeof *s);
    if (!s) return -2;
    s->name = cs_strndup(name, name_n);
    s->unit = cs_strndup(unit, unit_n);
    if (!s->name || !s->unit) return -2;
    s->start = (uint16_t)start;
    s->len = (uint16_t)len;
    s->intel = intel;
    s->is_signed = is_signed;
    s->factor = factor;
    s->offset = offset;
    s->min = min;
    s->max = max;
    s->mux = mux;
    s->mux_value = mux_value;
    return 0;
}

static int value_table(parser *p, cursor *c) {
    const char *w;
    size_t wn;
    uint64_t id;
    word(c, &w, &wn); /* VAL_ */
    if (!word(c, &w, &wn) || !cs_parse_u64(w, wn, 10, &id)) return -1;
    const char *sig;
    size_t sig_n;
    if (!word(c, &sig, &sig_n)) return -1;
    pending_vals *pv = cs_grow(&p->vals, &p->nvals, &p->capvals, sizeof *pv);
    if (!pv) return -2;
    pv->key = key_of(id);
    pv->signal = cs_strndup(sig, sig_n);
    if (!pv->signal) return -2;
    for (;;) {
        ws(c);
        if (peek(c) == ';' || peek(c) == 0) break;
        int64_t raw;
        if (!word(c, &w, &wn) || !cs_parse_i64(w, wn, 10, &raw)) return -1;
        const char *lab;
        size_t lab_n;
        if (!quoted(c, &lab, &lab_n)) return -1;
        cs_dbc_value *v = cs_grow(&pv->values, &pv->n, &pv->cap, sizeof *v);
        if (!v) return -2;
        v->raw = raw;
        v->label = cs_strndup(lab, lab_n);
        if (!v->label) return -2;
    }
    return 0;
}

static size_t count_quotes(const char *s, size_t n) {
    size_t q = 0;
    for (size_t i = 0; i < n; i++)
        if (s[i] == '"') q++;
    return q;
}

static int parse_text(parser *p, const char *text, size_t len, const char *path, int depth);

static int parse_file(parser *p, const char *path, int depth) {
    if (depth > 4) return bad(p, path, 0, "IMPORTs nested too deep");
    size_t len;
    char *text = cs_read_file(path, &len);
    if (!text) return bad(p, path, 0, "can't be read");
    int r = parse_text(p, text, len, path, depth);
    free(text);
    return r;
}

static int parse_text(parser *p, const char *text, size_t len, const char *path, int depth) {
    const char *where = path ? path : "(text)";
    bool in_string = false;
    int n = 0;
    size_t at = 0;
    const char *raw;
    size_t raw_n;
    while (cs_next_line(text, len, &at, &raw, &raw_n)) {
        n++;
        size_t ln = raw_n;
        const char *line = cs_trim(raw, &ln);
        size_t quotes = count_quotes(line, ln);
        if (in_string) {
            if (quotes % 2 == 1) in_string = false;
            continue;
        }
        cursor c = {line, ln, 0};
        if (cs_starts(line, ln, "CM_ \"IMPORT ")) {
            const char *rest = line + 12;
            size_t rest_n = ln - 12;
            size_t e = 0;
            while (e < rest_n && rest[e] != '"') e++;
            if (e == rest_n) return bad(p, where, n, "bad IMPORT");
            if (!path) return bad(p, where, n, "IMPORT without a file");
            p->current = -1;
            const char *slash = strrchr(path, '/');
            const char *bslash = strrchr(path, '\\');
            if (bslash && (!slash || bslash > slash)) slash = bslash;
            size_t dir_n = slash ? (size_t)(slash - path) : 1;
            char other[512];
            if (snprintf(other, sizeof other, "%.*s/%.*s", (int)dir_n, slash ? path : ".", (int)e, rest) >= (int)sizeof other)
                return bad(p, where, n, "IMPORT path too long");
            if (parse_file(p, other, depth + 1) != 0) return -1;
            continue;
        }
        int r = 0;
        if (cs_starts(line, ln, "BO_ ")) {
            r = message(p, &c);
            if (r == -1) return bad(p, where, n, "bad BO_ line");
        } else if (cs_starts(line, ln, "SG_ ")) {
            if (p->current < 0) {
                /* a signal of the placeholder message is skipped with it */
                continue;
            }
            r = parse_signal(p, &c);
            if (r == -1) return bad(p, where, n, "bad SG_ line");
        } else if (cs_starts(line, ln, "VAL_ ")) {
            p->current = -1;
            r = value_table(p, &c);
            if (r == -1) return bad(p, where, n, "bad VAL_ line");
        } else {
            if (ln > 0) p->current = -1;
            /* a comment or attribute string can run over several lines */
            if (quotes % 2 == 1) in_string = true;
        }
        if (r == -2) return bad(p, where, n, "out of memory");
    }
    return 0;
}

static int by_key_cmp(const void *a, const void *b) {
    uint32_t x = ((const cs_dbc_message *)a)->key, y = ((const cs_dbc_message *)b)->key;
    return x < y ? -1 : x > y;
}

static void free_vals(parser *p) {
    for (size_t i = 0; i < p->nvals; i++) {
        free(p->vals[i].signal);
        for (size_t j = 0; j < p->vals[i].n; j++) free(p->vals[i].values[j].label);
        free(p->vals[i].values);
    }
    free(p->vals);
}

static int finish(parser *p) {
    cs_dbc *db = p->db;
    qsort(db->messages, db->nmessages, sizeof *db->messages, by_key_cmp);
    for (size_t i = 0; i < p->nvals; i++) {
        pending_vals *pv = &p->vals[i];
        cs_dbc_message *m = (cs_dbc_message *)cs_dbc_by_key(db, pv->key);
        cs_dbc_signal *s = m ? (cs_dbc_signal *)cs_dbc_signal_named(m, pv->signal) : NULL;
        if (!s) continue;
        for (size_t j = 0; j < s->nvalues; j++) free(s->values[j].label);
        free(s->values);
        s->values = pv->values;
        s->nvalues = s->cap_values = pv->n;
        pv->values = NULL;
        pv->n = 0;
    }
    free_vals(p);
    return 0;
}

int cs_dbc_parse(cs_dbc *db, const char *text, size_t len, const char *path, cs_diag *d) {
    memset(db, 0, sizeof *db);
    parser p = {db, d, -1, NULL, 0, 0};
    if (parse_text(&p, text, len, path, 0) != 0) {
        free_vals(&p);
        cs_dbc_free(db);
        return -1;
    }
    return finish(&p);
}

int cs_dbc_load(cs_dbc *db, const char *path, cs_diag *d) {
    memset(db, 0, sizeof *db);
    parser p = {db, d, -1, NULL, 0, 0};
    if (parse_file(&p, path, 0) != 0) {
        free_vals(&p);
        cs_dbc_free(db);
        return -1;
    }
    return finish(&p);
}

void cs_dbc_free(cs_dbc *db) {
    for (size_t i = 0; i < db->nmessages; i++) {
        cs_dbc_message *m = &db->messages[i];
        for (size_t j = 0; j < m->nsignals; j++) {
            cs_dbc_signal *s = &m->signals[j];
            free(s->name);
            free(s->unit);
            for (size_t k = 0; k < s->nvalues; k++) free(s->values[k].label);
            free(s->values);
        }
        free(m->signals);
        free(m->name);
    }
    free(db->messages);
    memset(db, 0, sizeof *db);
}

const cs_dbc_message *cs_dbc_by_key(const cs_dbc *db, uint32_t key) {
    size_t lo = 0, hi = db->nmessages;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        uint32_t k = db->messages[mid].key;
        if (k == key) return &db->messages[mid];
        if (k < key) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

const cs_dbc_message *cs_dbc_by_name(const cs_dbc *db, const char *name) {
    for (size_t i = 0; i < db->nmessages; i++)
        if (strcmp(db->messages[i].name, name) == 0) return &db->messages[i];
    return NULL;
}

const cs_dbc_signal *cs_dbc_signal_named(const cs_dbc_message *m, const char *name) {
    for (size_t i = 0; i < m->nsignals; i++)
        if (strcmp(m->signals[i].name, name) == 0) return &m->signals[i];
    return NULL;
}

size_t cs_dbc_signal_count(const cs_dbc *db) {
    size_t n = 0;
    for (size_t i = 0; i < db->nmessages; i++) n += db->messages[i].nsignals;
    return n;
}

/* ---- bits ---- */

/* Motorola: from the most significant bit down, within a byte towards bit
 * 0, then on to bit 7 of the next byte. */
static size_t moto_next(size_t pos) { return pos % 8 == 0 ? pos + 15 : pos - 1; }

bool cs_dbc_raw(const cs_dbc_signal *s, const uint8_t *data, size_t len, uint64_t *out) {
    if (s->len == 0 || s->len > 64) return false;
    uint64_t v = 0;
    if (s->intel) {
        if (((size_t)s->start + s->len - 1) / 8 >= len) return false;
        for (uint16_t i = 0; i < s->len; i++) {
            size_t bit = (size_t)s->start + i;
            uint64_t b = (data[bit / 8] >> (bit % 8)) & 1u;
            v |= b << i;
        }
    } else {
        size_t pos = s->start;
        for (uint16_t i = 0; i < s->len; i++) {
            if (pos / 8 >= len) return false;
            uint64_t b = (data[pos / 8] >> (pos % 8)) & 1u;
            v = (v << 1) | b;
            pos = moto_next(pos);
        }
    }
    *out = v;
    return true;
}

int64_t cs_dbc_int(const cs_dbc_signal *s, uint64_t raw) {
    if (!s->is_signed || s->len == 64) return (int64_t)raw;
    uint64_t top = (uint64_t)1 << (s->len - 1);
    if ((raw & top) == 0) return (int64_t)raw;
    return (int64_t)raw - ((int64_t)1 << s->len);
}

double cs_dbc_physical(const cs_dbc_signal *s, uint64_t raw) {
    return (double)cs_dbc_int(s, raw) * s->factor + s->offset;
}

const char *cs_dbc_label(const cs_dbc_signal *s, uint64_t raw) {
    int64_t n = cs_dbc_int(s, raw);
    for (size_t i = 0; i < s->nvalues; i++)
        if (s->values[i].raw == n) return s->values[i].label;
    return NULL;
}

bool cs_dbc_label_raw(const cs_dbc_signal *s, const char *label, int64_t *out) {
    for (size_t i = 0; i < s->nvalues; i++)
        if (strcmp(s->values[i].label, label) == 0) {
            *out = s->values[i].raw;
            return true;
        }
    return false;
}

bool cs_dbc_present(const cs_dbc_message *m, const cs_dbc_signal *s, const uint8_t *data, size_t len) {
    if (s->mux != CS_MUX_MUXED) return true;
    for (size_t i = 0; i < m->nsignals; i++) {
        if (m->signals[i].mux != CS_MUX_MULTIPLEXER) continue;
        uint64_t r;
        if (!cs_dbc_raw(&m->signals[i], data, len, &r)) return false;
        return r == s->mux_value;
    }
    return false;
}

bool cs_dbc_put(const cs_dbc_signal *s, uint8_t *data, size_t len, uint64_t raw) {
    if (s->len == 0 || s->len > 64) return false;
    if (s->intel) {
        if (((size_t)s->start + s->len - 1) / 8 >= len) return false;
        for (uint16_t i = 0; i < s->len; i++) {
            size_t bit = (size_t)s->start + i;
            uint8_t mask = (uint8_t)(1u << (bit % 8));
            if ((raw >> i) & 1u) data[bit / 8] |= mask;
            else data[bit / 8] &= (uint8_t)~mask;
        }
    } else {
        /* check the whole span first, so a short frame is left as it was */
        size_t pos = s->start;
        for (uint16_t i = 0; i < s->len; i++) {
            if (pos / 8 >= len) return false;
            pos = moto_next(pos);
        }
        pos = s->start;
        for (uint16_t i = 0; i < s->len; i++) {
            uint8_t mask = (uint8_t)(1u << (pos % 8));
            if ((raw >> (s->len - 1 - i)) & 1u) data[pos / 8] |= mask;
            else data[pos / 8] &= (uint8_t)~mask;
            pos = moto_next(pos);
        }
    }
    return true;
}

bool cs_dbc_encode(const cs_dbc_signal *s, uint8_t *data, size_t len, double physical) {
    if (s->factor == 0) return false;
    double n = round((physical - s->offset) / s->factor);
    double lo, hi;
    if (s->len >= 64) {
        lo = s->is_signed ? -9.2e18 : 0;
        hi = s->is_signed ? 9.2e18 : 1.8e19;
    } else if (s->is_signed) {
        lo = -ldexp(1.0, s->len - 1);
        hi = ldexp(1.0, s->len - 1) - 1;
    } else {
        lo = 0;
        hi = ldexp(1.0, s->len) - 1;
    }
    if (n < lo) n = lo;
    if (n > hi) n = hi;
    uint64_t raw;
    if (n < 0) {
        int64_t v = (int64_t)n;
        raw = (uint64_t)v;
        if (s->len < 64) raw &= (((uint64_t)1 << s->len) - 1);
    } else {
        raw = (uint64_t)n;
    }
    return cs_dbc_put(s, data, len, raw);
}
