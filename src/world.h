#ifndef WORLD_H
#define WORLD_H

#include "raylib.h"
#include "build.h"
#include <stdbool.h>

#define MAP_W 256
#define MAP_H 256
#define TILE 32
#define MAX_SHRINES 12

typedef enum { T_VOID, T_NEBULA, T_DUST, T_REGOLITH, T_CRYSTAL, T_METEOR, T_COUNT } Tile;

typedef struct {
    Vector2 pos;   /* world pixels */
    bool found;
} Shrine;

#define MAX_POOLS 64

/* A slime pool: walk into it to fill your slime fetcher with its colour. Never runs dry. */
typedef struct {
    Vector2 pos;   /* world pixels */
    int kind;      /* SlimeKind */
} SlimePool;

#define MAX_EYES 24

/* An observer eye: pick it up for one observation. It grows back after a while,
   so everyone gets a turn. `regrow` is sim state, like a beacon's `found`. */
typedef struct {
    Vector2 pos;    /* world pixels */
    float regrow;   /* seconds until it's back; 0 = there to pick up */
} ObserverEye;

/* A block someone built (see build.h). Blocks are sim state, like a beacon's `found`. */
typedef struct { short tx, ty; unsigned char kind; } Block;

typedef struct {
    unsigned char tiles[MAP_H][MAP_W];
    unsigned char blockAt[MAP_H][MAP_W];   /* 0 = none, else BlockKind + 1 */
    Block blocks[MAX_BLOCKS];              /* the same blocks, as a list */
    int blockCount;
    unsigned char seen[MAP_H][MAP_W];
    int seenCount;
    Shrine shrines[MAX_SHRINES];
    int shrineCount;
    SlimePool pools[MAX_POOLS];
    int poolCount;
    ObserverEye eyes[MAX_EYES];
    int eyeCount;
    unsigned seed;

    /* minimap */
    Color mapPixels[MAP_W * MAP_H];
    Texture2D mapTex;
    bool mapDirty;
} World;

void    WorldGenerate(World *w, unsigned seed);
void    WorldInitGraphics(World *w);   /* call after InitWindow */
void    WorldUnloadGraphics(World *w);

Tile    WorldTileAt(const World *w, int tx, int ty);
bool    TileSolid(Tile t);
bool    WorldSolidAt(const World *w, float x, float y);
Vector2 WorldFindSpawn(const World *w);

/* Built blocks: particles can't pass them (players and slime can). */
int  WorldBlockAt(const World *w, float x, float y);    /* 0 = none, else BlockKind + 1 */
bool WorldAddBlock(World *w, int tx, int ty, int kind); /* false if full or taken */
int  WorldRemoveBlock(World *w, int tx, int ty);        /* the kind removed, or -1 */

void    WorldReveal(World *w, Vector2 pos, int radiusTiles);
float   WorldExploredPercent(const World *w);

void    WorldDraw(const World *w, Camera2D cam, int screenW, int screenH);
/* players: n positions, each drawn as a dot in its own colour */
void    WorldDrawMap(World *w, const Vector2 *players, const Color *colors, int n, Rectangle dest);

#endif
