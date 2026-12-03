/* The MCP server: JSON-RPC 2.0, one message a line, over whatever carries
 * the lines. It knows the car only through a cs_link, so the same server
 * runs in one program off QNX and as carside-mcp on QNX. */
#ifndef CS_MCP_H
#define CS_MCP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "act.h"
#include "util.h"

typedef struct cs_link cs_link;
struct cs_link {
    void *ctx;
    bool unlock; /* car_unlock offered */
    void (*status)(cs_link *l, cs_buf *text, cs_buf *json);
    void (*signals)(cs_link *l, const char *match, cs_buf *text, cs_buf *json);
    void (*orders)(cs_link *l, cs_buf *text, cs_buf *json);
    int (*order_add)(cs_link *l, const char *name, const char *when, const char *say, double quiet_s, bool once, char *why, size_t cap);
    bool (*order_remove)(cs_link *l, const char *name);
    void (*events)(cs_link *l, uint64_t after, int limit, cs_buf *text, cs_buf *json);
    uint64_t (*last_event)(cs_link *l);
    void (*logbook)(cs_link *l, const char *kind, double since, int limit, cs_buf *text, cs_buf *json);
    /* blocks until the car answers or CS_ACT_WAIT_S passes; 0 done, else
     * not done, with `answer` saying what happened either way */
    int (*act)(cs_link *l, cs_act_kind kind, bool on, double value, const char *label, char *answer, size_t cap);
    /* blocks until `when` holds or `timeout_s` passes: 1 held, 0 timed
     * out, -1 bad condition (in `answer`) */
    int (*wait)(cs_link *l, const char *when, double timeout_s, char *answer, size_t cap);
};

typedef struct {
    cs_link *link;
    bool initialized;
    bool subscribed_events;
    uint64_t told_event; /* the last event a notification was sent for */
    char client[64];
} cs_mcp;

void cs_mcp_init(cs_mcp *m, cs_link *link);
/* One line in; the lines to send back (each ended with \n) appended to
 * `out`, nothing for a notification. */
void cs_mcp_handle(cs_mcp *m, const char *line, size_t n, cs_buf *out);
/* Notifications that are due (an order fired since the last one). */
void cs_mcp_poll(cs_mcp *m, cs_buf *out);

#endif
