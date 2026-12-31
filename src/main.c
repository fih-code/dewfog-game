#include "raylib.h"
#include "raymath.h"
#include "world.h"
#include "entity.h"
#include "characters.h"
#include "chemistry.h"
#include "sim.h"
#include "fx.h"
#include "sfx.h"
#include "net.h"
#include "seal.h"
#include "replay.h"
#include "space.h"
#include "ghost.h"
#include "spark.h"
#include "glow.h"
#include "ground.h"
#include "keymap.h"
#include "menu.h"
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>

/* This file is the client: it reads input, steps the simulation (sim.c),
   turns sim events into sparkles, sounds and messages, and draws everything.
   One or two players share this computer's keyboard and screen. */

static const Color SLIME = { 150, 240, 110, 255 };
static const Color OBSERVE_COL = { 240, 170, 230, 255 };   /* observing and observer eyes */
static const Color MINT  = { 159, 232, 219, 255 };
static const Color MIST  = { 223, 240, 236, 255 };

#define LOCAL_MAX 2   /* players on one keyboard */
/* per player: pink, yellow, then (online) blue and orange */
static const Color PLAYER_COLOR[MAX_PLAYERS] = { { 214, 120, 196, 255 }, { 250, 214, 60, 255 },
                                                 { 110, 160, 255, 255 }, { 255, 150, 80, 255 } };

/* How far apart two players may walk: they always fit on screen at MIN_ZOOM. */
#define MIN_ZOOM  0.8f
#define MAX_ZOOM  1.5f
#define FRAME_X   120.0f   /* room around the players inside the play area, in world pixels */
#define FRAME_Y   140.0f

/* The part of the screen not covered by the HUD (hearts on top, map and lab panel
   on the right). With two players the camera keeps both inside it. */
static Rectangle PlayArea(int sw, int sh)
{
    return (Rectangle){ 16, 100, sw - 16 - 232.0f, sh - 100 - 40.0f };
}

static World world;   /* large; keep off the stack */
static Sim sim;
static unsigned worldSeed;

/* Every game played on this computer (offline or hosting) is recorded, and saved to
   the exports folder whenever an atom or molecule is made, ready for dewfog.com. */
static Replay rec;
static char exportPath[512];   /* this game's export file, once it has one */
static struct { int molecules, atoms, games; } saved;   /* everything in the exports folder */
static char notice[200];       /* import result, shown on the start screen */
static float noticeTimer;
static char hostCode[CODE_TEXT];   /* hosting: the join code friends type */

enum { NET_OFF, NET_HOST, NET_CLIENT };

typedef enum { SCREEN_MODE, SCREEN_ONLINE, SCREEN_SELECT, SCREEN_CONNECTING, SCREEN_PLAY, SCREEN_LOST, SCREEN_CONTROLS } Screen;

/* Which keys each player uses are in keymap.c, changed on the Controls screen. */

/* Everything that is only about this computer's screen, not the shared game. */
typedef struct {
    Screen screen;
    int players;              /* 1 or 2 on this computer */
    int modeChoice;           /* highlighted card on the "how many players" screen (0..2) */
    int net;                  /* NET_OFF, NET_HOST or NET_CLIENT */
    int onlineChoice;         /* 0 host, 1 join */
    char address[64];         /* the host's address, typed when joining */
    char code[32];            /* the host's join code, typed when joining */
    int joinField;            /* joining: typing 0 the address, 1 the code */
    char netError[160];       /* why going online didn't work */
    bool knownActive[MAX_PLAYERS];   /* online: who we've already said hello to */
    bool synced;              /* client: had the first snapshot */
    int character[LOCAL_MAX]; /* chosen / highlighted index into CHARACTERS */
    bool picked[LOCAL_MAX];   /* locked in on the character screen */
    int pid[LOCAL_MAX];       /* index in sim.players, -1 before joining */
    BuildMenu menu;           /* choosing what to build, at any time in play */
    int pick[LOCAL_MAX];      /* chosen in the menu, on its way to the sim */
    bool holdFire[LOCAL_MAX]; /* the key that chose is still down: don't sling slime with it */
    bool lowSaid[NEED_COUNT]; /* already warned that this is running low */
    bool seenSupply[SUPPLY_COUNT], seenDecay, seenChange;   /* explained these yet */
    Camera2D cam;
    bool discovered[PARTICLE_COUNT];
    int discoveredCount;
    bool seenFuzzy;     /* explained superposition yet */
    bool seenPair, seenMeasure;   /* explained entanglement yet */
    bool seenSlime[SLIME_COUNT];  /* explained each slime colour yet */
    bool seenStrong[SLIME_COUNT]; /* ...and what it is extra good at */
    bool seenRepel;               /* explained same charges pushing apart */
    bool seenObserve, seenEye;    /* explained observing and observer eyes */
    bool seenBlock[BLOCK_KINDS];  /* explained each kind of block */
    bool seenBuildIntro;          /* told the team they can build */
    float buildHint[MAX_PLAYERS]; /* per sim player: show where the next block goes, for a while */
    bool finale;        /* showing the all-five celebration */
    bool finaleShown;   /* only celebrate once */
    float finaleTimer;
    float fireworkTimer;
    int madeMolecule;   /* just finished: shown in a box for a moment, while play goes on */
    float madeTimer;
    bool bigMap;
    char message[200];
    float messageTimer;
} Game;

static void ShowMessage(Game *g, const char *text)
{
    snprintf(g->message, sizeof g->message, "%s", text);
    g->messageTimer = 3.5f;
}

static const Entity *Pl(const Game *g, int k) { return &sim.players[g->pid[k]].e; }

/* "1 H2O + 1 CO2": what a batch of blocks costs. */
static const char *RecipeText(int kind)
{
    static char buf[64];
    buf[0] = 0;
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        int n = BLOCKS[kind].recipe[m];
        if (!n) continue;
        snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s%d %s", buf[0] ? " + " : "", n, MOLECULES[m].formula);
    }
    return buf;
}

/* Shorter, for the build panel: "H2O+CO2" (a number only when it's more than one). */
static const char *RecipeShort(int kind)
{
    static char buf[64];
    buf[0] = 0;
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        int n = BLOCKS[kind].recipe[m];
        if (!n) continue;
        snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s%s%s", buf[0] ? "+" : "", n > 1 ? TextFormat("%d ", n) : "", MOLECULES[m].formula);
    }
    return buf;
}

static void ShowBuildHint(Game *g, int id) { if (id >= 0 && id < MAX_PLAYERS) g->buildHint[id] = 6.0f; }

/* Is sim player `id` someone playing on this computer? */
static bool IsLocal(const Game *g, int id)
{
    int count = g->net ? 1 : g->players;
    for (int k = 0; k < count; k++) if (g->pid[k] == id) return true;
    return false;
}

/* Whose keys local player k uses: one player alone has their own set. */
static KeyLayout LayoutFor(const Game *g, int k) { return g->players == 1 ? LAYOUT_SOLO : k == 0 ? LAYOUT_P1 : LAYOUT_P2; }

/* Which local player (0/1) owns sim player `id`, or -1. */
static int LocalOf(const Game *g, int id)
{
    for (int k = 0; k < g->players; k++) if (g->pid[k] == id) return k;
    return -1;
}

/* "Kael" when playing alone, "Player 2 (Kael)" with two. */
static const char *Who(const Game *g, int k)
{
    const char *name = CHARACTERS[g->character[k]].name;
    return g->players == 1 ? name : TextFormat("Player %d (%s)", k + 1, name);
}



/* ---------- gamepads ----------
   Playing alone, any gamepad controls you. With two players, gamepad 1 is
   Player 1 and gamepad 2 is Player 2. The keyboard always keeps working too. */

#define MAX_PADS  4
#define DEADZONE  0.25f

typedef struct {
    bool on;      /* plugged in */
    int navX;     /* -1 / +1 on the frame the stick or d-pad is pushed left / right */
    int navY;     /* -1 / +1 on the frame the stick or d-pad is pushed up / down */
    bool a, b, start;   /* menus always use these, whatever the Controls screen says */
} PadState;

static PadState pads[MAX_PADS];

/* Call once per frame, before any screen reads `pads`. */
static void PadsUpdate(void)
{
    static int prevDir[MAX_PADS], prevDirY[MAX_PADS];
    for (int i = 0; i < MAX_PADS; i++) {
        PadState *p = &pads[i];
        *p = (PadState){ 0 };
        if (!IsGamepadAvailable(i)) { prevDir[i] = prevDirY[i] = 0; continue; }
        p->on = true;
        float x = GetGamepadAxisMovement(i, GAMEPAD_AXIS_LEFT_X);
        int dir = x > 0.5f ? 1 : x < -0.5f ? -1 : 0;
        if (dir != 0 && dir != prevDir[i]) p->navX = dir;   /* one step per push */
        prevDir[i] = dir;
        float y = GetGamepadAxisMovement(i, GAMEPAD_AXIS_LEFT_Y);
        int dirY = y > 0.5f ? 1 : y < -0.5f ? -1 : 0;
        if (dirY != 0 && dirY != prevDirY[i]) p->navY = dirY;
        prevDirY[i] = dirY;
        if (IsGamepadButtonPressed(i, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) p->navX = 1;
        if (IsGamepadButtonPressed(i, GAMEPAD_BUTTON_LEFT_FACE_LEFT))  p->navX = -1;
        if (IsGamepadButtonPressed(i, GAMEPAD_BUTTON_LEFT_FACE_DOWN))  p->navY = 1;
        if (IsGamepadButtonPressed(i, GAMEPAD_BUTTON_LEFT_FACE_UP))    p->navY = -1;
        p->a     = IsGamepadButtonPressed(i, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
        p->b     = IsGamepadButtonPressed(i, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
        p->start = IsGamepadButtonPressed(i, GAMEPAD_BUTTON_MIDDLE_RIGHT);
    }
}

/* Does gamepad `pad` belong to local player k? (k = -1: anybody's pad counts) */
static bool PadOwned(const Game *g, int k, int pad)
{
    return pads[pad].on && (k < 0 || g->players == 1 || pad == k);
}

static int PadNav(const Game *g, int k)
{
    for (int i = 0; i < MAX_PADS; i++) if (PadOwned(g, k, i) && pads[i].navX) return pads[i].navX;
    return 0;
}

static bool PadA(const Game *g, int k)     { for (int i = 0; i < MAX_PADS; i++) if (PadOwned(g, k, i) && pads[i].a) return true; return false; }
static bool PadB(const Game *g, int k)     { for (int i = 0; i < MAX_PADS; i++) if (PadOwned(g, k, i) && pads[i].b) return true; return false; }
static bool PadStart(const Game *g, int k) { for (int i = 0; i < MAX_PADS; i++) if (PadOwned(g, k, i) && pads[i].start) return true; return false; }

static bool HasPad(const Game *g, int k)
{
    for (int i = 0; i < MAX_PADS; i++) if (PadOwned(g, k, i)) return true;
    return false;
}

/* Whose names to show in hints for local player k: their gamepad's buttons if they have one, else their keys. */
static KeyLayout ShownLayout(const Game *g, int k)
{
    if (HasPad(g, k)) return LAYOUT_PAD;
    return g->players == 1 ? LAYOUT_SOLO : k == 0 ? LAYOUT_P1 : LAYOUT_P2;
}

/* Gamepad part of a player's input. */
static void PadInput(const Game *g, int k, PlayerInput *in)
{
    for (int i = 0; i < MAX_PADS; i++) {
        if (!PadOwned(g, k, i)) continue;
        Vector2 mv = { GetGamepadAxisMovement(i, GAMEPAD_AXIS_LEFT_X), GetGamepadAxisMovement(i, GAMEPAD_AXIS_LEFT_Y) };
        if (Vector2Length(mv) < DEADZONE) mv = (Vector2){ 0 };
        /* the left stick always moves; the move buttons (the d-pad, unless changed) too */
        if (PadmapDown(i, ACT_UP))    mv.y -= 1;
        if (PadmapDown(i, ACT_DOWN))  mv.y += 1;
        if (PadmapDown(i, ACT_LEFT))  mv.x -= 1;
        if (PadmapDown(i, ACT_RIGHT)) mv.x += 1;
        if (Vector2Length(mv) > 1) mv = Vector2Normalize(mv);
        if (Vector2Length(in->move) < 0.1f) in->move = mv;   /* keyboard wins if both are used */

        /* the zap buttons slime where you face; the right stick aims and slimes */
        if (PadmapDown(i, ACT_ZAP)) in->shoot = true;
        Vector2 aim = { GetGamepadAxisMovement(i, GAMEPAD_AXIS_RIGHT_X), GetGamepadAxisMovement(i, GAMEPAD_AXIS_RIGHT_Y) };
        if (Vector2Length(aim) > 0.4f) { in->aim = Vector2Normalize(aim); in->shoot = true; }

        if (PadmapPressed(i, ACT_ZAP) || pads[i].start) in->respawn = true;
        if (PadmapPressed(i, ACT_OBSERVE)) in->observe = true;
        if (PadmapPressed(i, ACT_BUILD))   in->build = true;
        if (PadmapPressed(i, ACT_CYCLE))   in->cycle = true;
    }
}

/* Midpoint of the players still standing (all of them if nobody is). */
static Vector2 Middle(const Game *g, float *spanX, float *spanY)
{
    Vector2 lo = { 1e30f, 1e30f }, hi = { -1e30f, -1e30f };
    bool anyAlive = false;
    for (int k = 0; k < g->players; k++) anyAlive |= Pl(g, k)->alive;
    for (int k = 0; k < g->players; k++) {
        const Entity *p = Pl(g, k);
        if (anyAlive && !p->alive) continue;
        lo = Vector2Min(lo, p->pos);
        hi = Vector2Max(hi, p->pos);
    }
    if (spanX) *spanX = hi.x - lo.x;
    if (spanY) *spanY = hi.y - lo.y;
    return Vector2Scale(Vector2Add(lo, hi), 0.5f);
}

static PlayerInput ReadInput(const Game *g, int k, int sw, int sh)
{
    KeyLayout l = LayoutFor(g, k);
    bool mouse = k == 0;   /* the mouse belongs to player 1 (or the one player) */
    const Entity *me = Pl(g, k);
    PlayerInput in = { 0 };
    if (KeymapDown(l, ACT_UP))    in.move.y -= 1;
    if (KeymapDown(l, ACT_DOWN))  in.move.y += 1;
    if (KeymapDown(l, ACT_LEFT))  in.move.x -= 1;
    if (KeymapDown(l, ACT_RIGHT)) in.move.x += 1;
    if (Vector2Length(in.move) > 0) in.move = Vector2Normalize(in.move);

    /* hold the zap key to slime where you face, or hold the mouse button to aim */
    in.shoot = KeymapDown(l, ACT_ZAP);
    if (mouse && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        Vector2 m = GetScreenToWorld2D(GetMousePosition(), g->cam);
        Vector2 d = Vector2Subtract(m, me->pos);
        if (Vector2Length(d) > 1) in.aim = Vector2Normalize(d);
        in.shoot = true;
    }
    /* come back after a bump-out: the zap key, or R for player 1 */
    in.respawn = KeymapPressed(l, ACT_ZAP) || (k == 0 && IsKeyPressed(KEY_R));
    in.observe = KeymapPressed(l, ACT_OBSERVE) || (mouse && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT));
    in.build = KeymapPressed(l, ACT_BUILD);
    in.cycle = KeymapPressed(l, ACT_CYCLE);
    PadInput(g, k, &in);

    /* Two players share one screen: don't let them walk further apart than fits. */
    if (g->players == 2) {
        const Entity *o = Pl(g, 1 - k);
        if (me->alive && o->alive) {
            Rectangle view = PlayArea(sw, sh);
            float maxX = view.width / MIN_ZOOM - FRAME_X, maxY = view.height / MIN_ZOOM - FRAME_Y;
            float dx = me->pos.x - o->pos.x, dy = me->pos.y - o->pos.y;
            if (fabsf(dx) >= maxX && in.move.x * dx > 0) in.move.x = 0;
            if (fabsf(dy) >= maxY && in.move.y * dy > 0) in.move.y = 0;
        }
    }
    return in;
}

static const char *PartName(int t)
{
    return t == P_PHOTON ? "light" : PARTICLES[t].name;
}

/* ---------- export and import (.dewfog files for dewfog.com) ---------- */

static const char *ExportDir(void)
{
    static char dir[400];   /* leaves room for a file name in 512-byte paths */
    snprintf(dir, sizeof dir, "%sexports", GetApplicationDirectory());
    return dir;
}

/* Start recording a fresh game (call right after SimInit). */
static void StartRecording(unsigned seed)
{
    ReplayBegin(&rec, seed);
    sim.rec = &rec;
    exportPath[0] = 0;
}

/* Add up what's in the exports folder (from the files' own lists; each was checked
   when it was imported or made here). */
static void RefreshSaved(void)
{
    memset(&saved, 0, sizeof saved);
    if (!DirectoryExists(ExportDir())) return;
    FilePathList files = LoadDirectoryFilesEx(ExportDir(), ".dewfog", false);
    for (unsigned i = 0; i < files.count; i++) {
        ReplayInfo info;
        if (!ReplayReadInfo(files.paths[i], &info)) continue;
        saved.games++;
        for (int m = 0; m < MOLECULE_COUNT; m++) saved.molecules += info.molecules[m];
        for (int e = 0; e < ELEMENT_COUNT; e++) saved.atoms += info.atoms[e];
    }
    UnloadDirectoryFiles(files);
}

/* Save this game so far. Done after every atom and molecule, so nothing is lost. */
static void SaveExport(const Game *g)
{
    if (g->net == NET_CLIENT || sim.rec != &rec) return;   /* the host saves online games */
    mkdir(ExportDir(), 0755);
    if (!exportPath[0]) {
        char when[32];
        time_t t = (time_t)rec.created;
        strftime(when, sizeof when, "%Y%m%d-%H%M%S", localtime(&t));
        snprintf(exportPath, sizeof exportPath, "%s/dewfog-%s.dewfog", ExportDir(), when);
    }
    if (!ReplaySave(&rec, &sim, exportPath)) TraceLog(LOG_WARNING, "Could not save %s", exportPath);
    RefreshSaved();
}

/* "2 Water, 1 Oxygen" (or how many atoms, if no molecule was finished). */
static const char *MadeText(const ReplayInfo *info)
{
    static char text[160];
    text[0] = 0;
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        if (!info->molecules[m]) continue;
        size_t n = strlen(text);
        snprintf(text + n, sizeof text - n, "%s%d %s", n ? ", " : "", info->molecules[m], MOLECULES[m].name);
    }
    if (!text[0]) {
        int atoms = 0;
        for (int e = 0; e < ELEMENT_COUNT; e++) atoms += info->atoms[e];
        snprintf(text, sizeof text, "%d atom%s", atoms, atoms == 1 ? "" : "s");
    }
    return text;
}

static void Notice(const char *text)
{
    snprintf(notice, sizeof notice, "%s", text);
    noticeTimer = 7.0f;
}

/* A .dewfog file dropped on the window: check it by playing it again, then keep it. */
/* A file made with older rules: ask the checker kept for those rules (checkers/, next
   to the game) to play it again. Run directly, not through a shell, so any file name is safe. */
static bool VerifyWithKeptChecker(const char *path, const ReplayInfo *header)
{
    char checker[600];
    snprintf(checker, sizeof checker, "%scheckers/dewfog-verify-%08x", GetApplicationDirectory(), header->rules);
    if (!FileExists(checker)) return false;
    int out[2];
    if (pipe(out) != 0) return false;
    pid_t pid = fork();
    if (pid < 0) { close(out[0]); close(out[1]); return false; }
    if (pid == 0) {
        dup2(out[1], STDOUT_FILENO);
        close(out[0]); close(out[1]);
        execl(checker, checker, path, (char *)NULL);
        _exit(127);
    }
    close(out[1]);
    char buf[4096];
    int n = 0, r;
    while (n < (int)sizeof buf - 1 && (r = (int)read(out[0], buf + n, sizeof buf - 1 - n)) > 0) n += r;
    buf[n] = 0;
    close(out[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 && strstr(buf, "\"valid\":true") != NULL;
}

/* Take the molecules left over in saved games into this game, to build with. Each saved
   game's leftovers (brought + made - used) can be taken only once, in total: what other
   saves and this game already took is subtracted. Recorded, so the replay checks it. */
static void BringSaved(Game *g)
{
    if (g->net == NET_CLIENT || sim.rec != &rec || !DirectoryExists(ExportDir())) return;
    static ReplayInfo infos[256];
    int n = 0;
    FilePathList files = LoadDirectoryFilesEx(ExportDir(), ".dewfog", false);
    for (unsigned i = 0; i < files.count && n < 256; i++) {
        if (exportPath[0] && strcmp(files.paths[i], exportPath) == 0) continue;   /* this game itself */
        ReplayInfo in;
        if (!ReplayReadInfo(files.paths[i], &in)) continue;
        /* only games that can still be checked: this game's rules, or rules whose checker was kept
           (taking from an uncheckable game would make this game fail the spend-once check) */
        if (in.rules != DEWFOG_RULES &&
            !FileExists(TextFormat("%scheckers/dewfog-verify-%08x", GetApplicationDirectory(), in.rules))) continue;
        int same = -1;
        for (int k = 0; k < n; k++) if (infos[k].gameId == in.gameId) same = k;
        if (same < 0) infos[n++] = in;
        else if (in.streamLen > infos[same].streamLen) infos[same] = in;   /* keep the furthest save */
    }
    UnloadDirectoryFiles(files);

    int total[MOLECULE_COUNT] = { 0 };
    bool any = false;
    for (int k = 0; k < n && rec.broughtCount < MAX_BRING; k++) {
        int left[MOLECULE_COUNT];
        ReplayLeftover(&infos[k], left);
        for (int h = 0; h < n; h++)          /* what other saved games already took from it */
            for (int b = 0; b < infos[h].broughtCount; b++)
                if (h != k && infos[h].brought[b].gameId == infos[k].gameId)
                    for (int m = 0; m < MOLECULE_COUNT; m++) left[m] -= infos[h].brought[b].molecules[m];
        for (int b = 0; b < rec.broughtCount; b++)   /* and what this game already took */
            if (rec.brought[b].gameId == infos[k].gameId)
                for (int m = 0; m < MOLECULE_COUNT; m++) left[m] -= rec.brought[b].molecules[m];
        bool some = false;
        for (int m = 0; m < MOLECULE_COUNT; m++) { if (left[m] < 0) left[m] = 0; some |= left[m] > 0; }
        if (!some) continue;
        ReplayRecBring(&rec, infos[k].gameId, left);
        SimBring(&sim, left);
        for (int m = 0; m < MOLECULE_COUNT; m++) total[m] += left[m];
        any = true;
    }
    if (!any) return;
    char list[128] = "";
    for (int m = 0; m < MOLECULE_COUNT; m++)
        if (total[m]) snprintf(list + strlen(list), sizeof list - strlen(list), "%s%d %s", list[0] ? ", " : "", total[m], MOLECULES[m].formula);
    ShowMessage(g, TextFormat("From your saved games you brought %s to build with!", list));
    g->messageTimer = 6.0f;
}

static void ImportFile(const char *path)
{
    if (!IsFileExtension(path, ".dewfog")) { Notice("Only .dewfog files can be imported."); return; }
    ReplayInfo info;
    if (!ReplayVerifyFile(path, &info)) {
        ReplayInfo header;   /* made with older rules? the checker kept for them can still play it */
        if (!ReplayReadInfo(path, &header) || header.rules == DEWFOG_RULES || !VerifyWithKeptChecker(path, &header)) {
            Notice(TextFormat("That file didn't check out: %s", info.reason));
            return;
        }
        info = header;
    }

    /* the same game already here? keep whichever got further */
    char target[512];
    snprintf(target, sizeof target, "%s/dewfog-import-%016llx.dewfog", ExportDir(), info.gameId);
    if (DirectoryExists(ExportDir())) {
        FilePathList files = LoadDirectoryFilesEx(ExportDir(), ".dewfog", false);
        bool newer = true;
        for (unsigned i = 0; i < files.count; i++) {
            ReplayInfo have;
            if (!ReplayReadInfo(files.paths[i], &have) || have.gameId != info.gameId) continue;
            if (have.streamLen >= info.streamLen) newer = false;
            else snprintf(target, sizeof target, "%s", files.paths[i]);   /* replace the shorter save */
        }
        UnloadDirectoryFiles(files);
        if (!newer) { Notice("You already have that game."); return; }
    }

    int len = 0;
    unsigned char *data = LoadFileData(path, &len);
    mkdir(ExportDir(), 0755);
    bool ok = data && SaveFileData(target, data, len);
    UnloadFileData(data);
    Notice(ok ? TextFormat("Imported and checked: %s", MadeText(&info)) : "Couldn't save the imported file.");
    RefreshSaved();
}

static void HandleDrops(Game *g)
{
    if (!IsFileDropped()) return;
    FilePathList files = LoadDroppedFiles();
    for (unsigned i = 0; i < files.count; i++) ImportFile(files.paths[i]);
    UnloadDroppedFiles(files);
    if (g->screen == SCREEN_PLAY) ShowMessage(g, notice);   /* the start screen shows it by itself */
    if (g->pid[0] >= 0) BringSaved(g);   /* in a game already: its molecules are ready to build with now */
}

/* "Air is running low! Press C and use an Air tank." */
static void SayNeed(Game *g, int need)
{
    int best = -1;
    for (int k = 0; k < SUPPLY_COUNT; k++)   /* one that can be made now, or else the simplest */
        if (SUPPLIES[k].need == (Need)need && (best < 0 || (!SupplyPossible(&sim, best) && SupplyPossible(&sim, k)))) best = k;
    const char *state = sim.need[need] > 0 ? TextFormat("%s is running low!", NEEDS[need].name) : NEEDS[need].empty;
    const char *key = KeymapFirst(ShownLayout(g, 0), ACT_MENU);
    ShowMessage(g, SupplyPossible(&sim, best) ? TextFormat("%s  Press %s and use %s %s.", state, key, best == SUP_AIR ? "an" : "a", SUPPLIES[best].name)
                                              : TextFormat("%s  %s %s needs %s. Press %s to build them.", state, best == SUP_AIR ? "An" : "A", SUPPLIES[best].name, SupplyRecipe(best), key));
    g->messageTimer = 6.0f;
}

static void CheckNeeds(Game *g)
{
    for (int k = 0; k < NEED_COUNT; k++) {
        if (sim.need[k] > 0.5f) g->lowSaid[k] = false;
        if (sim.need[k] >= NEED_LOW || g->lowSaid[k] || g->messageTimer > 0) continue;
        g->lowSaid[k] = true;
        SayNeed(g, k);
    }
}

/* Turn what happened in the sim into effects, sounds and messages. */
static void HandleEvents(Game *g)
{
    for (int i = 0; i < sim.eventCount; i++) {
        const SimEvent *ev = &sim.events[i];
        switch (ev->type) {
        case EV_SHOT:
            SfxSlimeShot(ev->a);
            break;
        case EV_SPLAT:   /* the tongue stuck to something and pulls back */
            FxBurst(ev->pos, SLIMES[ev->b].color, ev->a ? 5 : 7, 80);
            break;
        case EV_GRAB:    /* zapped and caught: it rides the tongue home */
            FxBurst(ev->pos, PARTICLES[ev->a].color, ev->b ? 30 : 18, ev->b ? 240 : 180);
            FxBurst(ev->pos, SLIMES[ev->c].color, 10, 120);
            if (ev->b && IsLocal(g, ev->player) && !g->seenStrong[ev->c]) {
                g->seenStrong[ev->c] = true;
                ShowMessage(g, ev->c == SLIME_STICKY
                    ? TextFormat("So sticky! Yellow slime grabs a %s with no charge easily.", PARTICLES[ev->a].name)
                    : TextFormat("Opposites attract! %s grabs the %s easily.", SLIMES[ev->c].name, PARTICLES[ev->a].name));
                g->messageTimer = 5.0f;
            }
            break;
        case EV_REPEL: {   /* same charge: pushed away */
            Color c = SLIMES[ev->b].color;
            FxBurst(ev->pos, c, 12, 200);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 18 }, c, "Pushed away!");
            if (IsLocal(g, ev->player) && !g->seenRepel) {
                g->seenRepel = true;
                ShowMessage(g, TextFormat("Same charges push apart! %s won't stick to a %s.", SLIMES[ev->b].name, PARTICLES[ev->a].name));
                g->messageTimer = 6.0f;
            }
        } break;
        case EV_REFILL:
            if (!ev->b && ev->c < 5) break;   /* just topping up while standing in the pool */
            SfxRefill();
            FxBurst(ev->pos, SLIMES[ev->a].color, 24, 160);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 20 }, SLIMES[ev->a].color,
                    ev->b ? TextFormat("%s!", SLIMES[ev->a].name) : "Slime full!");
            if (IsLocal(g, ev->player) && ev->b && !g->seenSlime[ev->a]) {
                g->seenSlime[ev->a] = true;
                ShowMessage(g, SLIMES[ev->a].blurb);
                g->messageTimer = 6.0f;
            }
            break;
        case EV_OBSERVE:   /* the wave functions collapse */
            SfxObserve();
            FxWave(ev->pos, OBSERVE_COL, OBSERVE_RADIUS);
            FxBurst(ev->pos, OBSERVE_COL, 30, 260);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 34 }, OBSERVE_COL,
                    ev->a ? TextFormat("Observed! %d frozen", ev->a) : "Observed!");
            if (IsLocal(g, ev->player) && !g->seenObserve) {
                g->seenObserve = true;
                ShowMessage(g, "You looked! Observing makes the wave function collapse: each particle must pick one place and stay put.");
                g->messageTimer = 6.0f;
            }
            break;
        case EV_NO_OBSERVE:
            if (!IsLocal(g, ev->player)) break;
            SfxEmpty();
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 30 }, MIST, "No observations left!");
            ShowMessage(g, "Find a glowing observer eye on the map to observe again.");
            g->messageTimer = 3.5f;
            break;
        case EV_EYE:
            SfxEye();
            FxBurst(ev->pos, OBSERVE_COL, 24, 180);
            FxBurst(ev->pos, WHITE, 10, 140);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 20 }, OBSERVE_COL, "+1 observation");
            if (IsLocal(g, ev->player) && !g->seenEye) {
                g->seenEye = true;
                int k = LocalOf(g, ev->player);
                ShowMessage(g, TextFormat("An observer eye! Press %s when particles chase you, to freeze them all.",
                                          KeymapFirst(ShownLayout(g, k), ACT_OBSERVE)));
                g->messageTimer = 5.0f;
            }
            break;
        case EV_BUILD: {
            const BlockDef *b = &BLOCKS[ev->a];
            SfxBuild(ev->a);
            FxBurst(ev->pos, b->color, 14, 120);
            if (ev->b) FxPopup((Vector2){ ev->pos.x, ev->pos.y - 16 }, b->color,
                               TextFormat("%s = %d %s!", RecipeText(ev->a), b->yield, ev->a == BLOCK_STONE ? "stones" : b->name));
            if (IsLocal(g, ev->player)) {
                ShowBuildHint(g, ev->player);
                if (!g->seenBlock[ev->a]) { g->seenBlock[ev->a] = true; ShowMessage(g, b->blurb); g->messageTimer = 5.0f; }
            }
        } break;
        case EV_UNBUILD:
            SfxUnbuild();
            FxBurst(ev->pos, BLOCKS[ev->a].color, 10, 90);
            if (IsLocal(g, ev->player)) ShowBuildHint(g, ev->player);
            break;
        case EV_CANT_BUILD:
            if (!IsLocal(g, ev->player)) break;
            ShowBuildHint(g, ev->player);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 16 }, MIST,
                    ev->a == BUILD_NO_MOLECULES ? TextFormat("Needs %s", RecipeText(ev->b))
                    : ev->a == BUILD_FULL ? "This world is full of buildings!" : "Can't build there");
            if (ev->a == BUILD_NO_MOLECULES && g->messageTimer <= 0) {
                ShowMessage(g, TextFormat("To make %s you need %s. Build molecules first!", BLOCKS[ev->b].name, RecipeText(ev->b)));
                g->messageTimer = 4.0f;
            }
            break;
        case EV_CYCLE:
            if (!IsLocal(g, ev->player)) break;
            ShowBuildHint(g, ev->player);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 30 }, BLOCKS[ev->a].color, BLOCKS[ev->a].name);
            break;
        case EV_EMPTY:
            if (!IsLocal(g, ev->player)) break;
            SfxEmpty();
            FxBurst(ev->pos, (Color){ 120, 130, 120, 255 }, 5, 60);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 30 }, MIST, "Out of slime!");
            if (g->messageTimer <= 0) {
                ShowMessage(g, "Your slime fetcher is empty! Find a slime pool to fill it up.");
                g->messageTimer = 4.0f;
            }
            break;
        case EV_MEASURE: {   /* one half measured: the other is decided too, the opposite way */
            const char *mine = ev->a > 0 ? "Spin up!" : "Spin down!";
            const char *theirs = ev->a > 0 ? "Spin down!" : "Spin up!";
            Color up = { 120, 230, 255, 255 }, down = { 255, 120, 200, 255 };
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 18 }, ev->a > 0 ? up : down, mine);
            if (ev->b >= 0 && ev->b < MAX_ENEMIES && sim.enemies[ev->b].alive) {
                Vector2 other = sim.enemies[ev->b].pos;
                FxPopup((Vector2){ other.x, other.y - 18 }, ev->a > 0 ? down : up, theirs);
                FxBurst(other, ev->a > 0 ? down : up, 18, 150);
                for (int k = 1; k < 8; k++) FxBurst(Vector2Lerp(ev->pos, other, k / 8.0f), (Color){ 220, 200, 255, 255 }, 3, 60);   /* the thread snaps */
            }
            if (!g->seenMeasure) {
                g->seenMeasure = true;
                ShowMessage(g, "Always opposite! Zap the other one for a bonus part.");
                g->messageTimer = 5.0f;
            }
        } break;
        case EV_PAIR:
            FxBurst(ev->pos, (Color){ 220, 200, 255, 255 }, 40, 260);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y + 26 }, PARTICLES[ev->a].color, TextFormat("Pair complete! +1 %s", PartName(ev->a)));
            break;
        case EV_SETTLE: {   /* a fuzzy particle picked one spot */
            Color c = PARTICLES[ev->a].color;
            FxBurst(ev->pos, c, 22, 160);
            FxBurst(ev->pos, WHITE, 10, 220);
            FxPopup(ev->pos, c, ev->b ? "Lucky guess!" : "It picked a spot!");
        } break;
        case EV_ZAP: {
            const ParticleDef *d = &PARTICLES[ev->a];
            FxBurst(ev->pos, d->color, 16, 150);   /* fetched home: a little gulp */
            FxBurst(ev->pos, SLIME, 8, 100);
            int gift = ev->b;
            switch (ev->a) {
            case P_UP: case P_DOWN:
                if (gift >= 0) FxPopup(ev->pos, PARTICLES[gift].color, gift == P_PROTON ? "2 up + 1 down = a proton!" : "1 up + 2 down = a neutron!");
                else           FxPopup(ev->pos, d->color, TextFormat("+1 %s", d->name));
                break;
            case P_STRANGE: case P_CHARM: case P_BOTTOM: case P_TOP:
                FxPopup(ev->pos, d->color, TextFormat("+%d light, +1 up quark", ev->c));
                break;
            case P_MUON: case P_TAU:
                FxPopup(ev->pos, d->color, TextFormat("+1 Electron, +%d light", ParticleDecaySteps((ParticleType)ev->a)));
                break;
            case P_GLUON:
                FxPopup(ev->pos, d->color, "+1 heart");
                break;
            case P_NEUTRINO: case P_NU_MU: case P_NU_TAU:
                FxPopup(ev->pos, PARTICLES[gift].color, TextFormat("Lucky! +1 %s", PartName(gift)));
                break;
            case P_W:
                FxPopup(ev->pos, d->color, !ev->c ? "+1 Electron" : gift == P_PROTON ? "Neutron -> proton + electron!" : "Proton -> neutron!");
                break;
            case P_Z:
                FxPopup(ev->pos, d->color, TextFormat("+%d %s", ev->c, PartName(gift)));
                break;
            case P_HIGGS:
                FxPopup(ev->pos, d->color, "All hearts back, +2 light!");
                break;
            default:
                FxPopup(ev->pos, d->color, TextFormat("+1 %s", PartName(ev->a)));
                break;
            }
        } break;
        case EV_DECAY: {
            const ParticleDef *from = &PARTICLES[ev->a], *to = &PARTICLES[ev->b];
            FxBurst(ev->pos, from->color, 14, 140);
            FxBurst(ev->pos, to->color, 8, 90);
            bool near = false;
            for (int k = 0; k < g->players; k++) near |= Vector2Distance(ev->pos, Pl(g, k)->pos) < 330;
            if (!near) break;
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 18 }, to->color, TextFormat("%s!", to->name));
            bool *seen = IsNeutrino((ParticleType)ev->a) ? &g->seenChange : &g->seenDecay;
            if (*seen || g->messageTimer > 0) break;
            *seen = true;
            ShowMessage(g, IsNeutrino((ParticleType)ev->a) ? "Neutrinos change kind while they fly. Real ones do that too!"
                                                           : TextFormat("Heavy particles don't last: the %s turned into something lighter!", from->name));
            g->messageTimer = 6.0f;
        } break;
        case EV_CHOOSE: {
            int m = ev->a - ELEMENT_COUNT;
            ShowMessage(g, m >= 0 ? TextFormat("Now building %s! You keep all your parts and atoms.", MOLECULES[m].name)
                                  : TextFormat("Now building %s atoms! You keep all your parts and atoms.", ELEMENTS[ev->a].name));
        } break;
        case EV_SUPPLY: {
            const SupplyDef *d = &SUPPLIES[ev->a];
            const NeedDef *n = &NEEDS[d->need];
            SfxRefill();
            FxBurst(ev->pos, n->color, 40, 240);
            FxPopup((Vector2){ ev->pos.x, ev->pos.y - 30 }, n->color, TextFormat("%s! +%d%% %s", d->name, (int)(d->fill * 100), n->name));
            if (!g->seenSupply[ev->a]) { g->seenSupply[ev->a] = true; ShowMessage(g, d->blurb); g->messageTimer = 6.0f; }
            SaveExport(g);
        } break;
        case EV_NO_SUPPLY:
            if (!IsLocal(g, ev->player)) break;
            SfxEmpty();
            ShowMessage(g, TextFormat("To make %s %s you need %s.", ev->a == SUP_AIR ? "an" : "a", SUPPLIES[ev->a].name, SupplyRecipe(ev->a)));
            g->messageTimer = 5.0f;
            break;
        case EV_HUNGER:
            for (int k = 0; k < g->players; k++) FxPopup((Vector2){ Pl(g, k)->pos.x, Pl(g, k)->pos.y - 30 }, NEEDS[ev->a].color, NEEDS[ev->a].empty);
            if (g->messageTimer <= 0) SayNeed(g, ev->a);
            break;
        case EV_ATOM: {
            const ElementDef *el = &ELEMENTS[ev->a];
            ShowMessage(g, TextFormat("%s built %s %s atom!  (%s)", g->net ? "Your team" : g->players == 1 ? "You" : "You two",
                                      strchr("AEIOU", el->name[0]) ? "an" : "a", el->name, el->symbol));
            FxBurst(ev->pos, el->color, 60, 320);
            FxBurst(ev->pos, WHITE, 20, 260);
            SaveExport(g);
        } break;
        case EV_MOLECULE:
            SaveExport(g);
            for (int k = 0; k < 5; k++) FxBurst(ev->pos, k % 2 ? SLIME : MINT, 50, 300 + k * 60);
            g->madeMolecule = ev->a;
            g->madeTimer = 4.5f;
            g->messageTimer = 0;
            if (ev->b == MOLECULE_COUNT && !g->finaleShown) {
                g->finaleShown = true;
                g->finale = !g->net;   /* online the game doesn't wait for anyone, so there the box says it */
                g->madeTimer = g->net ? 9.0f : 0;
                SfxFanfare();
            }
            break;
        case EV_BEACON:
            if (ev->a == ev->b) ShowMessage(g, "Every beacon lit. The sector is yours.");
            else ShowMessage(g, "Beacon lit!  Max HP +1, respawn point set.");
            break;
        case EV_BUMPED_OUT: {
            int k = LocalOf(g, ev->player);
            if (k < 0) break;
            if (g->players == 1)
                ShowMessage(g, TextFormat("Bonk! Too many bumps.  Press %s%s to try again.",
                                          KeymapFirst(LAYOUT_SOLO, ACT_ZAP),
                                          HasPad(g, 0) ? TextFormat(" or %s", KeymapFirst(LAYOUT_PAD, ACT_ZAP)) : ""));
            else
                ShowMessage(g, TextFormat("Bonk! %s needs a rest.  Press %s%s to come back.", Who(g, k),
                                          KeymapFirst(LayoutFor(g, k), ACT_ZAP),
                                          HasPad(g, k) ? TextFormat(" or %s", KeymapFirst(LAYOUT_PAD, ACT_ZAP)) : ""));
        } break;
        }
    }
}

/* Particles count as discovered once they come near one of us. */
/* The first time the team has molecules to spare, tell them they can build. */
static void CheckBuildIntro(Game *g)
{
    if (g->seenBuildIntro || g->messageTimer > 0) return;
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        if (SimStock(&sim, m) <= 0) continue;
        g->seenBuildIntro = true;
        ShowMessage(g, TextFormat("You have molecules! Press %s to choose a block and %s to place it, or %s for the build menu.",
                                  KeymapFirst(ShownLayout(g, 0), ACT_CYCLE), KeymapFirst(ShownLayout(g, 0), ACT_BUILD),
                                  KeymapFirst(ShownLayout(g, 0), ACT_MENU)));
        g->messageTimer = 6.0f;
        ShowBuildHint(g, g->pid[0]);
        return;
    }
}

static void CheckDiscoveries(Game *g)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Entity *e = &sim.enemies[i];
        if (e->alive && e->partner >= 0 && !g->seenPair && g->messageTimer <= 0) {
            bool near = false;
            for (int k = 0; k < g->players; k++) near |= Vector2Distance(e->pos, Pl(g, k)->pos) < 330;
            if (near) {
                g->seenPair = true;
                ShowMessage(g, "Entangled! Zap one and the other's spin is decided too.");
                g->messageTimer = 6.0f;
                return;
            }
        }
        if (e->alive && e->fuzzy && !g->seenFuzzy && g->messageTimer <= 0) {   /* wait for a quiet moment */
            bool near = false;
            for (int k = 0; k < g->players; k++) near |= Vector2Distance(e->pos, Pl(g, k)->pos) < 330;
            if (near) {
                g->seenFuzzy = true;
                ShowMessage(g, TextFormat("Superposition! This %s is in 3 places until you slime it!",
                                          PARTICLES[e->type].name));
                g->messageTimer = 6.0f;   /* a big idea: give it time to be read */
                return;
            }
        }
        if (!e->alive || g->discovered[e->type]) continue;
        bool near = false;
        for (int k = 0; k < g->players; k++) near |= Vector2Distance(e->pos, Pl(g, k)->pos) < 330;
        if (!near) continue;
        g->discovered[e->type] = true;
        g->discoveredCount++;
        ShowMessage(g, TextFormat("New particle: %s!  %s", PARTICLES[e->type].name, PARTICLES[e->type].blurb));
    }
}

/* A shimmering thread between the two halves of each entangled pair. */
static void DrawLinks(void)
{
    float t = (float)GetTime();
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Entity *e = &sim.enemies[i];
        int j = e->partner;
        if (!e->alive || j <= i || j >= MAX_ENEMIES) continue;   /* draw each pair once */
        const Entity *o = &sim.enemies[j];
        if (!o->alive || o->partner != i) continue;
        Vector2 d = Vector2Subtract(o->pos, e->pos);
        float len = Vector2Length(d);
        if (len < 1) continue;
        Vector2 side = { -d.y / len, d.x / len };
        int dots = (int)(len / 9);
        for (int k = 1; k < dots; k++) {
            float f = (float)k / dots;
            float wave = sinf(f * 12.0f - t * 6.0f) * 5.0f * sinf(f * PI);
            Vector2 at = Vector2Add(Vector2Lerp(e->pos, o->pos, f), Vector2Scale(side, wave));
            float glow = 0.35f + 0.3f * sinf(f * 20.0f - t * 9.0f);
            DrawCircleV(at, 2.0f, ColorAlpha((Color){ 220, 200, 255, 255 }, glow));
        }
    }
}

/* A little + or - for the charged slimes, so kids can see which is which. */
static void DrawCharge(Vector2 c, int kind, float size, Color col)
{
    if (kind != SLIME_PLUS && kind != SLIME_MINUS) return;
    DrawLineEx((Vector2){ c.x - size, c.y }, (Vector2){ c.x + size, c.y }, 2.0f, col);
    if (kind == SLIME_PLUS) DrawLineEx((Vector2){ c.x, c.y - size }, (Vector2){ c.x, c.y + size }, 2.0f, col);
}

/* Slime tongues: a wobbly gooey strand from the player to a sticky blob at the tip.
   A caught particle sits inside the blob while it is pulled home. Each colour
   looks a bit different: red crackles with sparks, blue is bubbly, yellow is
   thick and drippy. */
static void DrawShots(void)
{
    float t = (float)GetTime();
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *s = &sim.shots[i];
        if (!s->alive) continue;
        const SimPlayer *o = &sim.players[s->owner];
        const SlimeDef *sd = &SLIMES[s->kind];
        Color fill = sd->color, dark = sd->dark;
        bool sticky = s->kind == SLIME_STICKY;

        if (o->active) {
            Vector2 base = Vector2Add(o->e.pos, Vector2Scale(o->e.facing, 8));
            Vector2 d = Vector2Subtract(s->pos, base);
            float len = Vector2Length(d);
            if (len > 4) {
                Vector2 side = { -d.y / len, d.x / len };
                /* wiggles more while stretching out, goes taut while pulling back */
                float amp = (s->back ? 2.0f : sticky ? 3.0f : 5.0f) * fminf(1.0f, len / 80.0f);
                float thick = sticky ? 1.3f : 0.0f;
                int dots = (int)(len / 5) + 2;
                #define STRAND_AT(f, extra) Vector2Add(Vector2Lerp(base, s->pos, (f)), \
                    Vector2Scale(side, sinf((f) * PI) * amp * sinf((f) * 9.0f - t * 16.0f + i) + (extra)))
                for (int pass = 0; pass < 2; pass++) {
                    for (int k = 0; k <= dots; k++) {
                        float f = (float)k / dots;
                        float r = 2.2f + 1.6f * f + thick;
                        DrawCircleV(STRAND_AT(f, 0), pass ? r : r + 1.3f, pass ? fill : dark);
                    }
                }
                for (int k = 1; k < dots; k += 3)   /* wet shine along the strand */
                    DrawCircleV(STRAND_AT((float)k / dots, -1.0f), 0.9f, ColorAlpha(WHITE, 0.55f));

                if (s->kind == SLIME_PLUS) {          /* electric crackles */
                    for (int k = 0; k < 3; k++) {
                        float f = fmodf(t * 3.7f + k * 0.37f + i * 0.13f, 1.0f);
                        Vector2 at = STRAND_AT(f, 0);
                        float j = 4.0f * sinf(t * 70.0f + k * 5);
                        DrawLineEx(at, Vector2Add(at, (Vector2){ j, -5 }), 1.5f, ColorAlpha((Color){ 255, 240, 170, 255 }, 0.9f));
                    }
                } else if (s->kind == SLIME_MINUS) {  /* bubbles travelling down the strand */
                    for (int k = 0; k < 4; k++) {
                        float f = fmodf(k * 0.25f - t * 1.6f + i * 0.1f + 4.0f, 1.0f);
                        Vector2 at = STRAND_AT(f, 0);
                        DrawCircleV(at, 3.6f, dark);
                        DrawCircleV(at, 2.8f, ColorAlpha((Color){ 190, 225, 255, 255 }, 0.9f));
                        DrawCircleV((Vector2){ at.x - 1, at.y - 1 }, 0.8f, WHITE);
                    }
                } else if (sticky) {                  /* drips hanging off the strand */
                    for (int k = 1; k < 4; k++) {
                        float f = k / 4.0f;
                        Vector2 at = STRAND_AT(f, 0);
                        float drop = 3.0f + 5.0f * (0.5f + 0.5f * sinf(t * 3.0f + k * 2.0f + i));
                        DrawLineEx(at, (Vector2){ at.x, at.y + drop }, 2.0f, fill);
                        DrawCircleV((Vector2){ at.x, at.y + drop }, 2.2f, fill);
                    }
                }
                #undef STRAND_AT
            }
        }

        float wob = 1.0f + 0.15f * sinf(t * 30.0f + i);
        if (s->carry >= 0) {   /* a particle stuck in a big blob of goo */
            const ParticleDef *pd = &PARTICLES[s->carry];
            float r = (pd->radius + 7.0f + (sticky ? 2.0f : 0.0f)) * wob;
            DrawCircleV(s->pos, r + 1.5f, dark);
            DrawCircleV(s->pos, r, fill);
            SparkDraw((ParticleType)s->carry, s->pos, SparkSize((ParticleType)s->carry), (Vector2){ 0.2f, 0.2f },
                      (Vector2){ -0.4f, 0.1f }, t + i, true, WHITE, 1.0f);
            DrawCircleV(s->pos, r, ColorAlpha(fill, 0.35f));   /* goo over the top */
            DrawCircleV((Vector2){ s->pos.x - r * 0.45f, s->pos.y - r * 0.45f }, 2.5f, ColorAlpha(WHITE, 0.85f));
        } else {
            float r = (SLIME_RADIUS + (sticky ? 2.0f : 0.0f)) * wob;
            DrawCircleV(s->pos, r + 1.5f, dark);
            DrawCircleV(s->pos, r, fill);
            DrawCircleV((Vector2){ s->pos.x - 2, s->pos.y - 2 }, 1.8f, ColorAlpha(WHITE, 0.85f));
            DrawCharge(s->pos, s->kind, 3.0f, WHITE);
        }
    }
}

/* One eye: white, a coloured iris and a pupil. `open` 0..1 (0 = shut, a line). */
static void DrawEyeIcon(Vector2 c, float size, float open, Color iris, float look)
{
    float h = size * 0.55f * open;
    if (open < 0.08f) { DrawLineEx((Vector2){ c.x - size, c.y }, (Vector2){ c.x + size, c.y }, 2, ColorAlpha(iris, 0.6f)); return; }
    DrawEllipse((int)c.x, (int)c.y, size + 1.5f, h + 1.5f, (Color){ 40, 20, 40, 255 });
    DrawEllipse((int)c.x, (int)c.y, size, h, (Color){ 250, 246, 250, 255 });
    float ir = fminf(size * 0.45f, h);
    Vector2 ic = { c.x + look * size * 0.25f, c.y };
    DrawCircleV(ic, ir, iris);
    DrawCircleV(ic, ir * 0.5f, (Color){ 20, 10, 25, 255 });
    DrawCircleV((Vector2){ ic.x - ir * 0.35f, ic.y - ir * 0.35f }, ir * 0.25f, WHITE);
}

/* Observer eyes: floating, blinking, looking around. A picked one is shut until it grows back. */
static void DrawEyes(Camera2D cam, int sw, int sh)
{
    float t = (float)GetTime();
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam), br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    for (int i = 0; i < world.eyeCount; i++) {
        const ObserverEye *e = &world.eyes[i];
        if (e->pos.x < tl.x - 40 || e->pos.x > br.x + 40 || e->pos.y < tl.y - 60 || e->pos.y > br.y + 40) continue;
        bool there = e->regrow <= 0;
        DrawEllipse((int)e->pos.x, (int)e->pos.y + 10, 14, 5, (Color){ 0, 0, 0, 70 });
        if (!there) { DrawEyeIcon((Vector2){ e->pos.x, e->pos.y - 8 }, 12, 0, OBSERVE_COL, 0); continue; }
        float bob = sinf(t * 2.2f + i) * 4.0f;
        Vector2 c = { e->pos.x, e->pos.y - 16 + bob };
        float pulse = 0.5f + 0.5f * sinf(t * 3.0f + i);
        BeginBlendMode(BLEND_ADDITIVE);
        GlowOval(c, 36, 36, ColorAlpha(OBSERVE_COL, 0.4f + 0.2f * pulse), ColorAlpha(OBSERVE_COL, 0));
        BeginBlendMode(BLEND_ALPHA);
        float blink = fmodf(t + i * 0.7f, 4.0f) > 3.85f ? 0.1f : 1.0f;   /* blinks now and then */
        DrawEyeIcon(c, 13, blink, (Color){ 200, 90, 190, 255 }, sinf(t * 0.9f + i * 2.0f));
        for (int k = 0; k < 3; k++) {   /* sparkles circling it */
            float a = t * 1.5f + k * 2.1f + i;
            DrawCircleV((Vector2){ c.x + cosf(a) * 22, c.y + sinf(a) * 12 }, 1.6f, ColorAlpha(WHITE, 0.8f));
        }
    }
}

static void DrawBlocks(Camera2D cam, int sw, int sh)
{
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam), br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    for (int i = 0; i < world.blockCount; i++) {   /* all the shadows first, so walls join up */
        Vector2 at = { world.blocks[i].tx * TILE + 18.0f, world.blocks[i].ty * TILE + 28.0f };
        if (at.x < tl.x - TILE || at.x > br.x + TILE || at.y < tl.y - TILE || at.y > br.y + TILE) continue;
        GlowOval(at, 26, 13, (Color){ 0, 0, 0, 150 }, BLANK);
    }
    for (int i = 0; i < world.blockCount; i++) {
        const Block *b = &world.blocks[i];
        float x = b->tx * (float)TILE, y = b->ty * (float)TILE;
        if (x < tl.x - TILE || x > br.x || y < tl.y - TILE || y > br.y) continue;
        GroundDrawBlock(b->kind, x, y, (unsigned)(b->tx * 73856093) ^ (unsigned)(b->ty * 19349663), 1.0f);
    }
}

/* For a few seconds after choosing or placing: a see-through block where F would put the next one. */
static void DrawBuildHints(const Game *g)
{
    float t = (float)GetTime();
    for (int k = 0; k < (g->net ? 1 : g->players); k++) {
        int id = g->pid[k];
        if (id < 0 || g->buildHint[id] <= 0) continue;
        const Entity *p = &sim.players[id].e;
        if (!p->alive) continue;
        Vector2 front = Vector2Add(p->pos, Vector2Scale(p->facing, 30));
        int tx = (int)floorf(front.x / TILE), ty = (int)floorf(front.y / TILE);
        float x = tx * (float)TILE, y = ty * (float)TILE, a = fminf(1.0f, g->buildHint[id]);
        if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H) continue;   /* the edge of the map */
        if (world.blockAt[ty][tx]) {   /* F would pick this one up */
            DrawRectangleLinesEx((Rectangle){ x - 2, y - 2, TILE + 4, TILE + 4 }, 2, ColorAlpha(MIST, 0.7f * a));
            continue;
        }
        GroundDrawBlock(p->buildKind, x, y, 1, 0.35f * a);
        float pulse = 0.5f + 0.5f * sinf(t * 6.0f);
        DrawRectangleLinesEx((Rectangle){ x, y, TILE, TILE }, 2, ColorAlpha(BLOCKS[p->buildKind].color, (0.5f + 0.4f * pulse) * a));
    }
}

/* The building panel, under the molecule panel: the three kinds of block, what they cost,
   how many are ready, and the molecules in stock. */
static void DrawBuildPanel(const Game *g, Rectangle area)
{
    const Entity *me = Pl(g, 0);
    DrawRectangleRounded(area, 0.08f, 6, (Color){ 7, 13, 16, 215 });
    DrawRectangleRoundedLinesEx(area, 0.08f, 6, 1.5f, ColorAlpha(MINT, 0.35f));
    float x = area.x + 10, y = area.y + 8;
    DrawText("BUILD", (int)x, (int)y, 14, ColorAlpha(MINT, 0.8f));
    const char *keys = HasPad(g, 0) ? "B choose  X place" : "Q choose  F place";
    DrawText(keys, (int)(area.x + area.width - 10 - MeasureText(keys, 12)), (int)y + 1, 12, ColorAlpha(MIST, 0.6f));
    y += 22;
    for (int k = 0; k < BLOCK_KINDS; k++) {
        bool sel = me->buildKind == k;
        if (sel) DrawRectangleRounded((Rectangle){ area.x + 4, y - 3, area.width - 8, 24 }, 0.3f, 4, ColorAlpha(BLOCKS[k].color, 0.18f));
        DrawRectangle((int)x, (int)y + 1, 16, 16, BLOCKS[k].color);
        DrawRectangleLines((int)x, (int)y + 1, 16, 16, BLOCKS[k].dark);
        DrawText(BLOCKS[k].name, (int)x + 24, (int)y + 2, 14, sel ? MIST : ColorAlpha(MIST, 0.7f));
        const char *right = sim.ready[k] > 0 ? TextFormat("%d ready", sim.ready[k]) : RecipeShort(k);
        DrawText(right, (int)(area.x + area.width - 10 - MeasureText(right, 12)), (int)y + 4, 12,
                 sim.ready[k] > 0 ? MINT : ColorAlpha(MIST, 0.55f));
        y += 26;
    }
    char stock[128] = "";
    for (int e = 0; e < ELEMENT_COUNT; e++)
        if (sim.lab.atoms[e] > 0) snprintf(stock + strlen(stock), sizeof stock - strlen(stock), "%s%d %s", stock[0] ? "  " : "", sim.lab.atoms[e], ELEMENTS[e].symbol);
    DrawText("Atoms in stock:", (int)x, (int)y + 1, 12, ColorAlpha(MIST, 0.6f));
    DrawText(stock[0] ? stock : "none", (int)x + 96, (int)y + 1, 12, stock[0] ? MIST : ColorAlpha(MIST, 0.5f));
    stock[0] = 0;
    y += 17;
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        int n = SimStock(&sim, m);
        if (n > 0) snprintf(stock + strlen(stock), sizeof stock - strlen(stock), "%s%d %s", stock[0] ? "  " : "", n, MOLECULES[m].formula);
    }
    DrawText("Molecules in stock:", (int)x, (int)y + 1, 12, ColorAlpha(MIST, 0.6f));
    int fs = 12;
    while (MeasureText(stock, fs) > area.width - 20 && fs > 8) fs--;
    DrawText(stock[0] ? stock : "none yet", (int)x, (int)y + 16, fs, stock[0] ? MIST : ColorAlpha(MIST, 0.5f));
}

/* Slime pools: bubbling puddles. Walk in to fill your slime fetcher. */
static void DrawPools(Camera2D cam, int sw, int sh)
{
    float t = (float)GetTime();
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam), br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    for (int i = 0; i < world.poolCount; i++) {
        const SlimePool *p = &world.pools[i];
        if (p->pos.x < tl.x - 40 || p->pos.x > br.x + 40 || p->pos.y < tl.y - 40 || p->pos.y > br.y + 40) continue;
        const SlimeDef *sd = &SLIMES[p->kind];
        float breathe = 1.0f + 0.04f * sinf(t * 2.0f + i);
        float rx = 22 * breathe, ry = 12 * breathe;
        Color lite = GlowMix(sd->color, WHITE, 0.45f);
        BeginBlendMode(BLEND_ADDITIVE);
        GlowOval(p->pos, 58, 38, ColorAlpha(sd->color, 0.26f + 0.05f * sinf(t * 2.0f + i)), ColorAlpha(sd->color, 0));
        BeginBlendMode(BLEND_ALPHA);
        for (int k = 0; k < 11; k++) {   /* a ring of pebbles around it */
            float a = k * (2 * PI / 11) + i, r = 3.2f + (k * 7 + i) % 3 * 0.8f;
            Vector2 c = { p->pos.x + cosf(a) * 28, p->pos.y + sinf(a) * 17 + 1 };
            GlowOval((Vector2){ c.x + 1, c.y + 2 }, r + 2, r + 1, (Color){ 0, 0, 0, 90 }, BLANK);
            GlowOval(c, r + 1, r * 0.8f + 1, (Color){ 14, 24, 30, 255 }, (Color){ 14, 24, 30, 255 });
            GlowOval(c, r, r * 0.8f, (Color){ 104, 130, 136, 255 }, (Color){ 58, 80, 88, 255 });
        }
        GlowOval(p->pos, rx + 2.5f, ry + 2.5f, sd->dark, sd->dark);
        GlowOval(p->pos, rx, ry, lite, sd->color);
        float slosh = fmodf(t * 0.35f + i * 0.4f, 1.0f);   /* a slow ripple */
        DrawEllipseLines((int)p->pos.x, (int)p->pos.y, rx * slosh, ry * slosh, ColorAlpha(WHITE, 0.45f * (1 - slosh)));
        GlowOval((Vector2){ p->pos.x - 8, p->pos.y - 5 }, 7, 2.6f, ColorAlpha(WHITE, 0.75f), ColorAlpha(WHITE, 0.35f));
        for (int k = 0; k < 3; k++) {   /* bubbles grow and pop */
            float life = fmodf(t * 0.8f + k * 0.33f + i * 0.17f, 1.0f);
            float bx = p->pos.x + sinf(i * 3.1f + k * 2.3f) * rx * 0.55f;
            float by = p->pos.y + cosf(i * 1.7f + k * 1.9f) * ry * 0.4f;
            if (life < 0.85f) {
                DrawCircleLines((int)bx, (int)by, 1.0f + life * 3.5f, ColorAlpha(WHITE, 0.7f));
            } else {
                DrawCircleV((Vector2){ bx, by - 3 }, 1.0f, ColorAlpha(WHITE, 0.8f));   /* pop! */
            }
        }
        DrawCharge(p->pos, p->kind, 4.0f, ColorAlpha(WHITE, 0.9f));
    }
}

/* With two players, a coloured ring and number so each kid can find themselves. */
static void DrawPlayerTags(const Game *g)
{
    if (g->players < 2 && !g->net) return;
    int count = g->net ? MAX_PLAYERS : g->players;
    for (int k = 0; k < count; k++) {
        int id = g->net ? k : g->pid[k];
        if (!sim.players[id].active) continue;
        const Entity *p = &sim.players[id].e;
        if (!p->alive) continue;
        Color c = PLAYER_COLOR[g->net ? id : k];
        DrawEllipseLines((int)p->pos.x, (int)(p->pos.y + p->radius * 0.8f), p->radius + 3, (p->radius + 3) * 0.4f, c);
        const char *n = !g->net ? TextFormat("%d", k + 1) : id == g->pid[0] ? "You" : CHARACTERS[sim.players[id].character].name;
        int y = (int)(p->pos.y - p->radius - 34);
        DrawTriangle((Vector2){ p->pos.x - 5, y + 14.0f }, (Vector2){ p->pos.x, y + 20.0f }, (Vector2){ p->pos.x + 5, y + 14.0f }, c);
        /* names of players standing close together go on separate rows */
        int w = MeasureText(n, 14), row = 0;
        for (int j = 0; j < k; j++) {
            int other = g->net ? j : g->pid[j];
            const Entity *o = &sim.players[other].e;
            if (sim.players[other].active && o->alive && fabsf(o->pos.x - p->pos.x) < w + 10 && fabsf(o->pos.y - p->pos.y) < 30) row++;
        }
        if (row > 0) DrawLine((int)p->pos.x, y + 14, (int)p->pos.x, y + 14 - row * 16, ColorAlpha(c, 0.6f));
        DrawText(n, (int)p->pos.x - w / 2, y - row * 16, 14, c);
    }
}

static void DrawHearts(const Game *g, int k, int y)
{
    const Entity *p = Pl(g, k);
    int x = 16;
    if (g->players > 1) {
        DrawText(TextFormat("P%d", k + 1), x, y, 18, PLAYER_COLOR[k]);
        x += 34;
    }
    if (g->net) {   /* online: a dot in my colour, matching my ring and map dot */
        DrawCircle(x + 6, y + 9, 6, PLAYER_COLOR[g->pid[0]]);
        x += 22;
    }
    for (int i = 0; i < p->maxHp; i++) {
        Color c = i < p->hp ? (Color){ 220, 50, 60, 255 } : (Color){ 60, 30, 35, 255 };
        DrawRectangle(x + i * 22, y, 18, 18, c);
        DrawRectangleLines(x + i * 22, y, 18, 18, (Color){ 20, 10, 10, 255 });
    }

    /* the slime fetcher: a tank that empties as you sling, in the slime's colour */
    const SlimeDef *sd = &SLIMES[p->slimeKind];
    int tx = x + p->maxHp * 22 + 16, tw = 110;
    float fill = (float)p->slime / SLIME_TANK;
    bool low = p->slime <= SLIME_TANK / 5;
    Rectangle tank = { (float)tx, (float)y + 1, (float)tw, 16 };
    DrawRectangleRounded(tank, 0.5f, 6, (Color){ 7, 13, 16, 220 });
    if (p->slime > 0)
        DrawRectangleRounded((Rectangle){ tank.x + 2, tank.y + 2, (tw - 4) * fill, 12 }, 0.5f, 6, sd->color);
    float blink = low && fmodf((float)GetTime(), 0.6f) < 0.3f ? 1.0f : 0.6f;
    DrawRectangleRoundedLinesEx(tank, 0.5f, 6, 1.5f, ColorAlpha(low ? (Color){ 255, 120, 120, 255 } : sd->color, blink));
    DrawCharge((Vector2){ tank.x + tw / 2.0f, tank.y + 8 }, p->slimeKind, 4.0f, WHITE);
    const char *label = p->slime > 0 ? sd->name : "Empty! Find a pool";
    DrawText(label, tx + tw + 8, y + 1, 16, ColorAlpha(p->slime > 0 ? sd->color : (Color){ 255, 120, 120, 255 }, 0.9f));

    /* observations: an open eye for each one you carry */
    int ex = tx + tw + 8 + MeasureText(label, 16) + 22;
    for (int i = 0; i < OBSERVE_MAX; i++)
        DrawEyeIcon((Vector2){ (float)ex + i * 26, (float)y + 9 }, 10, i < p->observes ? 1.0f : 0.0f, (Color){ 200, 90, 190, 255 }, 0);
}

/* One player's keys, in short, for the help line: "WASD, Space, E observe, Q/F build". */
static const char *DuoHelp(KeyLayout l)
{
    static char buf[2][128];
    char *b = buf[l == LAYOUT_P2];
    snprintf(b, sizeof buf[0], "%s, %s, %s observe, %s/%s block, %s menu", KeymapMoveName(l), KeymapFirst(l, ACT_ZAP),
             KeymapFirst(l, ACT_OBSERVE), KeymapFirst(l, ACT_CYCLE), KeymapFirst(l, ACT_BUILD), KeymapFirst(l, ACT_MENU));
    return b;
}

static void DrawHud(Game *g, int sw, int sh)
{
    for (int k = 0; k < g->players; k++) DrawHearts(g, k, 16 + k * 26);
    DrawText(TextFormat("Zapped %d    Beacons %d/%d    Particles %d/%d    Explored %.1f%%",
                        sim.zapped, sim.beaconsLit, world.shrineCount,
                        g->discoveredCount, PARTICLE_COUNT, WorldExploredPercent(&world)),
             16, 18 + g->players * 26, 20, ColorAlpha(MIST, 0.9f));

    Vector2 dots[MAX_PLAYERS];
    Color cols[MAX_PLAYERS];
    int nd = 0;
    if (g->net) {
        for (int i = 0; i < MAX_PLAYERS; i++) {
            if (!sim.players[i].active || i == g->pid[0]) continue;
            dots[nd] = sim.players[i].e.pos;
            cols[nd++] = PLAYER_COLOR[i];
        }
        dots[nd] = Pl(g, 0)->pos;   /* mine last, so it's on top */
        cols[nd++] = PLAYER_COLOR[g->pid[0]];
    } else {
        for (int k = 0; k < g->players; k++, nd++) {
            dots[nd] = Pl(g, k)->pos;
            cols[nd] = g->players == 1 ? PLAYER_COLOR[0] : PLAYER_COLOR[k];
        }
    }
    if (g->net) {
        int online = 0;
        for (int i = 0; i < MAX_PLAYERS; i++) online += sim.players[i].active;
        const char *who = TextFormat("%s:  %d player%s", g->net == NET_HOST ? "Hosting" : "Online", online, online == 1 ? "" : "s");
        DrawText(who, 16, 72 + g->players * 26, 18, ColorAlpha(MINT, 0.75f));
        if (g->net == NET_HOST) DrawText(TextFormat("Join code:  %s", hostCode), 16, 94 + g->players * 26, 18, ColorAlpha(MINT, 0.75f));
    }
    NeedsDraw(&sim, 16, 44 + g->players * 26);
    if (g->bigMap) {
        float size = (float)(sh < sw ? sh : sw) - 80;
        WorldDrawMap(&world, dots, cols, nd, (Rectangle){ (sw - size) / 2, (sh - size) / 2, size, size });
    } else {
        WorldDrawMap(&world, dots, cols, nd, (Rectangle){ (float)sw - 176, 16, 160, 160 });
        DrawLabPanel(&sim.lab, (Rectangle){ (float)sw - 216, 190, 200, 250 });
        const char *change = TextFormat("%s change", KeymapFirst(ShownLayout(g, 0), ACT_MENU));
        DrawText(change, sw - 26 - MeasureText(change, 12), 198, 12, ColorAlpha(MIST, 0.6f));
        DrawBuildPanel(g, (Rectangle){ (float)sw - 216, 448, 200, 165 });
    }

    bool anyOut = false;
    for (int k = 0; k < g->players; k++) anyOut |= !Pl(g, k)->alive;
    if (g->messageTimer > 0 || anyOut) {
        int fs = 26, w = MeasureText(g->message, fs);
        while (w > sw - 500 && fs > 16) w = MeasureText(g->message, fs -= 2);
        Rectangle box = { (sw - w) / 2.0f - 16, sh / 3.0f - 10, w + 32.0f, fs + 20.0f };
        DrawRectangleRounded(box, 0.3f, 6, (Color){ 7, 13, 16, 215 });
        DrawRectangleRoundedLinesEx(box, 0.3f, 6, 1.5f, ColorAlpha(MINT, 0.35f));
        DrawText(g->message, (sw - w) / 2, sh / 3, fs, MIST);
    }
    const char *help = g->players == 1
        ? (HasPad(g, 0) ? TextFormat("Stick move   %s: slime   %s: observe   %s/%s: choose/place block   %s: build menu   M map",
                                     KeymapFirst(LAYOUT_PAD, ACT_ZAP), KeymapFirst(LAYOUT_PAD, ACT_OBSERVE),
                                     KeymapFirst(LAYOUT_PAD, ACT_CYCLE), KeymapFirst(LAYOUT_PAD, ACT_BUILD), KeymapFirst(LAYOUT_PAD, ACT_MENU))
                        : TextFormat("%s move   %s/Click: slime   %s/Right-click: observe   %s/%s: choose/place block   %s: build menu   M map",
                                     KeymapMoveName(LAYOUT_SOLO), KeymapFirst(LAYOUT_SOLO, ACT_ZAP),
                                     KeymapFirst(LAYOUT_SOLO, ACT_OBSERVE), KeymapFirst(LAYOUT_SOLO, ACT_CYCLE),
                                     KeymapFirst(LAYOUT_SOLO, ACT_BUILD), KeymapFirst(LAYOUT_SOLO, ACT_MENU)))
        : TextFormat("P1: %s      P2: %s      M map",
                     HasPad(g, 0) ? "Gamepad 1" : DuoHelp(LAYOUT_P1), HasPad(g, 1) ? "Gamepad 2" : DuoHelp(LAYOUT_P2));
    DrawText(help, 16, sh - 28, 18, ColorAlpha(MINT, 0.6f));
}

/* Everyone has picked a character: straight into play. */
static void StartPlay(Game *g)
{
    for (int k = 0; k < g->players; k++) g->pid[k] = SimAddPlayer(&sim, g->character[k]);
    g->cam.target = Middle(g, NULL, NULL);
    g->cam.offset = (Vector2){ GetScreenWidth() / 2.0f, GetScreenHeight() / 2.0f };
    g->screen = SCREEN_PLAY;
    ShowMessage(g, TextFormat("Slime particles to collect their parts!  Press %s any time to choose what to build.",
                              KeymapFirst(ShownLayout(g, 0), ACT_MENU)));
    g->messageTimer = 7.0f;
    BringSaved(g);
}

static void DrawStarfield(int sw, int sh);

static void DrawFinale(Game *g, int sw, int sh)
{
    float t = (float)GetTime();

    DrawRectangle(0, 0, sw, sh, (Color){ 7, 13, 16, 230 });

    /* fireworks: bursts at random spots on screen, drawn with the world camera */
    g->fireworkTimer -= GetFrameTime();
    if (g->fireworkTimer <= 0) {
        g->fireworkTimer = 0.1f + (rand() % 20) / 100.0f;
        static const Color COLS[] = { { 159, 232, 219, 255 }, { 214, 120, 196, 255 }, { 150, 240, 110, 255 },
                                      { 250, 214, 60, 255 }, { 84, 128, 236, 255 }, { 226, 76, 76, 255 } };
        Vector2 sp = { (float)(rand() % sw), (float)(rand() % (sh * 2 / 3)) };
        FxBurst(GetScreenToWorld2D(sp, g->cam), COLS[rand() % 6], 70, 320);
    }
    BeginMode2D(g->cam);
        FxDraw();
    EndMode2D();

    int heroes[MAX_PLAYERS], nh = 0;
    if (g->net) { for (int i = 0; i < MAX_PLAYERS; i++) if (sim.players[i].active) heroes[nh++] = sim.players[i].character; }
    else        { for (int k = 0; k < g->players; k++) heroes[nh++] = g->character[k]; }
    const char *t1 = nh == 1 ? "You built them all!" : nh == 2 ? "You two built them all!" : "Your team built them all!";
    DrawText(t1, (sw - MeasureText(t1, 48)) / 2, 50, 48, MIST);
    const char *t2 = nh == 1 ? "MASTER MOLECULE MAKER" : "MASTER MOLECULE MAKERS";
    DrawText(t2, (sw - MeasureText(t2, 24)) / 2, 108, 24, ColorAlpha(MINT, 0.7f + 0.3f * sinf(t * 4)));

    /* the five molecules orbit the heroes */
    Vector2 c = { sw / 2.0f, sh / 2.0f + 30 };
    float ring = 170;
    for (int i = 0; i < MOLECULE_COUNT; i++) {
        float a = t * 0.35f + i * 2 * PI / MOLECULE_COUNT - PI / 2;
        Vector2 p = { c.x + cosf(a) * ring * 1.35f, c.y + sinf(a) * ring * 0.85f };
        DrawMolecule(i, p, 14, ALL_ATOMS);
        const char *name = MOLECULES[i].name;
        DrawText(name, (int)p.x - MeasureText(name, 16) / 2, (int)p.y + 50, 16, ColorAlpha(MIST, 0.85f));
    }
    DrawCircleV(c, 70 + 20 * (nh - 1), ColorAlpha(MINT, 0.08f + 0.04f * sinf(t * 3)));
    float scale = nh == 1 ? 5 : nh == 2 ? 4 : 3;
    for (int k = 0; k < nh; k++) {
        float bob = sinf(t * 3 + k * 1.5f) * 8;
        float x = c.x + (k - (nh - 1) / 2.0f) * 20 * scale * 1.2f;
        GhostDraw(heroes[k], (Vector2){ x, c.y - scale * 3 + bob }, scale * 6.5f, (Vector2){ 0.2f, 0.3f },
                  (Vector2){ -0.45f, 0.9f }, t + k, WHITE, 1.0f);
    }

    const char *st = TextFormat("Zapped %d particles   Lit %d beacons   Explored %.1f%%",
                                sim.zapped, sim.beaconsLit, WorldExploredPercent(&world));
    DrawText(st, (sw - MeasureText(st, 20)) / 2, sh - 84, 20, ColorAlpha(MIST, 0.8f));
    const char *h = HasPad(g, -1) ? "Press Enter or A to keep exploring" : "Press Enter to keep exploring";
    DrawText(h, (sw - MeasureText(h, 20)) / 2, sh - 48, 20, ColorAlpha(MINT, 0.6f + 0.4f * sinf(t * 4)));
}

/* "You made Water!": a box at the top for a moment, while play goes on. */
static void DrawMade(const Game *g, int sw)
{
    const MoleculeDef *m = &MOLECULES[g->madeMolecule];
    bool all = g->net && SimCollectionCount(&sim) == MOLECULE_COUNT && g->finaleShown;
    float a = fminf(1.0f, g->madeTimer * 2);
    Rectangle box = { sw / 2.0f - 230, 104, 460, 118 };
    DrawRectangleRounded(box, 0.15f, 8, ColorAlpha((Color){ 12, 26, 30, 255 }, 0.92f * a));
    DrawRectangleRoundedLinesEx(box, 0.15f, 8, 2.5f, ColorAlpha(MINT, a));
    if (a >= 1) DrawMolecule(g->madeMolecule, (Vector2){ box.x + 70, box.y + 58 + sinf((float)GetTime() * 2.5f) * 3 }, 13, ALL_ATOMS);
    int x = (int)box.x + 142;
    DrawText(all && g->madeTimer < 6 ? "Master Molecule Makers!" : TextFormat("You made %s!", m->name), x, (int)box.y + 16, 24, ColorAlpha(MIST, a));
    DrawText(m->blurb, x, (int)box.y + 48, 15, ColorAlpha(MIST, 0.85f * a));
    DrawText(TextFormat("%d in stock    Collection %d/%d", SimStock(&sim, g->madeMolecule), SimCollectionCount(&sim), MOLECULE_COUNT),
             x, (int)box.y + 72, 15, ColorAlpha(MINT, a));
    if (g->net != NET_CLIENT && exportPath[0]) DrawText("Saved for dewfog.com", x, (int)box.y + 94, 12, ColorAlpha(MINT, 0.6f * a));
}

/* ---------- the build menu ---------- */

static void CloseMenu(Game *g)
{
    g->menu.open = false;
    for (int k = 0; k < LOCAL_MAX; k++) g->holdFire[k] = true;
}

/* Open it, move around in it and choose. Offline the game waits meanwhile. */
static void UpdateMenu(Game *g)
{
    for (int k = 0; k < g->players; k++) {
        bool press = KeymapPressed(LayoutFor(g, k), ACT_MENU);
        for (int i = 0; i < MAX_PADS; i++) press |= PadOwned(g, k, i) && PadmapPressed(i, ACT_MENU);
        if (!press) continue;
        if (!g->menu.open) { MenuOpen(&g->menu, &sim, k); return; }
        if (g->menu.player == k) { CloseMenu(g); return; }
    }
    if (!g->menu.open) return;
    int k = g->menu.player, dx = 0, dy = 0;
    KeyLayout l = LayoutFor(g, k);
    dx = KeymapPressed(l, ACT_RIGHT) - KeymapPressed(l, ACT_LEFT);
    dy = KeymapPressed(l, ACT_DOWN) - KeymapPressed(l, ACT_UP);
    for (int i = 0; i < MAX_PADS; i++) {
        if (!PadOwned(g, k, i)) continue;
        if (pads[i].navX) dx = pads[i].navX;
        if (pads[i].navY) dy = pads[i].navY;
    }
    if (dx || dy) MenuMove(&g->menu, dx, dy);
    if (IsKeyPressed(KEY_BACKSPACE) || PadB(g, k)) { CloseMenu(g); return; }
    if (KeymapPressed(l, ACT_ZAP) || PadA(g, k) || (g->players == 1 && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)))) {
        g->pick[k] = MenuPick(&g->menu);
        CloseMenu(g);
    }
}

/* What the menu adds to a player's input: their choice, and no slime from the key that made it. */
static void MenuInput(Game *g, int k, PlayerInput *in)
{
    if (g->menu.open && g->menu.player == k) *in = (PlayerInput){ 0 };   /* online: stand still meanwhile */
    if (!in->shoot) g->holdFire[k] = false;
    if (g->holdFire[k]) { in->shoot = in->respawn = false; in->aim = (Vector2){ 0 }; }
    in->pick = (unsigned char)g->pick[k];
    g->pick[k] = 0;
}

static void DrawMenu(Game *g, int sw, int sh)
{
    int k = g->menu.player;
    KeyLayout l = ShownLayout(g, k);
    char hint[200];   /* a copy: the menu itself uses many TextFormats */
    snprintf(hint, sizeof hint, "%s", HasPad(g, k) ? TextFormat("Stick or d-pad: move    A: choose    B or %s: close", KeymapFirst(l, ACT_MENU))
                     : TextFormat("%s: move    %s or click: choose    %s: close%s", KeymapMoveName(l), KeymapFirst(l, ACT_ZAP), KeymapFirst(l, ACT_MENU),
                                  g->net ? "" : "    The game waits while you choose"));
    int pick = MenuDraw(&g->menu, &sim, sw, sh, hint);
    if (!pick) return;
    g->pick[k] = pick;
    CloseMenu(g);
}

/* Menus: the same deep-space backdrop as in play, drifting slowly past. */
static void DrawStarfield(int sw, int sh)
{
    float t = (float)GetTime();
    Vector2 drift = { MAP_W * TILE / 2.0f + t * 60.0f, MAP_H * TILE / 2.0f + t * 18.0f };
    SpaceDraw(drift, 1.0f, sw, sh);
}

/* ---------- 1 or 2 players ---------- */

static void UpdateDrawMode(Game *g, int sw, int sh)
{
    int *sel = &g->modeChoice;
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) *sel = (*sel + 1) % 3;
    if (IsKeyPressed(KEY_LEFT)  || IsKeyPressed(KEY_A)) *sel = (*sel + 2) % 3;
    int nav = PadNav(g, -1);
    if (nav) *sel = (*sel + 3 + nav) % 3;
    bool start = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || PadA(g, -1) || PadStart(g, -1);
    if (IsKeyPressed(KEY_ONE)   || IsKeyPressed(KEY_KP_1)) { *sel = 0; start = true; }
    if (IsKeyPressed(KEY_TWO)   || IsKeyPressed(KEY_KP_2)) { *sel = 1; start = true; }
    if (IsKeyPressed(KEY_THREE) || IsKeyPressed(KEY_KP_3)) { *sel = 2; start = true; }
    while (GetCharPressed() != 0) { }   /* don't let "3" end up in the address box */

    const int cardW = 280, cardH = 260, gap = 30;
    int x0 = (sw - 3 * cardW - 2 * gap) / 2, y0 = sh / 2 - cardH / 2 - 30;
    Vector2 mouse = GetMousePosition();
    float t = (float)GetTime();

    BeginDrawing();
    DrawStarfield(sw, sh);
    const char *title = "How many players?";
    DrawText(title, (sw - MeasureText(title, 40)) / 2, y0 - 80, 40, MIST);

    for (int i = 0; i < 3; i++) {
        Rectangle card = { (float)(x0 + i * (cardW + gap)), (float)y0, (float)cardW, (float)cardH };
        if (CheckCollisionPointRec(mouse, card)) {
            if (GetMouseDelta().x != 0 || GetMouseDelta().y != 0) *sel = i;
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { *sel = i; start = true; }
        }
        bool on = i == *sel;
        DrawRectangleRounded(card, 0.08f, 6, on ? (Color){ 26, 52, 56, 255 } : (Color){ 16, 30, 34, 255 });
        DrawRectangleRoundedLinesEx(card, 0.08f, 6, on ? 3 : 1, on ? MINT : ColorAlpha(MINT, 0.2f));

        int heroes = i == 0 ? 1 : i == 1 ? 2 : 3;
        float scale = i == 2 ? 4 : 5;
        for (int k = 0; k < heroes; k++) {
            float bob = on ? sinf(t * 4 + k * 1.5f) * 5 : 0;
            float spread = 20 * scale * (i == 2 ? 1.1f : 1.2f);
            float cx = card.x + cardW / 2.0f + (k - (heroes - 1) / 2.0f) * spread;
            GhostDraw(i == 2 ? k + 2 : k, (Vector2){ cx, card.y + 30 + (i == 2 ? 12 : 0) + scale * 9 - bob }, scale * 5.5f,
                      (Vector2){ 0.2f, 0.3f }, (Vector2){ -0.4f, 0.9f }, t + k, WHITE, on ? 1.0f : 0.8f);
        }
        if (i == 2) {   /* little signal waves above the online heroes */
            Vector2 c = { card.x + cardW / 2.0f, card.y + 40 };
            for (int r = 0; r < 3; r++)
                DrawRing(c, 10.0f + r * 9, 12.0f + r * 9, 225, 315, 12,
                         ColorAlpha(MINT, on ? 0.35f + 0.4f * (0.5f + 0.5f * sinf(t * 4 - r)) : 0.3f));
        }
        const char *label = i == 0 ? "1 Player" : i == 1 ? "2 Players" : "Online";
        DrawText(label, (int)(card.x + (cardW - MeasureText(label, 30)) / 2), (int)card.y + cardH - 70, 30, MIST);
        const char *sub = i == 0 ? "Explore on your own" : i == 1 ? "Together on this computer" : "Play with friends' computers";
        DrawText(sub, (int)(card.x + (cardW - MeasureText(sub, 18)) / 2), (int)card.y + cardH - 34, 18, ColorAlpha(MINT, 0.8f));
    }

    if (*sel == 1) {
        const char *l = TextFormat("Share the keyboard:  Player 1 uses %s + %s,  Player 2 uses %s + %s.",
                                   KeymapMoveName(LAYOUT_P1), KeymapFirst(LAYOUT_P1, ACT_ZAP),
                                   KeymapMoveName(LAYOUT_P2), KeymapFirst(LAYOUT_P2, ACT_ZAP));
        DrawText(l, (sw - MeasureText(l, 20)) / 2, y0 + cardH + 30, 20, ColorAlpha(MIST, 0.85f));
        const char *l2 = "Or plug in gamepads:  gamepad 1 is Player 1,  gamepad 2 is Player 2.";
        DrawText(l2, (sw - MeasureText(l2, 20)) / 2, y0 + cardH + 58, 20, ColorAlpha(MIST, 0.65f));
    } else if (*sel == 2) {
        const char *l = "Up to 4 friends, each on their own computer.  One of you hosts, the others join.";
        DrawText(l, (sw - MeasureText(l, 20)) / 2, y0 + cardH + 30, 20, ColorAlpha(MIST, 0.85f));
    }
    /* everything saved for dewfog.com, and what happened to a dropped file */
    const char *col = saved.games == 0 ? "Games you play are saved in the exports folder, ready for dewfog.com"
                    : TextFormat("Saved for dewfog.com:  %d molecule%s and %d atom%s from %d game%s",
                                 saved.molecules, saved.molecules == 1 ? "" : "s", saved.atoms, saved.atoms == 1 ? "" : "s",
                                 saved.games, saved.games == 1 ? "" : "s");
    DrawText(col, (sw - MeasureText(col, 18)) / 2, sh - 104, 18, ColorAlpha(MIST, 0.6f));
    const char *drop = noticeTimer > 0 ? notice : "Drop a .dewfog file here to import it";
    DrawText(drop, (sw - MeasureText(drop, 18)) / 2, sh - 80, 18,
             noticeTimer > 0 ? MINT : ColorAlpha(MIST, 0.4f));

    /* the Controls button: change which keys do what */
    Rectangle cb = { sw / 2.0f - 110, (float)(y0 + cardH + 88), 220, 40 };
    bool overC = CheckCollisionPointRec(mouse, cb);
    DrawRectangleRounded(cb, 0.4f, 8, overC ? (Color){ 26, 52, 56, 255 } : (Color){ 16, 30, 34, 230 });
    DrawRectangleRoundedLinesEx(cb, 0.4f, 8, overC ? 2 : 1, ColorAlpha(MINT, overC ? 0.9f : 0.4f));
    int padCount = 0;
    bool padY = false;   /* Y on any gamepad opens Controls too */
    for (int i = 0; i < MAX_PADS; i++) {
        padCount += pads[i].on;
        padY |= pads[i].on && IsGamepadButtonPressed(i, GAMEPAD_BUTTON_RIGHT_FACE_UP);
    }
    const char *cl = padCount ? "Controls  (C / Y)" : "Controls  (C)";
    DrawText(cl, (int)(cb.x + (cb.width - MeasureText(cl, 20)) / 2), (int)cb.y + 10, 20, overC ? MINT : MIST);
    bool controls = IsKeyPressed(KEY_C) || padY || (overC && IsMouseButtonPressed(MOUSE_BUTTON_LEFT));

    const char *hint = padCount == 0 ? "Left/Right to choose    Enter or click to pick    C controls    N music"
                     : TextFormat("Left/Right to choose    Enter, A or click to pick    C/Y controls    N music      %d gamepad%s connected",
                                  padCount, padCount == 1 ? "" : "s");
    DrawText(hint, (sw - MeasureText(hint, 20)) / 2, sh - 44, 20, ColorAlpha(MINT, 0.63f));
    EndDrawing();

    if (controls) { g->screen = SCREEN_CONTROLS; return; }
    if (start) {
        g->players = *sel == 1 ? 2 : 1;
        g->picked[0] = g->picked[1] = false;
        g->netError[0] = 0;
        g->screen = *sel == 2 ? SCREEN_ONLINE : SCREEN_SELECT;
        g->joinField = 0;
        if (*sel == 2 && !CodeNew(hostCode))   /* a new code each time */
            snprintf(g->netError, sizeof g->netError, "This computer couldn't make a safe join code, so it can't host.");
    }
}

/* ---------- online: host or join ---------- */

/* One typed (or pasted) character for the address or the code. */
static void TypeJoin(Game *g, int ch)
{
    bool letter = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-';
    char *text = g->joinField ? g->code : g->address;
    int len = (int)strlen(text), room = (int)(g->joinField ? sizeof g->code : sizeof g->address) - 1;
    if (g->joinField && ch >= 'a' && ch <= 'z') ch -= 32;   /* codes are shown in capitals */
    if (len < room && (letter || (!g->joinField && (ch == '.' || ch == ':')))) { text[len] = (char)ch; text[len + 1] = 0; }
}

static void UpdateDrawOnline(Game *g, int sw, int sh)
{
    static double copied = -10;   /* when the code was last copied */
    int *sel = &g->onlineChoice;
    bool back = PadB(g, -1);
    bool go = PadA(g, -1) || PadStart(g, -1) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);

    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (*sel == 1) {   /* typing the host's address and code */
        int ch;
        while ((ch = GetCharPressed()) != 0) if (!ctrl) TypeJoin(g, ch);
        if (ctrl && IsKeyPressed(KEY_V)) {
            const char *paste = GetClipboardText();
            for (int i = 0; paste && paste[i] && i < 200; i++) TypeJoin(g, (unsigned char)paste[i]);
        }
        char *text = g->joinField ? g->code : g->address;
        int len = (int)strlen(text);
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) {
            if (len > 0) text[len - 1] = 0;
            else if (IsKeyPressed(KEY_BACKSPACE)) { if (g->joinField) g->joinField = 0; else back = true; }
        }
        if (IsKeyPressed(KEY_TAB)) g->joinField = !g->joinField;
        if (IsKeyPressed(KEY_DOWN)) g->joinField = 1;
        if (IsKeyPressed(KEY_UP)) g->joinField = 0;
        if (IsKeyPressed(KEY_LEFT)) *sel = 0;
    } else {
        while (GetCharPressed() != 0) { }   /* ignore typing while "Host" is highlighted */
        if (ctrl && IsKeyPressed(KEY_C) && hostCode[0]) { SetClipboardText(hostCode); copied = GetTime(); }
        if (IsKeyPressed(KEY_BACKSPACE)) back = true;
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_TAB)) *sel = 1;
    }
    int nav = PadNav(g, -1);
    if (nav) *sel = nav > 0 ? 1 : 0;

    const int cardW = 400, cardH = 270, gap = 40;
    int x0 = (sw - 2 * cardW - gap) / 2, y0 = sh / 2 - cardH / 2 - 60;
    Vector2 mouse = GetMousePosition();

    BeginDrawing();
    DrawStarfield(sw, sh);
    const char *title = "Play online";
    DrawText(title, (sw - MeasureText(title, 40)) / 2, y0 - 80, 40, MIST);

    char addrs[4][48];
    int addrCount = NetLocalAddresses(addrs, 4);

    for (int i = 0; i < 2; i++) {
        Rectangle card = { (float)(x0 + i * (cardW + gap)), (float)y0, (float)cardW, (float)cardH };
        if (CheckCollisionPointRec(mouse, card)) {
            if (GetMouseDelta().x != 0 || GetMouseDelta().y != 0) *sel = i;
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { if (*sel == i && !(i == 1 && mouse.y > card.y + 74)) go = true; *sel = i; }   /* the lower part is for typing */
        }
        bool on = i == *sel;
        DrawRectangleRounded(card, 0.08f, 6, on ? (Color){ 26, 52, 56, 255 } : (Color){ 16, 30, 34, 255 });
        DrawRectangleRoundedLinesEx(card, 0.08f, 6, on ? 3 : 1, on ? MINT : ColorAlpha(MINT, 0.2f));
        int cx = (int)(card.x + cardW / 2), y = (int)card.y + 24;
        const char *label = i == 0 ? "Host a game" : "Join a game";
        DrawText(label, cx - MeasureText(label, 30) / 2, y, 30, MIST);
        y += 50;
        if (i == 0) {
            const char *a = "Friends join using your address:";
            DrawText(a, cx - MeasureText(a, 18) / 2, y, 18, ColorAlpha(MIST, 0.75f));
            y += 30;
            if (addrCount == 0) {
                const char *none = "(not connected to a network)";
                DrawText(none, cx - MeasureText(none, 22) / 2, y, 22, ColorAlpha(PLAYER_COLOR[0], 0.9f));
            }
            for (int k = 0; k < addrCount && k < 2; k++, y += 30)
                DrawText(addrs[k], cx - MeasureText(addrs[k], 26) / 2, y, 26, MINT);
            y = (int)card.y + 172;
            const char *c = "and this join code:";
            DrawText(c, cx - MeasureText(c, 18) / 2, y, 18, ColorAlpha(MIST, 0.75f));
            DrawText(hostCode, cx - MeasureText(hostCode, 26) / 2, y + 26, 26, MINT);
            const char *how = GetTime() - copied < 2 ? "Copied!" : "Ctrl+C copies the code";
            DrawText(how, cx - MeasureText(how, 16) / 2, y + 60, 16, ColorAlpha(MIST, 0.55f));
        } else {
            for (int f = 0; f < 2; f++, y += 90) {
                const char *a = f ? "...and the join code:" : "Type the address the host sees:";
                DrawText(a, cx - MeasureText(a, 18) / 2, y, 18, ColorAlpha(MIST, 0.75f));
                Rectangle box = { card.x + 30, y + 28.0f, cardW - 60.0f, 40 };
                if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, box)) g->joinField = f;
                bool typing = on && g->joinField == f;
                DrawRectangleRounded(box, 0.2f, 6, (Color){ 7, 13, 16, 255 });
                DrawRectangleRoundedLinesEx(box, 0.2f, 6, typing ? 2 : 1, ColorAlpha(MINT, typing ? 0.8f : 0.3f));
                const char *value = f ? g->code : g->address;
                const char *text = value[0] ? value : typing ? "" : f ? "BCDF-GHJK-LMNP-QRST" : "192.168.1.20";
                int fs = 24;
                while (MeasureText(text, fs) > box.width - 30 && fs > 10) fs--;
                DrawText(text, (int)box.x + 12, (int)box.y + 20 - fs / 2, fs, value[0] ? MIST : ColorAlpha(MIST, 0.25f));
                if (typing && fmodf((float)GetTime(), 1.0f) < 0.6f)
                    DrawRectangle((int)box.x + 14 + MeasureText(text, fs), (int)box.y + 8, 3, 24, MINT);
            }
        }
    }

    int iy = y0 + cardH + 30;
    if (g->netError[0]) {
        DrawText(g->netError, (sw - MeasureText(g->netError, 22)) / 2, iy, 22, PLAYER_COLOR[0]);
        iy += 36;
    }
    const char *l1 = "Works on the same home network (Wi-Fi) right away.";
    DrawText(l1, (sw - MeasureText(l1, 20)) / 2, iy, 20, ColorAlpha(MIST, 0.7f));
    const char *l2 = TextFormat("Over the internet, the host's grown-up needs to open port %d on the router.", NET_PORT);
    DrawText(l2, (sw - MeasureText(l2, 18)) / 2, iy + 28, 18, ColorAlpha(MIST, 0.5f));

    const char *hint = *sel == 1 ? "Up/Down: address or code    Ctrl+V: paste    Enter to go    Left: host instead    Backspace / B: back"
                                 : "Left/Right to choose    Enter to go    Backspace / B: back";
    DrawText(hint, (sw - MeasureText(hint, 20)) / 2, sh - 44, 20, ColorAlpha(MINT, 0.63f));
    EndDrawing();

    if (back) { g->screen = SCREEN_MODE; g->netError[0] = 0; return; }
    if (go) {
        char tidy[CODE_TEXT];
        if (*sel == 0 && !hostCode[0]) return;   /* no safe code: the message says so */
        if (*sel == 1 && !g->address[0]) { g->joinField = 0; snprintf(g->netError, sizeof g->netError, "Type the host's address first."); return; }
        if (*sel == 1 && !CodeTidy(g->code, tidy)) {
            snprintf(g->netError, sizeof g->netError, g->code[0] || g->joinField ? "The join code has 16 letters. The host can see it." : "Now type the join code.");
            g->joinField = 1;
            return;
        }
        g->net = *sel == 0 ? NET_HOST : NET_CLIENT;
        g->netError[0] = 0;
        g->picked[0] = false;
        g->screen = SCREEN_SELECT;
    }
}

/* Character picked: start hosting, or start joining. */
static void GoOnline(Game *g)
{
    if (g->net == NET_HOST) {
        if (!NetHostStart(NET_PORT, worldSeed, hostCode, g->netError, sizeof g->netError)) {
            g->net = NET_OFF;
            g->screen = SCREEN_ONLINE;
            return;
        }
        StartPlay(g);
    } else {
        if (!NetClientConnect(g->address, g->code, g->character[0], g->netError, sizeof g->netError)) {
            g->net = NET_OFF;
            g->screen = SCREEN_ONLINE;
            return;
        }
        g->screen = SCREEN_CONNECTING;
    }
}

/* Waiting for the host to answer, or for the first snapshot. */
static void UpdateDrawWaiting(Game *g, int sw, int sh, const char *title, const char *sub, const char *hint)
{
    float t = (float)GetTime();
    BeginDrawing();
    DrawStarfield(sw, sh);
    DrawText(title, (sw - MeasureText(title, 36)) / 2, sh / 2 - 60, 36, MIST);
    if (sub) DrawText(sub, (sw - MeasureText(sub, 22)) / 2, sh / 2, 22, ColorAlpha(MINT, 0.85f));
    if (g->screen == SCREEN_CONNECTING)
        for (int k = 0; k < 3; k++)
            DrawCircle(sw / 2 - 24 + k * 24, sh / 2 + 60, 6, ColorAlpha(MINT, 0.3f + 0.7f * (0.5f + 0.5f * sinf(t * 5 - k))));
    DrawText(hint, (sw - MeasureText(hint, 20)) / 2, sh - 44, 20, ColorAlpha(MINT, 0.63f));
    EndDrawing();
}

/* ---------- character select ---------- */

static void DrawStat(const char *label, float frac, int x, int y)
{
    DrawText(label, x, y, 18, ColorAlpha(MIST, 0.86f));
    DrawRectangle(x + 90, y + 3, 160, 12, ColorAlpha(MINT, 0.12f));
    DrawRectangle(x + 90, y + 3, (int)(160 * frac), 12, ColorAlpha(MINT, 0.9f));
}

static void DrawCharacterInfo(const CharacterDef *c, int x, int y, bool twoColumns, Color nameColor)
{
    DrawText(TextFormat("%s, %s", c->name, c->title), x, y, 28, nameColor);
    DrawText(c->blurb, x, y + 34, 20, ColorAlpha(MIST, 0.8f));
    int x2 = twoColumns ? x + 280 : x, y2 = twoColumns ? y + 70 : y + 142;
    DrawStat("Health", c->maxHp / 8.0f,          x,  y + 70);
    DrawStat("Speed",  (c->speed - 100) / 120.0f, x,  y + 94);
    DrawStat("Sight",  c->reveal / 13.0f,        x,  y + 118);
    DrawStat("Slime",  c->damage / 2.0f,         x2, y2);
    DrawStat("Range",  c->reach / 66.0f,         x2, y2 + 24);
    DrawStat("Attack", 0.26f / c->cooldown,      x2, y2 + 48);
}

static void UpdateDrawSelect(Game *g, int sw, int sh)
{
    const bool duo = g->players == 2;
    /* each player moves their cursor with their own left/right keys and picks with zap
       (one player alone can also use the arrows and Enter) */
    for (int k = 0; k < g->players; k++) {
        KeyLayout lay = LayoutFor(g, k);
        bool right = KeymapPressed(lay, ACT_RIGHT) || (!duo && IsKeyPressed(KEY_RIGHT));
        bool left  = KeymapPressed(lay, ACT_LEFT)  || (!duo && IsKeyPressed(KEY_LEFT));
        bool pick  = KeymapPressed(lay, ACT_ZAP)   || (!duo && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)));
        int *ch = &g->character[k];
        int nav = PadNav(g, k);
        if (!g->picked[k] && (right || nav > 0)) *ch = (*ch + 1) % CHARACTER_COUNT;
        if (!g->picked[k] && (left || nav < 0)) *ch = (*ch + CHARACTER_COUNT - 1) % CHARACTER_COUNT;
        if (pick || PadA(g, k)) g->picked[k] = !g->picked[k];   /* press again to change your mind */
        if (PadB(g, k)) {   /* B: un-pick, or go back if you hadn't picked */
            if (g->picked[k]) g->picked[k] = false;
            else { g->screen = g->net ? SCREEN_ONLINE : SCREEN_MODE; g->net = NET_OFF; return; }
        }
    }
    if (IsKeyPressed(KEY_BACKSPACE)) { g->screen = g->net ? SCREEN_ONLINE : SCREEN_MODE; g->net = NET_OFF; return; }

    const int scale = 5, cardW = 20 * scale + 30, cardH = 24 * scale + 60, gap = 16;
    int total = CHARACTER_COUNT * cardW + (CHARACTER_COUNT - 1) * gap;
    int x0 = (sw - total) / 2, y0 = sh / 2 - cardH / 2 - 60;
    Vector2 mouse = GetMousePosition();

    BeginDrawing();
    DrawStarfield(sw, sh);
    const char *title = duo ? "Choose your souls" : "Choose your soul";
    DrawText(title, (sw - MeasureText(title, 40)) / 2, y0 - 80, 40, MIST);

    for (int i = 0; i < CHARACTER_COUNT; i++) {
        Rectangle card = { (float)(x0 + i * (cardW + gap)), (float)y0, (float)cardW, (float)cardH };
        if (CheckCollisionPointRec(mouse, card) && !g->picked[0]) {   /* the mouse belongs to player 1 */
            if (GetMouseDelta().x != 0 || GetMouseDelta().y != 0) g->character[0] = i;
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { g->character[0] = i; g->picked[0] = true; }
        }
        int who = -1, count = 0;
        for (int k = 0; k < g->players; k++) if (g->character[k] == i) { who = k; count++; }
        bool sel = who >= 0;
        Color edge = !sel ? ColorAlpha(MINT, 0.2f) : duo ? PLAYER_COLOR[who] : MINT;
        DrawRectangleRounded(card, 0.08f, 6, sel ? (Color){ 26, 52, 56, 255 } : (Color){ 16, 30, 34, 255 });
        DrawRectangleRoundedLinesEx(card, 0.08f, 6, sel ? 3 : 1, edge);
        if (count == 2)   /* both on the same card: second outline in player 1's colour */
            DrawRectangleRoundedLinesEx((Rectangle){ card.x - 5, card.y - 5, card.width + 10, card.height + 10 }, 0.08f, 6, 3, PLAYER_COLOR[0]);

        bool locked = sel && g->picked[who];
        float now = (float)GetTime();
        float bob = sel && !locked ? sinf(now * 4.0f) * 4.0f : 0.0f;
        GhostDraw(i, (Vector2){ card.x + cardW / 2.0f, card.y + 58 + bob }, 30, (Vector2){ 0.15f, 0.3f },
                  (Vector2){ -0.4f, 0.9f }, sel ? now + i : 1.0f + i * 0.5f, WHITE, sel ? 1.0f : 0.85f);
        const char *name = CHARACTERS[i].name;
        DrawText(name, (int)(card.x + (cardW - MeasureText(name, 20)) / 2), (int)(card.y + cardH - 36), 20, MIST);

        if (duo) {   /* "P1" / "P2" badges above the card, with a tick once locked in */
            int bx = (int)card.x + 6;
            for (int k = 0; k < 2; k++) {
                if (g->character[k] != i) continue;
                const char *b = g->picked[k] ? TextFormat("P%d ready", k + 1) : TextFormat("P%d", k + 1);
                DrawText(b, bx, (int)card.y - 24, 18, PLAYER_COLOR[k]);
                bx += MeasureText(b, 18) + 10;
            }
        }
    }

    int iy = y0 + cardH + 30;
    if (!duo) {
        DrawCharacterInfo(&CHARACTERS[g->character[0]], sw / 2 - 260, iy, true, MINT);
    } else {
        for (int k = 0; k < 2; k++)
            DrawCharacterInfo(&CHARACTERS[g->character[k]], k == 0 ? sw / 2 - 420 : sw / 2 + 80, iy, false, PLAYER_COLOR[k]);
    }

    const char *hint = duo ? TextFormat("P1: %s/%s + %s      P2: %s/%s + %s      Gamepads: stick + A      Backspace / B: back",
                                        KeymapFirst(LAYOUT_P1, ACT_LEFT), KeymapFirst(LAYOUT_P1, ACT_RIGHT), KeymapFirst(LAYOUT_P1, ACT_ZAP),
                                        KeymapFirst(LAYOUT_P2, ACT_LEFT), KeymapFirst(LAYOUT_P2, ACT_RIGHT), KeymapFirst(LAYOUT_P2, ACT_ZAP))
                           : "Left/Right to choose    Enter, A or click to begin    Backspace / B: back    N music";
    DrawText(hint, (sw - MeasureText(hint, 20)) / 2, sh - 44, 20, ColorAlpha(MINT, 0.63f));
    EndDrawing();

    bool ready = true;
    for (int k = 0; k < g->players; k++) ready &= g->picked[k];
    if (ready) {
        if (g->net) GoOnline(g);
        else StartPlay(g);
    }
}

/* ---------- online, every frame ---------- */

/* Throw away the world and game and make a new one: a fresh random one, or the host's. */
static void NewWorld(unsigned seed)
{
    worldSeed = seed;
    WorldUnloadGraphics(&world);
    WorldGenerate(&world, seed);
    WorldInitGraphics(&world);
    SpaceUnload();
    SpaceLoad(seed);   /* each world has its own sky, the same for everyone in it */
    srand(seed ^ 0x9e3779b9u);
    SimInit(&sim, &world);
    StartRecording(seed);
    FxClear();
}

/* Keep who is playing and their choices; forget everything about the last game. */
static void ResetGame(Game *g)
{
    Game keep = *g;
    memset(g, 0, sizeof *g);
    g->players = keep.players;
    g->modeChoice = keep.modeChoice;
    g->onlineChoice = keep.onlineChoice;
    memcpy(g->character, keep.character, sizeof g->character);
    memcpy(g->address, keep.address, sizeof g->address);
    memcpy(g->code, keep.code, sizeof g->code);
    memcpy(g->netError, keep.netError, sizeof g->netError);
    g->pid[0] = g->pid[1] = -1;
    g->cam = (Camera2D){ .target = sim.spawn, .offset = { GetScreenWidth() / 2.0f, GetScreenHeight() / 2.0f }, .zoom = MAX_ZOOM };
}

/* Say who arrived and who left. */
static void Roster(Game *g)
{
    for (int i = 0; i < MAX_PLAYERS; i++) {
        bool on = sim.players[i].active;
        if (on == g->knownActive[i]) continue;
        g->knownActive[i] = on;
        if (i == g->pid[0]) continue;
        const char *name = CHARACTERS[sim.players[i].character].name;
        ShowMessage(g, on ? TextFormat("%s joined the game!", name) : TextFormat("%s left the game.", name));
    }
}

static void NetFrame(Game *g, float dt)
{
    if (g->net == NET_HOST) {
        NetHostPoll(&sim);
        NetHostSend(&sim, dt);
        Roster(g);
        return;
    }
    if (g->net != NET_CLIENT) return;

    sim.eventCount = 0;   /* events arrive with snapshots */
    NetClientResult r;
    /* at most a couple of seconds' worth per frame, so a host that never stops sending can't freeze us */
    for (int k = 0; k < 64 && (r = NetClientPoll(&sim, g->netError, sizeof g->netError)) != NETC_NOTHING; k++) {
        if (r == NETC_WELCOME) {
            NewWorld(NetClientSeed());   /* the host's asteroid, made from the same seed */
            sim.rec = NULL;              /* the host records this game, for everyone */
            int net = g->net;
            Screen screen = g->screen;
            ResetGame(g);
            g->net = net;
            g->screen = screen;
            g->pid[0] = NetClientPlayer();
        } else if (r == NETC_SNAPSHOT && !g->synced) {
            g->synced = true;
            for (int i = 0; i < MAX_PLAYERS; i++) g->knownActive[i] = sim.players[i].active;   /* no hello for everyone */
        } else if (r == NETC_FAILED) {
            g->net = NET_OFF;
            g->screen = SCREEN_ONLINE;
            return;
        } else if (r == NETC_LOST) {
            g->net = NET_OFF;
            g->screen = SCREEN_LOST;
            return;
        }
    }
    if (!g->synced) return;
    Roster(g);

    if (g->screen == SCREEN_CONNECTING) {   /* the first snapshot is here: we're in */
        g->screen = SCREEN_PLAY;
        g->cam.target = Pl(g, 0)->pos;
        ShowMessage(g, TextFormat("Slime particles to collect their parts!  Press %s any time to choose what to build.",
                                  KeymapFirst(ShownLayout(g, 0), ACT_MENU)));
        g->messageTimer = 7.0f;
    }
}

/* ---------- main loop ---------- */

/* ---------- Controls: which keys do what ---------- */

static struct {
    int layout;         /* KeyLayout being shown */
    int row;            /* 0 = the layout tabs, 1..ACT_COUNT = actions, ACT_COUNT + 1 = the buttons */
    int col;            /* key slot (0..KEY_SLOTS-1), or 0 Reset / 1 Done on the button row */
    bool waiting;       /* waiting for the new key */
    char note[200];
    float noteTimer;
} ctl;

static void ControlsNote(const char *text)
{
    snprintf(ctl.note, sizeof ctl.note, "%s", text);
    ctl.noteTimer = 5.0f;
}

/* "Move up", or "Player 2's Move up" when it belongs to the other player. */
static const char *ActionOf(int layout, int action)
{
    if (layout == ctl.layout) return ACTION_NAMES[action];
    return TextFormat("Player %d's %s", layout == LAYOUT_P1 ? 1 : 2, ACTION_NAMES[action]);
}

static void ControlsLeave(Game *g)
{
    ctl.waiting = false;
    SetExitKey(KEY_ESCAPE);
    g->screen = SCREEN_MODE;
}

static void UpdateDrawControls(Game *g, int sw, int sh)
{
    SetExitKey(KEY_NULL);   /* Esc must not close the game while on this screen */
    const int buttons = ACT_COUNT + 1;
    float dt = GetFrameTime();
    if (ctl.noteTimer > 0) ctl.noteTimer -= dt;

    /* layout of the page */
    const int labelW = 230, boxW = 160, boxH = 38, rowH = 41, gapX = 14;
    int tableW = labelW + KEY_SLOTS * (boxW + gapX);
    int x0 = (sw - tableW) / 2;
    int top = sh / 2 - (ACT_COUNT * rowH) / 2 + 4;
    Rectangle tabs[LAYOUT_COUNT], boxes[ACT_COUNT][KEY_SLOTS], btn[2];
    const int tabW = 220;
    for (int l = 0; l < LAYOUT_COUNT; l++)
        tabs[l] = (Rectangle){ sw / 2.0f - (LAYOUT_COUNT * (tabW + 10) - 10) / 2.0f + l * (tabW + 10), top - 70.0f, tabW, 40 };
    for (int a = 0; a < ACT_COUNT; a++)
        for (int s = 0; s < KEY_SLOTS; s++)
            boxes[a][s] = (Rectangle){ (float)(x0 + labelW + s * (boxW + gapX)), (float)(top + a * rowH), boxW, boxH };
    float by = top + ACT_COUNT * rowH + 14.0f;
    btn[0] = (Rectangle){ sw / 2.0f - 230, by, 220, 42 };
    btn[1] = (Rectangle){ sw / 2.0f + 10, by, 220, 42 };

    Vector2 mouse = GetMousePosition();
    bool moved = GetMouseDelta().x != 0 || GetMouseDelta().y != 0;
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    bool activate = false;

    bool padTab = ctl.layout == LAYOUT_PAD;
    if (ctl.waiting) {
        /* the next key (or, on the Gamepad tab, button) pressed goes in the box */
        int key = GetKeyPressed();
        int button = 0;
        for (int i = 0; i < MAX_PADS && !button; i++)
            for (int b = 1; b <= GAMEPAD_BUTTON_RIGHT_THUMB && !button; b++)
                if (IsGamepadButtonPressed(i, b)) button = b;
        int a = ctl.row - 1, s = ctl.col;
        if (click) ctl.waiting = false;
        else if (key == KEY_ESCAPE || (padTab && button == GAMEPAD_BUTTON_MIDDLE_RIGHT)) { ctl.waiting = false; ControlsNote("Nothing changed."); }
        else if (padTab) {
            if (button == GAMEPAD_BUTTON_MIDDLE)
                ControlsNote("The middle button belongs to the computer, so it can't be used here. Try another button!");
            else if (button > 0) {
                int ol = 0, oa = 0;
                int old = KeymapGet(LAYOUT_PAD, a, s);
                int r = KeymapSet(LAYOUT_PAD, a, s, button, &ol, &oa);
                if (r == SET_REFUSED)
                    ControlsNote(TextFormat("%s is the only button for %s. Give that another button first.", ButtonName(button), ACTION_NAMES[oa]));
                else {
                    if (r == SET_SWAPPED)
                        ControlsNote(TextFormat("%s now uses %s, and %s gets %s instead.", ACTION_NAMES[a], ButtonName(button), ACTION_NAMES[oa], ButtonName(old)));
                    else if (r == SET_TAKEN)
                        ControlsNote(TextFormat("%s now uses %s (it was %s's button).", ACTION_NAMES[a], ButtonName(button), ACTION_NAMES[oa]));
                    else
                        ControlsNote(TextFormat("%s now uses %s.", ACTION_NAMES[a], ButtonName(button)));
                    if (!KeymapSave()) ControlsNote("Couldn't save keys.cfg next to the game. The buttons work until you quit.");
                }
                ctl.waiting = false;
            }
        }
        else if (key > 0 && KeyReserved(key)) {
            const char *why = key == KEY_M ? "M opens the map" : key == KEY_N ? "N turns the music on and off"
                            : key == KEY_F11 ? "F11 is for full screen" : key == KEY_DELETE ? "Delete clears a box"
                            : "Esc and Backspace are for going back";
            ControlsNote(TextFormat("%s, so it can't be used here. Try another key!", why));
        } else if (key > 0) {
            int ol = 0, oa = 0;
            int old = KeymapGet(ctl.layout, a, s);
            int r = KeymapSet(ctl.layout, a, s, key, &ol, &oa);
            if (r == SET_REFUSED)
                ControlsNote(TextFormat("%s is the only key for %s. Give that another key first.", KeyName(key), ActionOf(ol, oa)));
            else {
                if (r == SET_SWAPPED)
                    ControlsNote(TextFormat("%s now uses %s, and %s gets %s instead.", ACTION_NAMES[a], KeyName(key), ActionOf(ol, oa), KeyName(old)));
                else if (r == SET_TAKEN)
                    ControlsNote(TextFormat("%s now uses %s (it was %s's key).", ACTION_NAMES[a], KeyName(key), ActionOf(ol, oa)));
                else
                    ControlsNote(TextFormat("%s now uses %s.", ACTION_NAMES[a], KeyName(key)));
                if (!KeymapSave()) ControlsNote("Couldn't save keys.cfg next to the game. The keys work until you quit.");
            }
            ctl.waiting = false;
        }
    } else {
        /* move around with the arrow keys or a gamepad's stick and d-pad (always, whatever they
           are set to do in play), or the mouse */
        int padX = 0, padY = 0;
        for (int i = 0; i < MAX_PADS; i++) { if (pads[i].navX) padX = pads[i].navX; if (pads[i].navY) padY = pads[i].navY; }
        if (IsKeyPressed(KEY_DOWN) || padY > 0) { ctl.row = (ctl.row + 1) % (buttons + 1); if (ctl.row == buttons) ctl.col = 1; }
        if (IsKeyPressed(KEY_UP) || padY < 0)   { ctl.row = (ctl.row + buttons) % (buttons + 1); if (ctl.row == buttons) ctl.col = 1; }
        int dx = IsKeyPressed(KEY_RIGHT) - IsKeyPressed(KEY_LEFT) + padX;
        if (dx) {
            if (ctl.row == 0) ctl.layout = (ctl.layout + LAYOUT_COUNT + dx) % LAYOUT_COUNT;
            else if (ctl.row == buttons) ctl.col = dx > 0;
            else ctl.col = (ctl.col + KEY_SLOTS + dx) % KEY_SLOTS;
        }
        if (IsKeyPressed(KEY_TAB)) ctl.layout = (ctl.layout + 1) % LAYOUT_COUNT;
        if (ctl.row >= 1 && ctl.row <= ACT_COUNT && ctl.col >= KEY_SLOTS) ctl.col = 0;
        activate = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE) || PadA(g, -1);

        for (int l = 0; l < LAYOUT_COUNT; l++)
            if (CheckCollisionPointRec(mouse, tabs[l]) && click) { ctl.layout = l; ctl.row = 0; }
        for (int a = 0; a < ACT_COUNT; a++)
            for (int s = 0; s < KEY_SLOTS; s++)
                if (CheckCollisionPointRec(mouse, boxes[a][s])) {
                    if (moved || click) { ctl.row = a + 1; ctl.col = s; }
                    if (click) activate = true;
                }
        for (int b = 0; b < 2; b++)
            if (CheckCollisionPointRec(mouse, btn[b])) {
                if (moved || click) { ctl.row = buttons; ctl.col = b; }
                if (click) activate = true;
            }

        bool padClear = false;   /* a gamepad's X clears a box (only on this screen) */
        for (int i = 0; i < MAX_PADS; i++) padClear |= pads[i].on && IsGamepadButtonPressed(i, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);
        if ((IsKeyPressed(KEY_DELETE) || padClear) && ctl.row >= 1 && ctl.row <= ACT_COUNT) {
            int a = ctl.row - 1;
            int before = KeymapGet(ctl.layout, a, ctl.col);
            KeymapClear(ctl.layout, a, ctl.col);
            if (KeymapGet(ctl.layout, a, ctl.col) == before && before >= 0)
                ControlsNote(TextFormat("%s needs at least one %s.", ACTION_NAMES[a], padTab ? "button" : "key"));
            else KeymapSave();
        }
        if (activate) {
            if (ctl.row >= 1 && ctl.row <= ACT_COUNT) {
                ctl.waiting = true;
                while (GetKeyPressed() != 0) { }   /* forget the Enter that started it */
            } else if (ctl.row == buttons && ctl.col == 0) {
                KeymapReset(ctl.layout);
                KeymapSave();
                ControlsNote(TextFormat("%s is back to the usual %s.", LAYOUT_NAMES[ctl.layout], padTab ? "buttons" : "keys"));
            } else if (ctl.row == buttons && ctl.col == 1) {
                ControlsLeave(g);
            }
        }
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE) || PadB(g, -1)) ControlsLeave(g);
    }
    while (GetCharPressed() != 0) { }

    BeginDrawing();
    DrawStarfield(sw, sh);
    const char *title = "Controls";
    DrawText(title, (sw - MeasureText(title, 40)) / 2, top - 136, 40, MIST);

    for (int l = 0; l < LAYOUT_COUNT; l++) {
        bool on = l == ctl.layout, focus = on && ctl.row == 0;
        Color accent = l == LAYOUT_SOLO ? MINT : l == LAYOUT_PAD ? (Color){ 150, 175, 255, 255 } : PLAYER_COLOR[l - 1];
        DrawRectangleRounded(tabs[l], 0.4f, 8, on ? (Color){ 26, 52, 56, 255 } : (Color){ 16, 30, 34, 220 });
        DrawRectangleRoundedLinesEx(tabs[l], 0.4f, 8, focus ? 3 : on ? 2 : 1, ColorAlpha(accent, on ? 1.0f : 0.35f));
        DrawText(LAYOUT_NAMES[l], (int)(tabs[l].x + (tabW - MeasureText(LAYOUT_NAMES[l], 20)) / 2), (int)tabs[l].y + 10, 20,
                 on ? accent : ColorAlpha(MIST, 0.7f));
    }

    float t = (float)GetTime();
    for (int a = 0; a < ACT_COUNT; a++) {
        bool rowOn = ctl.row == a + 1;
        int y = top + a * rowH;
        if (rowOn) DrawRectangleRounded((Rectangle){ x0 - 12.0f, y - 4.0f, tableW + 12.0f, boxH + 8.0f }, 0.3f, 8, (Color){ 20, 40, 44, 200 });
        DrawText(ACTION_NAMES[a], x0, y + 9, 22, rowOn ? MINT : MIST);
        for (int s = 0; s < KEY_SLOTS; s++) {
            Rectangle r = boxes[a][s];
            bool sel = rowOn && ctl.col == s, wait = sel && ctl.waiting;
            int key = KeymapGet(ctl.layout, a, s);
            DrawRectangleRounded(r, 0.3f, 8, wait ? (Color){ 40, 70, 74, 255 } : (Color){ 11, 22, 26, 235 });
            Color edge = wait ? ColorAlpha(MINT, 0.6f + 0.4f * sinf(t * 8)) : sel ? MINT : ColorAlpha(MINT, key >= 0 ? 0.35f : 0.15f);
            DrawRectangleRoundedLinesEx(r, 0.3f, 8, sel ? 2.5f : 1, edge);
            const char *txt = wait ? (padTab ? "press a button..." : "press a key...")
                            : key >= 0 ? KeymapName(ctl.layout, key) : "";   /* empty box: blank ("-" can be a key) */
            int fs = 20;
            while (MeasureText(txt, fs) > r.width - 12 && fs > 12) fs -= 2;
            DrawText(txt, (int)(r.x + (r.width - MeasureText(txt, fs)) / 2), (int)(r.y + (r.height - fs) / 2), fs,
                     wait ? MINT : key >= 0 ? MIST : ColorAlpha(MIST, 0.3f));
        }
    }

    const char *names[2] = { padTab ? "Usual buttons" : "Usual keys", "Done" };
    for (int b = 0; b < 2; b++) {
        bool sel = ctl.row == buttons && ctl.col == b;
        DrawRectangleRounded(btn[b], 0.4f, 8, sel ? (Color){ 26, 52, 56, 255 } : (Color){ 16, 30, 34, 220 });
        DrawRectangleRoundedLinesEx(btn[b], 0.4f, 8, sel ? 3 : 1, ColorAlpha(MINT, sel ? 1.0f : 0.4f));
        DrawText(names[b], (int)(btn[b].x + (btn[b].width - MeasureText(names[b], 22)) / 2), (int)btn[b].y + 10, 22, sel ? MINT : MIST);
    }

    int ny = (int)by + 60;
    int padCount = 0;
    for (int i = 0; i < MAX_PADS; i++) padCount += pads[i].on;
    const char *extra = ctl.layout == LAYOUT_P2 ? "The zap key also brings you back after a bump-out."
                      : padTab ? (padCount == 0 ? "No gamepad found: plug one in to try new buttons. Every gamepad uses these."
                                                : "Every gamepad uses these. The left stick always moves, the right stick aims and zaps,\n"
                                                  "Start or zap brings you back, and menus always use A to pick and B to go back.")
                      : "The mouse works too: left-click aims and zaps, right-click observes.  Zap or R brings you back after a bump-out.";
    if (ctl.noteTimer > 0)
        DrawText(ctl.note, (sw - MeasureText(ctl.note, 20)) / 2, ny, 20, MINT);
    else
        DrawText(extra, (sw - MeasureText(extra, 18)) / 2, ny, 18, ColorAlpha(MIST, 0.6f));

    const char *hint = ctl.waiting ? (padTab ? "Press the new button on the gamepad    Esc or Start: keep the old one"
                                             : "Press the new key    Esc: keep the old one")
                     : padCount > 0 ? "Arrows/d-pad: move    Enter, A or click: change    Delete or X: clear a box    Tab: next set    Backspace/B: back"
                                    : "Arrows: move    Enter or click: change a key    Delete: clear a box    Tab: next set    Backspace: back";
    DrawText(hint, (sw - MeasureText(hint, 20)) / 2, sh - 44, 20, ColorAlpha(MINT, 0.63f));
    EndDrawing();
}

int main(void)
{
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    InitWindow(1280, 720, "Dewfog");
    SetTargetFPS(60);

    /* background music: intro_tune.mp3 next to the executable, looped */
    InitAudioDevice();
    Music music = LoadMusicStream(TextFormat("%sintro_tune.mp3", GetApplicationDirectory()));
    bool haveMusic = IsMusicValid(music), musicOn = true;
    SfxLoad();
    if (haveMusic) { music.looping = true; SetMusicVolume(music, 0.6f); PlayMusicStream(music); }

    unsigned seed = (unsigned)time(NULL);
    srand(seed);
    WorldGenerate(&world, seed);
    WorldInitGraphics(&world);
    SpaceLoad(seed);
    CharactersLoad();
    KeymapLoad();
    ParticlesLoad();
    SparkLoadIcons();
    GroundLoad();
    srand(seed ^ 0x9e3779b9u);
    worldSeed = seed;

    SimInit(&sim, &world);
    StartRecording(seed);
    RefreshSaved();
    static Game g;   /* zero-initialised */
    g.players = 1;
    g.pid[0] = g.pid[1] = -1;
    g.character[1] = 1;   /* player 2 starts on a different card */
    g.cam = (Camera2D){ .target = sim.spawn, .zoom = MAX_ZOOM };

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 0.05f) dt = 0.05f;
        int sw = GetScreenWidth(), sh = GetScreenHeight();
        if (IsKeyPressed(KEY_F11)) ToggleFullscreen();
        PadsUpdate();
        if (haveMusic) {
            if (IsKeyPressed(KEY_N)) {
                musicOn = !musicOn;
                if (musicOn) ResumeMusicStream(music); else PauseMusicStream(music);
            }
            UpdateMusicStream(music);
        }

        NetFrame(&g, dt);
        HandleDrops(&g);
        if (noticeTimer > 0) noticeTimer -= dt;

        if (g.screen == SCREEN_MODE)     { UpdateDrawMode(&g, sw, sh);           continue; }
        if (g.screen == SCREEN_ONLINE)   { UpdateDrawOnline(&g, sw, sh);         continue; }
        if (g.screen == SCREEN_SELECT)   { UpdateDrawSelect(&g, sw, sh);         continue; }
        if (g.screen == SCREEN_CONTROLS) { UpdateDrawControls(&g, sw, sh);       continue; }
        if (g.screen == SCREEN_CONNECTING) {
            UpdateDrawWaiting(&g, sw, sh, TextFormat("Joining %s", g.address),
                              NetClientConnected() ? "Getting the world ready..." : "Saying hello to the host...",
                              "Backspace / B: cancel");
            if (IsKeyPressed(KEY_BACKSPACE) || PadB(&g, -1)) {
                NetClientStop();
                NewWorld((unsigned)time(NULL));
                ResetGame(&g);
                g.screen = SCREEN_ONLINE;
            }
            continue;
        }
        if (g.screen == SCREEN_LOST) {
            UpdateDrawWaiting(&g, sw, sh, "The online game ended", g.netError, "Press Enter to go back");
            if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || PadA(&g, -1) || PadStart(&g, -1)) {
                NewWorld((unsigned)time(NULL));
                g.netError[0] = 0;
                ResetGame(&g);
                g.screen = SCREEN_MODE;
            }
            continue;
        }

        if (g.finale) {   /* a short pause first, so someone still holding Enter to shoot doesn't skip it */
            g.finaleTimer += dt;
            if (g.finaleTimer > 0.8f && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || PadA(&g, -1) || PadStart(&g, -1))) {
                g.finale = false;
                for (int k = 0; k < LOCAL_MAX; k++) g.holdFire[k] = true;
            }
        } else UpdateMenu(&g);
        if (g.madeTimer > 0) g.madeTimer -= dt;
        bool paused = !g.net && (g.finale || g.menu.open);   /* online the game never waits */

        if (IsKeyPressed(KEY_M)) g.bigMap = !g.bigMap;

        PlayerInput inputs[MAX_PLAYERS] = { 0 };
        for (int k = 0; k < g.players; k++) {
            inputs[g.pid[k]] = ReadInput(&g, k, sw, sh);
            if (!paused) MenuInput(&g, k, &inputs[g.pid[k]]);
        }
        if (g.net == NET_CLIENT) {
            NetClientSendInput(&sim, &inputs[g.pid[0]], dt);   /* we move right away; the host has the final say */
            NetClientInterpolate(&sim, dt);
        } else if (paused) {
            sim.eventCount = 0;
        } else {
            NetHostInputs(inputs);   /* friends' input (does nothing offline) */
            SimStep(&sim, inputs, dt);
            NetHostQueueEvents(&sim);
        }
        HandleEvents(&g);
        for (int k = 0; k < g.players; k++)
            if (Pl(&g, k)->alive) WorldReveal(&world, Pl(&g, k)->pos, CHARACTERS[g.character[k]].reveal);
        CheckDiscoveries(&g);
        CheckNeeds(&g);
        CheckBuildIntro(&g);
        for (int i = 0; i < MAX_PLAYERS; i++) if (g.buildHint[i] > 0) g.buildHint[i] -= dt;
        for (int k = 0; k < g.players; k++) if (inputs[g.pid[k]].respawn) g.messageTimer = 0;
        FxUpdate(dt);
        if (g.messageTimer > 0) g.messageTimer -= dt;

        /* camera: follow the middle of the team, zooming out to fit everyone */
        float spanX, spanY;
        Vector2 mid = Middle(&g, &spanX, &spanY);
        float zoom = MAX_ZOOM;
        Vector2 offset = { sw / 2.0f, sh / 2.0f };
        if (g.players > 1) {
            Rectangle view = PlayArea(sw, sh);
            zoom = Clamp(fminf(view.width / (spanX + FRAME_X), view.height / (spanY + FRAME_Y)), 0.5f, MAX_ZOOM);
            offset = (Vector2){ view.x + view.width / 2, view.y + view.height / 2 };
        }
        float follow = 1.0f - powf(0.0005f, dt);
        g.cam.offset = Vector2Lerp(g.cam.offset, offset, follow);
        g.cam.target = Vector2Lerp(g.cam.target, mid, follow);
        g.cam.zoom = Lerp(g.cam.zoom, zoom, 1.0f - powf(0.02f, dt));

        GroundPrepare(&world, g.cam, sw, sh);
        BeginDrawing();
        ClearBackground(BLACK);
        if (GroundShowsSpace(&world, g.cam, sw, sh)) SpaceDraw(g.cam.target, g.cam.zoom, sw, sh);
        BeginMode2D(g.cam);
            GroundDraw(&world, g.cam, sw, sh);
            DrawPools(g.cam, sw, sh);
            DrawEyes(g.cam, sw, sh);
            DrawBlocks(g.cam, sw, sh);
            DrawLinks();
            for (int i = 0; i < MAX_ENEMIES; i++) SparkDrawEnemy(i, &sim.enemies[i]);
            for (int i = 0; i < MAX_PLAYERS; i++) if (sim.players[i].active) GhostDrawPlayer(i, &sim.players[i].e);
            DrawBuildHints(&g);
            DrawPlayerTags(&g);
            DrawShots();
            FxDraw();
        EndMode2D();
        bool allOut = true;
        for (int k = 0; k < g.players; k++) allOut &= !Pl(&g, k)->alive;
        if (allOut) DrawRectangle(0, 0, sw, sh, (Color){ 90, 20, 70, 90 });
        DrawHud(&g, sw, sh);
        if (g.finale)   DrawFinale(&g, sw, sh);
        else if (g.menu.open) DrawMenu(&g, sw, sh);
        else if (g.madeTimer > 0) DrawMade(&g, sw);
        EndDrawing();
    }

    NetHostStop();
    NetClientStop();
    if (haveMusic) UnloadMusicStream(music);
    SfxUnload();
    CloseAudioDevice();
    GroundUnload();
    ParticlesUnload();
    CharactersUnload();
    WorldUnloadGraphics(&world);
    SpaceUnload();
    CloseWindow();
    return 0;
}
