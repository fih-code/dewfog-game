#include "replay.h"
#include "characters.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------- the recording ----------
 * A stream of commands:
 *   0x01 slot character     a player joined (slot is where SimAddPlayer put them)
 *   0x02 slot               a player left
 *   0x03 molecule           started building a molecule
 *   0x04 id[8] n m[n x 4]   took molecules from saved game `id` (n = molecule kinds)
 *   0x80|T|mask ...         one step. Mask bit i: player i's input changed.
 *                           T = 0x40: the frame time changed by a little (1 signed byte follows)
 *                           T = 0x20: a new frame time follows (u16)
 *                           Then for each changed player, one byte:
 *                             bits 0-2  the flags (aiming, shooting, coming back)
 *                             bit 3     the move changed: mx, my follow
 *                             bit 4     the aim turned a little: 1 signed byte follows
 *                             bit 5     the aim is new: u16 follows
 *                             bit 6     observe was pressed
 *                             bit 7     one more byte follows: bit 0 build, bit 1 cycle
 * Anything that didn't change keeps its last value, so a quiet step is one byte and a
 * mouse-aiming step about four. */

enum { OP_ADD = 0x01, OP_REMOVE = 0x02, OP_START = 0x03, OP_BRING = 0x04, OP_STEP = 0x80,
       STEP_DT_SMALL = 0x40, STEP_DT_FULL = 0x20, STEP_SPARE = 0x10 };
enum { CH_FLAGS = 0x07, CH_MOVE = 0x08, CH_AIM_SMALL = 0x10, CH_AIM_FULL = 0x20, CH_OBSERVE = 0x40, CH_EXT = 0x80 };
enum { EXT_BUILD = 0x01, EXT_CYCLE = 0x02 };

static const unsigned char MAGIC[8] = { 'D', 'E', 'W', 'F', 'O', 'G', 0x1a, 0x01 };
#define FORMAT 3u   /* 2: also lists the blocks still standing; 3: and molecules used and brought */
#define ID_PREFIX 4096   /* the game id covers the start of the recording */

static void Put(Replay *r, const void *data, int n)
{
    if (r->full) return;
    if (r->len + n > REPLAY_MAX_BYTES) { r->full = true; return; }
    if (r->len + n > r->cap) {
        int cap = r->cap ? r->cap * 2 : 64 * 1024;
        while (cap < r->len + n) cap *= 2;
        unsigned char *b = realloc(r->buf, (size_t)cap);
        if (!b) { r->full = true; return; }
        r->buf = b;
        r->cap = cap;
    }
    memcpy(r->buf + r->len, data, (size_t)n);
    r->len += n;
}

static void Put8(Replay *r, int v) { unsigned char b = (unsigned char)v; Put(r, &b, 1); }

void ReplayFree(Replay *r)
{
    free(r->buf);
    memset(r, 0, sizeof *r);
}

void ReplayBegin(Replay *r, unsigned seed)
{
    ReplayFree(r);
    r->seed = seed;
    r->created = (long long)time(NULL);
}

void ReplayRecAdd(Replay *r, int slot, int character)
{
    Put8(r, OP_ADD);
    Put8(r, slot);
    Put8(r, character);
    memset(&r->last[slot], 0, sizeof r->last[slot]);
}

void ReplayRecRemove(Replay *r, int slot) { Put8(r, OP_REMOVE); Put8(r, slot); }
void ReplayRecStart(Replay *r, int molecule) { Put8(r, OP_START); Put8(r, molecule); }

static void Put32(Replay *r, unsigned v) { for (int i = 0; i < 4; i++) Put8(r, (int)(v >> (8 * i)) & 0xff); }

void ReplayRecBring(Replay *r, unsigned long long gameId, const int molecules[MOLECULE_COUNT])
{
    Put8(r, OP_BRING);
    Put32(r, (unsigned)gameId);
    Put32(r, (unsigned)(gameId >> 32));
    Put8(r, MOLECULE_COUNT);
    for (int m = 0; m < MOLECULE_COUNT; m++) Put32(r, (unsigned)molecules[m]);
    if (r->broughtCount < MAX_BRING) {
        Brought *b = &r->brought[r->broughtCount++];
        b->gameId = gameId;
        for (int m = 0; m < MOLECULE_COUNT; m++) b->molecules[m] = molecules[m];
    }
}

void ReplayLeftover(const ReplayInfo *info, int out[MOLECULE_COUNT])
{
    for (int m = 0; m < MOLECULE_COUNT; m++) {
        int n = info->molecules[m] - info->used[m];
        for (int b = 0; b < info->broughtCount; b++) n += info->brought[b].molecules[m];
        out[m] = n > 0 ? n : 0;
    }
}

static bool SameInput(PackedInput a, PackedInput b)
{
    return a.mx == b.mx && a.my == b.my && a.aim == b.aim && a.flags == b.flags;
}

/* -2048..2047: the shortest way round from one aim angle to the next */
static int AimTurn(int from, int to)
{
    int d = (to - from) & 4095;
    return d >= 2048 ? d - 4096 : d;
}

void ReplayRecStep(Replay *r, const Sim *s, const PackedInput in[MAX_PLAYERS], unsigned short dtq)
{
    int op = OP_STEP;
    int dtChange = (int)dtq - (int)r->lastDt;
    if (dtChange != 0) op |= (dtChange >= -128 && dtChange <= 127) ? STEP_DT_SMALL : STEP_DT_FULL;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (s->players[i].active && !SameInput(in[i], r->last[i])) op |= 1 << i;
    Put8(r, op);
    if (op & STEP_DT_SMALL) Put8(r, dtChange);
    if (op & STEP_DT_FULL) { Put8(r, dtq & 0xff); Put8(r, dtq >> 8); }
    r->lastDt = dtq;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (!(op & (1 << i))) continue;
        const PackedInput *p = &in[i], *was = &r->last[i];
        int ch = p->flags & CH_FLAGS;
        if (p->flags & IN_OBSERVE) ch |= CH_OBSERVE;
        int ext = ((p->flags & IN_BUILD) ? EXT_BUILD : 0) | ((p->flags & IN_CYCLE) ? EXT_CYCLE : 0);
        if (ext) ch |= CH_EXT;
        if (p->mx != was->mx || p->my != was->my) ch |= CH_MOVE;
        int turn = AimTurn(was->aim, p->aim);
        if (turn != 0) ch |= (turn >= -128 && turn <= 127) ? CH_AIM_SMALL : CH_AIM_FULL;
        Put8(r, ch);
        if (ch & CH_EXT) Put8(r, ext);
        if (ch & CH_MOVE) { Put8(r, p->mx); Put8(r, p->my); }
        if (ch & CH_AIM_SMALL) Put8(r, turn);
        if (ch & CH_AIM_FULL) { Put8(r, p->aim & 0xff); Put8(r, p->aim >> 8); }
        r->last[i] = *p;
    }
}

/* ---------- the file ----------
 * magic[8], u32 format, u32 rules, u32 seed, u64 created,
 * u8 n + n x u32 molecules made, u8 n + n x u32 atoms made,
 * u32 recording length, recording. All little-endian. */

static void W32(FILE *f, unsigned v)
{
    unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
    fwrite(b, 1, 4, f);
}

/* Blocks still standing in the world, by kind: what a game has built. */
static void StandingBlocks(const World *w, int out[BLOCK_KINDS])
{
    for (int k = 0; k < BLOCK_KINDS; k++) out[k] = 0;
    for (int i = 0; i < w->blockCount; i++) out[w->blocks[i].kind]++;
}

bool ReplaySave(const Replay *r, const Sim *s, const char *path)
{
    if (r->full) return false;
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    fwrite(MAGIC, 1, 8, f);
    W32(f, FORMAT);
    W32(f, DEWFOG_RULES);
    W32(f, r->seed);
    W32(f, (unsigned)(unsigned long long)r->created);
    W32(f, (unsigned)((unsigned long long)r->created >> 32));
    fputc(MOLECULE_COUNT, f);
    for (int i = 0; i < MOLECULE_COUNT; i++) W32(f, (unsigned)s->made[i]);
    fputc(ELEMENT_COUNT, f);
    for (int i = 0; i < ELEMENT_COUNT; i++) W32(f, (unsigned)s->atomsMade[i]);
    int standing[BLOCK_KINDS];
    StandingBlocks(s->world, standing);
    fputc(BLOCK_KINDS, f);
    for (int i = 0; i < BLOCK_KINDS; i++) W32(f, (unsigned)standing[i]);
    fputc(MOLECULE_COUNT, f);
    for (int i = 0; i < MOLECULE_COUNT; i++) W32(f, (unsigned)s->used[i]);
    fputc(r->broughtCount, f);
    for (int b = 0; b < r->broughtCount; b++) {
        W32(f, (unsigned)r->brought[b].gameId);
        W32(f, (unsigned)(r->brought[b].gameId >> 32));
        for (int i = 0; i < MOLECULE_COUNT; i++) W32(f, (unsigned)r->brought[b].molecules[i]);
    }
    W32(f, (unsigned)r->len);
    if (r->len) fwrite(r->buf, 1, (size_t)r->len, f);
    bool ok = !ferror(f);
    ok &= fclose(f) == 0;
    if (ok) ok = rename(tmp, path) == 0;   /* never leave a half-written export */
    if (!ok) remove(tmp);
    return ok;
}

/* ---------- reading ---------- */

typedef struct { const unsigned char *p; int len, pos; bool bad; } Rd;

static unsigned R8(Rd *r)
{
    if (r->pos + 1 > r->len) { r->bad = true; return 0; }
    return r->p[r->pos++];
}

static unsigned R32(Rd *r)
{
    if (r->pos + 4 > r->len) { r->bad = true; return 0; }
    const unsigned char *b = r->p + r->pos;
    r->pos += 4;
    return b[0] | (b[1] << 8) | (b[2] << 16) | ((unsigned)b[3] << 24);
}

static bool Fail(ReplayInfo *out, const char *why)
{
    out->valid = false;
    snprintf(out->reason, sizeof out->reason, "%s", why);
    return false;
}

/* Header and claims. Leaves `rd` at the start of the recording. */
/* Read the header. `anyFormat`: also accept older files (format 1 had no blocks, 2 had no
   molecules used or brought; those count as none), for reading what saved games hold. */
static bool ParseHeader(Rd *rd, ReplayInfo *out, bool anyFormat)
{
    memset(out, 0, sizeof *out);
    if (rd->len < 8 || memcmp(rd->p, MAGIC, 8) != 0) return Fail(out, "This isn't a Dewfog export file.");
    rd->pos = 8;
    unsigned format = R32(rd);
    out->rules = R32(rd);
    out->seed = R32(rd);
    unsigned lo = R32(rd), hi = R32(rd);
    out->created = (long long)(((unsigned long long)hi << 32) | lo);
    if (rd->bad) return Fail(out, "The file is cut short.");
    if (anyFormat && (format < 1 || format > FORMAT)) return Fail(out, "The file was made by a newer version of Dewfog.");
    if (!anyFormat && format != FORMAT && out->rules != DEWFOG_RULES) {   /* the rules are the useful thing to report */
        snprintf(out->reason, sizeof out->reason,
                 "The file was made with different game rules (%08x; this checker has %08x).", out->rules, (unsigned)DEWFOG_RULES);
        out->valid = false;
        return false;
    }
    if (!anyFormat && format < FORMAT) return Fail(out, "The file was made by an older version of Dewfog.");
    if (!anyFormat && format != FORMAT) return Fail(out, "The file was made by a newer version of Dewfog.");
    if (R8(rd) != MOLECULE_COUNT) return Fail(out, "The file lists a different set of molecules.");
    for (int i = 0; i < MOLECULE_COUNT; i++) out->molecules[i] = (int)R32(rd);
    if (R8(rd) != ELEMENT_COUNT) return Fail(out, "The file lists a different set of atoms.");
    for (int i = 0; i < ELEMENT_COUNT; i++) out->atoms[i] = (int)R32(rd);
    if (format >= 2) {
        if (R8(rd) != BLOCK_KINDS) return Fail(out, "The file lists a different set of blocks.");
        for (int i = 0; i < BLOCK_KINDS; i++) out->blocks[i] = (int)R32(rd);
    }
    if (format >= 3) {
        if (R8(rd) != MOLECULE_COUNT) return Fail(out, "The file lists a different set of molecules.");
        for (int i = 0; i < MOLECULE_COUNT; i++) out->used[i] = (int)R32(rd);
        out->broughtCount = (int)R8(rd);
        if (out->broughtCount > MAX_BRING) return Fail(out, "The file brings molecules from too many games.");
        for (int b = 0; b < out->broughtCount; b++) {
            unsigned lo = R32(rd), hi = R32(rd);
            out->brought[b].gameId = ((unsigned long long)hi << 32) | lo;
            for (int i = 0; i < MOLECULE_COUNT; i++) out->brought[b].molecules[i] = (int)R32(rd);
        }
    }
    unsigned streamLen = R32(rd);
    if (rd->bad) return Fail(out, "The file is cut short.");
    if (streamLen > REPLAY_MAX_BYTES || streamLen != (unsigned)(rd->len - rd->pos))
        return Fail(out, "The recording in the file is the wrong length.");
    out->streamLen = (int)streamLen;

    unsigned long long h = 1469598103934665603ull;   /* FNV-1a */
    for (int i = 0; i < 4; i++) { h ^= (out->seed >> (8 * i)) & 0xff; h *= 1099511628211ull; }
    int n = out->streamLen < ID_PREFIX ? out->streamLen : ID_PREFIX;
    for (int i = 0; i < n; i++) { h ^= rd->p[rd->pos + i]; h *= 1099511628211ull; }
    out->gameId = h;
    out->valid = true;
    return true;
}

static unsigned char *ReadAll(const char *path, int *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > REPLAY_MAX_BYTES + 4096) { fclose(f); return NULL; }
    unsigned char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = (int)n;
    return b;
}

bool ReplayReadInfo(const char *path, ReplayInfo *out)
{
    int len = 0;
    unsigned char *b = ReadAll(path, &len);
    if (!b) { memset(out, 0, sizeof *out); return Fail(out, "Couldn't read the file."); }
    Rd rd = { b, len, 0, false };
    bool ok = ParseHeader(&rd, out, true);
    free(b);
    return ok;
}

/* ---------- checking ---------- */

static World vWorld;   /* big: kept out of the stack */
static Sim vSim;

bool ReplayVerifyMemory(const unsigned char *data, int len, ReplayInfo *out)
{
    Rd rd = { data, len, 0, false };
    if (!ParseHeader(&rd, out, false)) return false;
    if (out->rules != DEWFOG_RULES) {
        snprintf(out->reason, sizeof out->reason,
                 "The file was made with different game rules (%08x; this checker has %08x).", out->rules, (unsigned)DEWFOG_RULES);
        out->valid = false;
        return false;
    }
    int claimedMol[MOLECULE_COUNT], claimedAtoms[ELEMENT_COUNT], claimedBlocks[BLOCK_KINDS];
    memcpy(claimedMol, out->molecules, sizeof claimedMol);
    memcpy(claimedAtoms, out->atoms, sizeof claimedAtoms);
    memcpy(claimedBlocks, out->blocks, sizeof claimedBlocks);
    int claimedUsed[MOLECULE_COUNT];
    memcpy(claimedUsed, out->used, sizeof claimedUsed);
    static Brought claimedBrought[MAX_BRING];
    int claimedBroughtCount = out->broughtCount;
    memcpy(claimedBrought, out->brought, sizeof claimedBrought);
    out->broughtCount = 0;

    WorldGenerate(&vWorld, out->seed);
    SimInit(&vSim, &vWorld);
    Sim *s = &vSim;
    PackedInput cur[MAX_PLAYERS];
    memset(cur, 0, sizeof cur);
    unsigned short dtq = 0;
    double seconds = 0;
    int players = 0;

    while (rd.pos < rd.len) {
        unsigned op = R8(&rd);
        if (op == OP_ADD) {
            unsigned slot = R8(&rd), character = R8(&rd);
            if (rd.bad || slot >= MAX_PLAYERS || character >= CHARACTER_COUNT) return Fail(out, "The recording is broken (join).");
            if (SimAddPlayer(s, (int)character) != (int)slot) return Fail(out, "The recording doesn't match the game (join).");
            memset(&cur[slot], 0, sizeof cur[slot]);
            int n = 0;
            for (int i = 0; i < MAX_PLAYERS; i++) n += s->players[i].active;
            if (n > players) players = n;
        } else if (op == OP_REMOVE) {
            unsigned slot = R8(&rd);
            if (rd.bad || slot >= MAX_PLAYERS || !s->players[slot].active) return Fail(out, "The recording is broken (leave).");
            SimRemovePlayer(s, (int)slot);
        } else if (op == OP_START) {
            unsigned m = R8(&rd);
            if (rd.bad || m >= MOLECULE_COUNT) return Fail(out, "The recording is broken (molecule).");
            SimStartMolecule(s, (int)m);
        } else if (op == OP_BRING) {   /* molecules taken from a saved game */
            unsigned lo = R32(&rd);
            unsigned hi = R32(&rd);
            if (R8(&rd) != MOLECULE_COUNT || out->broughtCount >= MAX_BRING) return Fail(out, "The recording is broken (bring).");
            Brought *b = &out->brought[out->broughtCount++];
            b->gameId = ((unsigned long long)hi << 32) | lo;
            for (int m = 0; m < MOLECULE_COUNT; m++) {
                unsigned v = R32(&rd);
                if (v > 1000000u) return Fail(out, "The recording is broken (bring).");
                b->molecules[m] = (int)v;
            }
            if (rd.bad) return Fail(out, "The recording is cut short.");
            SimBring(s, b->molecules);
        } else if (op & OP_STEP) {
            if ((op & STEP_SPARE) || ((op & STEP_DT_SMALL) && (op & STEP_DT_FULL)))
                return Fail(out, "The recording is broken (step).");
            int newDt = dtq;
            if (op & STEP_DT_SMALL) newDt += (signed char)R8(&rd);
            if (op & STEP_DT_FULL) { unsigned a = R8(&rd), b = R8(&rd); newDt = (int)(a | (b << 8)); }
            if (newDt < 1 || newDt > 500) return Fail(out, "The recording is broken (frame time).");
            dtq = (unsigned short)newDt;
            for (int i = 0; i < MAX_PLAYERS; i++) {
                if (!(op & (1u << i))) continue;
                if (!s->players[i].active) return Fail(out, "The recording is broken (input).");
                unsigned ch = R8(&rd);
                if ((ch & CH_AIM_SMALL) && (ch & CH_AIM_FULL)) return Fail(out, "The recording is broken (input).");
                unsigned ext = (ch & CH_EXT) ? R8(&rd) : 0;
                if (ext & ~(unsigned)(EXT_BUILD | EXT_CYCLE)) return Fail(out, "The recording is broken (input).");
                cur[i].flags = (unsigned char)((ch & CH_FLAGS) | ((ch & CH_OBSERVE) ? IN_OBSERVE : 0) |
                                               ((ext & EXT_BUILD) ? IN_BUILD : 0) | ((ext & EXT_CYCLE) ? IN_CYCLE : 0));
                if (ch & CH_MOVE) { cur[i].mx = (signed char)R8(&rd); cur[i].my = (signed char)R8(&rd); }
                if (ch & CH_AIM_SMALL) cur[i].aim = (unsigned short)((cur[i].aim + (signed char)R8(&rd)) & 4095);
                if (ch & CH_AIM_FULL) {
                    unsigned lo = R8(&rd), hi = R8(&rd);
                    if ((lo | (hi << 8)) > 4095) return Fail(out, "The recording is broken (aim).");
                    cur[i].aim = (unsigned short)(lo | (hi << 8));
                }
            }
            if (rd.bad) return Fail(out, "The recording is cut short.");
            if (!s->building) return Fail(out, "The recording is broken (step while not building).");
            SimStepPacked(s, cur, dtq);
            seconds += DtUnpack(dtq);
        } else {
            return Fail(out, "The recording is broken (unknown command).");
        }
        if (rd.bad) return Fail(out, "The recording is cut short.");
    }

    out->players = players;
    out->seconds = (float)seconds;
    for (int i = 0; i < MOLECULE_COUNT; i++) out->molecules[i] = s->made[i];
    for (int i = 0; i < ELEMENT_COUNT; i++) out->atoms[i] = s->atomsMade[i];
    if (memcmp(claimedMol, out->molecules, sizeof claimedMol) != 0 || memcmp(claimedAtoms, out->atoms, sizeof claimedAtoms) != 0)
        return Fail(out, "The file claims different atoms or molecules than its game really made.");
    StandingBlocks(s->world, out->blocks);
    if (memcmp(claimedBlocks, out->blocks, sizeof claimedBlocks) != 0)
        return Fail(out, "The file claims different buildings than its game really built.");
    for (int m = 0; m < MOLECULE_COUNT; m++) out->used[m] = s->used[m];
    if (memcmp(claimedUsed, out->used, sizeof claimedUsed) != 0 || claimedBroughtCount != out->broughtCount ||
        memcmp(claimedBrought, out->brought, sizeof(Brought) * (size_t)out->broughtCount) != 0)
        return Fail(out, "The file claims different molecules used or brought than its game really had.");
    out->valid = true;
    return true;
}

bool ReplayVerifyFile(const char *path, ReplayInfo *out)
{
    int len = 0;
    unsigned char *b = ReadAll(path, &len);
    if (!b) { memset(out, 0, sizeof *out); return Fail(out, "Couldn't read the file."); }
    bool ok = ReplayVerifyMemory(b, len, out);
    free(b);
    return ok;
}
