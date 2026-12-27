#ifndef PARTICLES_H
#define PARTICLES_H

#include "raylib.h"
#include <stdbool.h>

/* Enemy types. Order matches PARTICLES[] and the sprites from particles.py. */
typedef enum {
    P_PROTON, P_NEUTRON, P_ELECTRON, P_GLUON, P_UP, P_PHOTON, P_NEUTRINO /* electron neutrino */,
    P_DOWN, P_STRANGE, P_CHARM, P_BOTTOM, P_TOP,      /* the other quarks */
    P_MUON, P_TAU, P_NU_MU, P_NU_TAU,                 /* the electron's and neutrino's heavier relatives */
    P_W, P_Z, P_HIGGS,
    PARTICLE_COUNT                                    /* the 17 of the Standard Model, plus proton and neutron */
} ParticleType;

static inline bool IsNeutrino(ParticleType t)   { return t == P_NEUTRINO || t == P_NU_MU || t == P_NU_TAU; }
static inline bool IsHeavyQuark(ParticleType t) { return t >= P_STRANGE && t <= P_TOP; }
static inline bool IsQuark(ParticleType t)      { return t == P_UP || t == P_DOWN || IsHeavyQuark(t); }

/* What an unstable particle turns into, or -1 if it lasts. Each heavy quark becomes the
   next lighter one, and the heavy electrons end up as an ordinary electron. */
int ParticleDecay(ParticleType t);
/* How many steps until it is something that lasts (0 = it already is). */
int ParticleDecaySteps(ParticleType t);

typedef struct {
    const char *name;
    const char *blurb;   /* shown when first discovered */
    Color color;         /* signature colour, used for UI */
    int   hp;
    float speed;
    float aggro;         /* distance at which it notices the player */
    float radius;        /* hitbox */
    float anchorX;       /* sprite column the hitbox centres on */
    float life;          /* seconds before it decays (or a neutrino changes kind); 0 = it lasts */
} ParticleDef;

extern const ParticleDef PARTICLES[PARTICLE_COUNT];

void      ParticlesLoad(void);   /* call after InitWindow */
void      ParticlesUnload(void);
Texture2D ParticleTexture(ParticleType type);

#endif
