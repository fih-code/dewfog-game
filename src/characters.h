#ifndef CHARACTERS_H
#define CHARACTERS_H

#include "raylib.h"

typedef struct {
    const char *name;
    const char *title;
    const char *blurb;
    int   maxHp;
    float speed;      /* pixels per second */
    int   damage;     /* slime power per hit */
    float reach;      /* slime range (x6 pixels) */
    float cooldown;   /* seconds between slime shots */
    int   reveal;     /* fog-of-war reveal radius in tiles */
    float regen;      /* seconds per healed heart, 0 = none */
} CharacterDef;

#define CHARACTER_COUNT 6
extern const CharacterDef CHARACTERS[CHARACTER_COUNT];

void      CharactersLoad(void);     /* call after InitWindow */
void      CharactersUnload(void);
Texture2D CharacterTexture(int index);

#endif
