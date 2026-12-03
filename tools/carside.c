/* carside off QNX: the whole car's side in one program.
 *
 *   carside check PROFILE              the profile against its DBC files and VSS
 *   carside decode PROFILE LOG [S]     a candump log through the profile, a line every S seconds
 *   carside serve PROFILE SCENARIO     MCP on stdin and stdout, the scenario played in-process
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/candump.h"
#include "../src/decode.h"
#include "../src/profile.h"
#include "../src/store.h"
#include "../src/util.h"

int cs_serve_main(int argc, char **argv);

static const char usage[] =
    "usage: carside check PROFILE\n"
    "       carside decode PROFILE LOG [SECONDS]\n"
    "       carside serve PROFILE SCENARIO [--speed N] [--state DIR]\n";

static int load_profile(const char *path, cs_profile *p) {
    cs_diag d = {0};
    if (cs_profile_load(p, path, &d) != 0) {
        if (d.line) fprintf(stderr, "carside: %s line %d: %s\n", d.path, d.line, d.what);
        else fprintf(stderr, "carside: %s: %s\n", d.path, d.what);
        return -1;
    }
    return 0;
}

/* the last part of a VSS name, with the part before it when that names
 * an instance: "Row1.DriverSide.IsLocked" stays readable */
static const char *short_name(const char *name) {
    const char *last = strrchr(name, '.');
    if (!last) return name;
    const char *p = last;
    int parts = 0;
    while (p > name && parts < 2) {
        p--;
        while (p > name && *p != '.') p--;
        parts++;
    }
    return *p == '.' ? p + 1 : p;
}

static void snapshot(const cs_store *st, cs_buf *out) {
    bool first = true;
    for (size_t i = 0; i < st->n; i++) {
        const cs_sig *s = &st->sigs[i];
        if (!s->has) continue;
        char v[64];
        cs_value_text(&s->v, v, sizeof v);
        cs_buf_printf(out, "%s%s=%s%s%s", first ? "" : ", ", short_name(s->name), v, s->unit[0] && s->type == CS_NUM ? " " : "",
                      s->type == CS_NUM ? s->unit : "");
        first = false;
    }
}

static int decode_main(int argc, char **argv) {
    if (argc < 4) {
        fputs(usage, stderr);
        return 2;
    }
    double every = 10;
    if (argc > 4 && (!cs_parse_double(argv[4], strlen(argv[4]), &every) || every <= 0)) {
        fputs(usage, stderr);
        return 2;
    }
    cs_profile p;
    if (load_profile(argv[2], &p) != 0) return 1;
    size_t len;
    char *log = cs_read_file(argv[3], &len);
    if (!log) {
        fprintf(stderr, "carside: %s can't be read\n", argv[3]);
        cs_profile_free(&p);
        return 1;
    }
    cs_store st = {0};
    cs_decoder dec;
    if (cs_profile_fill_store(&p, &st) != 0 || cs_decoder_init(&dec, &p, &st) != 0) {
        fprintf(stderr, "carside: out of memory\n");
        return 1;
    }
    size_t at = 0;
    const char *line;
    size_t ln;
    double t0 = -1, next = 0;
    unsigned long long frames = 0, other = 0;
    cs_buf out = {0};
    while (cs_next_line(log, len, &at, &line, &ln)) {
        cs_candump c;
        if (!cs_candump_line(line, ln, &c)) continue;
        int bus = cs_profile_bus_by_log(&p, c.iface);
        if (bus < 0) {
            other++;
            continue;
        }
        if (t0 < 0) {
            t0 = c.frame.t;
            next = t0 + every;
        }
        cs_decoder_frame(&dec, bus, &c.frame, c.frame.t - t0);
        frames++;
        if (c.frame.t >= next) {
            cs_buf_printf(&out, "t=%.1f ", c.frame.t - t0);
            snapshot(&st, &out);
            cs_buf_puts(&out, "\n");
            next += every;
            if (next <= c.frame.t) next = c.frame.t + every;
        }
    }
    cs_buf_puts(&out, "end: ");
    snapshot(&st, &out);
    cs_buf_printf(&out, "\n%llu frames on the profile's buses, %llu on other interfaces\n", frames, other);
    fputs(cs_buf_str(&out), stdout);
    cs_buf_free(&out);
    free(log);
    cs_decoder_free(&dec);
    cs_store_free(&st);
    cs_profile_free(&p);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fputs(usage, stderr);
        return 2;
    }
    if (strcmp(argv[1], "check") == 0 && argc == 3) {
        cs_profile p;
        if (load_profile(argv[2], &p) != 0) return 1;
        cs_buf out = {0};
        cs_profile_describe(&p, &out);
        fputs(cs_buf_str(&out), stdout);
        cs_buf_free(&out);
        cs_profile_free(&p);
        return 0;
    }
    if (strcmp(argv[1], "decode") == 0) return decode_main(argc, argv);
    if (strcmp(argv[1], "serve") == 0) return cs_serve_main(argc, argv);
    fputs(usage, stderr);
    return 2;
}
