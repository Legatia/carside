/* The VSS names carside knows, with their type and unit as the COVESA
 * Vehicle Signal Specification gives them. A profile may only use these,
 * or say `overlay = yes` for a name of its own. */
#ifndef CS_VSS_H
#define CS_VSS_H

#include <stdbool.h>

#include "store.h"

typedef struct {
    const char *name;
    cs_type type;
    const char *unit;
    const char *kind; /* sensor, actuator or attribute */
} cs_vss;

/* Fills *out and returns true when `name` is one of them. */
bool cs_vss_find(const char *name, cs_vss *out);
/* The words a signal's values are also written with: for SelectedGear,
 * Park (126), Drive (127), Reverse (-1), Neutral (0). */
bool cs_vss_alias(const char *name, const char *word, cs_value *out);
/* The word for a value, if it has one ("Park" for 126), else NULL. */
const char *cs_vss_word(const char *name, const cs_value *v);
/* The VSS version the table was checked against. */
extern const char cs_vss_version[];

#endif
