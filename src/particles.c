#include "particles.h"
#include "sprites_particles.h"   /* generated from particles.py by the Makefile */

const ParticleDef PARTICLES[PARTICLE_COUNT] = {
    [P_PROTON]   = { "Proton",   "Positive and bouncy. Atoms need protons!", { 224,  64,  64, 255 }, 3,  75, 210, 12,  8.0f, 0 },
    [P_NEUTRON]  = { "Neutron",  "Sleepy until slimed. Atoms need neutrons!", {  86, 176,  82, 255 }, 5,  95, 240, 13,  8.0f, 0 },
    [P_ELECTRON] = { "Electron", "Tiny and jittery. Atoms need electrons!", {  60, 130, 230, 255 }, 1, 150, 260,  8, 11.5f, 0 },
    [P_GLUON]    = { "Gluon",    "Sticky! It glues quarks together. Zap it for a heart.", { 230,  90, 170, 255 }, 3,  80, 200, 12,  8.0f, 0 },
    [P_UP]       = { "Up quark", "2 up and 1 down quark make a proton!", { 240, 140,  40, 255 }, 2,  95, 220, 11,  8.0f, 0 },
    [P_PHOTON]   = { "Photon",   "A spark of light. It joins atoms together!", { 250, 214,  60, 255 }, 1, 420, 300, 11,  8.0f, 0 },
    [P_NEUTRINO] = { "Electron neutrino", "Shy, and it keeps changing kind. Zap it for a lucky gift!", {  90, 220, 220, 255 }, 1,  55, 170, 10,  8.0f, 9 },
    [P_DOWN]     = { "Down quark", "1 up and 2 down quarks make a neutron!", { 60, 190, 160, 255 }, 2,  90, 220, 11,  8.0f, 0 },
    [P_STRANGE]  = { "Strange quark", "A heavier down quark. It soon turns into an up quark.", { 170, 200, 60, 255 }, 2, 85, 220, 12, 8.0f, 24 },
    [P_CHARM]    = { "Charm quark", "A heavier up quark. It soon turns into a strange quark.", { 245, 120, 150, 255 }, 3, 80, 220, 12, 8.0f, 22 },
    [P_BOTTOM]   = { "Bottom quark", "Very heavy! It soon turns into a charm quark.", { 120, 120, 230, 255 }, 4, 65, 220, 14, 8.0f, 20 },
    [P_TOP]      = { "Top quark", "The heaviest particle of all! Quick, before it turns into a bottom quark.", { 245, 200, 90, 255 }, 6, 55, 240, 16, 8.0f, 16 },
    [P_MUON]     = { "Muon", "Like an electron, but 207 times heavier. It turns into an electron.", { 110, 100, 235, 255 }, 2, 120, 240, 10, 8.0f, 22 },
    [P_TAU]      = { "Tau", "The heaviest cousin of the electron. It turns into a muon.", { 165, 90, 225, 255 }, 3, 95, 240, 12, 8.0f, 18 },
    [P_NU_MU]    = { "Muon neutrino", "Passes through walls, and keeps changing kind!", { 130, 160, 250, 255 }, 1, 55, 170, 10, 8.0f, 9 },
    [P_NU_TAU]   = { "Tau neutrino", "Billions of neutrinos fly through you every second!", { 200, 150, 250, 255 }, 1, 55, 170, 10, 8.0f, 9 },
    [P_W]        = { "W boson", "It can turn neutrons into protons, and back. That helps the Sun shine!", { 235, 100, 80, 255 }, 4, 70, 230, 14, 8.0f, 20 },
    [P_Z]        = { "Z boson", "Heavy, with no charge. It bursts into two parts!", { 110, 180, 215, 255 }, 4, 70, 230, 14, 8.0f, 20 },
    [P_HIGGS]    = { "Higgs boson", "The most famous one! Its field gives other particles their mass.", { 250, 240, 200, 255 }, 6, 45, 200, 17, 8.0f, 24 },
};

int ParticleDecay(ParticleType t)
{
    switch (t) {
    case P_TOP:     return P_BOTTOM;
    case P_BOTTOM:  return P_CHARM;
    case P_CHARM:   return P_STRANGE;
    case P_STRANGE: return P_UP;
    case P_TAU:     return P_MUON;
    case P_MUON:    return P_ELECTRON;
    case P_W:       return P_ELECTRON;
    case P_Z:       return P_NEUTRINO;
    case P_HIGGS:   return P_PHOTON;
    default:        return -1;
    }
}

int ParticleDecaySteps(ParticleType t)
{
    int n = 0;
    for (int d = ParticleDecay(t); d >= 0; d = ParticleDecay((ParticleType)d)) n++;
    return n;
}

/* Only the pictures' size matters: the game paints over them when it starts (spark.c). */
static const unsigned int *Sprite(ParticleType t)
{
    switch (t) {
    case P_PROTON:   return sprite_proton;
    case P_NEUTRON:  return sprite_neutron;
    case P_ELECTRON: case P_MUON: case P_TAU: return sprite_electron;
    case P_GLUON:    return sprite_gluon;
    case P_NEUTRINO: case P_NU_MU: case P_NU_TAU: return sprite_neutrino;
    case P_PHOTON: case P_W: case P_Z: case P_HIGGS: return sprite_photon;
    default:         return sprite_quark;
    }
}

static Texture2D textures[PARTICLE_COUNT];

void ParticlesLoad(void)
{
    static Color pixels[PARTICLE_W * PARTICLE_H];
    for (int t = 0; t < PARTICLE_COUNT; t++) {
        for (int i = 0; i < PARTICLE_W * PARTICLE_H; i++) {
            unsigned int v = Sprite((ParticleType)t)[i];   /* 0xAARRGGBB */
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
