#ifndef GROUND_H
#define GROUND_H

/* How the terrain looks: the asteroid's ground with its rounded coast, cliffs and
 * glowing gas, crystals, boulders and craters, beacons, and the blocks players
 * build. Drawing only: where things are and what is solid is up to world.c, and
 * nothing here touches the game rules. */

#include "raylib.h"
#include "world.h"

void GroundLoad(void);     /* call after InitWindow */
void GroundUnload(void);

/* Get the ground this camera sees ready. Call every frame before drawing starts
   (not inside BeginMode2D): it paints into pictures of its own. */
void GroundPrepare(const World *w, Camera2D cam, int screenW, int screenH);

/* Is any open space in view? If not, the ground hides the whole backdrop and it needn't be drawn. */
bool GroundShowsSpace(const World *w, Camera2D cam, int screenW, int screenH);

/* Draw the terrain, instead of WorldDraw. Call inside BeginMode2D. */
void GroundDraw(const World *w, Camera2D cam, int screenW, int screenH);

/* One built block with its corner at (x, y). `h` is any number that picks its variation. */
void GroundDrawBlock(int kind, float x, float y, unsigned h, float alpha);

#endif
