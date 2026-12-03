/* carside serve PROFILE SCENARIO: the car's side in one program, with
 * the scenario played on its own thread and MCP on stdin and stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "../src/car.h"
#include "../src/cond.h"
#include "../src/mcp.h"
#include "../src/thread.h"
#include "../src/util.h"

typedef struct line {
    struct line *next;
    size_t n;
    char text[];
} line;

typedef struct {
    cs_car car;
    cs_mutex lock; /* the car */
    double speed;  /* --speed: on top of the scenario's */
    volatile int stop;
    /* lines read from stdin, for the main thread */
    cs_mutex qlock;
    cs_condvar qcond;
    line *head, *tail;
    int eof;
    char client[64];
} server;

/* ---- the bus: the scenario, the model and the acts, in car time ---- */

static void *bus_thread(void *arg) {
    server *s = arg;
    double last = cs_now();
    while (!s->stop) {
        double now = cs_now();
        double dt = now - last;
        last = now;
        cs_mutex_lock(&s->lock);
        double car_dt = dt * cs_car_speed(&s->car) * s->speed;
        /* steps of at most 0.1 car seconds keep the model and orders smooth */
        double target = s->car.now + car_dt;
        double t = s->car.now;
        int steps = 0;
        while (t < target && steps < 2000) {
            t = t + 0.1 < target ? t + 0.1 : target;
            cs_car_advance(&s->car, t);
            steps++;
        }
        cs_mutex_unlock(&s->lock);
        cs_sleep(0.01);
    }
    return NULL;
}

/* ---- stdin ---- */

static void *reader_thread(void *arg) {
    server *s = arg;
    cs_buf b = {0};
    int c;
    for (;;) {
        c = getchar();
        if (c == EOF || c == '\n') {
            if (b.n > 0) {
                line *l = malloc(sizeof *l + b.n + 1);
                if (l) {
                    l->next = NULL;
                    l->n = b.n;
                    memcpy(l->text, b.s, b.n);
                    l->text[b.n] = 0;
                    cs_mutex_lock(&s->qlock);
                    if (s->tail) s->tail->next = l;
                    else s->head = l;
                    s->tail = l;
                    cs_cond_signal(&s->qcond);
                    cs_mutex_unlock(&s->qlock);
                }
            }
            b.n = 0;
            if (c == EOF) break;
            continue;
        }
        if (b.n < (1u << 20)) {
            char ch = (char)c;
            cs_buf_add(&b, &ch, 1);
        }
    }
    cs_buf_free(&b);
    cs_mutex_lock(&s->qlock);
    s->eof = 1;
    cs_cond_signal(&s->qcond);
    cs_mutex_unlock(&s->qlock);
    return NULL;
}

/* ---- the link: the MCP server's view of the car ---- */

#define S(l) ((server *)(l)->ctx)

static void l_status(cs_link *l, cs_buf *t, cs_buf *j) {
    cs_mutex_lock(&S(l)->lock);
    cs_car_status(&S(l)->car, t, j);
    cs_mutex_unlock(&S(l)->lock);
}

static void l_signals(cs_link *l, const char *match, cs_buf *t, cs_buf *j) {
    cs_mutex_lock(&S(l)->lock);
    cs_car_signals(&S(l)->car, match, t, j);
    cs_mutex_unlock(&S(l)->lock);
}

static void l_orders(cs_link *l, cs_buf *t, cs_buf *j) {
    cs_mutex_lock(&S(l)->lock);
    cs_car_orders_text(&S(l)->car, t, j);
    cs_mutex_unlock(&S(l)->lock);
}

static int l_order_add(cs_link *l, const char *name, const char *when, const char *say, double quiet, bool once, char *why, size_t cap) {
    cs_mutex_lock(&S(l)->lock);
    int r = cs_car_order_add(&S(l)->car, name, when, say, quiet, once, why, cap);
    cs_mutex_unlock(&S(l)->lock);
    return r;
}

static bool l_order_remove(cs_link *l, const char *name) {
    cs_mutex_lock(&S(l)->lock);
    bool r = cs_car_order_remove(&S(l)->car, name);
    cs_mutex_unlock(&S(l)->lock);
    return r;
}

static void l_events(cs_link *l, uint64_t after, int limit, cs_buf *t, cs_buf *j) {
    cs_mutex_lock(&S(l)->lock);
    cs_car_events(&S(l)->car, after, limit, t, j);
    cs_mutex_unlock(&S(l)->lock);
}

static uint64_t l_last_event(cs_link *l) {
    cs_mutex_lock(&S(l)->lock);
    uint64_t r = cs_car_last_event(&S(l)->car);
    cs_mutex_unlock(&S(l)->lock);
    return r;
}

static void l_logbook(cs_link *l, const char *kind, double since, int limit, cs_buf *t, cs_buf *j) {
    cs_mutex_lock(&S(l)->lock);
    cs_car_logbook(&S(l)->car, kind, since, limit, t, j);
    cs_mutex_unlock(&S(l)->lock);
}

static int l_act(cs_link *l, cs_act_kind kind, bool on, double value, const char *label, char *answer, size_t cap) {
    server *s = S(l);
    char why[240];
    char args[64];
    snprintf(args, sizeof args, kind == CS_ACT_CLIMATE || kind == CS_ACT_CHARGE_LIMIT ? "{\"on\":%s,\"value\":%g}" : "{\"on\":%s}",
             on ? "true" : "false", value);
    const char *by = s->client[0] ? s->client : "an MCP client";
    cs_mutex_lock(&s->lock);
    int r = cs_car_act(&s->car, kind, on, value, why, sizeof why);
    if (r != 0) cs_car_act_done(&s->car, label, args, why, by);
    cs_mutex_unlock(&s->lock);
    if (r != 0) {
        snprintf(answer, cap, "Not done (%s): %s.", label, why);
        return -1;
    }
    double until = cs_now() + CS_ACT_WAIT_S;
    int result = -1;
    for (;;) {
        cs_mutex_lock(&s->lock);
        result = cs_car_act_result(&s->car);
        if (result >= 0 || cs_now() >= until) {
            if (result < 0) cs_act_give_up(&s->car.act);
            cs_car_act_done(&s->car, label, args, cs_act_result_text(result), by);
            cs_mutex_unlock(&s->lock);
            break;
        }
        cs_mutex_unlock(&s->lock);
        cs_sleep(0.01);
    }
    if (result == 0) {
        snprintf(answer, cap, "Done (%s): the car answered that it did it.", label);
        return 0;
    }
    snprintf(answer, cap, "Not done (%s): %s.", label, cs_act_result_text(result));
    return -1;
}

static int l_wait(cs_link *l, const char *when, double timeout_s, char *answer, size_t cap) {
    server *s = S(l);
    cs_cond c;
    char why[200];
    cs_mutex_lock(&s->lock);
    int r = cs_cond_parse(&c, when, &s->car.st, why, sizeof why);
    cs_mutex_unlock(&s->lock);
    if (r != 0) {
        snprintf(answer, cap, "Not a condition: %s.", why);
        return -1;
    }
    double until = cs_now() + timeout_s;
    double since = -1;
    for (;;) {
        cs_mutex_lock(&s->lock);
        bool holds = cs_cond_eval(&c, &s->car.st);
        double car_now = s->car.now;
        char iso[32];
        cs_iso_time(cs_car_wall(&s->car), iso, sizeof iso);
        cs_mutex_unlock(&s->lock);
        if (!holds) since = -1;
        else if (since < 0) since = car_now;
        if (holds && car_now - since >= c.hold_s) {
            snprintf(answer, cap, "It holds now (%s, car time).", iso);
            return 1;
        }
        if (cs_now() >= until) {
            snprintf(answer, cap, "It did not hold within %.0f s.", timeout_s);
            return 0;
        }
        cs_sleep(0.05);
    }
}

static void put_out(cs_buf *b) {
    if (b->n == 0) return;
    fwrite(b->s, 1, b->n, stdout);
    fflush(stdout);
    b->n = 0;
}

int cs_serve_main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: carside serve PROFILE SCENARIO [--speed N] [--state DIR]\n");
        return 2;
    }
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    server *s = calloc(1, sizeof *s);
    if (!s) return 1;
    s->speed = 1;
    const char *state = NULL;
    for (int i = 4; i < argc; i++) {
        if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc) {
            if (!cs_parse_double(argv[i + 1], strlen(argv[i + 1]), &s->speed) || s->speed <= 0 || s->speed > 1000) {
                fprintf(stderr, "carside: --speed is a number above 0, at most 1000\n");
                return 2;
            }
            i++;
        } else if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
            state = argv[++i];
        } else {
            fprintf(stderr, "carside: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    cs_car_opts o = {argv[2], argv[3], state, true, true};
    cs_diag d = {0};
    if (cs_car_open(&s->car, &o, &d) != 0) {
        if (d.line) fprintf(stderr, "carside: %s line %d: %s\n", d.path, d.line, d.what);
        else fprintf(stderr, "carside: %s: %s\n", d.path, d.what);
        return 1;
    }
    cs_mutex_init(&s->lock);
    cs_mutex_init(&s->qlock);
    cs_cond_init(&s->qcond);
    cs_link link = {s,          s->car.p.unlock, l_status,     l_signals, l_orders, l_order_add, l_order_remove,
                    l_events,   l_last_event,    l_logbook,    l_act,     l_wait};
    cs_mcp mcp;
    cs_mcp_init(&mcp, &link);
    char where[200];
    cs_scenario_where(&s->car.sc, where, sizeof where);
    fprintf(stderr, "carside: %s; %s\n", s->car.p.car_name, where);
    cs_thread bus, reader;
    if (cs_thread_start(&bus, bus_thread, s) != 0 || cs_thread_start(&reader, reader_thread, s) != 0) {
        fprintf(stderr, "carside: no threads\n");
        return 1;
    }
    cs_buf out = {0};
    for (;;) {
        cs_mutex_lock(&s->qlock);
        if (!s->head && !s->eof) cs_cond_wait(&s->qcond, &s->qlock, 0.2);
        line *l = s->head;
        if (l) {
            s->head = l->next;
            if (!s->head) s->tail = NULL;
        }
        int eof = s->eof && !s->head && !l;
        cs_mutex_unlock(&s->qlock);
        if (l) {
            cs_mcp_handle(&mcp, l->text, l->n, &out);
            if (mcp.client[0]) snprintf(s->client, sizeof s->client, "%s", mcp.client);
            free(l);
        }
        cs_mcp_poll(&mcp, &out);
        put_out(&out);
        if (eof) break;
    }
    s->stop = 1;
    cs_thread_join(bus);
    cs_thread_join(reader);
    cs_buf_free(&out);
    cs_car_close(&s->car);
    free(s);
    return 0;
}
