/* candump log lines: `(time) iface id#data`, or `id##Fdata` for CAN FD. */
#ifndef CS_CANDUMP_H
#define CS_CANDUMP_H

#include <stdbool.h>
#include <stddef.h>

#include "frame.h"

typedef struct {
    char iface[16];
    cs_frame frame; /* frame.t is the log's time */
} cs_candump;

/* One line; false for anything else (and for remote requests). */
bool cs_candump_line(const char *line, size_t n, cs_candump *out);

#endif
