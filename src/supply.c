#include "supply.h"
#include "build.h"   /* MOL_ names */

const NeedDef NEEDS[NEED_COUNT] = {
    [NEED_AIR]    = { "Air",    "No air left!",    24, { 159, 232, 219, 255 } },
    [NEED_WATER]  = { "Water",  "So thirsty!",     28, {  90, 170, 255, 255 } },
    [NEED_FOOD]   = { "Food",   "So hungry!",      45, { 130, 210,  90, 255 } },
    [NEED_WARMTH] = { "Warmth", "Freezing cold!",  36, { 255, 150,  70, 255 } },
};

const SupplyDef SUPPLIES[SUPPLY_COUNT] = {
    [SUP_AIR]    = { "Air tank", "Oxygen to breathe! Every breath you take uses some.",
                     NEED_AIR, 1.0f, 2, { [MOL_OXYGEN] = 1 }, { 0 }, { 0 } },
    [SUP_WATER]  = { "Water bottle", "Fresh water! More than half of your body is water.",
                     NEED_WATER, 1.0f, 2, { [MOL_WATER] = 1 }, { 0 }, { 0 } },
    /* CO2 + H2O -> CH2O (sugar) + O2 */
    [SUP_SUGAR]  = { "Sugar plant", "Plants turn carbon dioxide, water and light into sugar, and give back oxygen!",
                     NEED_FOOD, 0.5f, 2, { [MOL_CO2] = 1, [MOL_WATER] = 1 }, { 0 }, { [MOL_OXYGEN] = 1 } },
    [SUP_GARDEN] = { "Vegetable garden", "Ammonia feeds the soil, so the same plants grow much more food!",
                     NEED_FOOD, 1.0f, 3, { [MOL_CO2] = 1, [MOL_WATER] = 1, [MOL_AMMONIA] = 1 }, { 0 }, { [MOL_OXYGEN] = 1 } },
    /* C + O2 -> CO2 */
    [SUP_COAL]   = { "Charcoal fire", "Carbon burns with oxygen. That makes heat, and carbon dioxide!",
                     NEED_WARMTH, 0.5f, 2, { [MOL_OXYGEN] = 1 }, { [E_C] = 1 }, { [MOL_CO2] = 1 } },
    /* CH4 + 2 O2 -> CO2 + 2 H2O */
    [SUP_GAS]    = { "Gas heater", "Methane burns with oxygen. That makes lots of heat, carbon dioxide and water!",
                     NEED_WARMTH, 1.0f, 3, { [MOL_METHANE] = 1, [MOL_OXYGEN] = 2 }, { 0 }, { [MOL_CO2] = 1, [MOL_WATER] = 2 } },
};
