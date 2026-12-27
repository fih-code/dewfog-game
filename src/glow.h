#ifndef GLOW_H
#define GLOW_H

/* The brush strokes shared by everyone who glows: the players (ghost.c) and the
 * particles (spark.c). Big dark eyes, stubby arms, streaming wisps and soft
 * light, so they all look like they belong to the same world. Drawing only:
 * nothing here touches the game rules. */

#include "raylib.h"

extern const Color GLOW_EYE, GLOW_BLUSH;

Color   GlowMix(Color a, Color b, float k);
Color   GlowPaint(Color c, Color tint, float alpha);   /* multiply by the tint and fade */

/* A point along a tail, u = 0 at the body to 1 at the tip. */
Vector2 GlowTailAt(Vector2 base, Vector2 dir, Vector2 side, float len, float u, float t, float phase, float wave);
void    GlowWisp(Vector2 base, Vector2 dir, Vector2 side, float len, float width, float t, float phase, float wave, Color col);
void    GlowArm(Vector2 c, float s, float side, float lift, Color fill, Color edge);
void    GlowEye(Vector2 p, float s, bool sleepy, bool lashes, float side, bool blink, Color lid, Color tint, float alpha);

/* Filled shapes that fade from `inner` in the middle to `outer` at the edge.
   Points go clockwise on screen, and all must be visible from `mid`. */
void    GlowFan(Vector2 mid, const Vector2 *pts, int n, Color inner, Color outer);
void    GlowOval(Vector2 c, float rx, float ry, Color inner, Color outer);

/* Whatever `draw` paints around (0, 0), as a smooth picture with a see-through
   background. Needs a window (it may be hidden). */
Image   GlowImage(int w, int h, float zoom, void (*draw)(void *), void *arg);

#endif
