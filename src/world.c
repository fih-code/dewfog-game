#include "world.h"
#include "dmath.h"
#include "slime.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------- slime pools ---------- */

/* A pool needs open ground all around it, so nobody has to squeeze into a wall. */
static bool PoolFits(const World *w, int tx, int ty)
{
    for (int y = ty - 1; y <= ty + 1; y++)
        for (int x = tx - 1; x <= tx + 1; x++)
            if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H || w->tiles[y][x] != T_REGOLITH) return false;
    for (int i = 0; i < w->shrineCount; i++) {
        int sx = (int)(w->shrines[i].pos.x / TILE), sy = (int)(w->shrines[i].pos.y / TILE);
        if ((sx - tx) * (sx - tx) + (sy - ty) * (sy - ty) < 9) return false;
    }
    for (int i = 0; i < w->poolCount; i++) {
        int px = (int)(w->pools[i].pos.x / TILE), py = (int)(w->pools[i].pos.y / TILE);
        if ((px - tx) * (px - tx) + (py - ty) * (py - ty) < 13 * 13) return false;
    }
    return true;
}

static void AddPool(World *w, int tx, int ty, int kind)
{
    w->pools[w->poolCount++] = (SlimePool){ { tx * TILE + TILE / 2.0f, ty * TILE + TILE / 2.0f }, kind };
}

static void PlacePools(World *w, unsigned seed)
{
    w->poolCount = 0;
    /* a green pool close to where everyone starts */
    Vector2 sp = WorldFindSpawn(w);
    int cx = (int)(sp.x / TILE), cy = (int)(sp.y / TILE);
    for (int r = 3; r < 20 && w->poolCount == 0; r++)
        for (int y = cy - r; y <= cy + r && w->poolCount == 0; y++)
            for (int x = cx - r; x <= cx + r && w->poolCount == 0; x++)
                if ((x == cx - r || x == cx + r || y == cy - r || y == cy + r) && PoolFits(w, x, y))
                    AddPool(w, x, y, SLIME_GREEN);

    /* the rest scattered around: about a third green, the others shared out */
    static const int KINDS[] = { SLIME_GREEN, SLIME_GREEN, SLIME_PLUS, SLIME_MINUS, SLIME_STICKY,
                                 SLIME_GREEN, SLIME_PLUS, SLIME_MINUS, SLIME_STICKY };
    unsigned rng = seed ^ 0x2c1b3c6du;
    for (int tries = 0; tries < 40000 && w->poolCount < MAX_POOLS; tries++) {
        int tx = DRandInt(&rng, MAP_W), ty = DRandInt(&rng, MAP_H);
        if (!PoolFits(w, tx, ty)) continue;
        AddPool(w, tx, ty, KINDS[w->poolCount % (int)(sizeof KINDS / sizeof KINDS[0])]);
    }
}

/* ---------- observer eyes ---------- */

static bool EyeFits(const World *w, int tx, int ty)
{
    for (int y = ty - 1; y <= ty + 1; y++)
        for (int x = tx - 1; x <= tx + 1; x++)
            if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H || w->tiles[y][x] != T_REGOLITH) return false;
    for (int i = 0; i < w->shrineCount + w->poolCount; i++) {   /* not on top of a beacon or pool */
        Vector2 p = i < w->shrineCount ? w->shrines[i].pos : w->pools[i - w->shrineCount].pos;
        int px = (int)(p.x / TILE), py = (int)(p.y / TILE);
        if ((px - tx) * (px - tx) + (py - ty) * (py - ty) < 16) return false;
    }
    for (int i = 0; i < w->eyeCount; i++) {   /* spread out, so finding one is a little quest */
        int ex = (int)(w->eyes[i].pos.x / TILE), ey = (int)(w->eyes[i].pos.y / TILE);
        if ((ex - tx) * (ex - tx) + (ey - ty) * (ey - ty) < 22 * 22) return false;
    }
    return true;
}

static void PlaceEyes(World *w, unsigned seed)
{
    w->eyeCount = 0;
    unsigned rng = seed ^ 0x6a09e667u;
    for (int tries = 0; tries < 40000 && w->eyeCount < MAX_EYES; tries++) {
        int tx = DRandInt(&rng, MAP_W), ty = DRandInt(&rng, MAP_H);
        if (!EyeFits(w, tx, ty)) continue;
        w->eyes[w->eyeCount++] = (ObserverEye){ { tx * TILE + TILE / 2.0f, ty * TILE + TILE / 2.0f }, 0 };
    }
}

/* ---------- noise ---------- */

static unsigned Hash2(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float Rand2(int x, int y, unsigned seed)
{
    return (float)(Hash2(x, y, seed) & 0xFFFFFF) / (float)0xFFFFFF;
}

static float Smooth(float t) { return t * t * (3.0f - 2.0f * t); }

static float ValueNoise(float x, float y, unsigned seed)
{
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float u = Smooth(x - x0), v = Smooth(y - y0);
    float a = Rand2(x0, y0, seed),     b = Rand2(x0 + 1, y0, seed);
    float c = Rand2(x0, y0 + 1, seed), d = Rand2(x0 + 1, y0 + 1, seed);
    float top = a + (b - a) * u, bot = c + (d - c) * u;
    return top + (bot - top) * v;
}

static float Fbm(float x, float y, unsigned seed, int octaves)
{
    float sum = 0, amp = 0.5f, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum  += amp * ValueNoise(x * freq, y * freq, seed + (unsigned)i * 101u);
        norm += amp;
        amp  *= 0.5f;
        freq *= 2.0f;
    }
    return sum / norm;
}

/* ---------- tiles ---------- */

/* Palette inspired by dewfog.com: near-black teal void, mint glow, pale mist, a hint of magenta. */
#define DEW_MINT    (Color){ 159, 232, 219, 255 }
#define DEW_MIST    (Color){ 223, 240, 236, 255 }
#define DEW_MAGENTA (Color){ 214, 120, 196, 255 }

static const Color TILE_COLORS[T_COUNT] = {
    [T_VOID]     = {  9,  16,  19, 255 },   /* open space            (solid) */
    [T_NEBULA]   = { 14,  34,  38, 255 },   /* nebula rim            (solid) */
    [T_DUST]     = { 36,  52,  55, 255 },   /* pale stardust shore         */
    [T_REGOLITH] = { 23,  34,  38, 255 },   /* asteroid ground             */
    [T_CRYSTAL]  = { 18,  38,  42, 255 },   /* crystal fields              */
    [T_METEOR]   = { 52,  44,  60, 255 },   /* meteor boulders       (solid) */
};

bool TileSolid(Tile t) { return t == T_VOID || t == T_NEBULA || t == T_METEOR; }

Tile WorldTileAt(const World *w, int tx, int ty)
{
    if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H) return T_VOID;
    return (Tile)w->tiles[ty][tx];
}

bool WorldSolidAt(const World *w, float x, float y)
{
    return TileSolid(WorldTileAt(w, (int)floorf(x / TILE), (int)floorf(y / TILE)));
}

int WorldBlockAt(const World *w, float x, float y)
{
    int tx = (int)floorf(x / TILE), ty = (int)floorf(y / TILE);
    if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H) return 0;
    return w->blockAt[ty][tx];
}

bool WorldAddBlock(World *w, int tx, int ty, int kind)
{
    if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H || w->blockAt[ty][tx]) return false;
    if (w->blockCount >= MAX_BLOCKS || kind < 0 || kind >= BLOCK_KINDS) return false;
    w->blocks[w->blockCount++] = (Block){ (short)tx, (short)ty, (unsigned char)kind };
    w->blockAt[ty][tx] = (unsigned char)(kind + 1);
    return true;
}

int WorldRemoveBlock(World *w, int tx, int ty)
{
    if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H || !w->blockAt[ty][tx]) return -1;
    int kind = w->blockAt[ty][tx] - 1;
    w->blockAt[ty][tx] = 0;
    for (int i = 0; i < w->blockCount; i++) {
        if (w->blocks[i].tx != tx || w->blocks[i].ty != ty) continue;
        w->blocks[i] = w->blocks[--w->blockCount];   /* the last one fills the gap */
        break;
    }
    return kind;
}

/* Label the walkable area connected to (sx, sy) with `id`; returns its size in tiles.
   4-way only, since a body can't squeeze between two diagonal rocks. */
static int FloodRegion(const World *w, unsigned short label[MAP_H][MAP_W], int sx, int sy, unsigned short id)
{
    static int queue[MAP_W * MAP_H];
    int head = 0, tail = 0;
    label[sy][sx] = id;
    queue[tail++] = sy * MAP_W + sx;
    while (head < tail) {
        int x = queue[head] % MAP_W, y = queue[head] / MAP_W;
        head++;
        static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H) continue;
            if (label[ny][nx] || TileSolid((Tile)w->tiles[ny][nx])) continue;
            label[ny][nx] = id;
            queue[tail++] = ny * MAP_W + nx;
        }
    }
    return tail;
}

/* Keep only the biggest connected stretch of walkable ground. Every smaller pocket
   (ground walled in by rock or cut off by nebula) is filled in with whatever
   surrounds it most, so nobody can start, find a beacon or meet particles where
   they can't reach. */
static void FillPockets(World *w)
{
    static unsigned short label[MAP_H][MAP_W];
    static int size[MAP_W * MAP_H / 2 + 2];
    memset(label, 0, sizeof label);
    int regions = 0, biggest = 0;
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            if (label[y][x] || TileSolid((Tile)w->tiles[y][x])) continue;
            regions++;
            size[regions] = FloodRegion(w, label, x, y, (unsigned short)regions);
            if (size[regions] > size[biggest]) biggest = regions;
        }
    if (regions <= 1) return;

    /* what solid tile borders each pocket most */
    static int border[MAP_W * MAP_H / 2 + 2][T_COUNT];
    memset(border, 0, sizeof(border[0]) * (size_t)(regions + 1));
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            int id = label[y][x];
            if (!id || id == biggest) continue;
            static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
            for (int k = 0; k < 4; k++) {
                Tile t = WorldTileAt(w, x + DX[k], y + DY[k]);
                if (TileSolid(t)) border[id][t]++;
            }
        }
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            int id = label[y][x];
            if (!id || id == biggest) continue;
            Tile fill = T_METEOR;
            for (int t = 0; t < T_COUNT; t++) if (border[id][t] > border[id][fill]) fill = (Tile)t;
            w->tiles[y][x] = (unsigned char)fill;
        }
}

void WorldGenerate(World *w, unsigned seed)
{
    memset(w->tiles, 0, sizeof w->tiles);
    memset(w->seen, 0, sizeof w->seen);
    w->seenCount = 0;
    memset(w->blockAt, 0, sizeof w->blockAt);
    w->blockCount = 0;
    w->seed = seed;

    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < MAP_W; x++) {
            /* island shape: noise minus distance from centre */
            float dx = (float)x / MAP_W - 0.5f, dy = (float)y / MAP_H - 0.5f;
            float d  = sqrtf(dx * dx + dy * dy) * 2.0f;
            float h  = Fbm(x * 0.025f, y * 0.025f, seed, 5) + 0.36f - d * d * 0.80f;
            float m  = Fbm(x * 0.045f + 300.0f, y * 0.045f, seed ^ 0x5bd1e995u, 4);

            Tile t;
            if      (h < 0.30f) t = T_VOID;
            else if (h < 0.40f) t = T_NEBULA;
            else if (h < 0.44f) t = T_DUST;
            else if (h > 0.87f) t = T_METEOR;
            else if (m > 0.54f) t = T_CRYSTAL;
            else                t = T_REGOLITH;
            w->tiles[y][x] = (unsigned char)t;
        }
    }

    FillPockets(w);

    /* shrines: scattered on open grass, kept apart from each other */
    unsigned rng = seed ^ 0x51ed270bu;
    w->shrineCount = 0;
    for (int tries = 0; tries < 20000 && w->shrineCount < MAX_SHRINES; tries++) {
        int tx = DRandInt(&rng, MAP_W), ty = DRandInt(&rng, MAP_H);
        if (w->tiles[ty][tx] != T_REGOLITH) continue;
        Vector2 p = { tx * TILE + TILE / 2.0f, ty * TILE + TILE / 2.0f };
        bool ok = true;
        for (int i = 0; i < w->shrineCount && ok; i++) {
            float ddx = w->shrines[i].pos.x - p.x, ddy = w->shrines[i].pos.y - p.y;
            if (ddx * ddx + ddy * ddy < (28.0f * TILE) * (28.0f * TILE)) ok = false;
        }
        if (ok) w->shrines[w->shrineCount++] = (Shrine){ p, false };
    }

    PlacePools(w, seed);
    PlaceEyes(w, seed);

    for (int i = 0; i < MAP_W * MAP_H; i++) w->mapPixels[i] = (Color){ 5, 9, 11, 255 };
    w->mapDirty = true;
}

void WorldInitGraphics(World *w)
{
    Image img = { .data = w->mapPixels, .width = MAP_W, .height = MAP_H,
                  .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    w->mapTex = LoadTextureFromImage(img);   /* copies; does not take ownership */
    w->mapDirty = false;
}

void WorldUnloadGraphics(World *w) { UnloadTexture(w->mapTex); }

Vector2 WorldFindSpawn(const World *w)
{
    /* walk outward in rings from the centre until we hit grass */
    int cx = MAP_W / 2, cy = MAP_H / 2;
    for (int r = 0; r < MAP_W / 2; r++)
        for (int y = cy - r; y <= cy + r; y++)
            for (int x = cx - r; x <= cx + r; x++)
                if (WorldTileAt(w, x, y) == T_REGOLITH)
                    return (Vector2){ x * TILE + TILE / 2.0f, y * TILE + TILE / 2.0f };
    return (Vector2){ cx * TILE, cy * TILE };
}

void WorldReveal(World *w, Vector2 pos, int r)
{
    int px = (int)(pos.x / TILE), py = (int)(pos.y / TILE);
    for (int y = py - r; y <= py + r; y++) {
        for (int x = px - r; x <= px + r; x++) {
            if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) continue;
            if ((x - px) * (x - px) + (y - py) * (y - py) > r * r) continue;
            if (w->seen[y][x]) continue;
            w->seen[y][x] = 1;
            w->seenCount++;
            w->mapPixels[y * MAP_W + x] = TILE_COLORS[w->tiles[y][x]];
            w->mapDirty = true;
        }
    }
}

float WorldExploredPercent(const World *w)
{
    return 100.0f * (float)w->seenCount / (float)(MAP_W * MAP_H);
}

/* ---------- drawing ---------- */

static Color Shade(Color c, int delta)
{
    int r = c.r + delta, g = c.g + delta, b = c.b + delta;
    return (Color){ (unsigned char)(r < 0 ? 0 : r > 255 ? 255 : r),
                    (unsigned char)(g < 0 ? 0 : g > 255 ? 255 : g),
                    (unsigned char)(b < 0 ? 0 : b > 255 ? 255 : b), c.a };
}

static bool OpenAt(const World *w, int x, int y)
{
    Tile t = WorldTileAt(w, x, y);
    return t == T_VOID || t == T_NEBULA;
}

/* In open space next to the asteroid: the rock's side face hangs below its edge, so the
   asteroid has thickness and floats; a soft shadow hugs the other edges. */
static void DrawEdges(const World *w, int x, int y, float px, float py)
{
    const Color rock = { 30, 40, 46, 255 }, deep = { 12, 16, 22, 0 };
    if (!OpenAt(w, x, y - 1)) {   /* ground above: the cliff face */
        unsigned h = Hash2(x, y, w->seed ^ 0xc1u);
        int depth = 18 + (int)(h % 10);
        DrawRectangleGradientV((int)px, (int)py, TILE, depth, rock, deep);
        DrawRectangle((int)px, (int)py + 5, TILE, 1, ColorAlpha(BLACK, 0.35f));          /* rock layers */
        DrawRectangle((int)px, (int)py + 11, TILE, 1, ColorAlpha(BLACK, 0.25f));
        if (h % 3 == 0) DrawTriangle((Vector2){ px + 6 + h % 14, py + depth - 2 },          /* a hanging rock */
                                     (Vector2){ px + 14 + h % 14, py + depth - 2 },
                                     (Vector2){ px + 10 + h % 14, py + depth + 8 }, ColorAlpha(rock, 0.7f));
    }
    const Color shadow = { 0, 0, 0, 90 }, none = { 0, 0, 0, 0 };
    if (!OpenAt(w, x - 1, y)) DrawRectangleGradientH((int)px, (int)py, 10, TILE, shadow, none);
    if (!OpenAt(w, x + 1, y)) DrawRectangleGradientH((int)px + TILE - 10, (int)py, 10, TILE, none, shadow);
    if (!OpenAt(w, x, y + 1)) DrawRectangleGradientV((int)px, (int)py + TILE - 10, TILE, 10, none, shadow);
}

/* On ground at the asteroid's edge: a thin lit rim, catching starlight from above. */
static void DrawRims(const World *w, int x, int y, float px, float py, Color c)
{
    if (OpenAt(w, x, y - 1)) {
        DrawRectangle((int)px, (int)py, TILE, 2, ColorAlpha(DEW_MINT, 0.35f));
        DrawRectangle((int)px, (int)py + 2, TILE, 2, Shade(c, 12));
    }
    if (OpenAt(w, x - 1, y)) DrawRectangle((int)px, (int)py, 2, TILE, ColorAlpha(DEW_MINT, 0.18f));
    if (OpenAt(w, x + 1, y)) DrawRectangle((int)px + TILE - 2, (int)py, 2, TILE, ColorAlpha(BLACK, 0.3f));
}

void WorldDraw(const World *w, Camera2D cam, int sw, int sh)
{
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam);
    Vector2 br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    int x0 = (int)floorf(tl.x / TILE) - 1, y0 = (int)floorf(tl.y / TILE) - 1;
    int x1 = (int)floorf(br.x / TILE) + 1, y1 = (int)floorf(br.y / TILE) + 1;
    float t = (float)GetTime();

    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            Tile tile = WorldTileAt(w, x, y);
            unsigned h = Hash2(x, y, w->seed);
            Color c = Shade(TILE_COLORS[tile], (int)(h % 5) - 2);
            float px = (float)x * TILE, py = (float)y * TILE;

            if (tile == T_NEBULA)   /* slow drifting shimmer */
                c = Shade(c, (int)(7.0f * sinf(t * 0.8f + x * 0.35f + y * 0.5f)));
            /* open space is see-through: the deep-space backdrop (space.c) shows behind it,
               and the gas at the asteroid's rim is a thin glowing veil */
            if (tile != T_VOID && tile != T_NEBULA) {
                /* ground: shading flows smoothly from corner to corner, so there is no tile grid */
                Color base = TILE_COLORS[tile];
                Color k[4];
                for (int i = 0; i < 4; i++) {
                    int cx = x + (i & 1), cy = y + (i >> 1);
                    float n = Fbm(cx * 0.11f, cy * 0.11f, w->seed ^ 0x3c6ef372u, 3);
                    k[i] = Shade(base, (int)((n - 0.5f) * 34.0f));
                }
                /* raylib's corner order here is: top-left, bottom-left, bottom-right, top-right */
                DrawRectangleGradientEx((Rectangle){ px, py, TILE, TILE }, k[0], k[2], k[3], k[1]);
            }

            bool open = tile == T_VOID || tile == T_NEBULA;
            if (open) DrawEdges(w, x, y, px, py);
            else DrawRims(w, x, y, px, py, c);

            float ox = (float)((h >> 8) % 24) + 4, oy = (float)((h >> 16) % 24) + 4;
            switch (tile) {
            case T_NEBULA: {   /* the gas around the asteroid: soft glowing fog that fades out */
                float a = 0.16f + 0.08f * sinf(t * 0.6f + (h % 31));
                Color gc = (h % 9 == 0) ? DEW_MAGENTA : (Color){ 60, 140, 140, 255 };
                float r = 26.0f + (h >> 24) % 14;
                DrawCircleGradient((int)(px + 16 + (ox - 16) * 0.5f), (int)(py + 16 + (oy - 16) * 0.5f), r,
                                   ColorAlpha(gc, a), ColorAlpha(gc, 0));
            } break;
            case T_REGOLITH:
                if (h % 6 == 0) {   /* little crater */
                    int r = 3 + (h >> 24) % 4;
                    DrawCircle((int)(px + ox), (int)(py + oy) - 1, (float)r, Shade(c, 14));
                    DrawCircle((int)(px + ox), (int)(py + oy), (float)r, Shade(c, -12));
                } else if (h % 7 == 0) {   /* mint fleck */
                    DrawRectangle((int)(px + ox), (int)(py + oy), 2, 2, ColorAlpha(DEW_MINT, 0.45f));
                }
                break;
            case T_CRYSTAL: {   /* mint crystal cluster with a soft pulse */
                float pulse = 0.5f + 0.5f * sinf(t * 2.0f + (h % 53));
                float cx = px + 8 + (h >> 8) % 16, cy = py + 22 + (h >> 16) % 6;
                DrawCircleV((Vector2){ cx, cy - 6 }, 13, ColorAlpha(DEW_MINT, 0.03f + 0.05f * pulse));
                Color body = (Color){ 96, 190, 178, 255 }, lite = DEW_MIST;
                DrawTriangle((Vector2){ cx, cy - 18 }, (Vector2){ cx - 4, cy }, (Vector2){ cx + 4, cy }, body);
                DrawTriangle((Vector2){ cx - 6, cy - 9 }, (Vector2){ cx - 9, cy }, (Vector2){ cx - 3, cy }, Shade(body, -30));
                DrawTriangle((Vector2){ cx + 7, cy - 11 }, (Vector2){ cx + 3, cy }, (Vector2){ cx + 10, cy }, Shade(body, -15));
                DrawLineEx((Vector2){ cx, cy - 16 }, (Vector2){ cx - 1, cy - 4 }, 1.0f, ColorAlpha(lite, 0.5f + 0.4f * pulse));
            } break;
            case T_METEOR:
                DrawCircle((int)px + 17, (int)py + 18, 13, (Color){ 0, 0, 0, 70 });
                DrawCircle((int)px + 16, (int)py + 16, 13, Shade(c, -6));
                DrawCircle((int)px + 12, (int)py + 12, 5, ColorAlpha(DEW_MAGENTA, 0.35f));
                DrawCircle((int)px + 20, (int)py + 20, 3, Shade(c, -24));
                break;
            case T_DUST:
                if (h % 3 == 0) DrawRectangle((int)(px + ox), (int)(py + oy), 1, 1, ColorAlpha(DEW_MIST, 0.5f));
                break;
            default: break;
            }
        }
    }

    for (int i = 0; i < w->shrineCount; i++) {
        const Shrine *s = &w->shrines[i];
        if (s->pos.x < tl.x - TILE || s->pos.x > br.x + TILE || s->pos.y < tl.y - TILE || s->pos.y > br.y + TILE) continue;
        Color stone = s->found ? (Color){ 70, 90, 92, 255 } : (Color){ 120, 150, 150, 255 };
        DrawRectangle((int)s->pos.x - 12, (int)s->pos.y - 4, 24, 14, Shade(stone, -40));
        DrawRectangle((int)s->pos.x - 6, (int)s->pos.y - 22, 12, 22, stone);
        float pulse = 0.6f + 0.4f * sinf(t * 3.0f + i);
        if (!s->found) DrawCircle((int)s->pos.x, (int)s->pos.y - 26, 14, ColorAlpha(DEW_MINT, 0.18f * pulse));
        Color glow = s->found ? (Color){ 90, 120, 120, 255 } : ColorAlpha(DEW_MINT, pulse);
        DrawCircle((int)s->pos.x, (int)s->pos.y - 26, 5, glow);
    }
}

void WorldDrawMap(World *w, const Vector2 *players, const Color *colors, int n, Rectangle dest)
{
    if (w->mapDirty) {
        UpdateTexture(w->mapTex, w->mapPixels);
        w->mapDirty = false;
    }
    DrawRectangle((int)dest.x - 3, (int)dest.y - 3, (int)dest.width + 6, (int)dest.height + 6, (Color){ 5, 9, 11, 200 });
    DrawTexturePro(w->mapTex, (Rectangle){ 0, 0, MAP_W, MAP_H }, dest, (Vector2){ 0 }, 0, WHITE);

    float sx = dest.width / (MAP_W * TILE), sy = dest.height / (MAP_H * TILE);
    for (int i = 0; i < w->poolCount; i++) {   /* slime pools you have seen */
        const SlimePool *p = &w->pools[i];
        if (!w->seen[(int)(p->pos.y / TILE)][(int)(p->pos.x / TILE)]) continue;
        Vector2 at = { dest.x + p->pos.x * sx, dest.y + p->pos.y * sy };
        DrawCircleV(at, 2.5f, SLIMES[p->kind].dark);
        DrawCircleV(at, 1.8f, SLIMES[p->kind].color);
    }
    for (int i = 0; i < w->eyeCount; i++) {   /* observer eyes you have seen, while they're there */
        const ObserverEye *e = &w->eyes[i];
        if (e->regrow > 0 || !w->seen[(int)(e->pos.y / TILE)][(int)(e->pos.x / TILE)]) continue;
        Vector2 at = { dest.x + e->pos.x * sx, dest.y + e->pos.y * sy };
        DrawCircleV(at, 3.2f, (Color){ 40, 20, 40, 255 });
        DrawCircleV(at, 2.4f, (Color){ 240, 170, 230, 255 });
    }
    for (int i = 0; i < w->shrineCount; i++) {
        const Shrine *s = &w->shrines[i];
        if (!w->seen[(int)(s->pos.y / TILE)][(int)(s->pos.x / TILE)]) continue;
        DrawCircleV((Vector2){ dest.x + s->pos.x * sx, dest.y + s->pos.y * sy }, 3,
                    s->found ? (Color){ 90, 120, 120, 255 } : DEW_MINT);
    }
    for (int i = 0; i < n; i++)
        DrawCircleV((Vector2){ dest.x + players[i].x * sx, dest.y + players[i].y * sy }, 3, colors[i]);
    DrawRectangleLinesEx((Rectangle){ dest.x - 3, dest.y - 3, dest.width + 6, dest.height + 6 }, 2, ColorAlpha(DEW_MINT, 0.7f));
}
