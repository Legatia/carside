/* carsim: carside's body model as an ECU of its own on the bus: it reads
 * rx0 (the drive's speed, commands), sends its state to tx0 every 100 ms,
 * and takes the scenario's body changes at their car time (carbus's
 * clock).
 *
 *   carsim PROFILE SCENARIO
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../src/carsim.h"
#include "../src/profile.h"
#include "../src/scenario.h"
#include "../src/util.h"
#include "qnxbus.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static cs_profile p;
static cs_carsim sim;
static double car_now;

static void *bus_reader(void *arg) {
    (void)arg;
    for (;;) {
        int fd = cs_can_open(p.buses[p.body_bus].qnx, "rx0", O_RDONLY);
        if (fd < 0) {
            cs_sleep(1);
            continue;
        }
        cs_frame f;
        while (cs_can_read(fd, &f) == 0) {
            pthread_mutex_lock(&lock);
            cs_carsim_frame(&sim, &f, car_now);
            pthread_mutex_unlock(&lock);
        }
        close(fd);
    }
    return NULL;
}

static void drop(void *ctx, int bus, const cs_frame *f) {
    (void)ctx;
    (void)bus;
    (void)f; /* carbus plays the frames; carsim takes only the body's changes */
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: carsim PROFILE SCENARIO\n");
        return 2;
    }
    cs_diag d = {0};
    static cs_scenario sc;
    if (cs_profile_load(&p, argv[1], &d) != 0 || cs_scenario_load(&sc, argv[2], &p, &d) != 0) {
        fprintf(stderr, "carsim: %s line %d: %s\n", d.path, d.line, d.what);
        return 1;
    }
    if (cs_carsim_init(&sim, &p) != 0) {
        fprintf(stderr, "carsim: the profile has no body bus\n");
        return 1;
    }
    int tx = cs_can_open(p.buses[p.body_bus].qnx, "tx0", O_WRONLY);
    if (tx < 0) {
        fprintf(stderr, "carsim: %s/tx0: %s\n", p.buses[p.body_bus].qnx, strerror(errno));
        return 1;
    }
    pthread_t t;
    pthread_create(&t, NULL, bus_reader, NULL);
    double start = cs_now();
    for (;;) {
        cs_sleep(0.02);
        double now, wall0;
        if (!cs_car_clock(&now, &wall0)) now = cs_now() - start;
        cs_frame out[8];
        pthread_mutex_lock(&lock);
        car_now = now;
        cs_scenario_step(&sc, now, &sim, drop, NULL);
        int n = cs_carsim_step(&sim, now, out, 8);
        pthread_mutex_unlock(&lock);
        for (int i = 0; i < n; i++) cs_can_write(tx, &out[i]);
    }
}
