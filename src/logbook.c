#include "logbook.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define GEAR_PARK 126
/* a trip ends once the car has been in Park this long */
#define PARK_ENDS_TRIP_S 60

void cs_json_str(cs_buf *b, const char *s) {
    cs_buf_puts(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') cs_buf_printf(b, "\\%c", c);
        else if (c == '\n') cs_buf_puts(b, "\\n");
        else if (c < 0x20) cs_buf_printf(b, "\\u%04x", c);
        else cs_buf_add(b, (const char *)&c, 1);
    }
    cs_buf_puts(b, "\"");
}

static void keep(cs_logbook *lb, double wall, const char *kind, const char *json) {
    cs_log_entry *e = &lb->keep[lb->total % CS_LOG_KEEP];
    free(e->json);
    e->json = cs_strdup(json);
    e->wall = wall;
    snprintf(e->kind, sizeof e->kind, "%s", kind);
    lb->total++;
}

/* {"wall":W,"kind":"K", then the rest of the fields from `rest` */
static void add(cs_logbook *lb, double wall, const char *kind, const char *rest) {
    cs_buf b = {0};
    char iso[32];
    cs_iso_time(wall, iso, sizeof iso);
    cs_buf_puts(&b, "{\"wall\":");
    cs_buf_number(&b, floor(wall));
    cs_buf_printf(&b, ",\"kind\":\"%s\",\"time\":\"%s\"%s}", kind, iso, rest);
    if (!b.failed) {
        keep(lb, wall, kind, cs_buf_str(&b));
        if (lb->f) {
            fprintf(lb->f, "%s\n", cs_buf_str(&b));
            fflush(lb->f);
        }
    }
    cs_buf_free(&b);
}

static bool read_back(const char *line, size_t n, double *wall, char *kind, size_t kind_cap) {
    const char *p = "{\"wall\":";
    if (!cs_starts(line, n, p)) return false;
    size_t i = strlen(p), b = i;
    while (i < n && line[i] != ',') i++;
    if (!cs_parse_double(line + b, i - b, wall)) return false;
    const char *k = ",\"kind\":\"";
    if (!cs_starts(line + i, n - i, k)) return false;
    i += strlen(k);
    b = i;
    while (i < n && line[i] != '"') i++;
    if (i - b == 0 || i - b >= kind_cap) return false;
    memcpy(kind, line + b, i - b);
    kind[i - b] = 0;
    return true;
}

int cs_logbook_open(cs_logbook *lb, const cs_store *st, const char *path) {
    memset(lb, 0, sizeof *lb);
    lb->gear = cs_store_find(st, "Vehicle.Powertrain.Transmission.SelectedGear");
    lb->speed = cs_store_find(st, "Vehicle.Speed");
    lb->soc = cs_store_find(st, "Vehicle.Powertrain.TractionBattery.StateOfCharge.Displayed");
    lb->odo = cs_store_find(st, "Vehicle.TraveledDistance");
    lb->charging = cs_store_find(st, "Vehicle.Powertrain.TractionBattery.Charging.IsCharging");
    lb->park_since = -1;
    if (!path) return 0;
    size_t len;
    char *old = cs_read_file(path, &len);
    if (old) {
        size_t at = 0;
        const char *l;
        size_t ln;
        while (cs_next_line(old, len, &at, &l, &ln)) {
            double wall;
            char kind[12];
            if (!read_back(l, ln, &wall, kind, sizeof kind)) continue;
            char *json = cs_strndup(l, ln);
            if (!json) break;
            keep(lb, wall, kind, json);
            free(json);
        }
        free(old);
    }
    lb->f = fopen(path, "ab");
    return lb->f ? 0 : -1;
}

void cs_logbook_close(cs_logbook *lb) {
    for (size_t i = 0; i < CS_LOG_KEEP; i++) free(lb->keep[i].json);
    if (lb->f) fclose(lb->f);
    memset(lb, 0, sizeof *lb);
}

static bool num(const cs_store *st, int i, double *out) {
    if (i < 0 || !st->sigs[i].has || st->sigs[i].type == CS_STR) return false;
    *out = st->sigs[i].v.num;
    return true;
}

void cs_logbook_step(cs_logbook *lb, const cs_store *st, double now, double wall) {
    double gear, speed = 0, soc = -1, odo = -1, charging;
    num(st, lb->soc, &soc);
    num(st, lb->odo, &odo);
    if (num(st, lb->gear, &gear)) {
        bool parked = gear == GEAR_PARK;
        if (!lb->in_trip && !parked) {
            lb->in_trip = true;
            lb->trip_wall = wall;
            lb->trip_t = now;
            lb->last_t = now;
            lb->park_since = -1;
            lb->km = 0;
            lb->top = 0;
            lb->soc0 = soc;
            lb->odo0 = odo;
        } else if (lb->in_trip) {
            double dt = now - lb->last_t;
            if (dt > 0 && dt < 5 && num(st, lb->speed, &speed)) lb->km += fabs(speed) * dt / 3600.0;
            if (num(st, lb->speed, &speed) && fabs(speed) > lb->top) lb->top = fabs(speed);
            lb->last_t = now;
            if (!parked) {
                lb->park_since = -1;
            } else {
                if (lb->park_since < 0) lb->park_since = now;
                if (now - lb->park_since >= PARK_ENDS_TRIP_S) {
                    double km = (odo >= 0 && lb->odo0 >= 0 && odo >= lb->odo0) ? (odo - lb->odo0) / 1000.0 : lb->km;
                    cs_buf rest = {0};
                    char start[32], end[32];
                    cs_iso_time(lb->trip_wall, start, sizeof start);
                    cs_iso_time(wall - (now - lb->park_since), end, sizeof end);
                    cs_buf_printf(&rest, ",\"start\":\"%s\",\"end\":\"%s\",\"km\":", start, end);
                    cs_buf_number(&rest, round(km * 100) / 100);
                    cs_buf_puts(&rest, ",\"top_kmh\":");
                    cs_buf_number(&rest, round(lb->top));
                    if (soc >= 0 && lb->soc0 >= 0) {
                        cs_buf_puts(&rest, ",\"charge_used\":");
                        cs_buf_number(&rest, round((lb->soc0 - soc) * 10) / 10);
                    }
                    add(lb, lb->trip_wall, "trip", cs_buf_str(&rest));
                    cs_buf_free(&rest);
                    lb->in_trip = false;
                }
            }
        }
    }
    if (num(st, lb->charging, &charging)) {
        if (!lb->in_charge && charging != 0) {
            lb->in_charge = true;
            lb->charge_wall = wall;
            lb->charge_soc0 = soc;
        } else if (lb->in_charge && charging == 0) {
            cs_buf rest = {0};
            char start[32], end[32];
            cs_iso_time(lb->charge_wall, start, sizeof start);
            cs_iso_time(wall, end, sizeof end);
            cs_buf_printf(&rest, ",\"start\":\"%s\",\"end\":\"%s\"", start, end);
            if (soc >= 0 && lb->charge_soc0 >= 0) {
                cs_buf_puts(&rest, ",\"from\":");
                cs_buf_number(&rest, round(lb->charge_soc0 * 10) / 10);
                cs_buf_puts(&rest, ",\"to\":");
                cs_buf_number(&rest, round(soc * 10) / 10);
            }
            add(lb, lb->charge_wall, "charging", cs_buf_str(&rest));
            cs_buf_free(&rest);
            lb->in_charge = false;
        }
    }
}

void cs_logbook_event(cs_logbook *lb, const cs_event *e) {
    cs_buf rest = {0};
    cs_buf_printf(&rest, ",\"event\":%llu,\"order\":", (unsigned long long)e->id);
    cs_json_str(&rest, e->order);
    cs_buf_puts(&rest, ",\"say\":");
    cs_json_str(&rest, e->say);
    cs_buf_puts(&rest, ",\"values\":");
    cs_json_str(&rest, e->values);
    add(lb, e->wall, "event", cs_buf_str(&rest));
    cs_buf_free(&rest);
}

void cs_logbook_command(cs_logbook *lb, double wall, const char *act, const char *args, const char *result, const char *by) {
    cs_buf rest = {0};
    cs_buf_puts(&rest, ",\"act\":");
    cs_json_str(&rest, act);
    cs_buf_puts(&rest, ",\"args\":");
    cs_json_str(&rest, args);
    cs_buf_puts(&rest, ",\"result\":");
    cs_json_str(&rest, result);
    cs_buf_puts(&rest, ",\"by\":");
    cs_json_str(&rest, by);
    add(lb, wall, "command", cs_buf_str(&rest));
    cs_buf_free(&rest);
}

static bool wanted(const cs_log_entry *e, const char *kind, double since) {
    return e->json && (!kind[0] || strcmp(e->kind, kind) == 0) && e->wall >= since;
}

void cs_logbook_read(const cs_logbook *lb, const char *kind, double since, int limit, cs_buf *out) {
    cs_buf_puts(out, "[");
    int n = 0;
    size_t have = lb->total < CS_LOG_KEEP ? lb->total : CS_LOG_KEEP;
    for (size_t k = 0; k < have && n < limit; k++) {
        const cs_log_entry *e = &lb->keep[(lb->total - 1 - k) % CS_LOG_KEEP];
        if (!wanted(e, kind, since)) continue;
        cs_buf_printf(out, "%s%s", n ? "," : "", e->json);
        n++;
    }
    cs_buf_puts(out, "]");
}

int cs_logbook_count(const cs_logbook *lb, const char *kind, double since) {
    int n = 0;
    size_t have = lb->total < CS_LOG_KEEP ? lb->total : CS_LOG_KEEP;
    for (size_t k = 0; k < have; k++)
        if (wanted(&lb->keep[k], kind, since)) n++;
    return n;
}
