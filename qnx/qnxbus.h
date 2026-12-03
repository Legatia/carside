/* What carside's QNX programs share: a CAN device as QNX's dev-can-*
 * drivers offer it (/dev/canN/rxM, /dev/canN/txM, devctl() with
 * <sys/can_dcmd.h>), and carbus's clock. */
#ifndef CS_QNXBUS_H
#define CS_QNXBUS_H

#include <stdbool.h>

#include "../src/frame.h"

/* the paths carbus publishes */
#define CS_CARBUS_CLOCK "/dev/carbus/clock"
#define CS_CARSIDE_DIR "/dev/carside"
#define CS_ACT_NAME "carside-act"

/* An rx or tx device of the CAN unit `dev` ("/dev/can0"): "rx0", "tx0".
 * -1 with errno when it can't be opened. */
int cs_can_open(const char *dev, const char *which, int flags);
/* Blocks until a frame comes (CAN_DEVCTL_RX_FRAME_RAW_BLOCK). 0, or -1. */
int cs_can_read(int fd, cs_frame *f);
/* CAN_DEVCTL_TX_FRAME_RAW. 0, or -1. */
int cs_can_write(int fd, const cs_frame *f);

/* The car's clock as carbus keeps it: car time and the wall time at car
 * time 0. false when carbus does not answer (then the caller's own
 * clock goes on). */
bool cs_car_clock(double *car_now, double *wall0);

/* The request carside-mcp sends carside-act (QNX message passing). */
#define CS_ACT_MSG_TYPE 0x4353 /* above _IO_MAX */
typedef struct {
    unsigned short type; /* CS_ACT_MSG_TYPE */
    unsigned short subtype;
    int kind;            /* cs_act_kind */
    int on;
    double value;
    char label[32];
    char by[32];
} cs_act_req;

typedef struct {
    int result; /* 0 done; else not done */
    char answer[240];
} cs_act_rep;

#endif
