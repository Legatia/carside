/* twochan: one value, two paths, two channels. Reading /dev/twochan/get
 * gives the value; writing a number to /dev/twochan/set changes it. Each
 * path is attached on its own channel, with its own thread.
 *
 * The example of docs/tutorial.md. Built with qcc and run on QNX 8.0.
 *
 *   qcc -Vgcc_ntox86_64 -o twochan twochan.c
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h> /* before dispatch.h: it makes RESMGR_OCB_T the library's OCB, not void */
#include <sys/dispatch.h>
#include <sys/neutrino.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long value;

static iofunc_attr_t get_attr, set_attr;
static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t get_io, set_io;

/* read /dev/twochan/get: the value as a line of text */
static int get_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    static char text[32]; /* only the get channel's one thread comes here */
    pthread_mutex_lock(&lock);
    int n = snprintf(text, sizeof text, "%ld\n", value);
    pthread_mutex_unlock(&lock);
    size_t off = (size_t)ocb->offset;
    size_t left = off < (size_t)n ? (size_t)n - off : 0;
    size_t give = left < msg->i.nbytes ? left : msg->i.nbytes;
    _IO_SET_READ_NBYTES(ctp, give);
    ocb->offset += give;
    if (give == 0) return _RESMGR_NPARTS(0);
    SETIOV(ctp->iov, text + off, give);
    return _RESMGR_NPARTS(1);
}

/* write /dev/twochan/set: a number becomes the value */
static int set_write(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_write_verify(ctp, msg, ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    size_t n = _IO_WRITE_GET_NBYTES(msg);
    char buf[32];
    if (n >= sizeof buf) return E2BIG;
    if (resmgr_msgget(ctp, buf, n, sizeof msg->i) != (ssize_t)n) return EIO;
    buf[n] = 0;
    char *end;
    long v = strtol(buf, &end, 10);
    if (end == buf) return EINVAL;
    pthread_mutex_lock(&lock);
    value = v;
    pthread_mutex_unlock(&lock);
    _IO_SET_WRITE_NBYTES(ctp, n);
    return EOK;
}

/* each channel gets its own thread that receives and dispatches */
static void *serve(void *arg) {
    dispatch_t *dpp = arg;
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        ctp = dispatch_block(ctp);
        if (ctp) dispatch_handler(ctp);
    }
    return NULL;
}

static dispatch_t *publish(const char *path, iofunc_attr_t *attr, resmgr_io_funcs_t *io, mode_t mode) {
    dispatch_t *dpp = dispatch_create_channel(-1, 0); /* a channel of its own */
    if (!dpp) return NULL;
    iofunc_attr_init(attr, S_IFNAM | mode, NULL, NULL);
    resmgr_attr_t ra;
    memset(&ra, 0, sizeof ra);
    ra.nparts_max = 1;
    ra.msg_max_size = 512;
    if (resmgr_attach(dpp, &ra, path, _FTYPE_ANY, 0, &connect_funcs, io, attr) == -1) {
        fprintf(stderr, "twochan: %s: %s\n", path, strerror(errno));
        return NULL;
    }
    return dpp;
}

int main(void) {
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &get_io);
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &set_io);
    get_io.read = get_read;
    set_io.write = set_write;

    dispatch_t *get_dpp = publish("/dev/twochan/get", &get_attr, &get_io, 0444);
    dispatch_t *set_dpp = publish("/dev/twochan/set", &set_attr, &set_io, 0222);
    if (!get_dpp || !set_dpp) return 1;

    pthread_t t;
    pthread_create(&t, NULL, serve, set_dpp);
    serve(get_dpp); /* the main thread serves the other channel */
    return 0;
}
