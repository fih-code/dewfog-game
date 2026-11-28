#include "fx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define MAX_SPARKS 600
#define MAX_POPUPS 24

typedef struct { Vector2 pos, vel; float life, maxLife, size; Color color; } Spark;
typedef struct { Vector2 pos; float life; Color color; char text[48]; } Popup;

static Spark sparks[MAX_SPARKS];
static Popup popups[MAX_POPUPS];

static float Rnd(void) { return (float)rand() / (float)RAND_MAX; }

void FxBurst(Vector2 pos, Color color, int count, float speed)
{
    for (int i = 0, n = 0; i < MAX_SPARKS && n < count; i++) {
        if (sparks[i].life > 0) continue;
        float ang = Rnd() * 6.2832f, sp = speed * (0.35f + 0.65f * Rnd());
        float life = 0.35f + 0.45f * Rnd();
        sparks[i] = (Spark){ pos, { cosf(ang) * sp, sinf(ang) * sp }, life, life, 1.5f + 2.5f * Rnd(),
                             (n % 4 == 0) ? WHITE : color };
        n++;
    }
}

void FxPopup(Vector2 pos, Color color, const char *text)
{
    int slot = 0;
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (popups[i].life <= 0) { slot = i; break; }
        if (popups[i].life < popups[slot].life) slot = i;   /* else reuse the oldest */
    }
    popups[slot] = (Popup){ { pos.x, pos.y - 24 }, 1.3f, color, { 0 } };
    snprintf(popups[slot].text, sizeof popups[slot].text, "%s", text);
}

/* Expanding rings, for observing. */
#define MAX_WAVES 8
typedef struct { Vector2 pos; float life, radius; Color color; } Ring;
static Ring waves[MAX_WAVES];
#define WAVE_TIME 0.7f

void FxWave(Vector2 pos, Color color, float radius)
{
    for (int i = 0; i < MAX_WAVES; i++) {
        if (waves[i].life > 0) continue;
        waves[i] = (Ring){ pos, WAVE_TIME, radius, color };
        return;
    }
}

static void WavesUpdate(float dt)
{
    for (int i = 0; i < MAX_WAVES; i++) if (waves[i].life > 0) waves[i].life -= dt;
}

static void WavesDraw(void)
{
    for (int i = 0; i < MAX_WAVES; i++) {
        const Ring *w = &waves[i];
        if (w->life <= 0) continue;
        float k = 1.0f - w->life / WAVE_TIME;           /* 0 -> 1 */
        float r = w->radius * (1.0f - powf(1.0f - k, 3));  /* fast, then easing out */
        float a = 1.0f - k;
        DrawCircleV(w->pos, r, ColorAlpha(w->color, 0.10f * a));
        DrawRing(w->pos, r - 4, r, 0, 360, 64, ColorAlpha(w->color, 0.9f * a));
        DrawRing(w->pos, r * 0.7f - 2, r * 0.7f, 0, 360, 64, ColorAlpha(WHITE, 0.4f * a));
    }
}

void FxUpdate(float dt)
{
    WavesUpdate(dt);
    float drag = powf(0.05f, dt);
    for (int i = 0; i < MAX_SPARKS; i++) {
        Spark *s = &sparks[i];
        if (s->life <= 0) continue;
        s->life -= dt;
        s->pos.x += s->vel.x * dt;
        s->pos.y += s->vel.y * dt;
        s->vel.x *= drag;
        s->vel.y *= drag;
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (popups[i].life <= 0) continue;
        popups[i].life -= dt;
        popups[i].pos.y -= 34 * dt;
    }
}

void FxDraw(void)
{
    WavesDraw();
    for (int i = 0; i < MAX_SPARKS; i++) {
        const Spark *s = &sparks[i];
        if (s->life <= 0) continue;
        float k = s->life / s->maxLife;
        DrawCircleV(s->pos, s->size * (0.4f + 0.6f * k), ColorAlpha(s->color, k));
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        const Popup *p = &popups[i];
        if (p->life <= 0) continue;
        float a = p->life > 0.4f ? 1.0f : p->life / 0.4f;
        int w = MeasureText(p->text, 20);
        DrawText(p->text, (int)p->pos.x - w / 2 + 1, (int)p->pos.y + 2, 20, ColorAlpha(BLACK, 0.8f * a));
        DrawText(p->text, (int)p->pos.x - w / 2, (int)p->pos.y, 20, ColorAlpha(ColorBrightness(p->color, 0.35f), a));
    }
}

void FxClear(void)
{
    for (int i = 0; i < MAX_SPARKS; i++) sparks[i].life = 0;
    for (int i = 0; i < MAX_POPUPS; i++) popups[i].life = 0;
    for (int i = 0; i < MAX_WAVES; i++) waves[i].life = 0;
}
