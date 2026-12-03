/* One CAN frame as carside passes it around. */
#ifndef CS_FRAME_H
#define CS_FRAME_H

#include <stdint.h>

/* Set in an id (and a DBC message's key) when the id is 29 bits. */
#define CS_EXT_FLAG 0x80000000u
#define CS_ID_MASK 0x1FFFFFFFu
/* Classic CAN carries 8 bytes; CAN FD up to 64 (off QNX only). */
#define CS_FRAME_MAX 64

typedef struct {
    uint32_t id; /* with CS_EXT_FLAG for 29-bit ids */
    uint8_t len;
    uint8_t fd;
    uint8_t data[CS_FRAME_MAX];
    double t; /* seconds, on the clock of whoever made it */
} cs_frame;

#endif
