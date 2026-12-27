#include "spark.h"
#include "glow.h"
#include "raymath.h"
#include <math.h>
#include <stdlib.h>

typedef struct {
    Color body;     /* the particle itself */
    Color glow;     /* the light around it */
    Color deep;     /* its outline */
    float size;     /* in the world */
    int like;       /* Like: whose shape it has */
} SparkLook;

/* Which creature it is built like. Relatives look alike: a muon is a bigger electron. */
typedef enum { LIKE_PROTON, LIKE_NEUTRON, LIKE_ELECTRON, LIKE_GLUON, LIKE_QUARK, LIKE_PHOTON, LIKE_NEUTRINO, LIKE_BOSON } Like;

static const SparkLook LOOKS[PARTICLE_COUNT] = {
    [P_PROTON]   = { { 255, 112, 104, 255 }, { 255,  70,  70, 255 }, { 176,  38,  58, 255 }, 13.5f, LIKE_PROTON },
    [P_NEUTRON]  = { { 122, 208, 108, 255 }, {  90, 215,  90, 255 }, {  44, 122,  62, 255 }, 13.0f, LIKE_NEUTRON },
    [P_ELECTRON] = { {  98, 170, 255, 255 }, {  50, 130, 255, 255 }, {  32,  80, 190, 255 },  9.5f, LIKE_ELECTRON },
    [P_GLUON]    = { { 255, 132, 200, 255 }, { 255,  70, 175, 255 }, { 172,  46, 128, 255 }, 12.5f, LIKE_GLUON },
    [P_UP]       = { { 255, 166,  72, 255 }, { 255, 135,  30, 255 }, { 186,  86,  24, 255 }, 13.0f, LIKE_QUARK },
    [P_PHOTON]   = { { 255, 226,  84, 255 }, { 255, 215,  70, 255 }, { 212, 148,  24, 255 }, 13.0f, LIKE_PHOTON },
    [P_NEUTRINO] = { { 112, 232, 230, 255 }, {  70, 220, 225, 255 }, {  34, 146, 168, 255 }, 12.0f, LIKE_NEUTRINO },
    [P_DOWN]     = { {  92, 214, 180, 255 }, {  40, 200, 160, 255 }, {  22, 124, 108, 255 }, 13.0f, LIKE_QUARK },
    [P_STRANGE]  = { { 200, 224,  92, 255 }, { 180, 220,  50, 255 }, { 112, 134,  30, 255 }, 13.5f, LIKE_QUARK },
    [P_CHARM]    = { { 255, 146, 168, 255 }, { 255, 100, 140, 255 }, { 186,  52,  92, 255 }, 14.0f, LIKE_QUARK },
    [P_BOTTOM]   = { { 142, 146, 250, 255 }, { 110, 110, 255, 255 }, {  66,  62, 172, 255 }, 16.0f, LIKE_QUARK },
    [P_TOP]      = { { 255, 214, 122, 255 }, { 255, 190,  70, 255 }, { 176, 112,  30, 255 }, 18.5f, LIKE_QUARK },
    [P_MUON]     = { { 134, 130, 255, 255 }, { 100,  90, 255, 255 }, {  60,  50, 176, 255 }, 12.0f, LIKE_ELECTRON },
    [P_TAU]      = { { 194, 124, 250, 255 }, { 165,  80, 255, 255 }, {  96,  44, 164, 255 }, 14.5f, LIKE_ELECTRON },
    [P_NU_MU]    = { { 152, 180, 255, 255 }, { 110, 150, 255, 255 }, {  62,  86, 178, 255 }, 12.0f, LIKE_NEUTRINO },
    [P_NU_TAU]   = { { 216, 172, 255, 255 }, { 190, 130, 255, 255 }, { 124,  74, 178, 255 }, 12.0f, LIKE_NEUTRINO },
    [P_W]        = { { 255, 136, 106, 255 }, { 255,  96,  60, 255 }, { 176,  52,  36, 255 }, 16.0f, LIKE_BOSON },
    [P_Z]        = { { 138, 200, 232, 255 }, {  90, 175, 225, 255 }, {  44,  98, 142, 255 }, 16.0f, LIKE_BOSON },
    [P_HIGGS]    = { { 255, 248, 222, 255 }, { 255, 232, 170, 255 }, { 184, 146,  76, 255 }, 18.0f, LIKE_BOSON },
};

float SparkSize(ParticleType type) { return LOOKS[type].size; }

/* ---- body shapes: points around the middle, clockwise on screen, for size 1 ---- */

#define MAX_PTS 72

static int Shape(ParticleType type, float t, Vector2 *p)
{
    int n = 0, like = LOOKS[type].like;
    switch (like) {
    case LIKE_NEUTRON:   /* a soft, sturdy block */
        for (; n < 60; n++) {
            float a = n * (2 * PI / 60), c = cosf(a), s = sinf(a);
            float r = 0.92f / powf(powf(fabsf(c), 5) + powf(fabsf(s), 5), 0.2f);
            p[n] = (Vector2){ c * r, s * r };
        }
        break;
    case LIKE_GLUON: {   /* a wobbling drop of jelly, wide at the bottom */
        float wob = sinf(t * 7.0f) * 0.05f;
        for (; n < 60; n++) {
            float a = n * (2 * PI / 60), c = cosf(a), s = sinf(a);
            float low = s > 0 ? s : 0;
            float bumps = low * 0.05f * cosf(a * 10.0f + t * 2.0f);   /* a drippy hem */
            p[n] = (Vector2){ c * (1.0f + wob + low * 0.18f + bumps), s * (0.92f - wob + bumps) };
        }
        break;
    }
    case LIKE_QUARK: {   /* a triangle with very round corners */
        const float R = 0.36f;
        for (int k = 0; k < 3; k++) {
            float mid = -PI / 2 + k * (2 * PI / 3);
            Vector2 v = { cosf(mid) * 0.82f, sinf(mid) * 0.82f + 0.12f };
            for (int i = 0; i <= 12; i++) {
                float a = mid - PI / 3 + i * (2 * PI / 3 / 12);
                p[n++] = (Vector2){ v.x + cosf(a) * R, v.y + sinf(a) * R };
            }
        }
        if (type == P_DOWN || type == P_STRANGE || type == P_BOTTOM)   /* these point down (half a turn keeps the points clockwise) */
            for (int i = 0; i < n; i++) p[i] = (Vector2){ -p[i].x, -p[i].y };
        break;
    }
    case LIKE_PHOTON:    /* a plump five-pointed star */
        for (; n < 70; n++) {
            float a = -PI / 2 + n * (2 * PI / 70);
            float r = 0.74f + 0.5f * powf(0.5f + 0.5f * cosf((a + PI / 2) * 5), 1.6f);
            p[n] = (Vector2){ cosf(a) * r, sinf(a) * r };
        }
        break;
    case LIKE_NEUTRINO:  /* a floating veil: a dome on top, a rippling hem below */
        for (int i = 0; i <= 28; i++) {
            float a = PI + i * (PI / 28);
            p[n++] = (Vector2){ cosf(a) * 0.86f, sinf(a) * 0.95f };
        }
        for (int i = 0; i <= 30; i++) {
            float u = i / 30.0f, x = 0.86f + 0.1f * sinf(u * PI) - u * (1.72f + 0.2f * sinf(u * PI));
            float drop = 0.78f + 0.17f * cosf(u * 6 * PI + sinf(t * 3.0f) * 0.9f);
            p[n++] = (Vector2){ x, drop * fminf(1.0f, sinf(u * PI) * 3.0f + 0.25f) };
        }
        break;
    case LIKE_BOSON:
        for (; n < 70; n++) {
            float a = n * (2 * PI / 70), r = 1.0f;
            if (type == P_W)      r = 0.97f + 0.075f * cosf(a * 8 + t * 1.5f);    /* a cog that turns things into other things */
            else if (type == P_Z) r = 0.98f + 0.05f * cosf(a * 6 - t);
            else                  r = 1.0f + 0.03f * sinf(a * 3 + t * 2.0f);      /* Higgs: a calm, big ball */
            p[n] = (Vector2){ cosf(a) * r, sinf(a) * r };
        }
        break;
    default:          /* proton and electron: round */
        for (; n < 48; n++) {
            float a = n * (2 * PI / 48);
            p[n] = (Vector2){ cosf(a), sinf(a) };
        }
        break;
    }
    return n;
}

/* An outline, the body, and a lighter middle like it glows from inside. */
static void Body(const Vector2 *unit, int n, Vector2 c, float s, Color body, Color deep, Color light, float see, float alpha)
{
    Vector2 p[MAX_PTS], edge[MAX_PTS], in[MAX_PTS];
    for (int i = 0; i < n; i++) p[i] = (Vector2){ c.x + unit[i].x * s, c.y + unit[i].y * s };
    for (int i = 0; i < n; i++) {
        Vector2 along = Vector2Normalize(Vector2Subtract(p[(i + 1) % n], p[(i + n - 1) % n]));
        edge[i] = (Vector2){ p[i].x + along.y * 1.4f, p[i].y - along.x * 1.4f };
        in[i] = Vector2Lerp(c, p[i], 0.88f);
    }
    GlowFan(c, edge, n, ColorAlpha(deep, see * alpha), ColorAlpha(deep, alpha));
    GlowFan(c, p, n, ColorAlpha(body, see * alpha), ColorAlpha(body, see * alpha));
    GlowFan((Vector2){ c.x, c.y - s * 0.1f }, in, n, ColorAlpha(light, 0.72f * alpha), ColorAlpha(body, 0));
}

static void Smile(Vector2 p, float s, Color ink)
{
    DrawRing(p, s * 0.11f, s * 0.11f + fmaxf(1.2f, s * 0.06f), 25, 155, 12, ink);
}

/* A rounded stroke. */
static void Stroke(Vector2 a, Vector2 b, float w, Color col)
{
    DrawLineEx(a, b, w, col);
    DrawCircleV(a, w / 2, col);
    DrawCircleV(b, w / 2, col);
}

/* Eyes, rosy cheeks and a smile around `f`. */
static void Face(Vector2 f, float s, float t, Color lid, Color tint, float alpha)
{
    bool blink = fmodf(t, 4.2f) < 0.13f;
    Color blush = ColorAlpha(GlowPaint(GLOW_BLUSH, tint, 1), 0.45f * alpha);
    GlowEye((Vector2){ f.x - s * 0.36f, f.y }, s, false, false, -1, blink, lid, tint, alpha);
    GlowEye((Vector2){ f.x + s * 0.36f, f.y }, s, false, false, 1, blink, lid, tint, alpha);
    DrawCircleV((Vector2){ f.x - s * 0.6f, f.y + s * 0.26f }, s * 0.12f, blush);
    DrawCircleV((Vector2){ f.x + s * 0.6f, f.y + s * 0.26f }, s * 0.12f, blush);
    Smile((Vector2){ f.x, f.y + s * 0.18f }, s, GlowPaint(GLOW_EYE, tint, alpha));
}

void SparkDraw(ParticleType type, Vector2 c, float s, Vector2 look, Vector2 flow, float t, bool excited, Color tint, float alpha)
{
    if (type < 0 || type >= PARTICLE_COUNT) return;
    const SparkLook *L = &LOOKS[type];
    const int like = L->like;
    Color body  = GlowPaint(L->body, tint, alpha);
    Color glow  = GlowPaint(L->glow, tint, alpha);
    Color deep  = GlowPaint(L->deep, tint, alpha);
    Color light = GlowPaint(GlowMix(L->body, WHITE, 0.65f), tint, alpha);
    Color white = GlowPaint(WHITE, tint, alpha);
    Color ink   = GlowPaint(GLOW_EYE, tint, alpha);
    float facing = look.x < -0.05f ? -1.0f : 1.0f;
    float wave = sinf(t * 6.0f) * s * 0.08f;

    float stretch = Vector2Length(flow);
    Vector2 dir = stretch > 0.001f ? Vector2Scale(flow, 1.0f / stretch) : (Vector2){ 0, 1 };
    Vector2 side = { -dir.y, dir.x };
    stretch = fminf(stretch, 1.6f);

    /* the light around it, added on top of whatever is behind */
    float shine = like == LIKE_PHOTON ? (excited ? 0.6f : 0.42f) + 0.06f * sinf(t * 5.0f) : 0.32f;
    float reach = like == LIKE_PHOTON ? 2.9f : 2.3f;
    BeginBlendMode(BLEND_ADDITIVE);
    GlowOval(c, s * reach, s * reach, ColorAlpha(glow, shine * alpha), ColorAlpha(glow, 0));
    if (like == LIKE_PHOTON) {   /* slowly turning rays of light */
        for (int k = 0; k < 10; k++) {
            float a = k * (2 * PI / 10) + t * 0.5f, w = 0.09f;
            float r = s * (k % 2 ? 1.75f : 2.3f) * (excited ? 1.2f : 1.0f) * (1.0f + 0.08f * sinf(t * 4.0f + k * 2.0f));
            Vector2 ray[3] = { { c.x + cosf(a - w) * r, c.y + sinf(a - w) * r },
                               { c.x + cosf(a) * r * 1.04f, c.y + sinf(a) * r * 1.04f },
                               { c.x + cosf(a + w) * r, c.y + sinf(a + w) * r } };
            GlowFan(c, ray, 3, ColorAlpha(light, 0.5f * alpha), ColorAlpha(glow, 0));
        }
    }
    if (like == LIKE_ELECTRON) {   /* a crackling zig-zag tail */
        float len = s * 3.0f * stretch;
        for (int pass = 0; pass < 2; pass++) {
            Vector2 prev = Vector2Add(c, Vector2Scale(dir, s * 0.6f));
            for (int i = 1; i <= 7; i++) {
                float u = i / 7.0f;
                float zig = (i % 2 ? 1.0f : -1.0f) * s * 0.36f * (1.0f - u * 0.45f) * (0.8f + 0.35f * sinf(t * 17.0f + i * 2.3f));
                Vector2 p = Vector2Add(c, Vector2Add(Vector2Scale(dir, s * 0.6f + len * u), Vector2Scale(side, zig)));
                float w = s * (pass ? 0.16f : 0.42f) * (1.0f - u * 0.7f);
                Stroke(prev, p, fmaxf(1.0f, w), ColorAlpha(pass ? light : glow, (pass ? 0.95f : 0.4f) * (1.0f - u * 0.85f) * alpha));
                prev = p;
            }
        }
    }
    if (like == LIKE_NEUTRINO) {   /* thin wisps: it drifts through everything */
        for (int k = -1; k <= 1; k++)
            GlowWisp((Vector2){ c.x + k * s * 0.5f, c.y + s * 0.6f }, dir, side, s * (1.7f - 0.25f * abs(k)) * stretch, s * 0.14f,
                     t * 0.6f, k * 1.7f, s * 0.35f, ColorAlpha(light, 0.75f * alpha));
    }
    if (type == P_HIGGS) {   /* its field: rings spreading out through everything */
        for (int k = 0; k < 3; k++) {
            float u = fmodf(t * 0.35f + k / 3.0f, 1.0f), r = s * (1.1f + 1.5f * u);
            DrawRing(c, r, r + fmaxf(1.0f, s * 0.08f), 0, 360, 40, ColorAlpha(light, 0.45f * (1 - u) * alpha));
        }
    }
    if (type == P_TAU || type == P_MUON) {   /* heavier than an electron: rings of extra weight around it */
        for (int k = 0; k < (type == P_TAU ? 2 : 1); k++) {
            float tilt = t * 1.4f + k * PI / 2;
            for (int i = 0; i < 10; i++) {
                float a = tilt + i * (2 * PI / 10);
                DrawCircleV((Vector2){ c.x + cosf(a) * s * (1.45f + 0.3f * k), c.y + sinf(a) * s * (0.75f + 0.35f * k) }, s * 0.09f, ColorAlpha(light, 0.7f * alpha));
            }
        }
    }
    BeginBlendMode(BLEND_ALPHA);

    /* what sits behind the body */
    switch (like) {
    case LIKE_PROTON:
        GlowArm(c, s, -facing, -wave, body, deep);
        break;
    case LIKE_NEUTRON:   /* stubby feet and arms */
        for (int k = -1; k <= 1; k += 2) {
            Vector2 foot = { c.x + k * s * 0.45f, c.y + s * 0.95f };
            GlowOval(foot, s * 0.27f + 1.3f, s * 0.2f + 1.3f, deep, deep);
            GlowOval(foot, s * 0.27f, s * 0.2f, body, body);
            GlowArm(c, s, k, excited ? k * wave * 2 : -s * 0.1f, body, deep);
        }
        break;
    case LIKE_GLUON: {   /* a springy curl on top */
        Vector2 prev = { c.x, c.y - s * 0.75f };
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 1; i <= 22; i++) {
                float u = i / 22.0f, a = PI / 2 - u * 2.0f * PI * 1.15f, r = s * 0.33f * (1.0f - u * 0.68f);
                float sway = sinf(t * 7.0f) * s * 0.07f;
                Vector2 p = { c.x + facing * cosf(a) * r + sway, c.y - s * 1.3f + sinf(a) * r };
                if (i == 1) prev = (Vector2){ c.x, c.y - s * 0.75f };
                float w = s * 0.17f * (1.0f - u * 0.3f);
                Stroke(prev, p, pass ? w : w + 2.6f, pass ? body : deep);
                prev = p;
            }
        }
        break;
    }
    default: break;
    }

    Vector2 unit[MAX_PTS];
    int n = Shape(type, t, unit);
    if (like == LIKE_PHOTON) {   /* the star rocks a little */
        float a = sinf(t * 2.2f) * 0.12f;
        for (int i = 0; i < n; i++) unit[i] = Vector2Rotate(unit[i], a);
    }
    Body(unit, n, c, s, body, deep, light, like == LIKE_NEUTRINO ? 0.62f : 1.0f, alpha);

    if (type == P_TOP) {   /* the heaviest of all wears a crown */
        Vector2 b = { c.x, c.y - s * 1.0f };
        float bw = s * 0.36f, h = s * 0.42f;
        for (int pass = 0; pass < 2; pass++) {
            Color col = pass ? GlowPaint((Color){ 255, 240, 170, 255 }, tint, alpha) : deep;
            float ww = pass ? s * 0.12f : s * 0.12f + 2.4f;
            Vector2 z[5] = { { b.x - bw, b.y - h * 0.85f }, { b.x - bw * 0.5f, b.y - h * 0.25f }, { b.x, b.y - h },
                             { b.x + bw * 0.5f, b.y - h * 0.25f }, { b.x + bw, b.y - h * 0.85f } };
            for (int i = 0; i < 4; i++) Stroke(z[i], z[i + 1], ww, col);
            Stroke((Vector2){ b.x - bw * 0.85f, b.y }, (Vector2){ b.x + bw * 0.85f, b.y }, ww, col);
            Stroke(z[0], (Vector2){ b.x - bw * 0.85f, b.y }, ww, col);
            Stroke(z[4], (Vector2){ b.x + bw * 0.85f, b.y }, ww, col);
        }
    } else if (type == P_CHARM) {   /* a little heart floats above it */
        Vector2 h = { c.x + facing * s * 0.1f, c.y - s * (1.75f + 0.08f * sinf(t * 4)) };
        float r = s * 0.17f;
        DrawCircleV((Vector2){ h.x - r * 0.8f, h.y }, r, body);
        DrawCircleV((Vector2){ h.x + r * 0.8f, h.y }, r, body);
        DrawTriangle((Vector2){ h.x - r * 1.7f, h.y + r * 0.4f }, (Vector2){ h.x, h.y + r * 2.3f }, (Vector2){ h.x + r * 1.7f, h.y + r * 0.4f }, body);
    } else if (type == P_STRANGE) {   /* a curl that turns the wrong way */
        Vector2 prev = { c.x, c.y - s * 0.7f };
        for (int i = 1; i <= 16; i++) {
            float u = i / 16.0f, a = PI / 2 + u * 2.0f * PI * 1.1f + t * 0.6f * u, r = s * 0.3f * (1 - u * 0.6f);
            Vector2 p = { c.x + cosf(a) * r, c.y - s * 1.1f + sinf(a) * r };
            Stroke(prev, p, s * 0.11f, body);
            prev = p;
        }
    } else if (type == P_BOTTOM) {   /* so heavy it stands on two big feet */
        for (int k = -1; k <= 1; k += 2) {
            Vector2 foot = { c.x + k * s * 0.36f, c.y + s * 0.98f };
            GlowOval(foot, s * 0.3f + 1.3f, s * 0.18f + 1.3f, deep, deep);
            GlowOval(foot, s * 0.3f, s * 0.18f, body, body);
        }
    }

    /* the shine on its forehead */
    Vector2 hl = like == LIKE_QUARK  ? (Vector2){ c.x - facing * s * 0.2f, c.y - s * 0.68f }
               : like == LIKE_PHOTON ? (Vector2){ c.x - facing * s * 0.13f, c.y - s * 0.78f }
               : like == LIKE_NEUTRON ? (Vector2){ c.x - facing * s * 0.58f, c.y - s * 0.6f }
               :                    (Vector2){ c.x - facing * s * 0.48f, c.y - s * 0.54f };
    DrawCircleV(hl, s * (like == LIKE_QUARK || like == LIKE_PHOTON ? 0.1f : 0.15f), ColorAlpha(white, 0.6f * alpha));

    /* the face turns toward where it looks */
    Vector2 f = { c.x + look.x * s * 0.16f, c.y + look.y * s * 0.1f };
    switch (like) {
    case LIKE_PROTON: {   /* a glowing plus on its forehead */
        Face((Vector2){ f.x, f.y + s * 0.12f }, s, t, body, tint, alpha);
        Vector2 q = { f.x, c.y - s * 0.55f };
        float r = s * 0.2f, w = s * 0.15f;
        for (int pass = 0; pass < 2; pass++) {
            Color col = pass ? white : ColorAlpha(deep, 0.6f * alpha);
            float ww = pass ? w : w + 1.8f;
            Stroke((Vector2){ q.x - r, q.y }, (Vector2){ q.x + r, q.y }, ww, col);
            Stroke((Vector2){ q.x, q.y - r }, (Vector2){ q.x, q.y + r }, ww, col);
        }
        GlowArm(c, s, facing, wave, body, deep);
        break;
    }
    case LIKE_NEUTRON:
        if (excited) {
            Face(f, s, t, body, tint, alpha);
            break;
        }
        for (int k = -1; k <= 1; k += 2) {   /* fast asleep */
            DrawRing((Vector2){ f.x + k * s * 0.38f, f.y - s * 0.12f }, s * 0.15f, s * 0.15f + fmaxf(1.3f, s * 0.07f), 15, 165, 12, ink);
            DrawCircleV((Vector2){ f.x + k * s * 0.6f, f.y + s * 0.28f }, s * 0.12f, ColorAlpha(GLOW_BLUSH, 0.45f * alpha));
        }
        DrawCircleV((Vector2){ f.x, f.y + s * 0.32f }, s * (0.09f + 0.025f * sinf(t * 2.0f)), ink);
        for (int k = 0; k < 2; k++) {   /* z z */
            float u = fmodf(t * 0.35f + k * 0.5f, 1.0f), z = s * (0.13f + 0.12f * u);
            Vector2 o = { c.x + s * (0.85f + 0.35f * u), c.y - s * (0.95f + 0.75f * u) };
            Color zc = ColorAlpha(light, sinf(u * PI) * 0.9f * alpha);
            float w = fmaxf(1.1f, s * 0.07f);
            DrawLineEx((Vector2){ o.x - z, o.y - z }, (Vector2){ o.x + z, o.y - z }, w, zc);
            DrawLineEx((Vector2){ o.x + z, o.y - z }, (Vector2){ o.x - z, o.y + z }, w, zc);
            DrawLineEx((Vector2){ o.x - z, o.y + z }, (Vector2){ o.x + z, o.y + z }, w, zc);
        }
        break;
    case LIKE_ELECTRON: {  /* small, so its face is big; a minus on its forehead */
        Face((Vector2){ f.x, f.y + s * 0.14f }, s * 1.12f, t, body, tint, alpha);
        Vector2 a = { f.x - s * 0.22f, c.y - s * 0.56f }, b = { f.x + s * 0.22f, c.y - s * 0.56f };
        Stroke(a, b, s * 0.17f + 1.6f, ColorAlpha(deep, 0.6f * alpha));
        Stroke(a, b, s * 0.17f, white);
        break;
    }
    case LIKE_QUARK: {     /* one big curious eye */
        Vector2 e = { c.x + look.x * s * 0.06f, c.y + s * 0.08f };
        if (fmodf(t, 4.2f) < 0.13f) {
            Stroke((Vector2){ e.x - s * 0.3f, e.y }, (Vector2){ e.x + s * 0.3f, e.y }, fmaxf(1.5f, s * 0.08f), ink);
        } else {
            DrawCircleV(e, s * 0.36f + 1.2f, deep);
            DrawCircleV(e, s * 0.36f, white);
            Vector2 p = { e.x + look.x * s * 0.1f, e.y + look.y * s * 0.1f };
            DrawCircleV(p, s * 0.23f, ink);
            DrawCircleV((Vector2){ p.x - s * 0.07f, p.y - s * 0.09f }, s * 0.085f, white);
            DrawCircleV((Vector2){ p.x + s * 0.07f, p.y + s * 0.09f }, s * 0.04f, ColorAlpha(white, 0.8f * alpha));
        }
        for (int k = -1; k <= 1; k += 2)
            DrawCircleV((Vector2){ c.x + k * s * 0.56f, c.y + s * 0.52f }, s * 0.11f, ColorAlpha(GLOW_BLUSH, 0.5f * alpha));
        Smile((Vector2){ e.x, c.y + s * 0.5f }, s, ink);
        break;
    }
    case LIKE_BOSON: {   /* its letter on its forehead */
        Face((Vector2){ f.x, f.y + s * 0.16f }, s * 0.86f, t, body, tint, alpha);
        Vector2 q = { f.x, c.y - s * 0.52f };
        float r = s * 0.2f, w = s * 0.11f;
        Vector2 W[5] = { { q.x - r * 1.3f, q.y - r }, { q.x - r * 0.65f, q.y + r }, { q.x, q.y - r * 0.5f }, { q.x + r * 0.65f, q.y + r }, { q.x + r * 1.3f, q.y - r } };
        Vector2 Z[4] = { { q.x - r * 0.9f, q.y - r }, { q.x + r * 0.9f, q.y - r }, { q.x - r * 0.9f, q.y + r }, { q.x + r * 0.9f, q.y + r } };
        for (int pass = 0; pass < 2; pass++) {
            Color col = pass && type != P_HIGGS ? white : ColorAlpha(deep, pass ? alpha : 0.5f * alpha);
            float ww = pass ? w : w + 1.8f;
            if (type == P_W)      for (int i = 0; i < 4; i++) Stroke(W[i], W[i + 1], ww, col);
            else if (type == P_Z) for (int i = 0; i < 3; i++) Stroke(Z[i], Z[i + 1], ww, col);
            else {
                Stroke((Vector2){ q.x - r * 0.8f, q.y - r }, (Vector2){ q.x - r * 0.8f, q.y + r }, ww, col);
                Stroke((Vector2){ q.x + r * 0.8f, q.y - r }, (Vector2){ q.x + r * 0.8f, q.y + r }, ww, col);
                Stroke((Vector2){ q.x - r * 0.8f, q.y }, (Vector2){ q.x + r * 0.8f, q.y }, ww, col);
            }
        }
        GlowArm(c, s, facing, wave, body, deep);
        break;
    }
    case LIKE_PHOTON:
        Face((Vector2){ f.x, f.y - s * 0.02f }, s * 0.86f, t, body, tint, alpha);
        break;
    case LIKE_NEUTRINO:    /* shy: it peeks out with small eyes */
        Face((Vector2){ f.x, f.y - s * 0.12f }, s * 0.9f, t, body, tint, alpha);
        break;
    default:
        Face((Vector2){ f.x, f.y + s * 0.02f }, s, t, body, tint, alpha);
        break;
    }
}

/* ---- particles in the world ---- */

#define PHOTON_DASH 0.35f   /* as in entity.c: the last part of the cycle is the dash */
#define SLOTS 64
static Vector2 lastPos[SLOTS], tailDir[SLOTS];
static bool seen[SLOTS];

static void Shadow(const Entity *e, Vector2 at, float shrink, unsigned char a)
{
    GlowOval((Vector2){ at.x, at.y + e->radius * 0.8f }, e->radius * shrink, e->radius * 0.38f * shrink,
             (Color){ 0, 0, 0, a }, (Color){ 0, 0, 0, a });
}

/* Its middle, standing on the hitbox's feet line. */
static Vector2 Middle(const Entity *e, Vector2 at, float lift)
{
    return (Vector2){ at.x, at.y + e->radius - LOOKS[e->type].size * 0.95f - lift };
}

/* Several see-through copies in a soft cloud: the particle is in all of these
   places until something bumps into it. */
static void DrawFuzzy(const Entity *e, float t)
{
    Color glow = LOOKS[e->type].glow;
    BeginBlendMode(BLEND_ADDITIVE);
    GlowOval(e->pos, 66, 66, ColorAlpha(glow, 0.2f), ColorAlpha(glow, 0));
    BeginBlendMode(BLEND_ALPHA);
    for (int k = 0; k < GHOSTS; k++) {
        Vector2 g = EnemyGhostPos(e, k), next = EnemyGhostPos(e, (k + 1) % GHOSTS);
        for (int dot = 1; dot < 6; dot++)   /* dotted link between the possibilities */
            DrawCircleV(Vector2Lerp(g, next, dot / 6.0f), 1.5f, ColorAlpha(glow, 0.35f));
        float a = 0.42f + 0.22f * sinf(t * 4.0f + k * 2.1f);   /* each copy shimmers on its own */
        Shadow(e, g, 1.0f, 25);
        Vector2 look = { cosf(t + k) < 0 ? -0.8f : 0.8f, 0.2f };
        SparkDraw(e->type, Middle(e, g, 2.0f + sinf(t * 3.0f + k) * 2.0f), LOOKS[e->type].size, look,
                  (Vector2){ -look.x, 0.2f }, t + k * 1.3f, false, WHITE, a);
    }
}

void SparkDrawEnemy(int slot, const Entity *e)
{
    if (slot < 0 || slot >= SLOTS) slot = 0;
    if (!e->alive) { seen[slot] = false; return; }
    const ParticleDef *d = &PARTICLES[e->type];
    float t = (float)GetTime() + e->phase;
    if (e->fuzzy) { seen[slot] = false; DrawFuzzy(e, t); return; }

    /* tails stream away from the way it moves */
    float way = e->facing.x < -0.1f ? -1.0f : 1.0f;
    Vector2 rest = IsNeutrino(e->type) ? (Vector2){ -way * 0.25f, 0.9f } : (Vector2){ -way * 0.95f, 0.15f };
    if (!seen[slot]) { lastPos[slot] = e->pos; tailDir[slot] = rest; seen[slot] = true; }
    Vector2 moved = Vector2Subtract(e->pos, lastPos[slot]);
    lastPos[slot] = e->pos;
    float dist = Vector2Length(moved);
    Vector2 want = rest;
    if (dist > 0.3f && dist < 60.0f)   /* a big jump is a new particle, not movement */
        want = Vector2Add(Vector2Scale(moved, -1.0f / dist), Vector2Scale(rest, 0.3f));
    tailDir[slot] = Vector2Lerp(tailDir[slot], want, fminf(1.0f, GetFrameTime() * 7.0f));

    float lift = 0, alpha = 1;
    Color tint = WHITE;
    bool excited = e->type == P_NEUTRON && e->provoked;
    Vector2 look = e->facing;
    switch (LOOKS[e->type].like) {
    case LIKE_PROTON:
    case LIKE_GLUON:    lift = fabsf(sinf(t * 7.0f)) * 4.0f; break;   /* hop */
    case LIKE_BOSON:
    case LIKE_QUARK:    lift = fabsf(sinf(t * 9.0f)) * 2.0f; break;
    case LIKE_ELECTRON: lift = 2.0f + sinf(t * 6.0f) * 1.5f; break;
    case LIKE_NEUTRINO: lift = 4.0f + sinf(t * 2.5f) * 3.0f;           /* float, half see-through */
                     alpha = 0.8f + 0.12f * sinf(t * 3.0f); break;
    case LIKE_PHOTON:
        if (e->dashTimer <= PHOTON_DASH) excited = true;
        else if (e->dashTimer < 0.6f) lift = (float)((int)(t * 40) % 2) * 2.0f;   /* about to dash: shiver */
        else lift = 2.0f + sinf(t * 3.0f) * 1.5f;
        break;
    default: break;
    }

    float size = LOOKS[e->type].size;
    bool frozen = e->frozen > 0;
    if (frozen) {   /* observed: perfectly still, a pale "measured" glow, blinking as it wears off */
        lift = 0;
        t = e->phase + 1.0f;
        bool show = e->frozen > 1.0f || fmodf(e->frozen, 0.25f) < 0.15f;
        tint = show ? (Color){ 215, 225, 255, 255 } : WHITE;
        float a = show ? 0.8f : 0.3f, r = e->radius + 8;
        Color pale = { 240, 170, 230, 255 };
        BeginBlendMode(BLEND_ADDITIVE);
        GlowOval(e->pos, r * 1.5f, r * 1.5f, ColorAlpha(pale, 0.3f), ColorAlpha(pale, 0));
        BeginBlendMode(BLEND_ALPHA);
        for (int k = 0; k < 8; k++) {   /* a dashed ring, like a measuring frame */
            float a0 = k * 45.0f + (float)GetTime() * 34.0f;
            DrawRing(e->pos, r - 1, r + 1, a0, a0 + 26, 6, ColorAlpha(pale, a));
        }
    }
    if (e->life > 0 && e->life < 2.0f && !IsNeutrino(e->type) && !frozen)   /* about to change: it flickers */
        alpha *= 0.7f + 0.3f * sinf(e->life * 22.0f);
    if (e->hurtTimer > 0)   /* slimed! */
        tint = fmodf(e->hurtTimer, 0.12f) < 0.06f ? (Color){ 160, 255, 120, 255 } : (Color){ 200, 255, 170, 255 };

    Shadow(e, e->pos, 1.0f - lift * 0.03f, 60);
    Vector2 c = Middle(e, e->pos, lift);
    if (e->type == P_PHOTON && excited && !frozen) {   /* a streak of light while dashing */
        Vector2 back = Vector2Scale(e->dashDir, -1), across = { -back.y, back.x };
        BeginBlendMode(BLEND_ADDITIVE);
        for (int k = -1; k <= 1; k++)
            GlowWisp(Vector2Add(c, Vector2Scale(across, k * size * 0.45f)), back, across, size * (k ? 3.2f : 4.4f), size * (k ? 0.35f : 0.9f),
                     t, k * 1.4f, size * 0.12f, ColorAlpha(LOOKS[P_PHOTON].glow, 0.7f));
        BeginBlendMode(BLEND_ALPHA);
    }
    SparkDraw(e->type, c, size, look, tailDir[slot], t, excited, tint, alpha);

    if (e->partner >= 0 || e->spin != 0) {   /* spin badge above the head */
        float st = (float)GetTime() + e->phase;
        Vector2 b = { e->pos.x, e->pos.y + e->radius - 40 - lift };
        Color ring = e->spin > 0 ? (Color){ 120, 230, 255, 255 } : e->spin < 0 ? (Color){ 255, 120, 200, 255 } : (Color){ 220, 200, 255, 255 };
        BeginBlendMode(BLEND_ADDITIVE);
        GlowOval(b, 14, 14, ColorAlpha(ring, 0.35f), ColorAlpha(ring, 0));
        BeginBlendMode(BLEND_ALPHA);
        DrawCircleV(b, 7, (Color){ 7, 13, 16, 200 });
        DrawRing(b, 6.2f, 7.6f, 0, 360, 24, ring);
        if (e->spin == 0) {   /* undecided: a little arrow that keeps turning */
            float a = st * 5.0f;
            Vector2 tip = { b.x + cosf(a) * 5, b.y + sinf(a) * 5 };
            DrawLineEx((Vector2){ b.x - cosf(a) * 4, b.y - sinf(a) * 4 }, tip, 2, ring);
            DrawCircleV(tip, 2, ring);
        } else {
            float dir = (float)-e->spin;   /* up = negative y */
            DrawLineEx((Vector2){ b.x, b.y - dir * 4 }, (Vector2){ b.x, b.y + dir * 4 }, 2, ring);
            DrawTriangle((Vector2){ b.x, b.y + dir * 6 }, (Vector2){ b.x - 4 * dir, b.y + dir * 1 }, (Vector2){ b.x + 4 * dir, b.y + dir * 1 }, ring);
        }
    }

    if (e->hp < e->maxHp) {
        float w = 24, frac = (float)e->hp / e->maxHp;
        Rectangle bar = { e->pos.x - w / 2, e->pos.y + e->radius - (e->type == P_GLUON ? 42 : 36 + 1.6f * fmaxf(0, size - 13)), w, 4 };
        DrawRectangleRounded((Rectangle){ bar.x - 1, bar.y - 1, bar.width + 2, bar.height + 2 }, 1, 6, (Color){ 7, 13, 16, 200 });
        bar.width *= frac;
        if (bar.width > 0) DrawRectangleRounded(bar, 1, 6, d->color);
    }
}

/* ---- the lab panel's pictures ---- */

static void DrawIcon(void *arg)
{
    ParticleType type = *(ParticleType *)arg;
    bool tail = LOOKS[type].like == LIKE_ELECTRON;
    Vector2 c = tail ? (Vector2){ 5, 0 } : (Vector2){ 0, 0 };
    SparkDraw(type, c, fminf(SparkSize(type), tail ? 9.5f : 13.5f), (Vector2){ 0.2f, 0.2f }, (Vector2){ -0.6f, 0 }, 1.0f, false, WHITE, 1.0f);
}

void SparkLoadIcons(void)
{
    for (int k = 0; k < PARTICLE_COUNT; k++) {
        ParticleType type = (ParticleType)k;
        Texture2D tex = ParticleTexture(type);
        Image img = GlowImage(tex.width, tex.height, tex.height / 34.0f, DrawIcon, &type);
        UpdateTexture(tex, img.data);
        UnloadImage(img);
        GenTextureMipmaps(&tex);   /* it is shown small, so keep it smooth */
        SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
    }
}
