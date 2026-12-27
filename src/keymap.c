#include "keymap.h"
#include "raylib.h"
#include <stdio.h>
#include <string.h>

/* raylib is built on GLFW, which knows what each key says on this computer's layout. */
const char *glfwGetKeyName(int key, int scancode);

const char *const ACTION_NAMES[ACT_COUNT] = {
    "Move up", "Move down", "Move left", "Move right", "Zap (slime)", "Observe", "Place block", "Choose block", "Build menu",
};
const char *const LAYOUT_NAMES[LAYOUT_COUNT] = { "1 Player", "Player 1 of 2", "Player 2 of 2", "Gamepad" };

static const int DEFAULTS[LAYOUT_COUNT][ACT_COUNT][KEY_SLOTS] = {
    [LAYOUT_SOLO] = {
        { KEY_W, KEY_UP, -1 }, { KEY_S, KEY_DOWN, -1 }, { KEY_A, KEY_LEFT, -1 }, { KEY_D, KEY_RIGHT, -1 },
        { KEY_SPACE, KEY_J, -1 }, { KEY_E, KEY_K, -1 }, { KEY_F, KEY_L, -1 }, { KEY_Q, KEY_TAB, -1 }, { KEY_C, -1, -1 },
    },
    [LAYOUT_P1] = {
        { KEY_W, -1, -1 }, { KEY_S, -1, -1 }, { KEY_A, -1, -1 }, { KEY_D, -1, -1 },
        { KEY_SPACE, -1, -1 }, { KEY_E, -1, -1 }, { KEY_F, -1, -1 }, { KEY_Q, -1, -1 }, { KEY_C, -1, -1 },
    },
    [LAYOUT_P2] = {
        { KEY_UP, -1, -1 }, { KEY_DOWN, -1, -1 }, { KEY_LEFT, -1, -1 }, { KEY_RIGHT, -1, -1 },
        { KEY_ENTER, KEY_RIGHT_CONTROL, KEY_KP_0 }, { KEY_RIGHT_SHIFT, KEY_KP_1, -1 },
        { KEY_SLASH, KEY_KP_2, -1 }, { KEY_PERIOD, KEY_KP_3, -1 }, { KEY_COMMA, KEY_KP_4, -1 },
    },
    [LAYOUT_PAD] = {   /* gamepad buttons, Xbox names: d-pad to move, A/RB/RT zap, Y/LB observe, X place, B choose, Back menu */
        { GAMEPAD_BUTTON_LEFT_FACE_UP, -1, -1 }, { GAMEPAD_BUTTON_LEFT_FACE_DOWN, -1, -1 },
        { GAMEPAD_BUTTON_LEFT_FACE_LEFT, -1, -1 }, { GAMEPAD_BUTTON_LEFT_FACE_RIGHT, -1, -1 },
        { GAMEPAD_BUTTON_RIGHT_FACE_DOWN, GAMEPAD_BUTTON_RIGHT_TRIGGER_1, GAMEPAD_BUTTON_RIGHT_TRIGGER_2 },
        { GAMEPAD_BUTTON_RIGHT_FACE_UP, GAMEPAD_BUTTON_LEFT_TRIGGER_1, -1 },
        { GAMEPAD_BUTTON_RIGHT_FACE_LEFT, -1, -1 }, { GAMEPAD_BUTTON_RIGHT_FACE_RIGHT, -1, -1 },
        { GAMEPAD_BUTTON_MIDDLE_LEFT, -1, -1 },
    },
};

static int keys[LAYOUT_COUNT][ACT_COUNT][KEY_SLOTS];

static const char *CfgPath(void) { return TextFormat("%skeys.cfg", GetApplicationDirectory()); }

void KeymapReset(KeyLayout l) { memcpy(keys[l], DEFAULTS[l], sizeof keys[l]); }

bool KeymapIsDefault(KeyLayout l) { return memcmp(keys[l], DEFAULTS[l], sizeof keys[l]) == 0; }

static bool Together(int l, int m);

/* Is a key used by anything played at the same time, other than the build menu itself? */
static bool Taken(int l, int key)
{
    for (int m = 0; m < LAYOUT_COUNT; m++)
        for (int a = 0; a < ACT_COUNT && Together(l, m); a++)
            for (int s = 0; s < KEY_SLOTS; s++)
                if (keys[m][a][s] == key && !(m == l && a == ACT_MENU)) return true;
    return false;
}

/* A keys.cfg from before the build menu may already use the menu's usual key for
   something else: then the menu takes the first free one. */
static void FreeMenuKeys(const bool had[LAYOUT_COUNT])
{
    static const int KEYS[] = { KEY_C, KEY_V, KEY_X, KEY_Z, KEY_B, KEY_G, KEY_T, KEY_Y, KEY_H, KEY_U, KEY_I, KEY_O, KEY_P, KEY_COMMA };
    static const int BUTTONS[] = { GAMEPAD_BUTTON_MIDDLE_LEFT, GAMEPAD_BUTTON_LEFT_THUMB, GAMEPAD_BUTTON_RIGHT_THUMB,
                                   GAMEPAD_BUTTON_LEFT_TRIGGER_2 };
    for (int l = 0; l < LAYOUT_COUNT; l++) {
        if (had[l]) continue;
        int kept = 0;
        for (int s = 0; s < KEY_SLOTS; s++) {
            if (keys[l][ACT_MENU][s] >= 0 && Taken(l, keys[l][ACT_MENU][s])) keys[l][ACT_MENU][s] = -1;
            kept += keys[l][ACT_MENU][s] >= 0;
        }
        const int *list = l == LAYOUT_PAD ? BUTTONS : KEYS;
        int n = l == LAYOUT_PAD ? (int)(sizeof BUTTONS / sizeof *BUTTONS) : (int)(sizeof KEYS / sizeof *KEYS);
        for (int i = 0; i < n && !kept; i++)
            if (!Taken(l, list[i])) { keys[l][ACT_MENU][0] = list[i]; kept = 1; }
    }
}

/* keys.cfg: one line per action, "layout action key key key", -1 for an empty slot. */
void KeymapLoad(void)
{
    for (int l = 0; l < LAYOUT_COUNT; l++) KeymapReset(l);
    FILE *f = fopen(CfgPath(), "r");
    if (!f) return;
    bool had[LAYOUT_COUNT] = { false };   /* does the file set the build menu's key? */
    char line[128];
    while (fgets(line, sizeof line, f)) {
        int l, a, k[KEY_SLOTS];
        if (sscanf(line, "%d %d %d %d %d", &l, &a, &k[0], &k[1], &k[2]) != 5) continue;
        if (l < 0 || l >= LAYOUT_COUNT || a < 0 || a >= ACT_COUNT) continue;
        bool ok = false;
        for (int s = 0; s < KEY_SLOTS; s++) {
            bool bad = l == LAYOUT_PAD ? k[s] == 0 || k[s] > GAMEPAD_BUTTON_RIGHT_THUMB || ButtonReserved(k[s])
                                       : k[s] > 400 || KeyReserved(k[s]);
            if (k[s] < -1 || bad) k[s] = -1;
            ok |= k[s] >= 0;
        }
        if (ok && a == ACT_MENU) had[l] = true;
        if (ok) memcpy(keys[l][a], k, sizeof k);   /* an action is never left without a key */
    }
    fclose(f);
    FreeMenuKeys(had);
}

bool KeymapSave(void)
{
    FILE *f = fopen(CfgPath(), "w");
    if (!f) return false;
    fprintf(f, "# Dewfog keys: layout (0 one player, 1 player 1, 2 player 2), action, three raylib key codes (-1 = none)\n");
    for (int l = 0; l < LAYOUT_COUNT; l++)
        for (int a = 0; a < ACT_COUNT; a++)
            fprintf(f, "%d %d %d %d %d\n", l, a, keys[l][a][0], keys[l][a][1], keys[l][a][2]);
    return fclose(f) == 0;
}

int KeymapGet(KeyLayout l, KeyAction a, int slot) { return keys[l][a][slot]; }

/* Layouts that are played at the same time as l: itself, and the other player of two. */
static bool Together(int l, int m)
{
    if (l == LAYOUT_PAD || m == LAYOUT_PAD) return l == m;   /* buttons and keys never clash */
    return l == m || (l != LAYOUT_SOLO && m != LAYOUT_SOLO);
}

int KeymapSet(KeyLayout l, KeyAction a, int slot, int key, int *otherLayout, int *otherAction)
{
    int old = keys[l][a][slot];
    if (old == key) return SET_OK;
    for (int m = 0; m < LAYOUT_COUNT; m++) {
        if (!Together(l, m)) continue;
        for (int b = 0; b < ACT_COUNT; b++)
            for (int s = 0; s < KEY_SLOTS; s++) {
                if (keys[m][b][s] != key) continue;
                if (m == (int)l && b == (int)a) {   /* already one of this action's keys: just move it here */
                    keys[m][b][s] = old;
                    keys[l][a][slot] = key;
                    return SET_OK;
                }
                if (otherLayout) *otherLayout = m;
                if (otherAction) *otherAction = b;
                if (old < 0) {   /* nothing to give back: fine, unless it was that action's only key */
                    int left = 0;
                    for (int t = 0; t < KEY_SLOTS; t++) left += keys[m][b][t] >= 0;
                    if (left <= 1) return SET_REFUSED;
                }
                keys[m][b][s] = old;   /* the other action gets this slot's old key (or none) */
                keys[l][a][slot] = key;
                return old < 0 ? SET_TAKEN : SET_SWAPPED;
            }
    }
    keys[l][a][slot] = key;
    return SET_OK;
}

void KeymapClear(KeyLayout l, KeyAction a, int slot)
{
    int left = 0;
    for (int s = 0; s < KEY_SLOTS; s++) left += keys[l][a][s] >= 0 && s != slot;
    if (left > 0) keys[l][a][slot] = -1;
}

bool KeymapDown(KeyLayout l, KeyAction a)
{
    if (l == LAYOUT_PAD) return false;   /* buttons: PadmapDown */
    for (int s = 0; s < KEY_SLOTS; s++) if (keys[l][a][s] >= 0 && IsKeyDown(keys[l][a][s])) return true;
    return false;
}

bool KeymapPressed(KeyLayout l, KeyAction a)
{
    if (l == LAYOUT_PAD) return false;   /* buttons: PadmapPressed */
    for (int s = 0; s < KEY_SLOTS; s++) if (keys[l][a][s] >= 0 && IsKeyPressed(keys[l][a][s])) return true;
    return false;
}

bool PadmapDown(int pad, KeyAction a)
{
    for (int s = 0; s < KEY_SLOTS; s++) if (keys[LAYOUT_PAD][a][s] > 0 && IsGamepadButtonDown(pad, keys[LAYOUT_PAD][a][s])) return true;
    return false;
}

bool PadmapPressed(int pad, KeyAction a)
{
    for (int s = 0; s < KEY_SLOTS; s++) if (keys[LAYOUT_PAD][a][s] > 0 && IsGamepadButtonPressed(pad, keys[LAYOUT_PAD][a][s])) return true;
    return false;
}

bool ButtonReserved(int button)
{
    return button == GAMEPAD_BUTTON_MIDDLE_RIGHT || button == GAMEPAD_BUTTON_MIDDLE;   /* Start, and the big middle button */
}

const char *ButtonName(int button)
{
    switch (button) {
    case GAMEPAD_BUTTON_LEFT_FACE_UP:    return "D-pad Up";
    case GAMEPAD_BUTTON_LEFT_FACE_DOWN:  return "D-pad Down";
    case GAMEPAD_BUTTON_LEFT_FACE_LEFT:  return "D-pad Left";
    case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: return "D-pad Right";
    case GAMEPAD_BUTTON_RIGHT_FACE_DOWN:  return "A";
    case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return "B";
    case GAMEPAD_BUTTON_RIGHT_FACE_LEFT:  return "X";
    case GAMEPAD_BUTTON_RIGHT_FACE_UP:    return "Y";
    case GAMEPAD_BUTTON_LEFT_TRIGGER_1:  return "LB";
    case GAMEPAD_BUTTON_LEFT_TRIGGER_2:  return "LT";
    case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: return "RB";
    case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: return "RT";
    case GAMEPAD_BUTTON_MIDDLE_LEFT:  return "Back";
    case GAMEPAD_BUTTON_MIDDLE:       return "Home";
    case GAMEPAD_BUTTON_MIDDLE_RIGHT: return "Start";
    case GAMEPAD_BUTTON_LEFT_THUMB:  return "Left stick click";
    case GAMEPAD_BUTTON_RIGHT_THUMB: return "Right stick click";
    default: return "";
    }
}

const char *KeymapName(KeyLayout l, int code) { return l == LAYOUT_PAD ? ButtonName(code) : KeyName(code); }

bool KeyReserved(int key)
{
    return key == KEY_ESCAPE || key == KEY_BACKSPACE || key == KEY_DELETE || key == KEY_F11 || key == KEY_M || key == KEY_N;
}

/* A few rotating buffers, so several names can be used in one TextFormat. */
static char *Buf(void)
{
    static char bufs[8][64];
    static int next;
    return bufs[next++ % 8];
}

const char *KeyName(int key)
{
    switch (key) {
    case -1: return "";
    case KEY_SPACE: return "Space";
    case KEY_ENTER: return "Enter";
    case KEY_TAB: return "Tab";
    case KEY_UP: return "Up";
    case KEY_DOWN: return "Down";
    case KEY_LEFT: return "Left";
    case KEY_RIGHT: return "Right";
    case KEY_LEFT_SHIFT: return "L-Shift";
    case KEY_RIGHT_SHIFT: return "R-Shift";
    case KEY_LEFT_CONTROL: return "L-Ctrl";
    case KEY_RIGHT_CONTROL: return "R-Ctrl";
    case KEY_LEFT_ALT: return "Alt";
    case KEY_RIGHT_ALT: return "AltGr";
    case KEY_LEFT_SUPER: case KEY_RIGHT_SUPER: return "Super";
    case KEY_KB_MENU: return "Menu";
    case KEY_CAPS_LOCK: return "Caps Lock";
    case KEY_INSERT: return "Insert";
    case KEY_HOME: return "Home";
    case KEY_END: return "End";
    case KEY_PAGE_UP: return "Page Up";
    case KEY_PAGE_DOWN: return "Page Down";
    case KEY_KP_ENTER: return "Num Enter";
    case KEY_KP_ADD: return "Num +";
    case KEY_KP_SUBTRACT: return "Num -";
    case KEY_KP_MULTIPLY: return "Num *";
    case KEY_KP_DIVIDE: return "Num /";
    case KEY_KP_DECIMAL: return "Num ,";
    default: break;
    }
    char *b = Buf();
    if (key >= KEY_KP_0 && key <= KEY_KP_9) { snprintf(b, 64, "Num %d", key - KEY_KP_0); return b; }
    if (key >= KEY_F1 && key <= KEY_F12) { snprintf(b, 64, "F%d", key - KEY_F1 + 1); return b; }
    if (key > KEY_SPACE && key <= KEY_GRAVE) {
        /* printable keys: what this keyboard layout prints on them (a Swedish "-" is raylib's "/") */
        const char *n = IsWindowReady() ? glfwGetKeyName(key, 0) : NULL;
        if (n && n[0] == ',') return "Comma";   /* too small to read in a hint */
        if (n && n[0] == '.') return "Period";
        if (n && n[0]) {
            snprintf(b, 64, "%s", n);
            for (unsigned char *p = (unsigned char *)b; *p; p++) {
                if (*p >= 'a' && *p <= 'z') *p -= 32;
                else if (*p == 0xC3 && p[1] >= 0xA0 && p[1] <= 0xBE && p[1] != 0xB7) { p[1] -= 0x20; p++; }  /* å -> Å */
            }
            return b;
        }
        snprintf(b, 64, "%c", key);
        return b;
    }
    snprintf(b, 64, "Key %d", key);
    return b;
}

const char *KeymapFirst(KeyLayout l, KeyAction a)
{
    for (int s = 0; s < KEY_SLOTS; s++) if (keys[l][a][s] >= 0) return KeymapName(l, keys[l][a][s]);
    return "?";
}

const char *KeymapAll(KeyLayout l, KeyAction a)
{
    char *b = Buf();
    b[0] = 0;
    for (int s = 0; s < KEY_SLOTS; s++) {
        if (keys[l][a][s] < 0) continue;
        size_t n = strlen(b);
        snprintf(b + n, 64 - n, "%s%s", n ? "/" : "", KeymapName(l, keys[l][a][s]));
    }
    return b;
}

const char *KeymapMoveName(KeyLayout l)
{
    if (l == LAYOUT_PAD) return "Stick";   /* the left stick always moves */
    int u = keys[l][ACT_UP][0], d = keys[l][ACT_DOWN][0], le = keys[l][ACT_LEFT][0], r = keys[l][ACT_RIGHT][0];
    if (u == KEY_W && le == KEY_A && d == KEY_S && r == KEY_D) return "WASD";
    if (u == KEY_UP && le == KEY_LEFT && d == KEY_DOWN && r == KEY_RIGHT) return "the Arrows";
    char *b = Buf();
    snprintf(b, 64, "%s %s %s %s", KeymapFirst(l, ACT_UP), KeymapFirst(l, ACT_LEFT),
             KeymapFirst(l, ACT_DOWN), KeymapFirst(l, ACT_RIGHT));
    return b;
}
