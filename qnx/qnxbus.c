#include "qnxbus.h"

#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/can_dcmd.h>
#include <unistd.h>

int cs_can_open(const char *dev, const char *which, int flags) {
    char path[128];
    snprintf(path, sizeof path, "%s/%s", dev, which);
    return open(path, flags);
}

/* QNX's struct can_msg: the id in `mid`, a standard id in its bits 18 to
 * 28, an extended one in bits 0 to 28 with ext.is_extended_mid set (as
 * canctl documents it, and as carbus fills it). */
static void from_msg(const struct can_msg *m, cs_frame *f) {
    memset(f, 0, sizeof *f);
    if (m->ext.is_extended_mid) f->id = (m->mid & CS_ID_MASK) | CS_EXT_FLAG;
    else f->id = (m->mid >> 18) & 0x7FF;
    f->len = m->len > CAN_MSG_DATA_MAX ? CAN_MSG_DATA_MAX : m->len;
    memcpy(f->data, m->dat, f->len);
    f->t = m->ext.timestamp / 1000.0;
}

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
}

int cs_can_read(int fd, cs_frame *f) {
    struct can_msg m;
    int r = devctl(fd, CAN_DEVCTL_RX_FRAME_RAW_BLOCK, &m, sizeof m, NULL);
    if (r != EOK) {
        errno = r;
        return -1;
    }
    from_msg(&m, f);
    return 0;
}

int cs_can_write(int fd, const cs_frame *f) {
    struct can_msg m;
    to_msg(f, &m);
    int r = devctl(fd, CAN_DEVCTL_TX_FRAME_RAW, &m, sizeof m, NULL);
    if (r != EOK) {
        errno = r;
        return -1;
    }
    return 0;
}

bool cs_car_clock(double *car_now, double *wall0) {
    int fd = open(CS_CARBUS_CLOCK, O_RDONLY);
    if (fd < 0) return false;
    char buf[96];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = 0;
    return sscanf(buf, "%lf %lf", car_now, wall0) == 2;
}
