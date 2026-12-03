#include "vss.h"

#include <stdbool.h>
#include <string.h>

/* Checked against the COVESA VSS sources, tag v6.1 (and master of
 * 2026-12-01, 7.0.0-dev, where these are the same). A part written
 * (A|B) stands for each of its instances. */
const char cs_vss_version[] = "6.1";

typedef struct {
    const char *pattern;
    cs_type type;
    const char *unit;
    const char *kind;
} entry;

#define DOOR "Vehicle.Cabin.Door.(Row1|Row2).(DriverSide|PassengerSide)"
#define WHEEL "Vehicle.Chassis.Axle.(Row1|Row2).Wheel.(Left|Right)"
#define CHARGING "Vehicle.Powertrain.TractionBattery.Charging"

static const entry table[] = {
    {"Vehicle.Speed", CS_NUM, "km/h", "sensor"},
    {"Vehicle.IsMoving", CS_BOOL, "", "sensor"},
    {"Vehicle.TraveledDistance", CS_NUM, "m", "sensor"},
    {"Vehicle.Powertrain.Transmission.SelectedGear", CS_NUM, "", "actuator"},
    {"Vehicle.Powertrain.Transmission.CurrentGear", CS_NUM, "", "sensor"},
    {"Vehicle.Powertrain.Transmission.IsParkLockEngaged", CS_BOOL, "", "actuator"},
    {"Vehicle.Chassis.ParkingBrake.IsEngaged", CS_BOOL, "", "actuator"},
    {"Vehicle.Chassis.SteeringWheel.Angle", CS_NUM, "degrees", "sensor"},
    {"Vehicle.Chassis.Accelerator.PedalPosition", CS_NUM, "percent", "sensor"},
    {"Vehicle.Chassis.Brake.IsDriverEmergencyBrakingDetected", CS_BOOL, "", "sensor"},
    {DOOR ".IsOpen", CS_BOOL, "", "actuator"},
    {DOOR ".IsLocked", CS_BOOL, "", "actuator"},
    {DOOR ".Window.Position", CS_NUM, "percent", "actuator"},
    {DOOR ".Window.IsOpen", CS_BOOL, "", "actuator"},
    {"Vehicle.Body.Trunk.(Front|Rear).IsOpen", CS_BOOL, "", "actuator"},
    {"Vehicle.Body.Trunk.(Front|Rear).IsLocked", CS_BOOL, "", "actuator"},
    {"Vehicle.Body.Lights.Beam.(Low|High).IsOn", CS_BOOL, "", "actuator"},
    {"Vehicle.Body.Lights.DirectionIndicator.(Left|Right).IsSignaling", CS_BOOL, "", "actuator"},
    {"Vehicle.Body.Windshield.(Front|Rear).Wiping.Mode", CS_STR, "", "actuator"},
    {"Vehicle.Powertrain.Range", CS_NUM, "m", "sensor"},
    {"Vehicle.Powertrain.TractionBattery.Range", CS_NUM, "m", "sensor"},
    {"Vehicle.Powertrain.TractionBattery.StateOfCharge.Displayed", CS_NUM, "percent", "sensor"},
    {"Vehicle.Powertrain.TractionBattery.StateOfCharge.Current", CS_NUM, "percent", "sensor"},
    {CHARGING ".IsCharging", CS_BOOL, "", "sensor"},
    {CHARGING ".ChargeLimit", CS_NUM, "percent", "actuator"},
    {CHARGING ".TimeToComplete", CS_NUM, "s", "sensor"},
    {CHARGING ".ChargeRate", CS_NUM, "km/h", "sensor"},
    {CHARGING ".StartStopCharging", CS_STR, "", "actuator"},
    {CHARGING ".ChargingPort.AnyPosition.IsChargingCableConnected", CS_BOOL, "", "sensor"},
    {CHARGING ".ChargingPort.AnyPosition.IsFlapOpen", CS_BOOL, "", "actuator"},
    {WHEEL ".Tire.Pressure", CS_NUM, "kPa", "sensor"},
    {WHEEL ".Tire.IsPressureLow", CS_BOOL, "", "sensor"},
    {"Vehicle.Exterior.AirTemperature", CS_NUM, "celsius", "sensor"},
    {"Vehicle.Cabin.HVAC.AmbientAirTemperature", CS_NUM, "celsius", "sensor"},
    {"Vehicle.Cabin.HVAC.IsAirConditioningActive", CS_BOOL, "", "actuator"},
    {"Vehicle.Cabin.HVAC.IsFrontDefrosterActive", CS_BOOL, "", "actuator"},
    {"Vehicle.Cabin.HVAC.Station.Row1.(Driver|Passenger).Temperature", CS_NUM, "celsius", "actuator"},
    {"Vehicle.Service.DistanceToService", CS_NUM, "km", "sensor"},
    {"Vehicle.Service.TimeToService", CS_NUM, "s", "sensor"},
    {"Vehicle.Service.IsServiceDue", CS_BOOL, "", "sensor"},
    {"Vehicle.LowVoltageBattery.CurrentVoltage", CS_NUM, "V", "sensor"},
};

/* Does `name` match `pat`, where (A|B) in pat matches A or B? */
static bool match(const char *pat, const char *name) {
    while (*pat) {
        if (*pat == '(') {
            const char *close = strchr(pat, ')');
            if (!close) return false;
            const char *alt = pat + 1;
            while (alt < close) {
                const char *bar = alt;
                while (bar < close && *bar != '|') bar++;
                size_t n = (size_t)(bar - alt);
                if (strncmp(name, alt, n) == 0 && match(close + 1, name + n)) return true;
                alt = bar + 1;
            }
            return false;
        }
        if (*pat != *name) return false;
        pat++;
        name++;
    }
    return *name == 0;
}

bool cs_vss_find(const char *name, cs_vss *out) {
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (match(table[i].pattern, name)) {
            out->name = name;
            out->type = table[i].type;
            out->unit = table[i].unit;
            out->kind = table[i].kind;
            return true;
        }
    }
    return false;
}

static const struct {
    const char *name, *word;
    double v;
} aliases[] = {
    {"Vehicle.Powertrain.Transmission.SelectedGear", "Park", 126},
    {"Vehicle.Powertrain.Transmission.SelectedGear", "Drive", 127},
    {"Vehicle.Powertrain.Transmission.SelectedGear", "Reverse", -1},
    {"Vehicle.Powertrain.Transmission.SelectedGear", "Neutral", 0},
};

bool cs_vss_alias(const char *name, const char *word, cs_value *out) {
    for (size_t i = 0; i < sizeof aliases / sizeof aliases[0]; i++)
        if (strcmp(aliases[i].name, name) == 0 && strcmp(aliases[i].word, word) == 0) {
            *out = cs_num(aliases[i].v);
            return true;
        }
    return false;
}

const char *cs_vss_word(const char *name, const cs_value *v) {
    if (v->type != CS_NUM) return NULL;
    for (size_t i = 0; i < sizeof aliases / sizeof aliases[0]; i++)
        if (strcmp(aliases[i].name, name) == 0 && aliases[i].v == v->num) return aliases[i].word;
    return NULL;
}
