#include "slime.h"

const SlimeDef SLIMES[SLIME_COUNT] = {
    [SLIME_GREEN]  = { "Green goo", "Good old green goo. It works on everything!",
                       { 150, 240, 110, 255 }, {  50, 120,  50, 255 } },
    [SLIME_PLUS]   = { "Red + slime", "Plus charge! Opposites attract: it pulls in electrons, but pushes protons away.",
                       { 255, 110, 100, 255 }, { 140,  40,  40, 255 } },
    [SLIME_MINUS]  = { "Blue - slime", "Minus charge! Opposites attract: it pulls in protons, but pushes electrons away.",
                       {  90, 170, 255, 255 }, {  30,  70, 150, 255 } },
    [SLIME_STICKY] = { "Yellow sticky slime", "Extra sticky! Great on particles with no charge: neutrons, photons, neutrinos.",
                       { 255, 215,  70, 255 }, { 150, 110,  20, 255 } },
};

int ParticleCharge(ParticleType t)
{
    switch (t) {   /* only the sign matters here (a quark's real charge is +2/3 or -1/3) */
    case P_PROTON: case P_UP: case P_CHARM: case P_TOP: case P_W:                             return 1;
    case P_ELECTRON: case P_MUON: case P_TAU: case P_DOWN: case P_STRANGE: case P_BOTTOM:     return -1;
    default:                                                                                 return 0;
    }
}

SlimeEffect SlimeEffectOn(SlimeKind k, ParticleType t)
{
    int q = ParticleCharge(t);
    switch (k) {
    case SLIME_PLUS:   return q < 0 ? SLIME_GOOD : q > 0 ? SLIME_REPELLED : SLIME_NORMAL;
    case SLIME_MINUS:  return q > 0 ? SLIME_GOOD : q < 0 ? SLIME_REPELLED : SLIME_NORMAL;
    case SLIME_STICKY: return (t == P_NEUTRON || t == P_PHOTON || IsNeutrino(t) || t == P_Z || t == P_HIGGS) ? SLIME_GOOD : SLIME_NORMAL;
    default:           return SLIME_NORMAL;
    }
}
