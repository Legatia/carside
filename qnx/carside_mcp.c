/* carside-mcp: the MCP server on QNX, one for each ssh session. It holds
 * nothing of its own: it reads and writes carsided's files and sends acts
 * to carside-act. It never opens the bus (the security policy refuses it
 * that). MCP on stdin and stdout.
 *
 *   carside-mcp [--unlock]
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <unistd.h>

#include "../src/mcp.h"
#include "../src/util.h"
#include "qnxbus.h"

static char client[32];

/* write `query` (if any) to carsided's `file`, read the answer: the text,
 * and after a line of 0x1E the JSON. 0, or -1 with the text saying why. */
static int ask(const char *file, const char *query, cs_buf *text, cs_buf *json) {
    char path[64];
    snprintf(path, sizeof path, CS_CARSIDE_DIR "/%s", file);
    int fd = open(path, query ? O_RDWR : O_RDONLY);
    if (fd < 0) {
        cs_buf_printf(text, "The car's side does not answer (%s: %s).", path, strerror(errno));
        return -1;
    }
    if (query && write(fd, query, strlen(query)) < 0) {
        cs_buf_printf(text, "The car's side refused the request (%s).", strerror(errno));
        close(fd);
        return -1;
    }
    cs_buf all = {0};
    char buf[4096];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) cs_buf_add(&all, buf, (size_t)n);
    close(fd);
    const char *s = cs_buf_str(&all);
    const char *sep = strstr(s, "\x1e\n");
    if (sep) {
        cs_buf_add(text, s, (size_t)(sep - s));
        if (json) cs_buf_puts(json, sep + 2);
    } else {
        cs_buf_puts(text, s);
    }
    cs_buf_free(&all);
    return 0;
}

static void l_status(cs_link *l, cs_buf *t, cs_buf *j) { (void)l; ask("status", NULL, t, j); }

static void l_signals(cs_link *l, const char *match, cs_buf *t, cs_buf *j) {
    (void)l;
    ask("signals", match && match[0] ? match : NULL, t, j);
}

static void l_orders(cs_link *l, cs_buf *t, cs_buf *j) { (void)l; ask("orders", NULL, t, j); }

static int l_order_add(cs_link *l, const char *name, const char *when, const char *say, double quiet, bool once, char *why, size_t cap) {
    (void)l;
    cs_buf q = {0}, t = {0};
    cs_buf_printf(&q, "add\t%s\t%g\t%s\t%s\t%s", name, quiet, once ? "once" : "repeat", when, say);
    int r = ask("orders", cs_buf_str(&q), &t, NULL);
    const char *a = cs_buf_str(&t);
    if (r == 0 && strncmp(a, "ok", 2) == 0) r = 0;
    else {
        snprintf(why, cap, "%s", strncmp(a, "error: ", 7) == 0 ? a + 7 : a);
        size_t n = strlen(why);
        while (n && (why[n - 1] == '\n')) why[--n] = 0;
        r = -1;
    }
    cs_buf_free(&q);
    cs_buf_free(&t);
    return r;
}

static bool l_order_remove(cs_link *l, const char *name) {
    (void)l;
    cs_buf q = {0}, t = {0};
    cs_buf_printf(&q, "rm\t%s", name);
    bool ok = ask("orders", cs_buf_str(&q), &t, NULL) == 0 && strncmp(cs_buf_str(&t), "ok", 2) == 0;
    cs_buf_free(&q);
    cs_buf_free(&t);
    return ok;
}

static void l_events(cs_link *l, uint64_t after, int limit, cs_buf *t, cs_buf *j) {
    (void)l;
    char q[64];
    snprintf(q, sizeof q, "%llu %d", (unsigned long long)after, limit);
    ask("events", q, t, j);
}

static uint64_t l_last_event(cs_link *l) {
    (void)l;
    cs_buf t = {0};
    unsigned long long n = 0;
    if (ask("last", NULL, &t, NULL) == 0) sscanf(cs_buf_str(&t), "%llu", &n);
    cs_buf_free(&t);
    return n;
}

static void l_logbook(cs_link *l, const char *kind, double since, int limit, cs_buf *t, cs_buf *j) {
    (void)l;
    char q[96];
    snprintf(q, sizeof q, "%s %.0f %d", kind && kind[0] ? kind : "-", since, limit);
    ask("logbook", q, t, j);
}

static int l_act(cs_link *l, cs_act_kind kind, bool on, double value, const char *label, char *answer, size_t cap) {
    (void)l;
    int coid = name_open(CS_ACT_NAME, 0);
    if (coid == -1) {
        snprintf(answer, cap, "Not done (%s): the actuator does not answer (%s).", label, strerror(errno));
        return -1;
    }
    cs_act_req req;
    memset(&req, 0, sizeof req);
    req.type = CS_ACT_MSG_TYPE;
    req.kind = kind;
    req.on = on;
    req.value = value;
    snprintf(req.label, sizeof req.label, "%s", label);
    snprintf(req.by, sizeof req.by, "%s", client[0] ? client : "carside-mcp");
    cs_act_rep rep;
    memset(&rep, 0, sizeof rep);
    if (MsgSend(coid, &req, sizeof req, &rep, sizeof rep) == -1) {
        snprintf(answer, cap, "Not done (%s): the actuator did not answer (%s).", label, strerror(errno));
        name_close(coid);
        return -1;
    }
    name_close(coid);
    rep.answer[sizeof rep.answer - 1] = 0;
    snprintf(answer, cap, "%s", rep.answer);
    return rep.result == 0 ? 0 : -1;
}

static int l_wait(cs_link *l, const char *when, double timeout_s, char *answer, size_t cap) {
    (void)l;
    double until = cs_now() + timeout_s, since = -1;
    for (;;) {
        cs_buf t = {0};
        int r = ask("check", when, &t, NULL);
        const char *a = cs_buf_str(&t);
        int holds = 0;
        double car_now = 0, hold = 0;
        if (r != 0 || strncmp(a, "error: ", 7) == 0) {
            snprintf(answer, cap, "Not a condition: %s", r != 0 ? a : a + 7);
            cs_buf_free(&t);
            return -1;
        }
        sscanf(a, "%d %lf %lf", &holds, &car_now, &hold);
        cs_buf_free(&t);
        if (!holds) since = -1;
        else if (since < 0) since = car_now;
        if (holds && car_now - since >= hold) {
            snprintf(answer, cap, "It holds now (car time %.0f s).", car_now);
            return 1;
        }
        if (cs_now() >= until) {
            snprintf(answer, cap, "It did not hold within %.0f s.", timeout_s);
            return 0;
        }
        cs_sleep(0.1);
    }
}

int main(int argc, char **argv) {
    cs_link link = {NULL, argc > 1 && strcmp(argv[1], "--unlock") == 0, l_status, l_signals, l_orders, l_order_add, l_order_remove,
                    l_events, l_last_event, l_logbook, l_act, l_wait};
    cs_mcp mcp;
    cs_mcp_init(&mcp, &link);
    cs_buf in = {0}, out = {0};
    char buf[4096];
    for (;;) {
        struct pollfd pf = {0, POLLIN, 0};
        int r = poll(&pf, 1, 200);
        if (r > 0) {
            ssize_t n = read(0, buf, sizeof buf);
            if (n <= 0) break;
            cs_buf_add(&in, buf, (size_t)n);
            /* each whole line */
            size_t start = 0;
            for (size_t i = 0; i < in.n; i++) {
                if (in.s[i] != '\n') continue;
                cs_mcp_handle(&mcp, in.s + start, i - start, &out);
                if (mcp.client[0]) snprintf(client, sizeof client, "%.31s", mcp.client);
                start = i + 1;
            }
            memmove(in.s, in.s + start, in.n - start);
            in.n -= start;
            if (in.n > (1u << 20)) in.n = 0;
        }
        cs_mcp_poll(&mcp, &out);
        if (out.n) {
            fwrite(out.s, 1, out.n, stdout);
            fflush(stdout);
            out.n = 0;
        }
    }
    cs_buf_free(&in);
    cs_buf_free(&out);
    return 0;
}
