/* A profile: which buses a car has, which DBC files say what their bytes
 * mean, and which DBC signals carside offers under which VSS names.
 *
 *   [car]
 *   name = Tesla Model 3 (recorded drive) with carside's body model
 *   silent_s = 5            ; a bus quiet this long counts as asleep
 *   unlock = off            ; on: car_unlock exists
 *   acts_per_hour = 10
 *
 *   [bus party]
 *   log = can0              ; its name in candump logs
 *   dbc = ../dbc/tesla_model3_party.dbc
 *   dbc = ../dbc/carside_body.dbc
 *   qnx = /dev/can0         ; the device on QNX (rx0, tx0 under it)
 *   body = yes              ; carside's body model and commands are on it
 *
 *   [signal Vehicle.Speed]
 *   from = party DI_speed.DI_vehicleSpeed
 *   unit = km/h
 *
 *   [signal Vehicle.Powertrain.Transmission.SelectedGear]
 *   from = party DI_systemStatus.DI_gear
 *   values = DI_GEAR_P:126, DI_GEAR_R:-1, DI_GEAR_N:0, DI_GEAR_D:127
 *
 *   [signal Vehicle.Cabin.IsAnyDoorOpen]
 *   from = party UI_warning.anyDoorOpen
 *   overlay = yes           ; not a VSS name: carside's own
 *   type = boolean
 *
 * `values` maps the DBC's value names (or raw numbers) to what the VSS
 * signal holds. Relative paths are relative to the profile. */
#ifndef CS_PROFILE_H
#define CS_PROFILE_H

#include <stdbool.h>
#include <stddef.h>

#include "dbc.h"
#include "store.h"
#include "util.h"

#define CS_BUS_DBC_MAX 4

typedef struct {
    char *from; /* a DBC value name, or a raw number as text */
    cs_value to;
} cs_vmap;

typedef struct {
    char *name; /* the VSS name */
    int bus;
    char *message, *signal;
    const cs_dbc_message *m;
    const cs_dbc_signal *s;
    char *unit;
    cs_type type;
    cs_vmap *maps;
    size_t nmaps, cap_maps;
    bool overlay;
    char *note;
    int line;
} cs_psignal;

typedef struct {
    char *name;
    char *log;  /* candump interface name; default: the bus's name */
    char *qnx;  /* QNX device; default /dev/can0 */
    char *iface;/* SocketCAN interface; default the bus's name */
    bool body;
    char *dbc_path[CS_BUS_DBC_MAX];
    cs_dbc dbc[CS_BUS_DBC_MAX];
    size_t ndbc;
} cs_pbus;

typedef struct {
    char *path;
    char *car_name;
    double silent_s;
    bool unlock;
    int acts_per_hour;
    cs_pbus *buses;
    size_t nbuses, cap_buses;
    cs_psignal *signals;
    size_t nsignals, cap_signals;
    int body_bus; /* -1: no body on any bus */
} cs_profile;

int cs_profile_load(cs_profile *p, const char *path, cs_diag *d);
/* The same from text; DBC paths are taken relative to `path`. */
int cs_profile_parse(cs_profile *p, const char *text, size_t len, const char *path, cs_diag *d);
void cs_profile_free(cs_profile *p);

int cs_profile_bus(const cs_profile *p, const char *name);
/* The bus whose candump name is `log`, or -1. */
int cs_profile_bus_by_log(const cs_profile *p, const char *log);
/* A message by name on a bus, in any of its DBC files. */
const cs_dbc_message *cs_profile_message(const cs_profile *p, int bus, const char *name);
/* A message by key on a bus. */
const cs_dbc_message *cs_profile_message_by_key(const cs_profile *p, int bus, uint32_t key);

/* Adds every signal of the profile to the store (same order: index i of
 * the profile is index i of a fresh store). */
int cs_profile_fill_store(const cs_profile *p, cs_store *st);

/* What `carside check` prints. */
void cs_profile_describe(const cs_profile *p, cs_buf *out);

#endif
