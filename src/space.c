#include "space.h"
#include "world.h"   /* MAP_W, MAP_H, TILE: where the middle of the map is */
#include <math.h>
#include <stdlib.h>

#define NEB_SIZE 512          /* nebula texture, tiles seamlessly */
#define PLANET_W 520
#define PLANET_H 320

static Texture2D nebula, planet;
static unsigned spaceSeed;
static bool loaded;

/* ---------- hashing and tileable noise ---------- */

static unsigned Hash(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float Rand01(int x, int y, unsigned seed) { return (Hash(x, y, seed) & 0xffffff) / (float)0xffffff; }

static float Smooth(float t) { return t * t * (3 - 2 * t); }

/* Value noise on a lattice that wraps every `period` cells, so the texture tiles. */
static float Noise(float x, float y, int period, unsigned seed)
{
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = Smooth(x - x0), fy = Smooth(y - y0);
    int ax = ((x0 % period) + period) % period, ay = ((y0 % period) + period) % period;
    int bx = (ax + 1) % period, by = (ay + 1) % period;
    float a = Rand01(ax, ay, seed), b = Rand01(bx, ay, seed);
    float c = Rand01(ax, by, seed), d = Rand01(bx, by, seed);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}

static float Fbm(float u, float v, int period, int octaves, unsigned seed)   /* u, v in 0..1 */
{
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < octaves; o++) {
        sum += amp * Noise(u * period, v * period, period, seed + (unsigned)o * 101u);
        norm += amp;
        amp *= 0.5f;
        period *= 2;
    }
    return sum / norm;
}

static float SmoothStep(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return Smooth(t);
}

static unsigned char U8(float v) { return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* ---------- building the textures ---------- */

/* Soft clouds of teal and magenta gas with darker dust lanes through them. */
static Image MakeNebula(unsigned seed)
{
    Image img = GenImageColor(NEB_SIZE, NEB_SIZE, BLANK);
    Color *px = img.data;
    for (int y = 0; y < NEB_SIZE; y++) {
        for (int x = 0; x < NEB_SIZE; x++) {
            float u = (float)x / NEB_SIZE, v = (float)y / NEB_SIZE;
            float d = Fbm(u, v, 3, 5, seed);
            float hue = Fbm(u, v, 2, 3, seed ^ 0x9e37u);
            float lane = Fbm(u, v, 4, 4, seed ^ 0x51edu);
            float dens = SmoothStep(0.42f, 0.78f, d) * (1.0f - 0.7f * SmoothStep(0.55f, 0.72f, lane));
            float m = SmoothStep(0.35f, 0.7f, hue);   /* 0 teal .. 1 magenta */
            float r = 30 + m * 150, g = 110 - m * 60, b = 125 + m * 30;
            float glow = SmoothStep(0.7f, 0.95f, d);  /* brighter hearts */
            px[y * NEB_SIZE + x] = (Color){ U8(r + glow * 90), U8(g + glow * 90), U8(b + glow * 80), U8(dens * 150) };
        }
    }
    return img;
}

/* A far-off gas giant with rings, lit from the upper left. */
static Image MakePlanet(unsigned seed)
{
    Image img = GenImageColor(PLANET_W, PLANET_H, BLANK);
    Color *px = img.data;
    const float R = 110, cx = PLANET_W / 2.0f, cy = PLANET_H / 2.0f, tilt = -0.32f, flat = 0.27f;
    const float lx = -0.62f, ly = -0.48f, lz = 0.62f;   /* light direction */
    for (int y = 0; y < PLANET_H; y++) {
        for (int x = 0; x < PLANET_W; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            /* rings: a flattened, tilted annulus */
            float rx = dx * cosf(tilt) + dy * sinf(tilt), ry = (-dx * sinf(tilt) + dy * cosf(tilt)) / flat;
            float rr = sqrtf(rx * rx + ry * ry);
            float ringA = 0;
            if (rr > 138 && rr < 236) {
                float band = 0.55f + 0.45f * sinf(rr * 0.21f) * sinf(rr * 0.057f + 1.3f);
                if (rr > 178 && rr < 186) band *= 0.15f;   /* the gap */
                ringA = band * SmoothStep(138, 150, rr) * (1 - SmoothStep(224, 236, rr));
            }
            Color ring = { 222, 210, 220, U8(ringA * 200) };
            bool front = ry > 0;
            Color out = BLANK;
            if (ringA > 0 && !front) out = ring;

            float d2 = dx * dx + dy * dy;
            if (d2 < R * R) {
                float nx = dx / R, ny = dy / R, nz = sqrtf(1 - nx * nx - ny * ny);
                float lit = fmaxf(0, nx * lx + ny * ly + nz * lz);
                float lat = (dy * cosf(tilt) - dx * sinf(tilt)) / R;   /* bands follow the ring plane */
                float wob = Fbm((nx + 1) * 0.5f, (lat + 1) * 0.5f, 4, 3, seed) - 0.5f;
                float band = 0.5f + 0.5f * sinf(lat * 15.0f + wob * 4.0f);
                float r = 120 + band * 95, g = 82 + band * 70, b = 140 + band * 40;
                float shade = 0.12f + 0.95f * lit;
                float rim = powf(1 - nz, 3) * 0.6f;   /* thin glowing atmosphere at the edge */
                float a = SmoothStep(R, R - 1.5f, sqrtf(d2));
                Color p = { U8(r * shade + rim * 90), U8(g * shade + rim * 160), U8(b * shade + rim * 170), U8(255 * a) };
                out = a >= 1 ? p : ColorAlphaBlend(out, p, WHITE);
            }
            if (ringA > 0 && front) {
                /* the planet's shadow falls across the near ring on the far side from the light */
                float sh = (dx > 0 && fabsf(dy) < R * 0.9f) ? 0.45f : 1.0f;
                Color rc = { U8(222 * sh), U8(210 * sh), U8(220 * sh), ring.a };
                out = ColorAlphaBlend(out, rc, WHITE);
            }
            px[y * PLANET_W + x] = out;
        }
    }
    return img;
}

void SpaceLoad(unsigned seed)
{
    spaceSeed = seed;
    Image img = MakeNebula(seed);
    nebula = LoadTextureFromImage(img);
    SetTextureFilter(nebula, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(nebula, TEXTURE_WRAP_REPEAT);
    UnloadImage(img);
    img = MakePlanet(seed ^ 0x7f4a7c15u);
    planet = LoadTextureFromImage(img);
    SetTextureFilter(planet, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    loaded = true;
}

void SpaceUnload(void)
{
    if (!loaded) return;
    UnloadTexture(nebula);
    UnloadTexture(planet);
    loaded = false;
}

/* ---------- drawing ---------- */

/* The nebula texture, repeated across the screen, scrolling at `factor` of the camera. */
static void DrawNebulaLayer(Vector2 view, float factor, float scale, Color tint, float shift)
{
    Rectangle src = { view.x * factor / scale + shift, view.y * factor / scale + shift * 0.6f,
                      (float)GetScreenWidth() / scale, (float)GetScreenHeight() / scale };
    DrawTexturePro(nebula, src, (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() },
                   (Vector2){ 0 }, 0, tint);
}

typedef struct { float factor; int cell; int chance; float size; float alpha; } StarLayer;

static void DrawStars(Vector2 view, int sw, int sh, const StarLayer *L, unsigned layerSeed, float t)
{
    float ox = view.x * L->factor - sw / 2.0f, oy = view.y * L->factor - sh / 2.0f;   /* layer coords at screen 0,0 */
    int cx0 = (int)floorf(ox / L->cell), cy0 = (int)floorf(oy / L->cell);
    int cx1 = (int)floorf((ox + sw) / L->cell), cy1 = (int)floorf((oy + sh) / L->cell);
    for (int cy = cy0; cy <= cy1; cy++) {
        for (int cx = cx0; cx <= cx1; cx++) {
            unsigned h = Hash(cx, cy, spaceSeed ^ layerSeed);
            if ((int)(h % 100) >= L->chance) continue;
            float x = cx * L->cell + (float)((h >> 8) % L->cell) - ox;
            float y = cy * L->cell + (float)((h >> 16) % L->cell) - oy;
            int kind = (h >> 24) % 16;   /* star colours: mostly white, some blue, warm, mint, rarely magenta */
            Color c = kind < 8 ? (Color){ 235, 240, 245, 255 } : kind < 11 ? (Color){ 170, 200, 255, 255 }
                    : kind < 13 ? (Color){ 255, 220, 170, 255 } : kind < 15 ? (Color){ 159, 232, 219, 255 }
                    : (Color){ 230, 150, 215, 255 };
            float tw = 0.65f + 0.35f * sinf(t * (0.8f + (h % 7) * 0.35f) + (h % 628) * 0.01f);
            float r = L->size * (0.6f + ((h >> 4) % 10) * 0.08f);
            DrawCircleV((Vector2){ x, y }, r, ColorAlpha(c, L->alpha * tw));
            if (L->size >= 1.4f && h % 9 == 0) {   /* a bright one: soft glow and a little cross flare */
                float f = 7.0f + (h % 5) * 2.0f;
                DrawCircleV((Vector2){ x, y }, r * 3.5f, ColorAlpha(c, 0.10f * tw));
                DrawLineEx((Vector2){ x - f * tw, y }, (Vector2){ x + f * tw, y }, 1.0f, ColorAlpha(c, 0.45f * tw));
                DrawLineEx((Vector2){ x, y - f * tw }, (Vector2){ x, y + f * tw }, 1.0f, ColorAlpha(c, 0.45f * tw));
            }
        }
    }
}

/* Now and then a shooting star streaks across. */
static void DrawShootingStar(int sw, int sh, float t)
{
    const float every = 7.0f, lasts = 0.9f;
    int n = (int)(t / every);
    float k = (t - n * every) / lasts;
    if (k > 1) return;
    unsigned h = Hash(n, 7, spaceSeed);
    if (h % 3 == 0) return;   /* not every time */
    Vector2 from = { (float)(h % (unsigned)sw), (float)((h >> 12) % (unsigned)(sh / 2)) };
    float ang = 0.35f + ((h >> 20) % 40) * 0.01f;
    Vector2 dir = { cosf(ang) * ((h & 1) ? 1 : -1), sinf(ang) };
    float len = 520;
    Vector2 head = { from.x + dir.x * len * k, from.y + dir.y * len * k };
    float fade = k < 0.15f ? k / 0.15f : 1.0f - (k - 0.15f) / 0.85f;
    for (int i = 0; i < 24; i++) {
        float f = i / 24.0f;
        Vector2 p = { head.x - dir.x * 110 * f, head.y - dir.y * 110 * f };
        DrawCircleV(p, 2.2f * (1 - f) + 0.4f, ColorAlpha((Color){ 230, 245, 255, 255 }, fade * (1 - f) * 0.9f));
    }
    DrawCircleV(head, 6, ColorAlpha(WHITE, 0.15f * fade));
}

void SpaceDraw(Vector2 view, float zoom, int sw, int sh)
{
    (void)zoom;
    float t = (float)GetTime();
    DrawRectangleGradientV(0, 0, sw, sh, (Color){ 4, 7, 12, 255 }, (Color){ 10, 18, 26, 255 });
    if (!loaded) return;

    /* far stars, then two veils of nebula at different depths, then nearer stars */
    static const StarLayer FAR = { 0.05f, 22, 55, 0.8f, 0.55f }, MID = { 0.12f, 46, 45, 1.2f, 0.8f }, NEAR = { 0.22f, 90, 40, 1.7f, 1.0f };
    DrawStars(view, sw, sh, &FAR, 0x1111u, t);
    DrawNebulaLayer(view, 0.04f, 2.6f, ColorAlpha(WHITE, 0.55f), 0);
    DrawNebulaLayer(view, 0.09f, 1.6f, (Color){ 200, 220, 255, 90 }, 211);
    DrawStars(view, sw, sh, &MID, 0x2222u, t);

    /* a ringed giant far away: it barely moves, so it feels huge and distant */
    Vector2 mid = { MAP_W * TILE / 2.0f, MAP_H * TILE / 2.0f };
    Vector2 pp = { sw * 0.76f - (view.x - mid.x) * 0.025f, sh * 0.26f - (view.y - mid.y) * 0.025f };
    float ps = 0.9f;
    DrawTexturePro(planet, (Rectangle){ 0, 0, PLANET_W, PLANET_H },
                   (Rectangle){ pp.x - PLANET_W * ps / 2, pp.y - PLANET_H * ps / 2, PLANET_W * ps, PLANET_H * ps },
                   (Vector2){ 0 }, 0, ColorAlpha(WHITE, 0.92f));
    /* and its little moon, a crescent */
    Vector2 mp = { pp.x - 230 * ps, pp.y + 120 * ps };
    DrawCircleV(mp, 15, (Color){ 120, 128, 140, 255 });
    DrawCircleV((Vector2){ mp.x + 6, mp.y + 3 }, 14, (Color){ 22, 28, 38, 235 });

    DrawStars(view, sw, sh, &NEAR, 0x3333u, t);
    DrawShootingStar(sw, sh, t);
}
