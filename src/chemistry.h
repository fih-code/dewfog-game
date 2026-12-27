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

/* What the team is building: one of the atoms, or one of the molecules. It can be changed
   at any time, and nothing collected is lost: parts and finished atoms stay in the lab. */
#define PROJECT_COUNT (ELEMENT_COUNT + MOLECULE_COUNT)
#define PROJECT_MOLECULE(m) (ELEMENT_COUNT + (m))

typedef struct {
    int project;                        /* 0..ELEMENT_COUNT-1: an atom; from there on: a molecule */
    int parts[PARTICLE_COUNT];          /* zapped particles waiting to be used */
    int atoms[ELEMENT_COUNT];           /* finished atoms waiting to be used */
} Lab;

typedef enum { LAB_NOTHING, LAB_ATOM, LAB_MOLECULE } LabEvent;

void     LabChoose(Lab *lab, int project);          /* keeps all parts and atoms */
int      LabMolecule(const Lab *lab);               /* the molecule being built, -1 if it's an atom */
int      LabAtom(const Lab *lab);                   /* the Element to make next, -1 if only light is missing */
unsigned LabAtomsReady(const Lab *lab);             /* bit i: the molecule's atom i is in stock */
int      LabNeed(const Lab *lab, ParticleType t);   /* how many more the current step needs */
LabEvent LabTryBuild(Lab *lab);                     /* builds at most one thing per call */
void     MoleculeTotals(int molecule, int *p, int *n, int *e);

#define ALL_ATOMS (~0u)
/* ready: bit i = draw atom i solid */
void DrawMolecule(int molecule, Vector2 centre, float atomR, unsigned ready);
/* Same, highlighting atom `next` (-1 = none) and showing the electrons collected for it as a fainter cloud. */
void DrawMoleculeEx(int molecule, Vector2 centre, float atomR, unsigned ready, int next, int nextElectrons);
/* One atom on its own, solid or (made = false) still to be built. */
void DrawAtom(Element el, Vector2 centre, float r, bool made, int nextElectrons);
void DrawLabPanel(const Lab *lab, Rectangle area);

#endif
