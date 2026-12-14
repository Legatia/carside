/* carsided: the car's signals, standing orders and logbook, as a QNX
 * resource manager. It reads the bus (rx only) and publishes:
 *
 *   /dev/carside/status    the car for a person, then its values as JSON
 *   /dev/carside/signals   write "WORD" first to keep the names holding it
 *   /dev/carside/orders    write "add\tNAME\tQUIET_S\tonce|repeat\tWHEN\tSAY" or "rm\tNAME"
 *   /dev/carside/events    write "AFTER LIMIT" first; default the last 20
 *   /dev/carside/logbook   write "KIND SINCE LIMIT" first ("-" for any kind)
 *   /dev/carside/check     write a condition; read "1|0 CAR_TIME HOLD_S" or "error: why"
 *   /dev/carside/last      the number of the latest report
 *   /dev/carside/journal   write "ACT\tARGS\tRESULT\tBY": a command, into the logbook
 *
 * A read answers what was written on the same open file, or the default;
 * text first, then a line with a single 0x1E, then the JSON.
 *
 *   carsided PROFILE [--state DIR]   (default /data/carside)
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <unistd.h>

struct cs_ocb;
#define IOFUNC_OCB_T struct cs_ocb
#include <sys/iofunc.h>
#include <sys/dispatch.h>

#include "../src/car.h"
#include "../src/cond.h"
#include "../src/util.h"
#include "qnxbus.h"

enum { F_STATUS, F_SIGNALS, F_ORDERS, F_EVENTS, F_LOGBOOK, F_CHECK, F_LAST, F_JOURNAL, F_COUNT };
static const char *const names[F_COUNT] = {"status", "signals", "orders", "events", "logbook", "check", "last", "journal"};

struct cs_ocb {
    iofunc_ocb_t hdr;
    int file;
    char *answer; /* what a read gives; made at the first read or by a write */
    size_t n;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static cs_car car;
static iofunc_attr_t attrs[F_COUNT];
static iofunc_mount_t ocb_mount;
static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t io_funcs;

static int file_of(const iofunc_attr_t *a) {
    for (int i = 0; i < F_COUNT; i++)
        if (a == &attrs[i]) return i;
    return -1;
}

static IOFUNC_OCB_T *ocb_calloc(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr) {
    (void)ctp;
    struct cs_ocb *o = calloc(1, sizeof *o);
    if (o) o->file = file_of(attr);
    return o;
}

static void ocb_free(IOFUNC_OCB_T *o) {
    free(o->answer);
    free(o);
}

static iofunc_funcs_t ocb_funcs = {.nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = ocb_calloc, .ocb_free = ocb_free};

static void set_answer(struct cs_ocb *o, cs_buf *text, cs_buf *json) {
    cs_buf all = {0};
    cs_buf_puts(&all, cs_buf_str(text));
    if (json) {
        cs_buf_puts(&all, "\x1e\n");
        cs_buf_puts(&all, cs_buf_str(json));
        cs_buf_puts(&all, "\n");
    }
    free(o->answer);
    o->answer = all.s ? all.s : cs_strdup("");
    o->n = all.n;
}

/* the answer to `query` (NULL: the file's default); the lock is held */
static void answer(struct cs_ocb *o, const char *query) {
    cs_buf t = {0}, j = {0};
    char why[240];
    switch (o->file) {
    case F_STATUS:
        cs_car_status(&car, &t, &j);
        break;
    case F_SIGNALS:
        cs_car_signals(&car, query ? query : "", &t, &j);
        break;
    case F_ORDERS:
        if (query) {
            char *f[6] = {0};
            char *copy = cs_strdup(query), *p = copy;
            int nf = 0;
            f[nf++] = p;
            for (; *p && nf < 6; p++)
                if (*p == '\t') {
                    *p = 0;
                    f[nf++] = p + 1;
                }
            double quiet;
            if (nf == 6 && strcmp(f[0], "add") == 0 && cs_parse_double(f[2], strlen(f[2]), &quiet)) {
                if (cs_car_order_add(&car, f[1], f[4], f[5], quiet, strcmp(f[3], "once") == 0, why, sizeof why) == 0)
                    cs_buf_printf(&t, "ok\n");
                else cs_buf_printf(&t, "error: %s\n", why);
            } else if (nf == 2 && strcmp(f[0], "rm") == 0) {
                cs_buf_puts(&t, cs_car_order_remove(&car, f[1]) ? "ok\n" : "error: no such order\n");
            } else {
                cs_buf_puts(&t, "error: add\\tNAME\\tQUIET_S\\tonce|repeat\\tWHEN\\tSAY, or rm\\tNAME\n");
            }
            free(copy);
            set_answer(o, &t, NULL);
            cs_buf_free(&t);
            return;
        }
        cs_car_orders_text(&car, &t, &j);
        break;
    case F_EVENTS: {
        unsigned long long after = 0;
        int limit = 20;
        if (query) sscanf(query, "%llu %d", &after, &limit);
        if (limit < 1 || limit > 100) limit = 20;
        cs_car_events(&car, after, limit, &t, &j);
        break;
    }
    case F_LOGBOOK: {
        char kind[16] = "-";
        double since = 0;
        int limit = 20;
        if (query) sscanf(query, "%15s %lf %d", kind, &since, &limit);
        if (limit < 1 || limit > 100) limit = 20;
        cs_car_logbook(&car, strcmp(kind, "-") == 0 ? "" : kind, since, limit, &t, &j);
        break;
    }
    case F_CHECK: {
        cs_cond c;
        if (!query) cs_buf_puts(&t, "error: write a condition first\n");
        else if (cs_cond_parse(&c, query, &car.st, why, sizeof why) != 0) cs_buf_printf(&t, "error: %s\n", why);
        else cs_buf_printf(&t, "%d %.3f %.0f\n", cs_cond_eval(&c, &car.st) ? 1 : 0, car.now, c.hold_s);
        set_answer(o, &t, NULL);
        cs_buf_free(&t);
        return;
    }
    case F_LAST:
        cs_buf_printf(&t, "%llu\n", (unsigned long long)cs_car_last_event(&car));
        set_answer(o, &t, NULL);
        cs_buf_free(&t);
        return;
    case F_JOURNAL: {
        if (query) {
            char *copy = cs_strdup(query), *f[4] = {copy, "", "", ""};
            int nf = 1;
            for (char *p = copy; *p && nf < 4; p++)
                if (*p == '\t') {
                    *p = 0;
                    f[nf++] = p + 1;
                }
            cs_car_act_done(&car, f[0], f[1], f[2], f[3]);
            free(copy);
        }
        cs_buf_puts(&t, "ok\n");
        set_answer(o, &t, NULL);
        cs_buf_free(&t);
        return;
    }
    }
    set_answer(o, &t, &j);
    cs_buf_free(&t);
    cs_buf_free(&j);
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_read_verify(ctp, msg, &ocb->hdr, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    if (!ocb->answer) {
        pthread_mutex_lock(&lock);
        answer(ocb, NULL);
        pthread_mutex_unlock(&lock);
    }
    size_t off = (size_t)ocb->hdr.offset;
    size_t left = off < ocb->n ? ocb->n - off : 0;
    size_t give = left < msg->i.nbytes ? left : msg->i.nbytes;
    _IO_SET_READ_NBYTES(ctp, give);
    ocb->hdr.offset += give;
    if (give == 0) return _RESMGR_NPARTS(0);
    SETIOV(ctp->iov, ocb->answer + off, give);
    return _RESMGR_NPARTS(1);
}

static int io_write(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_write_verify(ctp, msg, &ocb->hdr, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    size_t n = _IO_WRITE_GET_NBYTES(msg);
    if (n > 4096) return E2BIG;
    if (ocb->file == F_STATUS || ocb->file == F_LAST) return EBADF;
    char *q = malloc(n + 1);
    if (!q) return ENOMEM;
    if (resmgr_msgget(ctp, q, n, sizeof msg->i) != (ssize_t)n) {
        free(q);
        return EIO;
    }
    q[n] = 0;
    while (n > 0 && (q[n - 1] == '\n' || q[n - 1] == '\r')) q[--n] = 0;
    pthread_mutex_lock(&lock);
    answer(ocb, q);
    pthread_mutex_unlock(&lock);
    free(q);
    ocb->hdr.offset = 0; /* the answer is read from its start */
    _IO_SET_WRITE_NBYTES(ctp, _IO_WRITE_GET_NBYTES(msg));
    return EOK;
}

/* ---- the bus and the clock ---- */

static const char *dev;

static void *bus_reader(void *arg) {
    (void)arg;
    for (;;) {
        int fd = cs_can_open(dev, "rx0", O_RDONLY);
        if (fd < 0) {
            fprintf(stderr, "carsided: %s/rx0: %s; trying again\n", dev, strerror(errno));
            cs_sleep(1);
            continue;
        }
        cs_frame f;
        while (cs_can_read(fd, &f) == 0) {
            pthread_mutex_lock(&lock);
            cs_car_frame(&car, 0, &f, car.now);
            pthread_mutex_unlock(&lock);
        }
        close(fd);
    }
    return NULL;
}

static void *ticker(void *arg) {
    (void)arg;
    double start = cs_now();
    for (;;) {
        cs_sleep(0.1);
        double now, wall0;
        bool clock = cs_car_clock(&now, &wall0);
        pthread_mutex_lock(&lock);
        if (clock) car.wall0 = wall0;
        else now = cs_now() - start;
        cs_car_advance(&car, now);
        pthread_mutex_unlock(&lock);
    }
    return NULL;
}

int main(int argc, char **argv) {
    const char *state = "/data/carside";
    if (argc < 2) {
        fprintf(stderr, "usage: carsided PROFILE [--state DIR]\n");
        return 2;
    }
    if (argc == 4 && strcmp(argv[2], "--state") == 0) state = argv[3];
    mkdir(state, 0700);
    cs_car_opts o = {argv[1], NULL, state, false, false};
    cs_diag d = {0};
    if (cs_car_open(&car, &o, &d) != 0) {
        fprintf(stderr, "carsided: %s line %d: %s\n", d.path, d.line, d.what);
        return 1;
    }
    dev = car.p.buses[0].qnx;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.read = io_read;
    io_funcs.write = io_write;
    memset(&ocb_mount, 0, sizeof ocb_mount);
    ocb_mount.funcs = &ocb_funcs;
    dispatch_t *dpp = dispatch_create_channel(-1, 0);
    if (!dpp) {
        fprintf(stderr, "carsided: no channel: %s\n", strerror(errno));
        return 1;
    }
    resmgr_attr_t ra;
    memset(&ra, 0, sizeof ra);
    ra.nparts_max = 1;
    ra.msg_max_size = 8192;
    for (int i = 0; i < F_COUNT; i++) {
        bool ro = i == F_STATUS || i == F_LAST;
        iofunc_attr_init(&attrs[i], S_IFNAM | (ro ? 0444 : 0666), NULL, NULL);
        attrs[i].mount = &ocb_mount;
        char path[64];
        snprintf(path, sizeof path, CS_CARSIDE_DIR "/%s", names[i]);
        if (resmgr_attach(dpp, &ra, path, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, &attrs[i]) == -1) {
            fprintf(stderr, "carsided: can't attach %s: %s\n", path, strerror(errno));
            return 1;
        }
    }
    pthread_t t1, t2;
    pthread_create(&t1, NULL, bus_reader, NULL);
    pthread_create(&t2, NULL, ticker, NULL);
    fprintf(stderr, "carsided: %s, %zu signals, %d standing orders, on " CS_CARSIDE_DIR "\n", car.p.car_name, car.st.n,
            car.orders->n);
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        ctp = dispatch_block(ctp);
        if (ctp) dispatch_handler(ctp);
    }
}
