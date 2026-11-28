#ifndef PARTICLES_H
#define PARTICLES_H

#include "raylib.h"

/* Enemy types. Order matches PARTICLES[] and the sprites from particles.py. */
typedef enum {
    P_PROTON, P_NEUTRON, P_ELECTRON, P_GLUON, P_QUARK, P_PHOTON, P_NEUTRINO,
    PARTICLE_COUNT
} ParticleType;

typedef struct {
    const char *name;
    const char *blurb;   /* shown when first discovered */
    Color color;         /* signature colour, used for UI */
    int   hp;
    float speed;
    float aggro;         /* distance at which it notices the player */
    float radius;        /* hitbox */
    float anchorX;       /* sprite column the hitbox centres on */
} ParticleDef;

extern const ParticleDef PARTICLES[PARTICLE_COUNT];

void      ParticlesLoad(void);   /* call after InitWindow */
void      ParticlesUnload(void);
Texture2D ParticleTexture(ParticleType type);

#endif
