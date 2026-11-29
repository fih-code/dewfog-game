#ifndef GHOST_H
#define GHOST_H

/* How the player characters look: glowing little ghosts with big dark eyes, a
 * small smile, stubby arms and a wispy tail that streams out behind them.
 * Each character has its own colour and something to wear (a helmet, a chef's
 * hat...). Drawn with shapes, no sprite files. Drawing only: nothing here
 * touches the game rules. */

#include "raylib.h"
#include "entity.h"

/* Draw one ghost. `c` is the middle of its head, `size` the head's radius.
   `look` is where the eyes look (any length up to 1), `flow` points where the
   tail streams (its length stretches the tail; length 1 is normal). `alpha` fades
   the whole ghost. */
void GhostDraw(int character, Vector2 c, float size, Vector2 look, Vector2 flow, float t, Color tint, float alpha);

/* Draw a player in the world, where EntityDraw used to draw its sprite. `slot` is
   the player's index; it remembers how the player moved so the tail can trail. */
void GhostDrawPlayer(int slot, const Entity *e);

#endif
