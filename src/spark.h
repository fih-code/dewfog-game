#ifndef SPARK_H
#define SPARK_H

/* How the particles look: glowing little creatures drawn the same way as the
 * players (see ghost.h), each with its own shape and colour. Drawn with shapes,
 * no sprite files. Drawing only: nothing here touches the game rules. */

#include "raylib.h"
#include "entity.h"

/* Draw one particle. `c` is its middle, `s` its size (about its radius), `look`
   where it looks, `flow` where its tail streams (length 1 is normal). `excited`
   wakes up a neutron and makes a photon flare. */
void SparkDraw(ParticleType type, Vector2 c, float s, Vector2 look, Vector2 flow, float t, bool excited, Color tint, float alpha);

float SparkSize(ParticleType type);   /* the size it has in the world */

/* Draw an enemy in the world, instead of EntityDraw. `slot` is its index; it
   remembers how the particle moved so its tail can trail. */
void SparkDrawEnemy(int slot, const Entity *e);

/* Paint the small pictures in the lab panel in the same style. Call after ParticlesLoad. */
void SparkLoadIcons(void);

#endif
