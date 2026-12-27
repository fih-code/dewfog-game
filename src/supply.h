#ifndef SUPPLY_H
#define SUPPLY_H

/* Staying alive with what you've made. The team shares four needs, and each one slowly
 * runs down. Supplies made from molecules and atoms fill them up again. The recipes are
 * real chemistry and balance: whatever a reaction leaves behind goes back into stock. */

#include "raylib.h"
#include "chemistry.h"

typedef enum { NEED_AIR, NEED_WATER, NEED_FOOD, NEED_WARMTH, NEED_COUNT } Need;

typedef struct {
    const char *name;
    const char *empty;      /* what to say when it has run out */
    float minutes;          /* how long a full one lasts */
    Color color;
} NeedDef;

extern const NeedDef NEEDS[NEED_COUNT];

#define NEED_LOW      0.25f   /* below this it's time to do something */
#define HUNGER_EVERY  30.0f   /* with something empty, everyone loses a heart this often (seconds) */

typedef enum { SUP_AIR, SUP_WATER, SUP_SUGAR, SUP_GARDEN, SUP_COAL, SUP_GAS, SUPPLY_COUNT } SupplyKind;

typedef struct {
    const char *name;
    const char *blurb;                 /* the chemistry, shown when it's made */
    Need need;
    float fill;                        /* how much one portion fills, 0..1 */
    int portions;                      /* one batch makes this many */
    int molecules[MOLECULE_COUNT];     /* used for a batch */
    int atoms[ELEMENT_COUNT];
    int gives[MOLECULE_COUNT];         /* what the reaction leaves behind, back into stock */
} SupplyDef;

extern const SupplyDef SUPPLIES[SUPPLY_COUNT];

#endif
