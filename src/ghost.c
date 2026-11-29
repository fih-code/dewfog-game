#include "ghost.h"
#include "characters.h"
#include "raymath.h"
#include <math.h>

typedef struct {
    Color body;     /* the ghost itself */
    Color glow;     /* the light around it */
    Color deep;     /* its outline and shading */
} GhostLook;

/* Same order as CHARACTERS: Kael, Sola, Ironleaf, Pip, Marigold, Tumble. */
static const GhostLook LOOKS[CHARACTER_COUNT] = {
    { { 160, 228, 255, 255 }, {  70, 185, 255, 255 }, {  70, 150, 225, 255 } },   /* Kael: icy blue */
    { { 255, 236, 150, 255 }, { 255, 196,  70, 255 }, { 220, 160,  50, 255 } },   /* Sola: sunny yellow */
    { { 175, 245, 205, 255 }, {  80, 225, 145, 255 }, {  60, 175, 120, 255 } },   /* Ironleaf: mint */
    { { 210, 190, 255, 255 }, { 150, 120, 255, 255 }, { 120,  95, 215, 255 } },   /* Pip: lavender */
    { { 255, 205, 175, 255 }, { 255, 140, 100, 255 }, { 220, 115,  85, 255 } },   /* Marigold: peach */
    { { 228, 236, 248, 255 }, { 185, 205, 255, 255 }, { 145, 160, 200, 255 } },   /* Tumble: silver */
};

enum { KAEL, SOLA, IRONLEAF, PIP, MARIGOLD, TUMBLE };

static const Color EYE   = { 22, 26, 44, 255 };
static const Color BLUSH = { 255, 130, 170, 255 };

static Color Mix(Color a, Color b, float k)
{
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * k), (unsigned char)(a.g + (b.g - a.g) * k),
                    (unsigned char)(a.b + (b.b - a.b) * k), (unsigned char)(a.a + (b.a - a.a) * k) };
}

/* Multiply by the tint and fade by alpha. */
static Color Paint(Color c, Color tint, float alpha)
{
    return (Color){ (unsigned char)(c.r * tint.r / 255), (unsigned char)(c.g * tint.g / 255),
                    (unsigned char)(c.b * tint.b / 255), (unsigned char)(c.a * tint.a / 255 * alpha) };
}

/* A point along the tail, u = 0 at the body to 1 at the tip. It waves more toward the tip. */
static Vector2 TailAt(Vector2 base, Vector2 dir, Vector2 side, float len, float u, float t, float phase, float wave)
{
    float sway = sinf(t * 5.0f - u * 6.0f + phase) * wave * u;
    return Vector2Add(base, Vector2Add(Vector2Scale(dir, len * u), Vector2Scale(side, sway)));
}

/* A thin streaming strand, like the wisps behind a ghost. */
static void Wisp(Vector2 base, Vector2 dir, Vector2 side, float len, float width, float t, float phase,
                 float wave, Color col)
{
    const int N = 14;
    Vector2 prev = TailAt(base, dir, side, len, 0, t, phase, wave);
    for (int i = 1; i <= N; i++) {
        float u = (float)i / N;
        Vector2 p = TailAt(base, dir, side, len, u, t, phase, wave);
        DrawLineEx(prev, p, fmaxf(1.0f, width * (1.0f - u * 0.8f)), ColorAlpha(col, (col.a / 255.0f) * (1.0f - u)));
        prev = p;
    }
}

static void Arm(Vector2 c, float s, float side, float lift, Color fill, Color edge)
{
    Vector2 a = { c.x + side * s * 0.92f, c.y + s * 0.32f - lift };
    Vector2 b = { c.x + side * s * 1.12f, c.y + s * 0.22f - lift * 1.6f };
    DrawCircleV(a, s * 0.24f + 1, edge);
    DrawCircleV(b, s * 0.17f + 1, edge);
    DrawCircleV(a, s * 0.24f, fill);
    DrawCircleV(b, s * 0.17f, fill);
}

static void Eye(Vector2 p, float s, bool sleepy, bool lashes, float side, bool blink, Color lid, Color tint, float alpha)
{
    Color dark = Paint(EYE, tint, alpha);
    if (blink) {
        DrawLineEx((Vector2){ p.x - s * 0.17f, p.y }, (Vector2){ p.x + s * 0.17f, p.y }, fmaxf(1.5f, s * 0.07f), dark);
        return;
    }
    DrawEllipse((int)roundf(p.x), (int)roundf(p.y), s * 0.19f, s * 0.24f, dark);
    DrawCircleV((Vector2){ p.x - s * 0.06f, p.y - s * 0.09f }, s * 0.075f, Paint(WHITE, tint, alpha));
    DrawCircleV((Vector2){ p.x + s * 0.06f, p.y + s * 0.08f }, s * 0.035f, Paint(WHITE, tint, alpha * 0.8f));
    if (sleepy)   /* a heavy lid over the top half */
        DrawRectangleV((Vector2){ p.x - s * 0.22f, p.y - s * 0.27f }, (Vector2){ s * 0.44f, s * 0.2f }, lid);
    if (lashes) {   /* two little flicks at the outer corner */
        Vector2 o = { p.x + side * s * 0.16f, p.y - s * 0.17f };
        DrawLineEx(o, (Vector2){ o.x + side * s * 0.13f, o.y - s * 0.07f }, fmaxf(1.2f, s * 0.05f), dark);
        DrawLineEx((Vector2){ o.x - side * s * 0.05f, o.y - s * 0.05f },
                   (Vector2){ o.x + side * s * 0.03f, o.y - s * 0.16f }, fmaxf(1.2f, s * 0.05f), dark);
    }
}

void GhostDraw(int character, Vector2 c, float s, Vector2 look, Vector2 flow, float t, Color tint, float alpha)
{
    if (character < 0 || character >= CHARACTER_COUNT) character = 0;
    const GhostLook *L = &LOOKS[character];
    Color body  = Paint(L->body, tint, alpha);
    Color glow  = Paint(L->glow, tint, alpha);
    Color deep  = Paint(L->deep, tint, alpha);
    Color light = Paint(Mix(L->body, WHITE, 0.65f), tint, alpha);
    float facing = look.x < -0.05f ? -1.0f : 1.0f;

    float stretch = Vector2Length(flow);
    Vector2 dir = stretch > 0.001f ? Vector2Scale(flow, 1.0f / stretch) : (Vector2){ 0, 1 };
    Vector2 side = { -dir.y, dir.x };
    float len = s * 2.3f * fminf(stretch, 1.6f);
    Vector2 base = Vector2Add(c, Vector2Add((Vector2){ 0, s * 0.35f }, Vector2Scale(dir, s * 0.25f)));

    /* the glow: soft light added on top of whatever is behind */
    BeginBlendMode(BLEND_ADDITIVE);
    DrawCircleGradient((int)roundf(c.x), (int)roundf(c.y), s * 2.4f, ColorAlpha(glow, 0.32f * alpha), ColorAlpha(glow, 0));
    Vector2 mid = TailAt(base, dir, side, len, 0.5f, t, 0, s * 0.3f);
    DrawCircleGradient((int)roundf(mid.x), (int)roundf(mid.y), s * 1.4f, ColorAlpha(glow, 0.18f * alpha), ColorAlpha(glow, 0));
    /* thin glowing wisps trailing past the tail */
    Wisp(Vector2Add(base, Vector2Scale(side, s * 0.35f)), dir, side, len * 1.35f, s * 0.16f, t, 1.3f, s * 0.45f, ColorAlpha(light, 0.9f * alpha));
    Wisp(Vector2Add(base, Vector2Scale(side, -s * 0.3f)), dir, side, len * 1.2f, s * 0.13f, t, 2.6f, s * 0.4f, ColorAlpha(light, 0.8f * alpha));
    BeginBlendMode(BLEND_ALPHA);

    /* the back arm sits behind the body */
    float wave = sinf(t * 6.0f) * s * 0.08f;
    Arm(c, s, -facing, -wave, body, deep);

    /* the tail: a row of shrinking puffs, solid near the body and fading out */
    const int N = 16;
    for (int pass = 0; pass < 2; pass++) {   /* outline first, then the fill on top */
        for (int i = N; i >= 0; i--) {
            float u = (float)i / N;
            Vector2 p = TailAt(base, dir, side, len, u, t, 0, s * 0.3f);
            float r = s * 0.82f * powf(1.0f - u, 1.1f) + s * 0.05f;
            float fade = u < 0.55f ? 1.0f : 1.0f - (u - 0.55f) / 0.45f * 0.85f;
            if (pass == 0) DrawCircleV(p, r + 1.2f, ColorAlpha(deep, fade * 0.7f * alpha));
            else DrawCircleV(p, r, ColorAlpha(Mix(body, light, u * 0.6f), fade * alpha));
        }
    }

    /* the head: an outline, the body, and a lighter middle like it glows from inside */
    DrawCircleV(c, s + 1.4f, deep);
    DrawCircleV(c, s, body);
    DrawCircleGradient((int)roundf(c.x), (int)roundf(c.y - s * 0.1f), s * 0.85f, ColorAlpha(light, 0.75f * alpha), ColorAlpha(body, 0));
    DrawCircleV((Vector2){ c.x - facing * s * 0.42f, c.y - s * 0.5f }, s * 0.16f, ColorAlpha(WHITE, 0.55f * alpha));

    /* the face turns toward where it looks */
    Vector2 f = { c.x + look.x * s * 0.2f, c.y + look.y * s * 0.12f - s * 0.04f };
    bool blink = fmodf(t + character * 0.7f, 4.2f) < 0.13f;
    bool sleepy = character == TUMBLE;
    bool lashes = character == SOLA || character == MARIGOLD;
    Vector2 le = { f.x - s * 0.36f, f.y }, re = { f.x + s * 0.36f, f.y };
    Eye(le, s, sleepy, lashes, -1, blink, body, tint, alpha);
    Eye(re, s, sleepy, lashes, 1, blink, body, tint, alpha);
    DrawCircleV((Vector2){ f.x - s * 0.58f, f.y + s * 0.26f }, s * 0.12f, ColorAlpha(Paint(BLUSH, tint, alpha), 0.35f * alpha));
    DrawCircleV((Vector2){ f.x + s * 0.58f, f.y + s * 0.26f }, s * 0.12f, ColorAlpha(Paint(BLUSH, tint, alpha), 0.35f * alpha));
    Color ink = Paint(EYE, tint, alpha);
    float line = fmaxf(1.3f, s * 0.055f);
    if (character == TUMBLE) {
        /* bushy eyebrows and a curly moustache */
        Color fluff = Paint((Color){ 250, 250, 255, 255 }, tint, alpha);
        for (int k = -1; k <= 1; k += 2) {
            Vector2 b = { f.x + k * s * 0.36f, f.y - s * 0.34f };
            DrawEllipse((int)roundf(b.x), (int)roundf(b.y), s * 0.2f, s * 0.08f, deep);
            DrawEllipse((int)roundf(b.x), (int)roundf(b.y - 1), s * 0.18f, s * 0.07f, fluff);
            Vector2 m = { f.x + k * s * 0.13f, f.y + s * 0.3f };
            DrawCircleV(m, s * 0.13f + 1, deep);
            DrawCircleV(m, s * 0.13f, fluff);
        }
    } else {
        DrawRing((Vector2){ f.x, f.y + s * 0.2f }, s * 0.11f, s * 0.11f + line, 25, 155, 12, ink);
    }

    /* the front arm, waving a little */
    Arm(c, s, facing, wave, body, deep);

    /* something to wear */
    switch (character) {
    case SOLA: {   /* a red scarf whose end flaps behind */
        Color red = Paint((Color){ 235, 80, 80, 255 }, tint, alpha), redDark = Paint((Color){ 170, 45, 60, 255 }, tint, alpha);
        Rectangle band = { c.x - s * 0.82f, c.y + s * 0.5f, s * 1.64f, s * 0.26f };
        DrawRectangleRounded((Rectangle){ band.x - 1, band.y - 1, band.width + 2, band.height + 2 }, 1, 8, redDark);
        DrawRectangleRounded(band, 1, 8, red);
        Vector2 knot = { c.x - facing * s * 0.5f, c.y + s * 0.63f };
        Wisp(knot, Vector2Normalize(Vector2Add(dir, (Vector2){ -facing * 0.6f, 0 })), side, s * 0.9f, s * 0.22f, t * 1.6f, 0.5f, s * 0.25f, red);
        break;
    }
    case IRONLEAF: {   /* a shiny knight's helmet with a red plume */
        Color steel = Paint((Color){ 190, 200, 215, 255 }, tint, alpha), steelDark = Paint((Color){ 110, 120, 140, 255 }, tint, alpha);
        DrawRing(c, s * 0.5f, s * 1.1f, 192, 348, 24, steelDark);
        DrawRing(c, s * 0.54f, s * 1.05f, 194, 346, 24, steel);
        DrawRing(c, s * 0.5f, s * 0.6f, 192, 348, 24, steelDark);
        DrawCircleV((Vector2){ c.x - facing * s * 0.3f, c.y - s * 0.85f }, s * 0.08f, ColorAlpha(WHITE, 0.8f * alpha));
        Color plume = Paint((Color){ 230, 70, 90, 255 }, tint, alpha);
        for (int k = 0; k < 4; k++) {
            float a = (k / 3.0f) * 0.9f;
            Vector2 p = { c.x - facing * s * (0.1f + a * 0.6f), c.y - s * (1.15f + 0.25f * sinf(a * 3.0f)) + sinf(t * 7 + k) * s * 0.03f };
            DrawCircleV(p, s * (0.2f - k * 0.025f), plume);
        }
        break;
    }
    case PIP: {   /* a brown explorer's hat */
        Color hat = Paint((Color){ 150, 100, 60, 255 }, tint, alpha), hatDark = Paint((Color){ 95, 60, 35, 255 }, tint, alpha);
        Color band = Paint((Color){ 225, 85, 70, 255 }, tint, alpha);
        Rectangle crown = { c.x - s * 0.55f, c.y - s * 1.42f, s * 1.1f, s * 0.62f };
        DrawRectangleRounded((Rectangle){ crown.x - 1, crown.y - 1, crown.width + 2, crown.height + 2 }, 0.6f, 8, hatDark);
        DrawRectangleRounded(crown, 0.6f, 8, hat);
        DrawRectangleV((Vector2){ crown.x, crown.y + crown.height - s * 0.22f }, (Vector2){ crown.width, s * 0.15f }, band);
        DrawEllipse((int)roundf(c.x), (int)roundf(c.y - s * 0.8f), s * 1.0f + 1, s * 0.2f + 1, hatDark);
        DrawEllipse((int)roundf(c.x), (int)roundf(c.y - s * 0.8f), s * 1.0f, s * 0.2f, hat);
        break;
    }
    case MARIGOLD: {   /* a puffy chef's hat */
        Color hat = Paint((Color){ 252, 252, 255, 255 }, tint, alpha), edge = Paint((Color){ 190, 195, 210, 255 }, tint, alpha);
        Vector2 puffs[3] = { { c.x - s * 0.36f, c.y - s * 1.2f }, { c.x, c.y - s * 1.38f }, { c.x + s * 0.36f, c.y - s * 1.2f } };
        float pr[3] = { s * 0.36f, s * 0.44f, s * 0.36f };
        for (int k = 0; k < 3; k++) DrawCircleV(puffs[k], pr[k] + 1.2f, edge);
        Rectangle band = { c.x - s * 0.55f, c.y - s * 1.05f, s * 1.1f, s * 0.34f };
        DrawRectangleRounded((Rectangle){ band.x - 1, band.y - 1, band.width + 2, band.height + 2 }, 0.4f, 6, edge);
        for (int k = 0; k < 3; k++) DrawCircleV(puffs[k], pr[k], hat);
        DrawRectangleRounded(band, 0.4f, 6, hat);
        break;
    }
    default: break;   /* Kael and Tumble wear nothing */
    }
}

/* ---- players in the world ---- */

#define SLOTS 8
static Vector2 lastPos[SLOTS], tailDir[SLOTS];
static bool seen[SLOTS];

void GhostDrawPlayer(int slot, const Entity *e)
{
    if (!e->alive) return;
    if (slot < 0 || slot >= SLOTS) slot = 0;
    float t = (float)GetTime();
    float dt = GetFrameTime();
    float side = e->facing.x < -0.1f ? -1.0f : 1.0f;

    /* the tail streams away from the way the ghost moves, and droops behind when still */
    Vector2 rest = { -side * 0.75f, 0.65f };
    if (!seen[slot]) { lastPos[slot] = e->pos; tailDir[slot] = rest; seen[slot] = true; }
    Vector2 moved = Vector2Subtract(e->pos, lastPos[slot]);
    lastPos[slot] = e->pos;
    Vector2 want = rest;
    float dist = Vector2Length(moved);
    if (dist > 0.3f && dist < 60.0f) {   /* a big jump is a respawn, not movement */
        want = Vector2Add(Vector2Scale(moved, -1.0f / dist), (Vector2){ 0, 0.35f });
        want = Vector2Scale(Vector2Normalize(want), 1.25f);
    }
    float k = fminf(1.0f, dt * 7.0f);
    tailDir[slot] = Vector2Lerp(tailDir[slot], want, k);

    /* ghosts float: a gentle hover, with the shadow on the ground below */
    float hover = sinf(t * 3.0f + slot * 1.7f) * 2.5f;
    Vector2 head = { e->pos.x, e->pos.y - 9 + hover };
    DrawEllipse((int)e->pos.x, (int)(e->pos.y + e->radius * 0.8f), e->radius * (0.9f - hover * 0.03f),
                e->radius * 0.35f, (Color){ 0, 0, 0, 55 });

    bool flash = e->hurtTimer > 0 && fmodf(e->hurtTimer, 0.12f) < 0.06f;
    if (flash) return;
    Color tint = e->slowTimer > 0 ? (Color){ 255, 170, 215, 255 } : WHITE;   /* gluon goo */
    GhostDraw(e->character, head, 15,e->facing, tailDir[slot], t + slot * 0.9f, tint, 1.0f);
}
