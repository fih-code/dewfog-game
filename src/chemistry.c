#include "chemistry.h"
#include <math.h>

const ElementDef ELEMENTS[ELEMENT_COUNT] = {
    [E_H] = { "Hydrogen", "H", 1, 0, 1, { 236, 242, 242, 255 }, {  20,  30,  34, 255 } },
    [E_C] = { "Carbon",   "C", 6, 6, 6, {  96,  96, 108, 255 }, { 236, 242, 242, 255 } },
    [E_N] = { "Nitrogen", "N", 7, 7, 7, {  84, 128, 236, 255 }, { 236, 242, 242, 255 } },
    [E_O] = { "Oxygen",   "O", 8, 8, 8, { 226,  76,  76, 255 }, { 236, 242, 242, 255 } },
};

/* Easiest atoms first so kids get an early win. */
const MoleculeDef MOLECULES[MOLECULE_COUNT] = {
    { "Water", "H2O", "Every living thing needs it!", 1,
      3, { E_H, E_H, E_O }, { { -0.8f, 0.55f }, { 0.8f, 0.55f }, { 0, -0.1f } },
      2, { { 0, 2 }, { 1, 2 } } },
    { "Methane", "CH4", "A gas that cooks food and heats homes.", 2,
      5, { E_H, E_H, E_H, E_H, E_C },
      { { -0.8f, -0.8f }, { 0.8f, -0.8f }, { -0.8f, 0.8f }, { 0.8f, 0.8f }, { 0, 0 } },
      4, { { 0, 4 }, { 1, 4 }, { 2, 4 }, { 3, 4 } } },
    { "Ammonia", "NH3", "Helps plants grow big and strong.", 2,
      4, { E_H, E_H, E_H, E_N }, { { -0.95f, 0.55f }, { 0.95f, 0.55f }, { 0, 0.95f }, { 0, -0.3f } },
      3, { { 0, 3 }, { 1, 3 }, { 2, 3 } } },
    { "Oxygen", "O2", "The air we breathe in.", 3,
      2, { E_O, E_O }, { { -0.5f, 0 }, { 0.5f, 0 } },
      1, { { 0, 1 } } },
    { "Carbon dioxide", "CO2", "Plants eat it to make sugar.", 3,
      3, { E_C, E_O, E_O }, { { 0, 0 }, { -1.05f, 0 }, { 1.05f, 0 } },
      2, { { 0, 1 }, { 0, 2 } } },
};

void LabChoose(Lab *lab, int project) { lab->project = project; }

int LabMolecule(const Lab *lab) { return lab->project >= ELEMENT_COUNT ? lab->project - ELEMENT_COUNT : -1; }

unsigned LabAtomsReady(const Lab *lab)
{
    int mol = LabMolecule(lab), left[ELEMENT_COUNT];
    unsigned ready = 0;
    if (mol < 0) return 0;
    for (int e = 0; e < ELEMENT_COUNT; e++) left[e] = lab->atoms[e];
    for (int i = 0; i < MOLECULES[mol].atomCount; i++)
        if (left[MOLECULES[mol].atoms[i]]-- > 0) ready |= 1u << i;
    return ready;
}

/* The first of the molecule's atoms that isn't in stock, or -1. */
static int NextAtomIndex(const Lab *lab)
{
    int mol = LabMolecule(lab);
    if (mol < 0) return -1;
    unsigned ready = LabAtomsReady(lab);
    for (int i = 0; i < MOLECULES[mol].atomCount; i++) if (!(ready & (1u << i))) return i;
    return -1;
}

int LabAtom(const Lab *lab)
{
    int mol = LabMolecule(lab);
    if (mol < 0) return lab->project;
    int i = NextAtomIndex(lab);
    return i < 0 ? -1 : (int)MOLECULES[mol].atoms[i];
}

static int AtomNeeds(Element el, ParticleType t)
{
    const ElementDef *d = &ELEMENTS[el];
    return t == P_PROTON ? d->protons : t == P_NEUTRON ? d->neutrons : t == P_ELECTRON ? d->electrons : 0;
}

int LabNeed(const Lab *lab, ParticleType t)
{
    int el = LabAtom(lab), need;
    if (el >= 0) need = AtomNeeds((Element)el, t);
    else         need = t == P_PHOTON ? MOLECULES[LabMolecule(lab)].bondCount : 0;
    need -= lab->parts[t];
    return need > 0 ? need : 0;
}

LabEvent LabTryBuild(Lab *lab)
{
    int el = LabAtom(lab);
    if (el >= 0) {
        if (LabNeed(lab, P_PROTON) || LabNeed(lab, P_NEUTRON) || LabNeed(lab, P_ELECTRON)) return LAB_NOTHING;
        lab->parts[P_PROTON]   -= ELEMENTS[el].protons;
        lab->parts[P_NEUTRON]  -= ELEMENTS[el].neutrons;
        lab->parts[P_ELECTRON] -= ELEMENTS[el].electrons;
        lab->atoms[el]++;
        return LAB_ATOM;
    }
    if (LabNeed(lab, P_PHOTON)) return LAB_NOTHING;
    const MoleculeDef *m = &MOLECULES[LabMolecule(lab)];
    lab->parts[P_PHOTON] -= m->bondCount;
    for (int i = 0; i < m->atomCount; i++) lab->atoms[m->atoms[i]]--;
    return LAB_MOLECULE;
}

void MoleculeTotals(int molecule, int *p, int *n, int *e)
{
    const MoleculeDef *m = &MOLECULES[molecule];
    *p = *n = *e = 0;
    for (int i = 0; i < m->atomCount; i++) {
        *p += ELEMENTS[m->atoms[i]].protons;
        *n += ELEMENTS[m->atoms[i]].neutrons;
        *e += ELEMENTS[m->atoms[i]].electrons;
    }
}

/* ---------- drawing ---------- */

#define MINT (Color){ 159, 232, 219, 255 }
#define MIST (Color){ 223, 240, 236, 255 }

#define ELECTRON_BLUE (Color){ 110, 170, 255, 255 }

static float Hash01(unsigned n)
{
    n = (n ^ 61u) ^ (n >> 16);
    n *= 9u;
    n ^= n >> 4;
    n *= 0x27d4eb2du;
    n ^= n >> 15;
    return (n & 0xffffff) / (float)0x1000000;
}

/* An electron isn't a little ball on a ring: it's a cloud of places it might be.
   Draw each electron as a swarm of speckles that keep jumping around, thickest
   near the atom and fading outwards. The first 2 electrons fill an inner shell,
   the rest a wider outer one. `count` is how many electrons; `alpha` dims it. */
static void DrawElectronCloud(Vector2 at, float r, int count, int salt, float alpha)
{
    if (count <= 0) return;
    float t = (float)GetTime();
    int inner = count < 2 ? count : 2;
    DrawCircleGradient((int)at.x, (int)at.y, r * (count > 2 ? 2.3f : 1.9f), ColorAlpha(ELECTRON_BLUE, 0.22f * alpha), ColorAlpha(ELECTRON_BLUE, 0));
    unsigned frame = (unsigned)(t * 14.0f);   /* new guesses ~14 times a second */
    for (int e = 0; e < count; e++) {
        bool outer = e >= inner;
        float shell = outer ? 1.95f : 1.35f;
        for (int k = 0; k < 9; k++) {
            unsigned id = (unsigned)(salt * 977 + e * 131 + k * 17) + frame * 7919u;
            float ang = Hash01(id) * 2.0f * PI;
            /* two randoms averaged: most speckles near the shell, a few further out */
            float spread = (Hash01(id + 1) + Hash01(id + 2) - 1.0f) * 0.7f;
            float d = r * (shell + spread);
            if (d < r * 1.08f) d = r * 1.08f;   /* stay outside the nucleus */
            Vector2 p = { at.x + cosf(ang) * d, at.y + sinf(ang) * d };
            float a = (0.35f + 0.45f * Hash01(id + 3)) * alpha;
            DrawCircleV(p, fmaxf(1.0f, r * 0.09f), ColorAlpha(ELECTRON_BLUE, a));
        }
    }
}

/* A finished atom: a shiny ball with its letter. */
static void SolidAtom(const ElementDef *el, Vector2 p, float r)
{
    int fs = (int)(r * 1.1f) < 10 ? 10 : (int)(r * 1.1f);
    DrawCircleV(p, r, el->color);
    DrawCircleV((Vector2){ p.x - r * 0.35f, p.y - r * 0.35f }, r * 0.28f, ColorAlpha(WHITE, 0.45f));
    DrawText(el->symbol, (int)(p.x - MeasureText(el->symbol, fs) / 2.0f), (int)(p.y - fs / 2.0f + 1), fs, el->ink);
}

/* One still to be built: an outline, pulsing if it's the next one. */
static void EmptyAtom(const ElementDef *el, Vector2 p, float r, bool next)
{
    int fs = (int)(r * 1.1f) < 10 ? 10 : (int)(r * 1.1f);
    float a = next ? 0.55f + 0.45f * sinf((float)GetTime() * 5.0f) : 0.3f;
    DrawCircleV(p, r, (Color){ 12, 24, 28, 255 });
    DrawCircleLinesV(p, r, ColorAlpha(next ? MINT : MIST, a));
    DrawText(el->symbol, (int)(p.x - MeasureText(el->symbol, fs) / 2.0f), (int)(p.y - fs / 2.0f + 1), fs,
             ColorAlpha(MIST, next ? 0.8f : 0.3f));
}

void DrawAtom(Element e, Vector2 c, float r, bool made, int nextElectrons)
{
    const ElementDef *el = &ELEMENTS[e];
    if (made) DrawElectronCloud(c, r, el->electrons, 900 + e, 1.0f);
    else if (nextElectrons > 0) DrawElectronCloud(c, r, nextElectrons < el->electrons ? nextElectrons : el->electrons, 900 + e, 0.7f);
    if (made) SolidAtom(el, c, r); else EmptyAtom(el, c, r, true);
}

void DrawMolecule(int molecule, Vector2 c, float r, unsigned ready) { DrawMoleculeEx(molecule, c, r, ready, -1, -1); }

void DrawMoleculeEx(int molecule, Vector2 c, float r, unsigned ready, int next, int nextElectrons)
{
    const MoleculeDef *m = &MOLECULES[molecule];
    float unit = r * 2.2f;
    Vector2 pos[MAX_MOL_ATOMS];
    bool joined = true;
    for (int i = 0; i < m->atomCount; i++) {
        pos[i] = (Vector2){ c.x + m->layout[i].x * unit, c.y + m->layout[i].y * unit };
        joined &= (ready >> i) & 1;
    }
    for (int b = 0; b < m->bondCount; b++) {
        int a = m->bonds[b][0], z = m->bonds[b][1];
        DrawLineEx(pos[a], pos[z], fmaxf(2.0f, r * 0.35f), joined ? MIST : ColorAlpha(MINT, 0.18f));
    }
    /* electron clouds go underneath, so neighbours' clouds overlap like real bonds */
    if (r >= 9) {
        for (int i = 0; i < m->atomCount; i++) {
            const ElementDef *el = &ELEMENTS[m->atoms[i]];
            if ((ready >> i) & 1) DrawElectronCloud(pos[i], r, el->electrons, molecule * 16 + i, 1.0f);
            else if (i == next && nextElectrons > 0)   /* filling in as electrons are collected */
                DrawElectronCloud(pos[i], r, nextElectrons < el->electrons ? nextElectrons : el->electrons, molecule * 16 + i, 0.7f);
        }
    }
    for (int i = 0; i < m->atomCount; i++) {
        if ((ready >> i) & 1) SolidAtom(&ELEMENTS[m->atoms[i]], pos[i], r);
        else                  EmptyAtom(&ELEMENTS[m->atoms[i]], pos[i], r, i == next);
    }
}

static void PartRow(ParticleType t, int have, int need, int x, int y)
{
    Texture2D tex = ParticleTexture(t);
    float scale = 18.0f / tex.height;
    DrawTextureEx(tex, (Vector2){ (float)x, (float)y }, 0, scale, WHITE);
    if (have > need) have = need;
    bool ok = have >= need;
    DrawText(TextFormat("%s  %d/%d", PARTICLES[t].name, have, need), x + 26, y + 2, 16,
             ok ? MINT : ColorAlpha(MIST, 0.85f));
}

void DrawLabPanel(const Lab *lab, Rectangle a)
{
    int mol = LabMolecule(lab), el = LabAtom(lab);
    DrawRectangleRec(a, (Color){ 7, 13, 16, 215 });
    DrawRectangleLinesEx(a, 1.5f, ColorAlpha(MINT, 0.45f));

    int x = (int)a.x + 10, y = (int)a.y + 8;
    DrawText("BUILDING", x, y, 12, ColorAlpha(MINT, 0.7f));
    Vector2 mid = { a.x + a.width / 2, a.y + 82 };
    if (mol >= 0) {
        DrawText(TextFormat("%s  %s", MOLECULES[mol].name, MOLECULES[mol].formula), x, y + 15, 18, MIST);
        DrawMoleculeEx(mol, mid, 13, LabAtomsReady(lab), NextAtomIndex(lab), lab->parts[P_ELECTRON]);
    } else {
        DrawText(TextFormat("%s atoms", ELEMENTS[el].name), x, y + 15, 18, MIST);
        DrawAtom((Element)el, mid, 20, false, lab->parts[P_ELECTRON]);
    }

    y = (int)a.y + 130;
    if (el >= 0) {
        const ElementDef *d = &ELEMENTS[el];
        DrawText(TextFormat("Next atom: %s", d->name), x, y, 16, MINT);
        y += 24;
        if (d->protons)   { PartRow(P_PROTON,   lab->parts[P_PROTON],   d->protons,   x, y); y += 22; }
        if (d->neutrons)  { PartRow(P_NEUTRON,  lab->parts[P_NEUTRON],  d->neutrons,  x, y); y += 22; }
        if (d->electrons) { PartRow(P_ELECTRON, lab->parts[P_ELECTRON], d->electrons, x, y); y += 22; }
    } else {
        DrawText("Join them with light!", x, y, 16, MINT);
        y += 24;
        PartRow(P_PHOTON, lab->parts[P_PHOTON], MOLECULES[mol].bondCount, x, y);
        y += 22;
    }
    if (lab->parts[P_UP] || lab->parts[P_DOWN])
        DrawText(TextFormat("Quarks: %d up  %d down", lab->parts[P_UP], lab->parts[P_DOWN]), x, y + 4, 14, ColorAlpha(MIST, 0.55f));
}
