#ifndef SPACE_H
#define SPACE_H

/* The deep-space backdrop behind the asteroid: a soft gradient, drifting nebula
 * clouds, three layers of stars, a far-off ringed planet and the odd shooting star.
 * Each layer moves at its own speed as the camera moves (parallax), so space feels
 * deep. Drawing only: nothing here touches the game rules. */

#include "raylib.h"

void SpaceLoad(unsigned seed);   /* after InitWindow: builds the nebula textures */
void SpaceUnload(void);

/* Draw in screen space, before BeginMode2D. `view` is the point the camera looks at. */
void SpaceDraw(Vector2 view, float zoom, int sw, int sh);

#endif
