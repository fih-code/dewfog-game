#ifndef KEYMAP_H
#define KEYMAP_H

/* Which keyboard keys do what, for the three ways of sharing the keyboard:
 * one player alone, and player 1 and player 2 when two share it. Players change
 * them on the Controls screen; they are saved in keys.cfg next to the game.
 * Only this computer's keys: nothing here touches the game rules. */

#include <stdbool.h>

/* LAYOUT_PAD holds gamepad buttons instead of keys. Every gamepad uses it: gamepad 1
   is Player 1 (or the one player) and gamepad 2 is Player 2. */
typedef enum { LAYOUT_SOLO, LAYOUT_P1, LAYOUT_P2, LAYOUT_PAD, LAYOUT_COUNT } KeyLayout;

typedef enum {
    ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT,
    ACT_ZAP,        /* hold to sling slime (also: come back after a bump-out) */
    ACT_OBSERVE,    /* freeze the particles around you */
    ACT_BUILD,      /* place a block, or pick one up */
    ACT_CYCLE,      /* choose the next kind of block */
    ACT_MENU,       /* open the build menu: atoms, molecules and supplies */
    ACT_COUNT
} KeyAction;

#define KEY_SLOTS 3   /* up to three keys for each action */

extern const char *const ACTION_NAMES[ACT_COUNT];
extern const char *const LAYOUT_NAMES[LAYOUT_COUNT];

void KeymapLoad(void);              /* after InitWindow; defaults if there is no keys.cfg */
bool KeymapSave(void);
void KeymapReset(KeyLayout l);      /* back to the default keys */
bool KeymapIsDefault(KeyLayout l);

int  KeymapGet(KeyLayout l, KeyAction a, int slot);   /* raylib key, or -1 for none */
/* Put `key` in a slot. If another action that is played at the same time (the same
   layout, or the other player's when two share the keyboard) already has it, that
   action gets this slot's old key instead (SET_SWAPPED), or just loses the key when
   the slot was empty (SET_TAKEN). If it was that action's only key, nothing changes
   (SET_REFUSED). *otherLayout and *otherAction say which action it was. */
enum { SET_OK, SET_SWAPPED, SET_TAKEN, SET_REFUSED };
int  KeymapSet(KeyLayout l, KeyAction a, int slot, int key, int *otherLayout, int *otherAction);
void KeymapClear(KeyLayout l, KeyAction a, int slot); /* keeps at least one key */

bool KeymapDown(KeyLayout l, KeyAction a);
bool KeymapPressed(KeyLayout l, KeyAction a);

/* Keys kept for other jobs (Esc, Backspace, Delete, F11, M map, N music). */
bool KeyReserved(int key);

/* Gamepad `pad`'s buttons for an action (LAYOUT_PAD). */
bool PadmapDown(int pad, KeyAction a);
bool PadmapPressed(int pad, KeyAction a);
/* Buttons kept for other jobs: Start (start, come back) and the big middle button. */
bool ButtonReserved(int button);
/* "A", "RB", "D-pad Up"... (Xbox names) */
const char *ButtonName(int button);
/* A key's or a button's name, depending on the layout. */
const char *KeymapName(KeyLayout l, int code);

/* The name printed on the key, using this computer's keyboard layout where it can. */
const char *KeyName(int key);
/* The first key of an action: "E". */
const char *KeymapFirst(KeyLayout l, KeyAction a);
/* All of an action's keys: "E / K". */
const char *KeymapAll(KeyLayout l, KeyAction a);
/* The movement keys in short: "WASD", "the Arrows" or "I J K L". */
const char *KeymapMoveName(KeyLayout l);

#endif
