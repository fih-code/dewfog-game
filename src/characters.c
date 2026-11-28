#include "characters.h"
#include "sprites2.h"   /* generated from set2.py by the Makefile */

/* Order must match the sprite table below. */
const CharacterDef CHARACTERS[CHARACTER_COUNT] = {
    { "Kael",     "The Wanderer",  "A balanced slime slinger.",           5, 170, 1, 46, 0.32f,  9, 0 },
    { "Sola",     "The Scout",     "Fast, and sees far ahead.",       4, 215, 1, 40, 0.26f, 13, 0 },
    { "Ironleaf", "The Knight",    "Heavy armour, slow stride.",      8, 140, 1, 48, 0.40f,  8, 0 },
    { "Pip",      "The Traveller", "His slime flies the furthest.", 5, 165, 1, 66, 0.38f, 10, 0 },
    { "Marigold", "The Cook",      "Snacks heal a heart every 8s.",   6, 155, 1, 44, 0.34f,  9, 8 },
    { "Tumble",   "The Elder",     "Slow, but his slime is extra gooey.", 4, 145, 2, 50, 0.50f, 12, 0 },
};

static const unsigned int *SPRITES[CHARACTER_COUNT] = {
    sprite_kael, sprite_sola, sprite_ironleaf, sprite_pip, sprite_marigold, sprite_tumble,
};

static Texture2D textures[CHARACTER_COUNT];

void CharactersLoad(void)
{
    static Color pixels[SPRITE_W * SPRITE_H];
    for (int c = 0; c < CHARACTER_COUNT; c++) {
        for (int i = 0; i < SPRITE_W * SPRITE_H; i++) {
            unsigned int v = SPRITES[c][i];   /* 0xAARRGGBB */
            pixels[i] = (Color){ (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, (v >> 24) & 0xFF };
        }
        Image img = { .data = pixels, .width = SPRITE_W, .height = SPRITE_H,
                      .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        textures[c] = LoadTextureFromImage(img);
        SetTextureFilter(textures[c], TEXTURE_FILTER_POINT);
        SetTextureWrap(textures[c], TEXTURE_WRAP_CLAMP);
    }
}

void CharactersUnload(void)
{
    for (int c = 0; c < CHARACTER_COUNT; c++) UnloadTexture(textures[c]);
}

Texture2D CharacterTexture(int index) { return textures[index]; }
