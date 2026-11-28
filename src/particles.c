#include "particles.h"
#include "sprites_particles.h"   /* generated from particles.py by the Makefile */

const ParticleDef PARTICLES[PARTICLE_COUNT] = {
    [P_PROTON]   = { "Proton",   "Positive and bouncy. Atoms need protons!", { 224,  64,  64, 255 }, 3,  75, 210, 12,  8.0f },
    [P_NEUTRON]  = { "Neutron",  "Sleepy until slimed. Atoms need neutrons!",     {  86, 176,  82, 255 }, 5,  95, 240, 13,  8.0f },
    [P_ELECTRON] = { "Electron", "Tiny and jittery. Atoms need electrons!",                     {  60, 130, 230, 255 }, 1, 150, 260,  8, 11.5f },
    [P_GLUON]    = { "Gluon",    "Sticky! Zap it and its glue gives a heart.",        { 230,  90, 170, 255 }, 3,  80, 200, 12,  8.0f },
    [P_QUARK]    = { "Quark",    "Always in threes. 3 quarks = 1 free part!",      { 240, 140,  40, 255 }, 2,  95, 220, 11,  8.0f },
    [P_PHOTON]   = { "Photon",   "A spark of light. It joins atoms together!",     { 250, 214,  60, 255 }, 1, 420, 300, 11,  8.0f },
    [P_NEUTRINO] = { "Neutrino", "Rare and shy. Zap it for a lucky gift!",   {  90, 220, 220, 255 }, 1,  55, 170, 10,  8.0f },
};

static const unsigned int *SPRITES[PARTICLE_COUNT] = {
    sprite_proton, sprite_neutron, sprite_electron, sprite_gluon,
    sprite_quark, sprite_photon, sprite_neutrino,
};

static Texture2D textures[PARTICLE_COUNT];

void ParticlesLoad(void)
{
    static Color pixels[PARTICLE_W * PARTICLE_H];
    for (int t = 0; t < PARTICLE_COUNT; t++) {
        for (int i = 0; i < PARTICLE_W * PARTICLE_H; i++) {
            unsigned int v = SPRITES[t][i];   /* 0xAARRGGBB */
            pixels[i] = (Color){ (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, (v >> 24) & 0xFF };
        }
        Image img = { .data = pixels, .width = PARTICLE_W, .height = PARTICLE_H,
                      .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        textures[t] = LoadTextureFromImage(img);
        SetTextureFilter(textures[t], TEXTURE_FILTER_POINT);
        SetTextureWrap(textures[t], TEXTURE_WRAP_CLAMP);
    }
}

void ParticlesUnload(void)
{
    for (int t = 0; t < PARTICLE_COUNT; t++) UnloadTexture(textures[t]);
}

Texture2D ParticleTexture(ParticleType type) { return textures[type]; }
