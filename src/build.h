#ifndef BUILD_H
#define BUILD_H

/* Building with what you've made. Molecules are turned into blocks (one molecule
 * makes several), and blocks are placed one by one on the ground. Particles can't
 * get through a block, but players and slime can, so a ring of blocks is a shelter
 * you can walk in and out of. Neutrinos pass through everything, as real ones do. */

#include "raylib.h"
#include "chemistry.h"

/* Molecule indices, in the order of MOLECULES[] */
enum { MOL_WATER, MOL_METHANE, MOL_AMMONIA, MOL_OXYGEN, MOL_CO2 };

typedef enum { BLOCK_ICE, BLOCK_STONE, BLOCK_HEDGE, BLOCK_KINDS } BlockKind;

#define MAX_BLOCKS 400   /* standing blocks in one world */

typedef struct {
    const char *name;
    const char *blurb;                 /* the chemistry, shown the first time */
    int recipe[MOLECULE_COUNT];        /* molecules used to make a batch */
    int yield;                         /* blocks in a batch */
    Color color, dark;
} BlockDef;

extern const BlockDef BLOCKS[BLOCK_KINDS];

#endif
