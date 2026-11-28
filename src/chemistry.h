#ifndef CHEMISTRY_H
#define CHEMISTRY_H

#include "raylib.h"
#include "particles.h"
#include <stdbool.h>

/* ---------- atoms ---------- */

typedef enum { E_H, E_C, E_N, E_O, ELEMENT_COUNT } Element;

typedef struct {
    const char *name, *symbol;
    int protons, neutrons, electrons;   /* real counts (most common isotope) */
    Color color;                        /* classic ball-and-stick colours */
    Color ink;                          /* letter colour on top of it */
} ElementDef;

extern const ElementDef ELEMENTS[ELEMENT_COUNT];

/* ---------- molecules (the raw materials you can build) ---------- */

#define MAX_MOL_ATOMS 6
#define MOLECULE_COUNT 5

typedef struct {
    const char *name, *formula, *blurb;
    int difficulty;                     /* 1..3 */
    int atomCount;
    Element atoms[MAX_MOL_ATOMS];       /* build order */
    Vector2 layout[MAX_MOL_ATOMS];      /* drawing positions, in atom diameters */
    int bondCount;                      /* = photons needed to join the atoms */
    int bonds[MAX_MOL_ATOMS][2];
} MoleculeDef;

extern const MoleculeDef MOLECULES[MOLECULE_COUNT];

/* ---------- the player's building progress ---------- */

typedef struct {
    int molecule;
    int built;                          /* atoms finished so far, in build order */
    int parts[PARTICLE_COUNT];          /* zapped particles waiting to be used */
    bool done;
} Lab;

typedef enum { LAB_NOTHING, LAB_ATOM, LAB_MOLECULE } LabEvent;

void     LabStart(Lab *lab, int molecule);          /* keeps leftover parts */
int      LabNeed(const Lab *lab, ParticleType t);   /* how many more the current step needs */
LabEvent LabTryBuild(Lab *lab);                     /* builds at most one thing per call */
Element  LabCurrentAtom(const Lab *lab);            /* only valid while built < atomCount */
void     MoleculeTotals(int molecule, int *p, int *n, int *e);

/* built = how many atoms to draw solid; next = highlight atom index `built` */
void DrawMolecule(int molecule, Vector2 centre, float atomR, int built, bool next);
/* Same, also showing the electrons collected so far for the next atom as a fainter cloud. */
void DrawMoleculeEx(int molecule, Vector2 centre, float atomR, int built, bool next, int nextElectrons);
void DrawLabPanel(const Lab *lab, int quarks, Rectangle area);

#endif
