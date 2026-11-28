#ifndef SLIME_H
#define SLIME_H

/* Slime colours. Each one is good at different particles, which teaches a little
 * about charge: opposite charges pull together, the same charges push apart.
 * Players fill their slime fetcher at slime pools; the colour of the pool is the
 * colour they get. */

#include "raylib.h"
#include "particles.h"

typedef enum { SLIME_GREEN, SLIME_PLUS, SLIME_MINUS, SLIME_STICKY, SLIME_COUNT } SlimeKind;

#define SLIME_TANK   30      /* globs in a full slime fetcher */
#define SLIME_STRONG 3       /* power multiplier on the particles a colour is good at */

typedef struct {
    const char *name;
    const char *blurb;   /* shown the first time someone fills up with it */
    Color color, dark;
} SlimeDef;

extern const SlimeDef SLIMES[SLIME_COUNT];

int ParticleCharge(ParticleType t);   /* +1, -1 or 0 */

typedef enum { SLIME_REPELLED, SLIME_NORMAL, SLIME_GOOD } SlimeEffect;
SlimeEffect SlimeEffectOn(SlimeKind k, ParticleType t);

#endif
