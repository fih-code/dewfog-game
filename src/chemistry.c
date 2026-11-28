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

void LabStart(Lab *lab, int molecule)
{
    lab->molecule = molecule;
    lab->built = 0;
    lab->done = false;
}

Element LabCurrentAtom(const Lab *lab)
{
    return MOLECULES[lab->molecule].atoms[lab->built];
}

static int AtomNeeds(Element el, ParticleType t)
{
    const ElementDef *d = &ELEMENTS[el];
    return t == P_PROTON ? d->protons : t == P_NEUTRON ? d->neutrons : t == P_ELECTRON ? d->electrons : 0;
}

int LabNeed(const Lab *lab, ParticleType t)
{
    const MoleculeDef *m = &MOLECULES[lab->molecule];
    if (lab->done) return 0;
    int need;
    if (lab->built < m->atomCount) need = AtomNeeds(LabCurrentAtom(lab), t);
    else                           need = t == P_PHOTON ? m->bondCount : 0;
    need -= lab->parts[t];
    return need > 0 ? need : 0;
}

LabEvent LabTryBuild(Lab *lab)
{
    const MoleculeDef *m = &MOLECULES[lab->molecule];
    if (lab->done) return LAB_NOTHING;
    if (lab->built < m->atomCount) {
        Element el = LabCurrentAtom(lab);
        if (LabNeed(lab, P_PROTON) || LabNeed(lab, P_NEUTRON) || LabNeed(lab, P_ELECTRON)) return LAB_NOTHING;
        lab->parts[P_PROTON]   -= ELEMENTS[el].protons;
        lab->parts[P_NEUTRON]  -= ELEMENTS[el].neutrons;
        lab->parts[P_ELECTRON] -= ELEMENTS[el].electrons;
        lab->built++;
        return LAB_ATOM;
    }
    if (LabNeed(lab, P_PHOTON)) return LAB_NOTHING;
    lab->parts[P_PHOTON] -= m->bondCount;
    lab->done = true;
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

void DrawMolecule(int molecule, Vector2 c, float r, int built, bool next)
{
    DrawMoleculeEx(molecule, c, r, built, next, -1);
}

void DrawMoleculeEx(int molecule, Vector2 c, float r, int built, bool next, int nextElectrons)
{
    const MoleculeDef *m = &MOLECULES[molecule];
    float unit = r * 2.2f, t = (float)GetTime();
    Vector2 pos[MAX_MOL_ATOMS];
    for (int i = 0; i < m->atomCount; i++)
        pos[i] = (Vector2){ c.x + m->layout[i].x * unit, c.y + m->layout[i].y * unit };

    bool joined = built >= m->atomCount;
    for (int b = 0; b < m->bondCount; b++) {
        int a = m->bonds[b][0], z = m->bonds[b][1];
        DrawLineEx(pos[a], pos[z], fmaxf(2.0f, r * 0.35f), joined ? MIST : ColorAlpha(MINT, 0.18f));
    }
    /* electron clouds go underneath, so neighbours' clouds overlap like real bonds */
    if (r >= 9) {
        for (int i = 0; i < m->atomCount; i++) {
            const ElementDef *el = &ELEMENTS[m->atoms[i]];
            if (i < built) DrawElectronCloud(pos[i], r, el->electrons, molecule * 16 + i, 1.0f);
            else if (next && i == built && nextElectrons > 0)   /* filling in as electrons are collected */
                DrawElectronCloud(pos[i], r, nextElectrons < el->electrons ? nextElectrons : el->electrons, molecule * 16 + i, 0.7f);
        }
    }
    for (int i = 0; i < m->atomCount; i++) {
        const ElementDef *el = &ELEMENTS[m->atoms[i]];
        const char *s = el->symbol;
        int fs = (int)(r * 1.1f);
        if (fs < 10) fs = 10;
        Vector2 tp = { pos[i].x - MeasureText(s, fs) / 2.0f, pos[i].y - fs / 2.0f + 1 };
        if (i < built) {
            DrawCircleV(pos[i], r, el->color);
            DrawCircleV((Vector2){ pos[i].x - r * 0.35f, pos[i].y - r * 0.35f }, r * 0.28f, ColorAlpha(WHITE, 0.45f));
            DrawText(s, (int)tp.x, (int)tp.y, fs, el->ink);
        } else {
            bool hl = next && i == built;
            float a = hl ? 0.55f + 0.45f * sinf(t * 5.0f) : 0.3f;
            DrawCircleV(pos[i], r, (Color){ 12, 24, 28, 255 });
            DrawCircleLinesV(pos[i], r, ColorAlpha(hl ? MINT : MIST, a));
            DrawText(s, (int)tp.x, (int)tp.y, fs, ColorAlpha(MIST, hl ? 0.8f : 0.3f));
        }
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

void DrawLabPanel(const Lab *lab, int quarks, Rectangle a)
{
    const MoleculeDef *m = &MOLECULES[lab->molecule];
    DrawRectangleRec(a, (Color){ 7, 13, 16, 215 });
    DrawRectangleLinesEx(a, 1.5f, ColorAlpha(MINT, 0.45f));

    int x = (int)a.x + 10, y = (int)a.y + 8;
    DrawText("BUILDING", x, y, 12, ColorAlpha(MINT, 0.7f));
    DrawText(TextFormat("%s  %s", m->name, m->formula), x, y + 15, 18, MIST);

    DrawMoleculeEx(lab->molecule, (Vector2){ a.x + a.width / 2, a.y + 82 }, 13, lab->built, true, lab->parts[P_ELECTRON]);

    y = (int)a.y + 130;
    if (lab->done) {
        DrawText("Finished!", x, y, 18, MINT);
        return;
    }
    if (lab->built < m->atomCount) {
        Element el = LabCurrentAtom(lab);
        const ElementDef *d = &ELEMENTS[el];
        DrawText(TextFormat("Next atom: %s", d->name), x, y, 16, MINT);
        y += 24;
        if (d->protons)   { PartRow(P_PROTON,   lab->parts[P_PROTON],   d->protons,   x, y); y += 22; }
        if (d->neutrons)  { PartRow(P_NEUTRON,  lab->parts[P_NEUTRON],  d->neutrons,  x, y); y += 22; }
        if (d->electrons) { PartRow(P_ELECTRON, lab->parts[P_ELECTRON], d->electrons, x, y); y += 22; }
    } else {
        DrawText("Join them with light!", x, y, 16, MINT);
        y += 24;
        PartRow(P_PHOTON, lab->parts[P_PHOTON], m->bondCount, x, y);
        y += 22;
    }
    DrawText(TextFormat("Quarks %d/3 -> free part", quarks), x, y + 4, 14, ColorAlpha(MIST, 0.55f));
}
