#include "menu.h"
#include "build.h"
#include "raymath.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MINT (Color){ 159, 232, 219, 255 }
#define MIST (Color){ 223, 240, 236, 255 }
#define WARN (Color){ 255, 120, 120, 255 }

enum { ROW_ATOMS, ROW_MOLECULES, ROW_SUPPLIES, ROWS };

static int Cols(int row) { return row == ROW_ATOMS ? ELEMENT_COUNT : row == ROW_MOLECULES ? MOLECULE_COUNT : SUPPLY_COUNT; }

static int PickAt(int row, int col)
{
    return row == ROW_ATOMS ? PICK_PROJECT(col) : row == ROW_MOLECULES ? PICK_PROJECT(PROJECT_MOLECULE(col)) : PICK_SUPPLY(col);
}

void MenuOpen(BuildMenu *m, const Sim *s, int player)
{
    int mol = LabMolecule(&s->lab);
    *m = (BuildMenu){ .open = true, .player = player, .row = mol >= 0 ? ROW_MOLECULES : ROW_ATOMS, .col = mol >= 0 ? mol : s->lab.project };
}

void MenuMove(BuildMenu *m, int dx, int dy)
{
    if (dy) {   /* stay about as far along when the rows have different lengths */
        float along = (m->col + 0.5f) / Cols(m->row);
        m->row = (m->row + ROWS + dy) % ROWS;
        m->col = (int)(along * Cols(m->row));
    }
    if (dx) m->col = (m->col + Cols(m->row) + dx) % Cols(m->row);
}

int MenuPick(const BuildMenu *m) { return PickAt(m->row, m->col); }

bool SupplyPossible(const Sim *s, int kind)
{
    const SupplyDef *d = &SUPPLIES[kind];
    if (s->supply[kind] > 0) return true;
    for (int m = 0; m < MOLECULE_COUNT; m++) if (SimStock(s, m) < d->molecules[m]) return false;
    for (int e = 0; e < ELEMENT_COUNT; e++)  if (s->lab.atoms[e] < d->atoms[e]) return false;
    return true;
}

static void Add(char *b, size_t size, const char *sep, const char *text)
{
    size_t n = strlen(b);
    snprintf(b + n, size - n, "%s%s", n ? sep : "", text);
}

const char *SupplyRecipe(int kind)
{
    static char b[96];
    b[0] = 0;
    for (int e = 0; e < ELEMENT_COUNT; e++)
        if (SUPPLIES[kind].atoms[e]) Add(b, sizeof b, " + ", TextFormat("%d %s atom", SUPPLIES[kind].atoms[e], ELEMENTS[e].name));
    for (int m = 0; m < MOLECULE_COUNT; m++)
        if (SUPPLIES[kind].molecules[m]) Add(b, sizeof b, " + ", TextFormat("%d %s", SUPPLIES[kind].molecules[m], MOLECULES[m].formula));
    return b;
}

static const char *Leaves(int kind)
{
    static char b[64];
    b[0] = 0;
    for (int m = 0; m < MOLECULE_COUNT; m++)
        if (SUPPLIES[kind].gives[m]) Add(b, sizeof b, " + ", TextFormat("%d %s", SUPPLIES[kind].gives[m], MOLECULES[m].formula));
    return b;
}

/* What a molecule (or atom) is good for: "Water bottle, Sugar plant, Ice block". */
static const char *UsedFor(int molecule, int atom)
{
    static char b[200];
    b[0] = 0;
    for (int k = 0; k < SUPPLY_COUNT; k++)
        if (molecule >= 0 ? SUPPLIES[k].molecules[molecule] : SUPPLIES[k].atoms[atom]) Add(b, sizeof b, ", ", SUPPLIES[k].name);
    for (int k = 0; k < BLOCK_KINDS; k++) if (molecule >= 0 && BLOCKS[k].recipe[molecule]) Add(b, sizeof b, ", ", BLOCKS[k].name);
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        bool in = false;
        for (int i = 0; i < MOLECULES[m].atomCount; i++) in |= atom >= 0 && MOLECULES[m].atoms[i] == (Element)atom;
        if (in) Add(b, sizeof b, ", ", MOLECULES[m].name);
    }
    return b;
}

/* ---------- little pictures ---------- */

static void NeedIcon(int need, Vector2 c, float r, Color col)
{
    switch (need) {
    case NEED_AIR:      /* three puffs */
        DrawCircleV((Vector2){ c.x - r * 0.45f, c.y + r * 0.2f }, r * 0.45f, col);
        DrawCircleV((Vector2){ c.x + r * 0.45f, c.y + r * 0.2f }, r * 0.45f, col);
        DrawCircleV((Vector2){ c.x, c.y - r * 0.25f }, r * 0.55f, col);
        break;
    case NEED_WATER:    /* a drop */
        DrawCircleV((Vector2){ c.x, c.y + r * 0.3f }, r * 0.6f, col);
        DrawTriangle((Vector2){ c.x, c.y - r }, (Vector2){ c.x - r * 0.55f, c.y + r * 0.1f }, (Vector2){ c.x + r * 0.55f, c.y + r * 0.1f }, col);
        break;
    case NEED_FOOD:     /* a sprout */
        DrawLineEx((Vector2){ c.x, c.y + r }, (Vector2){ c.x, c.y - r * 0.2f }, fmaxf(1.5f, r * 0.2f), col);
        DrawEllipse((int)(c.x - r * 0.45f), (int)(c.y - r * 0.3f), r * 0.5f, r * 0.3f, col);
        DrawEllipse((int)(c.x + r * 0.45f), (int)(c.y - r * 0.5f), r * 0.5f, r * 0.3f, col);
        break;
    default:            /* a flame */
        DrawCircleV((Vector2){ c.x, c.y + r * 0.35f }, r * 0.6f, col);
        DrawTriangle((Vector2){ c.x + r * 0.1f, c.y - r }, (Vector2){ c.x - r * 0.58f, c.y + r * 0.25f }, (Vector2){ c.x + r * 0.58f, c.y + r * 0.25f }, col);
        DrawCircleV((Vector2){ c.x, c.y + r * 0.5f }, r * 0.28f, ColorAlpha((Color){ 255, 240, 170, 255 }, col.a / 255.0f));
        break;
    }
}

static void Bar(Rectangle r, float f, Color col, bool low)
{
    float blink = low && fmodf((float)GetTime(), 0.6f) < 0.3f ? 1.0f : 0.6f;
    DrawRectangleRounded(r, 0.5f, 6, (Color){ 7, 13, 16, 220 });
    if (f > 0.02f) DrawRectangleRounded((Rectangle){ r.x + 2, r.y + 2, (r.width - 4) * f, r.height - 4 }, 0.5f, 6, col);
    DrawRectangleRoundedLinesEx(r, 0.5f, 6, 1.5f, ColorAlpha(low ? WARN : col, blink));
}

void NeedsDraw(const Sim *s, int x, int y)
{
    for (int k = 0; k < NEED_COUNT; k++, x += 118) {
        const NeedDef *d = &NEEDS[k];
        bool low = s->need[k] < NEED_LOW;
        NeedIcon(k, (Vector2){ x + 10.0f, y + 10.0f }, 9, d->color);
        Rectangle r = { x + 24.0f, (float)y + 2, 82, 16 };
        Bar(r, s->need[k], ColorAlpha(d->color, 0.75f), low);
        DrawText(d->name, (int)(r.x + (r.width - MeasureText(d->name, 10)) / 2), y + 5, 10, WHITE);
    }
}

/* ---------- the menu ---------- */

static void Fit(const char *text, int cx, int y, int fs, int width, Color col)
{
    while (MeasureText(text, fs) > width && fs > 10) fs--;
    DrawText(text, cx - MeasureText(text, fs) / 2, y, fs, col);
}

int MenuDraw(BuildMenu *m, const Sim *s, int sw, int sh, const char *hint)
{
    static const char *const TITLES[ROWS] = { "ATOMS", "MOLECULES", "STAY ALIVE" };
    static const int CARD_H[ROWS] = { 98, 138, 118 };
    int clicked = 0;
    float t = (float)GetTime();
    float w = fminf(sw - 40.0f, 1000), h = 600;
    Rectangle box = { (sw - w) / 2, fmaxf(8, (sh - h) / 2), w, h };
    DrawRectangle(0, 0, sw, sh, (Color){ 7, 13, 16, 150 });
    DrawRectangleRounded(box, 0.04f, 8, (Color){ 11, 23, 27, 248 });
    DrawRectangleRoundedLinesEx(box, 0.04f, 8, 2, MINT);
    DrawText("What will you build?", (int)box.x + 22, (int)box.y + 14, 28, MIST);
    NeedsDraw(s, (int)(box.x + w) - 22 - 4 * 118 + 12, (int)box.y + 18);

    Vector2 mouse = GetMousePosition();
    bool moved = GetMouseDelta().x != 0 || GetMouseDelta().y != 0;
    int y = (int)box.y + 56;
    for (int row = 0; row < ROWS; row++) {
        DrawText(TITLES[row], (int)box.x + 22, y, 14, ColorAlpha(MINT, 0.8f));
        y += 19;
        int n = Cols(row), gap = 10;
        float cw = (w - 44 - (n - 1) * gap) / n, ch = (float)CARD_H[row];
        for (int i = 0; i < n; i++) {
            Rectangle r = { box.x + 22 + i * (cw + gap), (float)y, cw, ch };
            if (CheckCollisionPointRec(mouse, r)) {
                if (moved) { m->row = row; m->col = i; }
                if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { m->row = row; m->col = i; clicked = PickAt(row, i); }
            }
            bool on = m->row == row && m->col == i;
            int project = row == ROW_ATOMS ? i : row == ROW_MOLECULES ? PROJECT_MOLECULE(i) : -1;
            bool now = project == s->lab.project, can = row != ROW_SUPPLIES || SupplyPossible(s, i);
            Color edge = row == ROW_SUPPLIES ? NEEDS[SUPPLIES[i].need].color : MINT;
            DrawRectangleRounded(r, 0.1f, 6, on ? (Color){ 30, 60, 64, 255 } : (Color){ 17, 33, 38, 255 });
            DrawRectangleRoundedLinesEx(r, 0.1f, 6, on ? 3 : 1, ColorAlpha(edge, on ? 1 : now ? 0.8f : 0.25f));
            int cx = (int)(r.x + cw / 2);
            float bob = on ? sinf(t * 3) * 2 : 0;
            if (row == ROW_ATOMS) {
                DrawAtom((Element)i, (Vector2){ r.x + 48, r.y + ch / 2 + bob }, 17, true, 0);
                DrawText(ELEMENTS[i].name, (int)r.x + 96, (int)r.y + 26, 20, MIST);
                DrawText(TextFormat("%d in stock", s->lab.atoms[i]), (int)r.x + 96, (int)r.y + 52, 14,
                         s->lab.atoms[i] ? MINT : ColorAlpha(MIST, 0.5f));
            } else if (row == ROW_MOLECULES) {
                DrawMolecule(i, (Vector2){ (float)cx, r.y + 52 + bob }, 11, ALL_ATOMS);
                Fit(TextFormat("%s  %s", MOLECULES[i].name, MOLECULES[i].formula), cx, (int)r.y + 98, 16, (int)cw - 12, MIST);
                Fit(TextFormat("%d in stock", SimStock(s, i)), cx, (int)r.y + 118, 14, (int)cw - 12, SimStock(s, i) > 0 ? MINT : ColorAlpha(MIST, 0.5f));
            } else {
                const SupplyDef *d = &SUPPLIES[i];
                NeedIcon(d->need, (Vector2){ (float)cx, r.y + 27 + bob }, 15, ColorAlpha(edge, can ? 1 : 0.4f));
                Fit(d->name, cx, (int)r.y + 52, 16, (int)cw - 12, ColorAlpha(MIST, can ? 1 : 0.6f));
                if (s->supply[i]) Fit(TextFormat("%d ready", s->supply[i]), cx, (int)r.y + 74, 14, (int)cw - 12, MINT);
                else              Fit(SupplyRecipe(i), cx, (int)r.y + 74, 14, (int)cw - 12, can ? MINT : ColorAlpha(MIST, 0.6f));
                Fit(TextFormat("+%d%% %s", (int)(d->fill * 100), NEEDS[d->need].name), cx, (int)r.y + 95, 13, (int)cw - 12, ColorAlpha(edge, can ? 0.9f : 0.5f));
            }
            if (now) {
                int tw = MeasureText("building", 10);
                DrawRectangleRounded((Rectangle){ r.x + cw - tw - 14, r.y + 5, tw + 10.0f, 15 }, 0.6f, 6, MINT);
                DrawText("building", (int)(r.x + cw) - tw - 9, (int)r.y + 8, 10, (Color){ 11, 23, 27, 255 });
            }
        }
        y += CARD_H[row] + 11;
    }

    /* about the highlighted one */
    int cx = (int)(box.x + w / 2), tw = (int)w - 44;
    if (m->row == ROW_SUPPLIES) {
        const SupplyDef *d = &SUPPLIES[m->col];
        const char *left = Leaves(m->col);
        Fit(d->blurb, cx, y + 2, 18, tw, MINT);
        Fit(TextFormat("%s makes %d portions.%s%s", SupplyRecipe(m->col), d->portions, left[0] ? "  You get back " : "", left), cx, y + 27, 16, tw, ColorAlpha(MIST, 0.85f));
    } else if (m->row == ROW_MOLECULES) {
        int p, n, e;
        MoleculeTotals(m->col, &p, &n, &e);
        Fit(TextFormat("%s  Good for: %s.", MOLECULES[m->col].blurb, UsedFor(m->col, -1)), cx, y + 2, 18, tw, MINT);
        Fit(TextFormat("From scratch: %d protons, %d neutrons, %d electrons and %d light to join the atoms.", p, n, e, MOLECULES[m->col].bondCount),
            cx, y + 27, 16, tw, ColorAlpha(MIST, 0.85f));
    } else {
        const ElementDef *d = &ELEMENTS[m->col];
        Fit(TextFormat("Good for: %s.", UsedFor(-1, m->col)), cx, y + 2, 18, tw, MINT);
        Fit(d->neutrons ? TextFormat("One atom: %d protons, %d neutrons and %d electrons.", d->protons, d->neutrons, d->electrons)
                        : "One atom: 1 proton and 1 electron. The smallest atom there is!", cx, y + 27, 16, tw, ColorAlpha(MIST, 0.85f));
    }
    Fit(hint, cx, (int)(box.y + h) - 24, 15, tw, ColorAlpha(MINT, 0.6f));
    return clicked;
}
