#ifndef MENU_H
#define MENU_H

/* The build menu, open to anyone at any time: a row of atoms, a row of molecules and a
 * row of supplies for staying alive. And the four bars that show how the team is doing.
 * Drawing and choosing only: the choice itself goes to the sim as a player's `pick`. */

#include "raylib.h"
#include "sim.h"

typedef struct {
    bool open;
    int player;      /* which player on this computer opened it */
    int row, col;    /* 0 atoms, 1 molecules, 2 supplies */
} BuildMenu;

void MenuOpen(BuildMenu *m, const Sim *s, int player);   /* starts on what's being built now */
void MenuMove(BuildMenu *m, int dx, int dy);
int  MenuPick(const BuildMenu *m);                       /* the highlighted card, as a PlayerInput pick */
/* Draw it. With the mouse: hovering highlights, and a click returns that card's pick (else 0). */
int  MenuDraw(BuildMenu *m, const Sim *s, int sw, int sh, const char *hint);

bool SupplyPossible(const Sim *s, int kind);             /* a portion is ready, or there's stock to make one */
const char *SupplyRecipe(int kind);                      /* "1 CO2 + 1 H2O" */

void NeedsDraw(const Sim *s, int x, int y);              /* the four bars, 4 x 118 wide and 22 high */

#endif
