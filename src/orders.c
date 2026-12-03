#include "orders.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void cs_orders_init(cs_orders *os) {
    memset(os, 0, sizeof *os);
    os->next_id = 1;
}

static bool name_ok(const char *s) {
    size_t n = strlen(s);
    if (n == 0 || n >= CS_NAME_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return true;
}

static bool text_ok(const char *s) {
    for (; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r') return false;
    return true;
}

int cs_orders_add(cs_orders *os, const cs_store *st, const char *name, const char *when, const char *say, double quiet_s,
                  bool once, char *why, size_t why_cap) {
    if (!name_ok(name)) {
        snprintf(why, why_cap, "a name is 1 to %d letters, digits, - or _", CS_NAME_MAX - 1);
        return -1;
    }
    if (strlen(when) >= CS_WHEN_MAX || strlen(say) >= CS_SAY_MAX || !text_ok(when) || !text_ok(say)) {
        snprintf(why, why_cap, "when is at most %d characters and say at most %d, each one line", CS_WHEN_MAX - 1, CS_SAY_MAX - 1);
        return -1;
    }
    if (say[0] == 0) {
        snprintf(why, why_cap, "say what the order reports");
        return -1;
    }
    if (quiet_s < 0 || quiet_s > 30 * 86400.0) {
        snprintf(why, why_cap, "quiet is 0 to 30 days");
        return -1;
    }
    cs_cond c;
    if (cs_cond_parse(&c, when, st, why, why_cap) != 0) return -1;
    cs_order *o = NULL;
    for (int i = 0; i < os->n; i++)
        if (strcmp(os->o[i].name, name) == 0) o = &os->o[i];
    if (!o) {
        if (os->n >= CS_ORDERS_MAX) {
            snprintf(why, why_cap, "at most %d standing orders; remove one first", CS_ORDERS_MAX);
            return -1;
        }
        o = &os->o[os->n++];
    }
    memset(o, 0, sizeof *o);
    snprintf(o->name, sizeof o->name, "%s", name);
    snprintf(o->when, sizeof o->when, "%s", when);
    snprintf(o->say, sizeof o->say, "%s", say);
    o->quiet_s = quiet_s;
    o->once = once;
    o->cond = c;
    o->last_fired = -1;
    o->true_since = -1;
    os->seen_version = 0; /* look at it at the next check */
    return 0;
}

bool cs_orders_remove(cs_orders *os, const char *name) {
    for (int i = 0; i < os->n; i++) {
        if (strcmp(os->o[i].name, name) != 0) continue;
        memmove(&os->o[i], &os->o[i + 1], (size_t)(os->n - i - 1) * sizeof os->o[0]);
        os->n--;
        return true;
    }
    return false;
}

const cs_order *cs_orders_find(const cs_orders *os, const char *name) {
    for (int i = 0; i < os->n; i++)
        if (strcmp(os->o[i].name, name) == 0) return &os->o[i];
    return NULL;
}

static void values_text(const cs_cond *c, const cs_store *st, char *out, size_t cap) {
    size_t used = 0;
    out[0] = 0;
    for (int k = 0; k < c->count; k++) {
        if (c->n[k].kind != CS_N_CMP) continue;
        int sig = c->n[k].sig;
        bool dup = false;
        for (int j = 0; j < k; j++)
            if (c->n[j].kind == CS_N_CMP && c->n[j].sig == sig) dup = true;
        if (dup) continue;
        const cs_sig *s = &st->sigs[sig];
        char v[48];
        if (s->has) cs_value_text(&s->v, v, sizeof v);
        else snprintf(v, sizeof v, "(none)");
        int w = snprintf(out + used, cap - used, "%s%s=%s", used ? ", " : "", s->name, v);
        if (w < 0 || (size_t)w >= cap - used) break;
        used += (size_t)w;
    }
}

static void fire(cs_orders *os, cs_order *o, const cs_store *st, double now, double wall) {
    cs_event *e = &os->ev[(os->next_id - 1) % CS_EVENTS_MAX];
    memset(e, 0, sizeof *e);
    e->id = os->next_id++;
    e->t = now;
    e->wall = wall;
    snprintf(e->order, sizeof e->order, "%s", o->name);
    snprintf(e->say, sizeof e->say, "%s", o->say);
    values_text(&o->cond, st, e->values, sizeof e->values);
    o->last_fired = now;
    o->fired++;
    if (os->on_event) os->on_event(os->ctx, e);
}

int cs_orders_check(cs_orders *os, const cs_store *st, double now, double wall) {
    bool changed = st->version != os->seen_version;
    bool pending = false;
    for (int i = 0; i < os->n && !pending; i++)
        if (os->o[i].was_true && !os->o[i].handled) pending = true;
    if (!changed && !pending) return 0;
    os->seen_version = st->version;
    int fired = 0;
    for (int i = 0; i < os->n; i++) {
        cs_order *o = &os->o[i];
        bool now_true = cs_cond_eval(&o->cond, st);
        if (!now_true) {
            o->was_true = false;
            o->handled = false;
            o->true_since = -1;
            continue;
        }
        if (!o->was_true) {
            o->was_true = true;
            o->true_since = now;
        }
        if (o->handled || now - o->true_since < o->cond.hold_s) continue;
        o->handled = true; /* answered for this stretch, fired or kept quiet */
        if (o->once && o->fired > 0) continue;
        if (o->last_fired >= 0 && now - o->last_fired < o->quiet_s) continue;
        fire(os, o, st, now, wall);
        fired++;
    }
    return fired;
}

const cs_event *cs_orders_event(const cs_orders *os, uint64_t id) {
    if (id == 0 || id >= os->next_id) return NULL;
    if (os->next_id - id > CS_EVENTS_MAX) return NULL;
    return &os->ev[(id - 1) % CS_EVENTS_MAX];
}

void cs_orders_save_text(const cs_orders *os, cs_buf *out) {
    for (int i = 0; i < os->n; i++) {
        const cs_order *o = &os->o[i];
        cs_buf_printf(out, "%s\t%g\t%s\t%s\t%s\n", o->name, o->quiet_s, o->once ? "once" : "repeat", o->when, o->say);
    }
}

int cs_orders_load_text(cs_orders *os, const cs_store *st, const char *text, size_t len, int *skipped) {
    size_t at = 0;
    const char *l;
    size_t ln;
    *skipped = 0;
    while (cs_next_line(text, len, &at, &l, &ln)) {
        if (ln == 0) continue;
        char *line = cs_strndup(l, ln);
        if (!line) return -1;
        char *f[5];
        int nf = 0;
        char *p = line;
        f[nf++] = p;
        while (*p && nf < 5) {
            if (*p == '\t') {
                *p = 0;
                f[nf++] = p + 1;
            }
            p++;
        }
        double quiet;
        char why[200];
        if (nf != 5 || !cs_parse_double(f[1], strlen(f[1]), &quiet) ||
            cs_orders_add(os, st, f[0], f[3], f[4], quiet, strcmp(f[2], "once") == 0, why, sizeof why) != 0)
            (*skipped)++;
        free(line);
    }
    return 0;
}
