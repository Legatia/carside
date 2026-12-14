/* carside-act: the only program that may write commands to the bus. It
 * reads the bus itself (its own decoder) and takes requests by QNX
 * message passing on the name "carside-act": each is checked against the
 * gate and the limits, put on tx0 as a command frame, and answered with
 * what the car's body replied (or that it did not, within 2 s). Every
 * request goes into the logbook through /dev/carside/journal.
 *
 *   carside-act PROFILE
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <unistd.h>

#include "../src/act.h"
#include "../src/profile.h"
#include "../src/util.h"
#include "qnxbus.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static cs_profile p;
static cs_act act;
static double start;

static double car_time(void) {
    double now, wall0;
    return cs_car_clock(&now, &wall0) ? now : cs_now() - start;
}

static void *bus_reader(void *arg) {
    (void)arg;
    for (;;) {
        int fd = cs_can_open(p.buses[0].qnx, "rx0", O_RDONLY);
        if (fd < 0) {
            cs_sleep(1);
            continue;
        }
        cs_frame f;
        while (cs_can_read(fd, &f) == 0) {
            pthread_mutex_lock(&lock);
            cs_act_frame(&act, 0, &f, f.t);
            pthread_mutex_unlock(&lock);
        }
        close(fd);
    }
    return NULL;
}

static void journal(const char *label, const cs_act_req *r, const char *result) {
    int fd = open(CS_CARSIDE_DIR "/journal", O_WRONLY);
    if (fd < 0) return;
    char line[400];
    int n = snprintf(line, sizeof line, "%s\t{\"on\":%s,\"value\":%g}\t%s\t%s", label, r->on ? "true" : "false", r->value, result,
                     r->by[0] ? r->by : "carside-mcp");
    if (n > 0) write(fd, line, (size_t)n);
    close(fd);
}

static void handle(const cs_act_req *r, cs_act_rep *rep, int tx) {
    char label[40];
    snprintf(label, sizeof label, "%.31s", r->label[0] ? r->label : "act");
    char why[200];
    cs_frame f;
    memset(rep, 0, sizeof *rep);
    pthread_mutex_lock(&lock);
    int ok = cs_act_begin(&act, (cs_act_kind)r->kind, r->on != 0, r->value, car_time(), &f, why, sizeof why);
    pthread_mutex_unlock(&lock);
    if (ok != 0) {
        rep->result = -1;
        snprintf(rep->answer, sizeof rep->answer, "Not done (%s): %.180s.", label, why);
        journal(label, r, why);
        return;
    }
    if (cs_can_write(tx, &f) != 0) {
        pthread_mutex_lock(&lock);
        cs_act_give_up(&act);
        pthread_mutex_unlock(&lock);
        rep->result = -1;
        snprintf(rep->answer, sizeof rep->answer, "Not done (%s): the bus did not take the command (%s).", label, strerror(errno));
        journal(label, r, "the bus did not take it");
        return;
    }
    double until = cs_now() + CS_ACT_WAIT_S;
    int result;
    for (;;) {
        pthread_mutex_lock(&lock);
        result = cs_act_result(&act);
        if (result < 0 && cs_now() >= until) cs_act_give_up(&act);
        pthread_mutex_unlock(&lock);
        if (result >= 0 || cs_now() >= until) break;
        cs_sleep(0.01);
    }
    rep->result = result == 0 ? 0 : -1;
    if (result == 0) snprintf(rep->answer, sizeof rep->answer, "Done (%s): the car answered that it did it.", label);
    else snprintf(rep->answer, sizeof rep->answer, "Not done (%s): %s.", label, cs_act_result_text(result));
    journal(label, r, cs_act_result_text(result));
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: carside-act PROFILE\n");
        return 2;
    }
    cs_diag d = {0};
    if (cs_profile_load(&p, argv[1], &d) != 0) {
        fprintf(stderr, "carside-act: %s line %d: %s\n", d.path, d.line, d.what);
        return 1;
    }
    if (cs_act_init(&act, &p) != 0) {
        fprintf(stderr, "carside-act: the profile has no body bus\n");
        return 1;
    }
    start = cs_now();
    int tx = cs_can_open(p.buses[0].qnx, "tx0", O_WRONLY);
    if (tx < 0) {
        fprintf(stderr, "carside-act: %s/tx0: %s\n", p.buses[0].qnx, strerror(errno));
        return 1;
    }
    name_attach_t *att = name_attach(NULL, CS_ACT_NAME, 0);
    if (!att) {
        fprintf(stderr, "carside-act: name_attach: %s\n", strerror(errno));
        return 1;
    }
    pthread_t t;
    pthread_create(&t, NULL, bus_reader, NULL);
    fprintf(stderr, "carside-act: ready, as %s\n", CS_ACT_NAME);
    union {
        struct _pulse pulse;
        unsigned short type;
        cs_act_req req;
    } msg;
    for (;;) {
        rcvid_t rcvid = MsgReceive(att->chid, &msg, sizeof msg, NULL);
        if (rcvid == -1) continue;
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT) ConnectDetach(msg.pulse.scoid);
            continue;
        }
        if (msg.type == _IO_CONNECT) {
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        if (msg.type != CS_ACT_MSG_TYPE) {
            MsgError(rcvid, ENOSYS);
            continue;
        }
        cs_act_req r = msg.req;
        r.label[sizeof r.label - 1] = 0;
        r.by[sizeof r.by - 1] = 0;
        cs_act_rep rep;
        handle(&r, &rep, tx);
        MsgReply(rcvid, EOK, &rep, sizeof rep);
    }
}
