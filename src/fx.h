#ifndef FX_H
#define FX_H

#include "raylib.h"

/* Little sparkles and floating "+1 Proton" bubbles, drawn in world space. */
void FxBurst(Vector2 pos, Color color, int count, float speed);
void FxPopup(Vector2 pos, Color color, const char *text);
void FxWave(Vector2 pos, Color color, float radius);   /* a ring that sweeps out to `radius` */
void FxUpdate(float dt);
void FxDraw(void);
void FxClear(void);

#endif
