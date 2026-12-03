#include "scenario.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "candump.h"
#include "cond.h"
#include "ini.h"

static int fail(cs_diag *d, const char *path, int line, const char *fmt, const char *arg) {
    char msg[300];
    snprintf(msg, sizeof msg, fmt, arg);
    cs_diag_set(d, path, line, "%s", msg);
    return -1;
}

/* days from 1970-01-01 to y-m-d (proleptic Gregorian) */
static long days_from_civil(long y, long m, long d) {
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

bool cs_parse_iso(const char *s, double *out) {
    int y, mo, d, h, mi, se;
    char z = 0;
    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%c", &y, &mo, &d, &h, &mi, &se, &z) != 7 || z != 'Z') return false;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return false;
    *out = (double)days_from_civil(y, mo, d) * 86400.0 + h * 3600.0 + mi * 60.0 + se;
    return true;
}

static int load_log(cs_sc_log *lg, const char *file, char maps[][2][32], int nmaps, const cs_profile *p, const char *path,
                    int line, cs_diag *d) {
    size_t len;
    char *text = cs_read_file(file, &len);
    if (!text) return fail(d, path, line, "%s can't be read", file);
    size_t cap = 0, n = 0;
    double t0 = -1, last = 0;
    size_t at = 0;
    const char *l;
    size_t ln;
    while (cs_next_line(text, len, &at, &l, &ln)) {
        cs_candump c;
        if (!cs_candump_line(l, ln, &c)) continue;
        int bus = -1;
        for (int k = 0; k < nmaps; k++)
            if (strcmp(maps[k][0], c.iface) == 0) bus = cs_profile_bus(p, maps[k][1]);
        if (bus < 0) continue;
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 4096;
            cs_frame *nf = realloc(lg->f, nc * sizeof *nf);
            unsigned char *nb = realloc(lg->bus, nc);
            if (nf) lg->f = nf;
            if (nb) lg->bus = nb;
            if (!nf || !nb) {
                free(text);
                return fail(d, path, line, "%s is too big to keep", file);
            }
            cap = nc;
        }
        if (t0 < 0) t0 = c.frame.t;
        c.frame.t -= t0;
        if (c.frame.t < last) c.frame.t = last; /* a log a little out of order stays in order */
        last = c.frame.t;
        lg->f[n] = c.frame;
        lg->bus[n] = (unsigned char)bus;
        n++;
    }
    free(text);
    if (n == 0) return fail(d, path, line, "%s has no frames on the mapped interfaces", file);
    lg->n = n;
    lg->dur = last + 0.01;
    return 0;
}

int cs_scenario_load(cs_scenario *sc, const char *path, const cs_profile *p, cs_diag *d) {
    memset(sc, 0, sizeof *sc);
    snprintf(sc->name, sizeof sc->name, "a scenario");
    if (!cs_parse_iso("2026-12-04T05:30:00Z", &sc->start_wall)) return -1;
    sc->last_park = -1e9;
    cs_ini ini;
    if (cs_ini_load(&ini, path, d) != 0) return -1;
    int r = -1;
    /* logs first: phases name them */
    for (size_t i = 0; i < ini.n; i++) {
        cs_ini_entry *e = &ini.e[i];
        if (strcmp(e->kind, "log") != 0 || e->key[0]) continue;
        if (sc->nlogs == CS_SC_LOGS) {
            fail(d, path, e->line, "at most 4 logs%s", "");
            goto out;
        }
        char file[512] = "";
        char maps[8][2][32];
        int nmaps = 0;
        for (size_t k = i + 1; k < ini.n && ini.e[k].key[0]; k++) {
            cs_ini_entry *x = &ini.e[k];
            if (strcmp(x->key, "file") == 0) {
                cs_path_near(path, x->value, file, sizeof file);
            } else if (strcmp(x->key, "map") == 0) {
                const char *colon = strchr(x->value, ':');
                if (!colon || nmaps == 8) {
                    fail(d, path, x->line, "map = INTERFACE:BUS%s", "");
                    goto out;
                }
                snprintf(maps[nmaps][0], 32, "%.*s", (int)(colon - x->value), x->value);
                snprintf(maps[nmaps][1], 32, "%s", colon + 1);
                if (cs_profile_bus(p, maps[nmaps][1]) < 0) {
                    fail(d, path, x->line, "map: no bus %s in the profile", maps[nmaps][1]);
                    goto out;
                }
                nmaps++;
            } else {
                fail(d, path, x->line, "a [log] takes file and map%s", "");
                goto out;
            }
        }
        if (!file[0] || nmaps == 0) {
            fail(d, path, e->line, "a [log] needs file and map%s", "");
            goto out;
        }
        cs_sc_log *lg = &sc->logs[sc->nlogs];
        snprintf(lg->name, sizeof lg->name, "%s", e->name);
        if (load_log(lg, file, maps, nmaps, p, path, e->line, d) != 0) goto out;
        sc->nlogs++;
    }
    int park_bus = -1;
    for (size_t i = 0; i < ini.n; i++) {
        cs_ini_entry *e = &ini.e[i];
        if (strcmp(e->kind, "log") == 0) continue;
        if (!e->key[0]) {
            if (strcmp(e->kind, "phase") == 0) {
                if (sc->nphases == CS_SC_PHASES) {
                    fail(d, path, e->line, "at most 16 phases%s", "");
                    goto out;
                }
                cs_sc_phase *ph = &sc->phases[sc->nphases++];
                snprintf(ph->name, sizeof ph->name, "%s", e->name);
                ph->drive = -1;
                ph->times = 1;
                ph->speed = 1;
            } else if (strcmp(e->kind, "at") == 0) {
                double at;
                if (!cs_duration(e->name, strlen(e->name), &at)) {
                    fail(d, path, e->line, "[at TIME]: 30s, 20m, 1h%s", "");
                    goto out;
                }
            } else if (strcmp(e->kind, "scenario") != 0 && strcmp(e->kind, "park") != 0 && strcmp(e->kind, "body") != 0) {
                fail(d, path, e->line, "a scenario has [scenario], [log NAME], [park], [body], [phase NAME] and [at TIME]%s", "");
                goto out;
            }
            continue;
        }
        if (strcmp(e->kind, "scenario") == 0) {
            if (strcmp(e->key, "name") == 0) snprintf(sc->name, sizeof sc->name, "%s", e->value);
            else if (strcmp(e->key, "start") == 0) {
                if (!cs_parse_iso(e->value, &sc->start_wall)) {
                    fail(d, path, e->line, "start = 2026-12-04T05:30:00Z%s", "");
                    goto out;
                }
            } else {
                fail(d, path, e->line, "[scenario] takes name and start%s", "");
                goto out;
            }
        } else if (strcmp(e->kind, "phase") == 0) {
            cs_sc_phase *ph = &sc->phases[sc->nphases - 1];
            if (strcmp(e->key, "park") == 0) {
                if (!cs_duration(e->value, strlen(e->value), &ph->dur)) {
                    fail(d, path, e->line, "park = DURATION%s", "");
                    goto out;
                }
            } else if (strcmp(e->key, "drive") == 0) {
                for (int k = 0; k < sc->nlogs; k++)
                    if (strcmp(sc->logs[k].name, e->value) == 0) ph->drive = k;
                if (ph->drive < 0) {
                    fail(d, path, e->line, "drive: no [log %s]", e->value);
                    goto out;
                }
            } else if (strcmp(e->key, "times") == 0) {
                int64_t n;
                if (!cs_parse_i64(e->value, strlen(e->value), 10, &n) || n < 1 || n > 100) {
                    fail(d, path, e->line, "times = 1 to 100%s", "");
                    goto out;
                }
                ph->times = (int)n;
            } else if (strcmp(e->key, "speed") == 0) {
                if (!cs_parse_double(e->value, strlen(e->value), &ph->speed) || ph->speed <= 0 || ph->speed > 10000) {
                    fail(d, path, e->line, "speed = how many times faster than real time%s", "");
                    goto out;
                }
            } else {
                fail(d, path, e->line, "a [phase] takes park or drive, times, speed%s", "");
                goto out;
            }
        } else if (strcmp(e->kind, "body") == 0 || strcmp(e->kind, "at") == 0) {
            if (sc->nsets == CS_SC_SETS) {
                fail(d, path, e->line, "at most 64 body lines%s", "");
                goto out;
            }
            cs_sc_set *s = &sc->sets[sc->nsets++];
            s->at = 0;
            if (strcmp(e->kind, "at") == 0) cs_duration(e->name, strlen(e->name), &s->at);
            snprintf(s->key, sizeof s->key, "%s", e->key);
            snprintf(s->value, sizeof s->value, "%s", e->value);
            /* checked on a model of its own, so a bad line says where */
            cs_carsim probe;
            if (cs_carsim_init(&probe, p) != 0 || !cs_carsim_set(&probe, s->key, s->value)) {
                fail(d, path, e->line, "the body model has no %s, or not that value", e->key);
                goto out;
            }
        } else if (strcmp(e->kind, "park") == 0) {
            if (strcmp(e->key, "bus") == 0) {
                park_bus = cs_profile_bus(p, e->value);
                if (park_bus < 0) {
                    fail(d, path, e->line, "bus: no bus %s in the profile", e->value);
                    goto out;
                }
                continue;
            }
            if (park_bus < 0) {
                fail(d, path, e->line, "[park] needs bus = first%s", "");
                goto out;
            }
            if (sc->npark == CS_SC_PARK) {
                fail(d, path, e->line, "at most 16 [park] lines%s", "");
                goto out;
            }
            const char *dot = strchr(e->key, '.');
            char mname[64];
            if (!dot) {
                fail(d, path, e->line, "MESSAGE.SIGNAL = VALUE%s", "");
                goto out;
            }
            snprintf(mname, sizeof mname, "%.*s", (int)(dot - e->key), e->key);
            cs_sc_park *pk = &sc->park[sc->npark];
            pk->bus = park_bus;
            pk->m = cs_profile_message(p, park_bus, mname);
            pk->s = pk->m ? cs_dbc_signal_named(pk->m, dot + 1) : NULL;
            if (!pk->s) {
                fail(d, path, e->line, "no %s on that bus", e->key);
                goto out;
            }
            int64_t raw;
            if (cs_dbc_label_raw(pk->s, e->value, &raw)) {
                pk->raw_given = true;
                pk->raw = (uint64_t)raw;
            } else if (!cs_parse_double(e->value, strlen(e->value), &pk->value)) {
                fail(d, path, e->line, "%s is neither a value name nor a number", e->value);
                goto out;
            }
            sc->npark++;
        }
    }
    /* in time order */
    for (int i = 1; i < sc->nsets; i++)
        for (int k = i; k > 0 && sc->sets[k].at < sc->sets[k - 1].at; k--) {
            cs_sc_set t = sc->sets[k];
            sc->sets[k] = sc->sets[k - 1];
            sc->sets[k - 1] = t;
        }
    r = 0;
out:
    cs_ini_free(&ini);
    if (r != 0) cs_scenario_free(sc);
    return r;
}

void cs_scenario_free(cs_scenario *sc) {
    for (int i = 0; i < sc->nlogs; i++) {
        free(sc->logs[i].f);
        free(sc->logs[i].bus);
    }
    memset(sc, 0, sizeof *sc);
}

static void park_frames(cs_scenario *sc, double now, void (*emit)(void *, int, const cs_frame *), void *ctx, int *n) {
    /* one frame for each message the [park] lines name */
    for (int i = 0; i < sc->npark; i++) {
        bool first = true;
        for (int k = 0; k < i; k++)
            if (sc->park[k].m == sc->park[i].m) first = false;
        if (!first) continue;
        cs_frame f;
        memset(&f, 0, sizeof f);
        f.id = sc->park[i].m->key;
        f.len = sc->park[i].m->size > CS_FRAME_MAX ? CS_FRAME_MAX : (uint8_t)sc->park[i].m->size;
        f.t = now;
        for (int k = i; k < sc->npark; k++) {
            const cs_sc_park *pk = &sc->park[k];
            if (pk->m != sc->park[i].m) continue;
            if (pk->raw_given) cs_dbc_put(pk->s, f.data, f.len, pk->raw);
            else cs_dbc_encode(pk->s, f.data, f.len, pk->value);
        }
        emit(ctx, sc->park[i].bus, &f);
        (*n)++;
    }
}

int cs_scenario_step(cs_scenario *sc, double now, cs_carsim *sim, void (*emit)(void *ctx, int bus, const cs_frame *f), void *ctx) {
    int n = 0;
    while (sc->next_set < sc->nsets && sc->sets[sc->next_set].at <= now) {
        if (sim) cs_carsim_set(sim, sc->sets[sc->next_set].key, sc->sets[sc->next_set].value);
        sc->next_set++;
    }
    for (;;) {
        if (sc->phase >= sc->nphases) {
            if (now - sc->last_park >= 1.0) {
                park_frames(sc, now, emit, ctx, &n);
                sc->last_park = now;
            }
            return n;
        }
        cs_sc_phase *ph = &sc->phases[sc->phase];
        if (ph->drive < 0) {
            double end = sc->phase_at + ph->dur;
            double upto = now < end ? now : end;
            if (upto - sc->last_park >= 1.0) {
                park_frames(sc, upto, emit, ctx, &n);
                sc->last_park = upto;
            }
            if (now < end) return n;
            sc->phase++;
            sc->phase_at = end;
            sc->loop = 0;
            sc->idx = 0;
            continue;
        }
        cs_sc_log *lg = &sc->logs[ph->drive];
        for (;;) {
            double base = sc->phase_at + sc->loop * lg->dur;
            while (sc->idx < lg->n && base + lg->f[sc->idx].t <= now) {
                cs_frame f = lg->f[sc->idx];
                f.t = base + f.t;
                emit(ctx, lg->bus[sc->idx], &f);
                n++;
                sc->idx++;
            }
            if (sc->idx < lg->n) return n;
            sc->loop++;
            sc->idx = 0;
            if (sc->loop >= ph->times) break;
        }
        sc->phase++;
        sc->phase_at += ph->times * lg->dur;
        sc->loop = 0;
        sc->idx = 0;
        sc->last_park = -1e9;
    }
}

double cs_scenario_speed(const cs_scenario *sc) {
    if (sc->phase >= sc->nphases) return 1;
    return sc->phases[sc->phase].speed;
}

void cs_scenario_where(const cs_scenario *sc, char *out, size_t cap) {
    if (sc->phase >= sc->nphases) {
        snprintf(out, cap, "%s: over, the car stays parked", sc->name);
        return;
    }
    const cs_sc_phase *ph = &sc->phases[sc->phase];
    if (ph->drive < 0)
        snprintf(out, cap, "%s: phase %s (parked, %.0f min, %gx)", sc->name, ph->name, ph->dur / 60, ph->speed);
    else
        snprintf(out, cap, "%s: phase %s (driving %s, loop %d of %d, %gx)", sc->name, ph->name, sc->logs[ph->drive].name, sc->loop + 1,
                 ph->times, ph->speed);
}
