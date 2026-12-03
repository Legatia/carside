#include "profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ini.h"
#include "vss.h"

static int fail(cs_diag *d, const char *path, int line, const char *msg) {
    cs_diag_set(d, path, line, "%s", msg);
    return -1;
}

int cs_profile_bus(const cs_profile *p, const char *name) {
    for (size_t i = 0; i < p->nbuses; i++)
        if (strcmp(p->buses[i].name, name) == 0) return (int)i;
    return -1;
}

int cs_profile_bus_by_log(const cs_profile *p, const char *log) {
    for (size_t i = 0; i < p->nbuses; i++)
        if (strcmp(p->buses[i].log, log) == 0) return (int)i;
    return -1;
}

const cs_dbc_message *cs_profile_message(const cs_profile *p, int bus, const char *name) {
    if (bus < 0 || (size_t)bus >= p->nbuses) return NULL;
    const cs_pbus *b = &p->buses[bus];
    for (size_t i = 0; i < b->ndbc; i++) {
        const cs_dbc_message *m = cs_dbc_by_name(&b->dbc[i], name);
        if (m) return m;
    }
    return NULL;
}

const cs_dbc_message *cs_profile_message_by_key(const cs_profile *p, int bus, uint32_t key) {
    if (bus < 0 || (size_t)bus >= p->nbuses) return NULL;
    const cs_pbus *b = &p->buses[bus];
    for (size_t i = 0; i < b->ndbc; i++) {
        const cs_dbc_message *m = cs_dbc_by_key(&b->dbc[i], key);
        if (m) return m;
    }
    return NULL;
}

static bool yes(const char *v, bool *out) {
    if (strcmp(v, "yes") == 0 || strcmp(v, "on") == 0 || strcmp(v, "true") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(v, "no") == 0 || strcmp(v, "off") == 0 || strcmp(v, "false") == 0) {
        *out = false;
        return true;
    }
    return false;
}

static cs_type type_named(const char *v) {
    if (strcmp(v, "number") == 0) return CS_NUM;
    if (strcmp(v, "boolean") == 0 || strcmp(v, "bool") == 0) return CS_BOOL;
    if (strcmp(v, "string") == 0) return CS_STR;
    return CS_NONE;
}

/* "DI_GEAR_P:126, DI_GEAR_R:-1" into s's maps (the targets are read once
 * the signal's type is known) */
static int read_maps(cs_psignal *s, const char *v, const char *path, int line, cs_diag *d) {
    const char *at = v;
    while (*at) {
        const char *comma = strchr(at, ',');
        size_t n = comma ? (size_t)(comma - at) : strlen(at);
        const char *item = cs_trim(at, &n);
        if (n > 0) {
            size_t colon = 0;
            while (colon < n && item[colon] != ':') colon++;
            if (colon == 0 || colon >= n - 1) return fail(d, path, line, "values = FROM:TO, FROM:TO …");
            cs_vmap *m = cs_grow(&s->maps, &s->nmaps, &s->cap_maps, sizeof *m);
            if (!m) return fail(d, path, line, "out of memory");
            size_t fn = colon, tn = n - colon - 1;
            const char *f = cs_trim(item, &fn);
            const char *t = cs_trim(item + colon + 1, &tn);
            m->from = cs_strndup(f, fn);
            /* kept as text in to.str until the type is known */
            if (tn >= CS_STR_MAX) return fail(d, path, line, "a value in values = is too long");
            m->to = cs_str("");
            memcpy(m->to.str, t, tn);
            m->to.str[tn] = 0;
            if (!m->from) return fail(d, path, line, "out of memory");
        }
        if (!comma) break;
        at = comma + 1;
    }
    return 0;
}

static int finish_signal(cs_profile *p, cs_psignal *s, cs_type given, cs_diag *d) {
    const char *path = p->path;
    if (s->bus < 0) return fail(d, path, s->line, "a [signal] needs from = BUS MESSAGE.SIGNAL");
    cs_vss found;
    const cs_vss *vss = cs_vss_find(s->name, &found) ? &found : NULL;
    if (!vss && !s->overlay) {
        char msg[300];
        snprintf(msg, sizeof msg, "%s is not a VSS name carside knows (overlay = yes for a name of the profile's own)", s->name);
        return fail(d, path, s->line, msg);
    }
    if (vss) {
        if (given != CS_NONE && given != vss->type) {
            char msg[300];
            snprintf(msg, sizeof msg, "%s is a %s in VSS", s->name, cs_type_name(vss->type));
            return fail(d, path, s->line, msg);
        }
        s->type = vss->type;
        if (!s->unit || !s->unit[0]) {
            free(s->unit);
            s->unit = cs_strdup(vss->unit);
        }
    } else {
        if (given == CS_NONE) return fail(d, path, s->line, "a signal of the profile's own needs type = number, boolean or string");
        s->type = given;
    }
    if (!s->unit) s->unit = cs_strdup("");
    s->m = cs_profile_message(p, s->bus, s->message);
    if (!s->m) {
        char msg[300];
        snprintf(msg, sizeof msg, "no message %s in the DBC files of bus %s", s->message, p->buses[s->bus].name);
        return fail(d, path, s->line, msg);
    }
    s->s = cs_dbc_signal_named(s->m, s->signal);
    if (!s->s) {
        char msg[300];
        snprintf(msg, sizeof msg, "message %s has no signal %s", s->message, s->signal);
        return fail(d, path, s->line, msg);
    }
    for (size_t i = 0; i < s->nmaps; i++) {
        cs_vmap *m = &s->maps[i];
        char text[CS_STR_MAX];
        snprintf(text, sizeof text, "%s", m->to.str);
        if (!cs_value_parse(text, strlen(text), s->type, &m->to)) {
            char msg[300];
            snprintf(msg, sizeof msg, "values: %s is not a %s", text, cs_type_name(s->type));
            return fail(d, path, s->line, msg);
        }
        int64_t raw;
        double num;
        if (!cs_dbc_label_raw(s->s, m->from, &raw) && !cs_parse_double(m->from, strlen(m->from), &num)) {
            char msg[300];
            snprintf(msg, sizeof msg, "values: %s is neither a value name of %s nor a number", m->from, s->signal);
            return fail(d, path, s->line, msg);
        }
    }
    return 0;
}

int cs_profile_parse(cs_profile *p, const char *text, size_t len, const char *path, cs_diag *d) {
    memset(p, 0, sizeof *p);
    p->path = cs_strdup(path ? path : "(text)");
    p->silent_s = 5;
    p->acts_per_hour = 10;
    p->body_bus = -1;
    cs_ini ini;
    if (cs_ini_parse(&ini, text, len, p->path, d) != 0) {
        cs_profile_free(p);
        return -1;
    }
    int r = -1;
    cs_type *given = NULL; /* type = of each signal, in order */
    size_t ngiven = 0, capgiven = 0;
    /* buses first: a signal names one */
    for (size_t i = 0; i < ini.n; i++) {
        cs_ini_entry *e = &ini.e[i];
        if (strcmp(e->kind, "bus") != 0) continue;
        if (!e->name[0]) {
            fail(d, p->path, e->line, "[bus NAME]");
            goto out;
        }
        int b = cs_profile_bus(p, e->name);
        if (e->key[0] == 0) {
            if (b >= 0) {
                fail(d, p->path, e->line, "a bus named twice");
                goto out;
            }
            cs_pbus *bus = cs_grow(&p->buses, &p->nbuses, &p->cap_buses, sizeof *bus);
            if (!bus) goto oom;
            bus->name = cs_strdup(e->name);
            continue;
        }
        cs_pbus *bus = &p->buses[b];
        if (strcmp(e->key, "log") == 0) {
            free(bus->log);
            bus->log = cs_strdup(e->value);
        } else if (strcmp(e->key, "qnx") == 0) {
            free(bus->qnx);
            bus->qnx = cs_strdup(e->value);
        } else if (strcmp(e->key, "interface") == 0) {
            free(bus->iface);
            bus->iface = cs_strdup(e->value);
        } else if (strcmp(e->key, "body") == 0) {
            if (!yes(e->value, &bus->body)) {
                fail(d, p->path, e->line, "body = yes or no");
                goto out;
            }
        } else if (strcmp(e->key, "dbc") == 0) {
            if (bus->ndbc == CS_BUS_DBC_MAX) {
                fail(d, p->path, e->line, "at most 4 dbc = lines a bus");
                goto out;
            }
            char full[512];
            cs_path_near(p->path, e->value, full, sizeof full);
            cs_diag dd = {0};
            if (cs_dbc_load(&bus->dbc[bus->ndbc], full, &dd) != 0) {
                char msg[600];
                snprintf(msg, sizeof msg, "%s: %s%s%.0d", full, dd.what, dd.line ? " at line " : "", dd.line);
                fail(d, p->path, e->line, msg);
                goto out;
            }
            bus->dbc_path[bus->ndbc] = cs_strdup(full);
            bus->ndbc++;
        } else {
            fail(d, p->path, e->line, "a [bus] takes log, dbc, qnx, interface, body");
            goto out;
        }
    }
    for (size_t i = 0; i < p->nbuses; i++) {
        cs_pbus *b = &p->buses[i];
        if (!b->log) b->log = cs_strdup(b->name);
        if (!b->iface) b->iface = cs_strdup(b->name);
        if (!b->qnx) b->qnx = cs_strdup("/dev/can0");
        if (b->ndbc == 0) {
            char msg[200];
            snprintf(msg, sizeof msg, "bus %s has no dbc =", b->name);
            fail(d, p->path, 0, msg);
            goto out;
        }
        if (b->body) {
            if (p->body_bus >= 0) {
                fail(d, p->path, 0, "body = yes on more than one bus");
                goto out;
            }
            p->body_bus = (int)i;
        }
    }
    for (size_t i = 0; i < ini.n; i++) {
        cs_ini_entry *e = &ini.e[i];
        if (strcmp(e->kind, "bus") == 0) continue;
        if (strcmp(e->kind, "car") == 0) {
            if (!e->key[0]) continue;
            if (strcmp(e->key, "name") == 0) {
                free(p->car_name);
                p->car_name = cs_strdup(e->value);
            } else if (strcmp(e->key, "silent_s") == 0) {
                if (!cs_parse_double(e->value, strlen(e->value), &p->silent_s) || p->silent_s <= 0) {
                    fail(d, p->path, e->line, "silent_s = seconds");
                    goto out;
                }
            } else if (strcmp(e->key, "unlock") == 0) {
                if (!yes(e->value, &p->unlock)) {
                    fail(d, p->path, e->line, "unlock = on or off");
                    goto out;
                }
            } else if (strcmp(e->key, "acts_per_hour") == 0) {
                int64_t n;
                if (!cs_parse_i64(e->value, strlen(e->value), 10, &n) || n < 1 || n > 60) {
                    fail(d, p->path, e->line, "acts_per_hour = 1 to 60");
                    goto out;
                }
                p->acts_per_hour = (int)n;
            } else {
                fail(d, p->path, e->line, "[car] takes name, silent_s, unlock, acts_per_hour");
                goto out;
            }
            continue;
        }
        if (strcmp(e->kind, "signal") == 0) {
            if (!e->key[0]) {
                if (!e->name[0]) {
                    fail(d, p->path, e->line, "[signal VSS.NAME]");
                    goto out;
                }
                for (size_t k = 0; k < p->nsignals; k++)
                    if (strcmp(p->signals[k].name, e->name) == 0) {
                        fail(d, p->path, e->line, "a signal named twice");
                        goto out;
                    }
                cs_psignal *s = cs_grow(&p->signals, &p->nsignals, &p->cap_signals, sizeof *s);
                cs_type *g = cs_grow(&given, &ngiven, &capgiven, sizeof *g);
                if (!s || !g) goto oom;
                s->name = cs_strdup(e->name);
                s->bus = -1;
                s->line = e->line;
                continue;
            }
            cs_psignal *s = &p->signals[p->nsignals - 1];
            if (strcmp(e->key, "from") == 0) {
                /* BUS MESSAGE.SIGNAL */
                const char *v = e->value;
                const char *sp = strchr(v, ' ');
                const char *dot = sp ? strchr(sp + 1, '.') : NULL;
                if (!sp || !dot || !dot[1]) {
                    fail(d, p->path, e->line, "from = BUS MESSAGE.SIGNAL");
                    goto out;
                }
                char busname[64];
                snprintf(busname, sizeof busname, "%.*s", (int)(sp - v), v);
                s->bus = cs_profile_bus(p, busname);
                if (s->bus < 0) {
                    fail(d, p->path, e->line, "from: no such [bus]");
                    goto out;
                }
                size_t mn = (size_t)(dot - sp - 1);
                const char *mstart = sp + 1;
                while (*mstart == ' ' && mn > 0) {
                    mstart++;
                    mn--;
                }
                s->message = cs_strndup(mstart, mn);
                s->signal = cs_strdup(dot + 1);
            } else if (strcmp(e->key, "unit") == 0) {
                free(s->unit);
                s->unit = cs_strdup(e->value);
            } else if (strcmp(e->key, "values") == 0) {
                if (read_maps(s, e->value, p->path, e->line, d) != 0) goto out;
            } else if (strcmp(e->key, "overlay") == 0) {
                if (!yes(e->value, &s->overlay)) {
                    fail(d, p->path, e->line, "overlay = yes or no");
                    goto out;
                }
            } else if (strcmp(e->key, "type") == 0) {
                given[p->nsignals - 1] = type_named(e->value);
                if (given[p->nsignals - 1] == CS_NONE) {
                    fail(d, p->path, e->line, "type = number, boolean or string");
                    goto out;
                }
            } else if (strcmp(e->key, "note") == 0) {
                free(s->note);
                s->note = cs_strdup(e->value);
            } else {
                fail(d, p->path, e->line, "a [signal] takes from, unit, values, overlay, type, note");
                goto out;
            }
            continue;
        }
        fail(d, p->path, e->line, "a profile has [car], [bus NAME] and [signal VSS.NAME] sections");
        goto out;
    }
    if (!p->car_name) p->car_name = cs_strdup("a car");
    for (size_t i = 0; i < p->nsignals; i++)
        if (finish_signal(p, &p->signals[i], given[i], d) != 0) goto out;
    r = 0;
    goto out;
oom:
    fail(d, p->path, 0, "out of memory");
out:
    free(given);
    cs_ini_free(&ini);
    if (r != 0) cs_profile_free(p);
    return r;
}

int cs_profile_load(cs_profile *p, const char *path, cs_diag *d) {
    size_t len;
    char *text = cs_read_file(path, &len);
    if (!text) {
        memset(p, 0, sizeof *p);
        return fail(d, path, 0, "can't be read");
    }
    int r = cs_profile_parse(p, text, len, path, d);
    free(text);
    return r;
}

void cs_profile_free(cs_profile *p) {
    for (size_t i = 0; i < p->nbuses; i++) {
        cs_pbus *b = &p->buses[i];
        free(b->name);
        free(b->log);
        free(b->qnx);
        free(b->iface);
        for (size_t k = 0; k < b->ndbc; k++) {
            cs_dbc_free(&b->dbc[k]);
            free(b->dbc_path[k]);
        }
    }
    free(p->buses);
    for (size_t i = 0; i < p->nsignals; i++) {
        cs_psignal *s = &p->signals[i];
        free(s->name);
        free(s->message);
        free(s->signal);
        free(s->unit);
        free(s->note);
        for (size_t k = 0; k < s->nmaps; k++) free(s->maps[k].from);
        free(s->maps);
    }
    free(p->signals);
    free(p->car_name);
    free(p->path);
    memset(p, 0, sizeof *p);
}

int cs_profile_fill_store(const cs_profile *p, cs_store *st) {
    for (size_t i = 0; i < p->nsignals; i++)
        if (cs_store_add(st, p->signals[i].name, p->signals[i].type, p->signals[i].unit) < 0) return -1;
    return 0;
}

void cs_profile_describe(const cs_profile *p, cs_buf *out) {
    cs_buf_printf(out, "%s: %zu bus%s, %zu signals\n", p->car_name, p->nbuses, p->nbuses == 1 ? "" : "es", p->nsignals);
    for (size_t i = 0; i < p->nbuses; i++) {
        const cs_pbus *b = &p->buses[i];
        cs_buf_printf(out, "bus %s (in logs: %s; on QNX: %s)%s\n", b->name, b->log, b->qnx, b->body ? ", carside's body model and commands" : "");
        for (size_t k = 0; k < b->ndbc; k++)
            cs_buf_printf(out, "  %s: %zu messages, %zu signals\n", b->dbc_path[k], b->dbc[k].nmessages, cs_dbc_signal_count(&b->dbc[k]));
    }
    for (size_t i = 0; i < p->nsignals; i++) {
        const cs_psignal *s = &p->signals[i];
        cs_buf_printf(out, "%s: %s %s.%s, %s%s%s%s\n", s->name, p->buses[s->bus].name, s->message, s->signal,
                      cs_type_name(s->type), s->unit[0] ? " in " : "", s->unit, s->overlay ? " (carside's own, not VSS)" : "");
    }
    cs_buf_printf(out, "acts: lock, close windows, climate, charging%s; at most %d an hour, only when parked\n",
                  p->unlock ? ", unlock" : "", p->acts_per_hour);
}
