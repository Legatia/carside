/* carbus: a CAN bus in software, for QNX without a CAN controller. It
 * plays a scenario's recorded drive and parked frames, and answers the
 * requests QNX's dev-can-* drivers answer, so the programs reading it
 * would read a real CAN device the same way:
 *
 *   /dev/can0/rx0   devctl CAN_DEVCTL_RX_FRAME_RAW_BLOCK: the next frame
 *   /dev/can0/tx0   devctl CAN_DEVCTL_TX_FRAME_RAW: a frame onto the bus
 *   /dev/carbus/clock   read: the car's time and the wall time at its 0
 *
 * A frame written to tx0 goes to every reader of rx0, as on a bus. rx and
 * tx are attached on two channels, each with its thread, so a slow writer
 * does not hold up the readers. (QNX 8.0's security policy fences the
 * whole process, not one channel: see qnx/secpol-carside.txt.)
 *
 *   carbus PROFILE SCENARIO
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/can_dcmd.h>
#include <sys/neutrino.h>

struct rx_ocb;
#define IOFUNC_OCB_T struct rx_ocb
#include <sys/iofunc.h>
#include <sys/dispatch.h>

#include "../src/profile.h"
#include "../src/scenario.h"
#include "../src/util.h"
#include "qnxbus.h"

#define QUEUE 256

struct rx_ocb {
    iofunc_ocb_t hdr; /* first: the library's part */
    struct rx_ocb *next;
    cs_frame q[QUEUE];
    unsigned head, count;
    unsigned long dropped;
    bool waiting;
    rcvid_t rcvid;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct rx_ocb *readers;
static double car_now, wall0;
static unsigned long frames_sent;

static iofunc_attr_t rx_attr, tx_attr, clock_attr;
static iofunc_mount_t rx_mount;
static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t rx_io, tx_io, clock_io;

/* ---- readers ---- */

static IOFUNC_OCB_T *ocb_calloc(resmgr_context_t *ctp, IOFUNC_ATTR_T *attr) {
    (void)ctp;
    (void)attr;
    struct rx_ocb *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    pthread_mutex_lock(&lock);
    o->next = readers;
    readers = o;
    pthread_mutex_unlock(&lock);
    return o;
}

static void ocb_free(IOFUNC_OCB_T *o) {
    pthread_mutex_lock(&lock);
    for (struct rx_ocb **p = &readers; *p; p = &(*p)->next)
        if (*p == o) {
            *p = o->next;
            break;
        }
    pthread_mutex_unlock(&lock);
    free(o);
}

static iofunc_funcs_t ocb_funcs = {.nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = ocb_calloc, .ocb_free = ocb_free};

static void to_msg(const cs_frame *f, struct can_msg *m) {
    memset(m, 0, sizeof *m);
    if (f->id & CS_EXT_FLAG) {
        m->mid = f->id & CS_ID_MASK;
        m->ext.is_extended_mid = 1;
    } else {
        m->mid = (f->id & 0x7FF) << 18;
    }
    m->len = f->len > CAN_MSG_DATA_MAX ? CAN_MSG_DATA_MAX : f->len;
    memcpy(m->dat, f->data, m->len);
    m->ext.timestamp = (uint32_t)(f->t * 1000.0);
}

static void from_msg(const struct can_msg *m, cs_frame *f) {
    memset(f, 0, sizeof *f);
    if (m->ext.is_extended_mid) f->id = (m->mid & CS_ID_MASK) | CS_EXT_FLAG;
    else f->id = (m->mid >> 18) & 0x7FF;
    f->len = m->len > CAN_MSG_DATA_MAX ? CAN_MSG_DATA_MAX : m->len;
    memcpy(f->data, m->dat, f->len);
}

typedef struct {
    struct _io_devctl_reply o;
    struct can_msg m;
} rx_reply;

/* A frame on the bus: to every reader, now if one waits, else queued.
 * The lock is held. */
static void deliver(const cs_frame *f) {
    frames_sent++;
    for (struct rx_ocb *o = readers; o; o = o->next) {
        if (o->waiting) {
            rx_reply rep;
            memset(&rep, 0, sizeof rep);
            to_msg(f, &rep.m);
            rep.o.nbytes = sizeof rep.m;
            MsgReply(o->rcvid, EOK, &rep, sizeof rep); /* a reader gone meanwhile: ESRCH, nothing to do */
            o->waiting = false;
            continue;
        }
        if (o->count == QUEUE) {
            o->head = (o->head + 1) % QUEUE; /* the oldest goes */
            o->count--;
            o->dropped++;
        }
        o->q[(o->head + o->count) % QUEUE] = *f;
        o->count++;
    }
}

static int rx_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_devctl_default(ctp, msg, &ocb->hdr);
    if (status != _RESMGR_DEFAULT) return status;
    if (msg->i.dcmd != CAN_DEVCTL_RX_FRAME_RAW_BLOCK && msg->i.dcmd != CAN_DEVCTL_RX_FRAME_RAW_NOBLOCK) return ENOTTY;
    pthread_mutex_lock(&lock);
    if (ocb->count == 0) {
        if (msg->i.dcmd == CAN_DEVCTL_RX_FRAME_RAW_NOBLOCK) {
            pthread_mutex_unlock(&lock);
            return EAGAIN;
        }
        /* answered by deliver() when the next frame comes */
        ocb->waiting = true;
        ocb->rcvid = ctp->rcvid;
        pthread_mutex_unlock(&lock);
        return _RESMGR_NOREPLY;
    }
    cs_frame f = ocb->q[ocb->head];
    ocb->head = (ocb->head + 1) % QUEUE;
    ocb->count--;
    pthread_mutex_unlock(&lock);
    struct can_msg *m = _DEVCTL_DATA(msg->o);
    memset(&msg->o, 0, sizeof msg->o);
    to_msg(&f, m);
    msg->o.nbytes = sizeof *m;
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o + sizeof *m);
}

/* a reader that gives up waiting (a signal, a timeout) is let go */
static int rx_unblock(resmgr_context_t *ctp, io_pulse_t *msg, RESMGR_OCB_T *ocb) {
    (void)msg;
    pthread_mutex_lock(&lock);
    if (ocb->waiting && ocb->rcvid == ctp->rcvid) {
        ocb->waiting = false;
        MsgError(ctp->rcvid, EINTR);
    }
    pthread_mutex_unlock(&lock);
    return _RESMGR_NOREPLY;
}

static int tx_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_devctl_default(ctp, msg, &ocb->hdr);
    if (status != _RESMGR_DEFAULT) return status;
    if (msg->i.dcmd != CAN_DEVCTL_TX_FRAME_RAW) return ENOTTY;
    /* the frame must have come whole with the message */
    if (ctp->size < sizeof msg->i + sizeof(struct can_msg)) return EINVAL;
    cs_frame f;
    from_msg((struct can_msg *)_DEVCTL_DATA(msg->i), &f);
    pthread_mutex_lock(&lock);
    f.t = car_now;
    deliver(&f);
    pthread_mutex_unlock(&lock);
    memset(&msg->o, 0, sizeof msg->o);
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o);
}

static int clock_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_read_verify(ctp, msg, &ocb->hdr, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    char text[96];
    pthread_mutex_lock(&lock);
    int n = snprintf(text, sizeof text, "%.3f %.0f %lu\n", car_now, wall0, frames_sent);
    pthread_mutex_unlock(&lock);
    size_t off = (size_t)ocb->hdr.offset;
    size_t left = off < (size_t)n ? (size_t)n - off : 0;
    size_t give = left < msg->i.nbytes ? left : msg->i.nbytes;
    _IO_SET_READ_NBYTES(ctp, give);
    ocb->hdr.offset += give;
    if (give == 0) return _RESMGR_NPARTS(0);
    SETIOV(ctp->iov, text + off, give);
    return _RESMGR_NPARTS(1);
}

/* ---- the channels ---- */

static void *serve(void *arg) {
    dispatch_t *dpp = arg;
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        ctp = dispatch_block(ctp);
        if (!ctp) continue;
        dispatch_handler(ctp);
    }
    return NULL;
}

static int attach(dispatch_t *dpp, const char *path, iofunc_attr_t *attr, resmgr_io_funcs_t *io) {
    resmgr_attr_t ra;
    memset(&ra, 0, sizeof ra);
    ra.nparts_max = 1;
    ra.msg_max_size = 2048;
    if (resmgr_attach(dpp, &ra, path, _FTYPE_ANY, 0, &connect_funcs, io, attr) == -1) {
        fprintf(stderr, "carbus: can't attach %s: %s\n", path, strerror(errno));
        return -1;
    }
    return 0;
}

/* ---- the player ---- */

static void emit(void *ctx, int bus, const cs_frame *f) {
    (void)ctx;
    if (bus != 0) return; /* one bus a carbus */
    deliver(f);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: carbus PROFILE SCENARIO\n");
        return 2;
    }
    cs_diag d = {0};
    cs_profile p;
    static cs_scenario sc;
    if (cs_profile_load(&p, argv[1], &d) != 0 || cs_scenario_load(&sc, argv[2], &p, &d) != 0) {
        fprintf(stderr, "carbus: %s line %d: %s\n", d.path, d.line, d.what);
        return 1;
    }
    wall0 = sc.start_wall;
    const char *dev = p.buses[0].qnx;
    char rx_path[128], tx_path[128];
    snprintf(rx_path, sizeof rx_path, "%s/rx0", dev);
    snprintf(tx_path, sizeof tx_path, "%s/tx0", dev);

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &rx_io);
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &tx_io);
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &clock_io);
    rx_io.devctl = rx_devctl;
    rx_io.unblock = rx_unblock;
    tx_io.devctl = tx_devctl;
    clock_io.read = clock_read;
    iofunc_attr_init(&rx_attr, S_IFCHR | 0666, NULL, NULL);
    iofunc_attr_init(&tx_attr, S_IFCHR | 0666, NULL, NULL);
    iofunc_attr_init(&clock_attr, S_IFNAM | 0444, NULL, NULL);
    memset(&rx_mount, 0, sizeof rx_mount);
    rx_mount.funcs = &ocb_funcs;
    rx_attr.mount = &rx_mount;

    /* rx (and the clock) on one channel, tx on another */
    dispatch_t *rx_dpp = dispatch_create_channel(-1, 0);
    dispatch_t *tx_dpp = dispatch_create_channel(-1, 0);
    if (!rx_dpp || !tx_dpp) {
        fprintf(stderr, "carbus: no channel: %s\n", strerror(errno));
        return 1;
    }
    if (attach(rx_dpp, rx_path, &rx_attr, &rx_io) != 0 || attach(rx_dpp, CS_CARBUS_CLOCK, &clock_attr, &clock_io) != 0 ||
        attach(tx_dpp, tx_path, &tx_attr, &tx_io) != 0)
        return 1;
    pthread_t t1, t2;
    pthread_create(&t1, NULL, serve, rx_dpp);
    pthread_create(&t2, NULL, serve, tx_dpp);
    fprintf(stderr, "carbus: %s on %s and %s\n", sc.name, rx_path, tx_path);

    double last = cs_now();
    for (;;) {
        cs_sleep(0.005);
        double now = cs_now();
        pthread_mutex_lock(&lock);
        car_now += (now - last) * cs_scenario_speed(&sc);
        cs_scenario_step(&sc, car_now, NULL, emit, NULL);
        pthread_mutex_unlock(&lock);
        last = now;
    }
}
