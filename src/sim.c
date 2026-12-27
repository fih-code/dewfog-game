#include "sim.h"
#include "characters.h"
#include "slime.h"
#include "raymath.h"
#include "dmath.h"
#include "replay.h"
#include "build.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FUZZY_AFTER    10   /* particles zapped before superposition shows up */
#define ENTANGLE_AFTER 20   /* ...and before entangled pairs do */
#define PAIR_APART     260.0f

static void Emit(Sim *s, SimEventType type, int player, Vector2 pos, int a, int b, int c)
{
    if (s->eventCount < MAX_EVENTS)
        s->events[s->eventCount++] = (SimEvent){ type, player, pos, a, b, c };
}

static bool BodyFits(const Sim *s, Vector2 at);
static Vector2 RespawnPoint(const Sim *s, int who);

void SimInit(Sim *s, World *w)
{
    memset(s, 0, sizeof *s);
    s->world = w;
    s->spawn = WorldFindSpawn(w);
    LabChoose(&s->lab, PROJECT_MOLECULE(MOL_WATER));   /* something to start with; change it any time */
    for (int k = 0; k < NEED_COUNT; k++) s->need[k] = 1.0f;
    s->rng = w->seed ^ 0x9e3779b9u;   /* the same world always gets the same dice */
}

int SimAddPlayer(Sim *s, int character)
{
    for (int i = 0; i < MAX_PLAYERS; i++) {
        if (s->players[i].active) continue;
        /* first player on the spawn point; others beside it if their whole body fits */
        static const Vector2 OFFSET[MAX_PLAYERS] = { { 0, 0 }, { 26, 0 }, { -26, 0 }, { 0, 26 } };
        Vector2 at = Vector2Add(s->spawn, OFFSET[i]);
        if (!BodyFits(s, at)) at = s->spawn;
        for (int k = 0; k < MAX_PLAYERS; k++)   /* joining a game in progress: appear beside a friend */
            if (s->players[k].active && s->players[k].e.alive) { at = RespawnPoint(s, i); break; }
        s->players[i] = (SimPlayer){ .active = true, .character = character, .e = PlayerCreate(at, character) };
        if (s->rec) ReplayRecAdd(s->rec, i, character);
        return i;
    }
    return -1;
}

void SimRemovePlayer(Sim *s, int player)
{
    if (player < 0 || player >= MAX_PLAYERS || !s->players[player].active) return;
    s->players[player].active = false;
    if (s->rec) ReplayRecRemove(s->rec, player);
}

void SimBring(Sim *s, const int molecules[MOLECULE_COUNT])
{
    for (int m = 0; m < MOLECULE_COUNT; m++) if (molecules[m] > 0) s->brought[m] += molecules[m];
}

int SimStock(const Sim *s, int m) { return s->brought[m] + s->made[m] - s->used[m]; }

int SimCollectionCount(const Sim *s)
{
    int n = 0;
    for (int i = 0; i < MOLECULE_COUNT; i++) n += s->made[i] > 0;
    return n;
}

/* Nearest active player to `pos`, preferring ones still standing. NULL if none. */
static const Entity *NearestPlayer(const Sim *s, Vector2 pos, float *distOut)
{
    const Entity *best = NULL;
    float bestD = 1e30f;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const SimPlayer *sp = &s->players[i];
        if (!sp->active) continue;
        float d = Vector2Distance(sp->e.pos, pos) + (sp->e.alive ? 0 : 1e6f);
        if (d < bestD) { bestD = d; best = &sp->e; }
    }
    if (distOut) *distOut = best ? Vector2Distance(best->pos, pos) : 1e30f;
    return best;
}

/* ---------- spawning ---------- */

/* Which particles live where: percentage weights per tile type. */
static ParticleType PickParticle(Sim *s, Tile t)
{
    static const struct { Tile tile; ParticleType type; int weight; } TABLE[] = {
        { T_REGOLITH, P_PROTON, 40 }, { T_REGOLITH, P_UP,      25 }, { T_REGOLITH, P_ELECTRON, 25 }, { T_REGOLITH, P_NEUTRINO, 10 },
        { T_CRYSTAL,  P_GLUON,  45 }, { T_CRYSTAL,  P_NEUTRON, 45 }, { T_CRYSTAL,  P_NEUTRINO, 10 },
        { T_DUST,     P_PHOTON, 60 }, { T_DUST,     P_ELECTRON, 30 }, { T_DUST,    P_NEUTRINO, 10 },
    };
    int roll = DRandInt(&s->rng, 100);
    for (size_t i = 0; i < sizeof TABLE / sizeof TABLE[0]; i++) {
        if (TABLE[i].tile != t) continue;
        if (roll < TABLE[i].weight) return TABLE[i].type;
        roll -= TABLE[i].weight;
    }
    return P_PROTON;
}

/* Rare visitors, once the team has warmed up: the particles that only turn up in cosmic
   rays, stars and big machines. The heavier, the rarer. */
#define RARE_AFTER 5    /* particles zapped before they show up */
#define RARE_CHANCE 16  /* percent of arrivals */
static ParticleType PickRare(Sim *s)
{
    static const struct { ParticleType type; int weight; } TABLE[] = {
        { P_STRANGE, 15 }, { P_CHARM, 12 }, { P_BOTTOM, 9 }, { P_TOP, 7 }, { P_MUON, 18 }, { P_TAU, 11 },
        { P_W, 11 }, { P_Z, 10 }, { P_HIGGS, 7 },
    };
    int roll = DRandInt(&s->rng, 100);
    for (size_t i = 0; i < sizeof TABLE / sizeof TABLE[0]; i++) {
        if (roll < TABLE[i].weight) return TABLE[i].type;
        roll -= TABLE[i].weight;
    }
    return P_MUON;
}

static ParticleType AnyNeutrino(Sim *s)
{
    static const ParticleType KINDS[3] = { P_NEUTRINO, P_NU_MU, P_NU_TAU };
    return KINDS[DRandInt(&s->rng, 3)];
}

/* Once the team has warmed up, some electrons and photons arrive in superposition. */
static bool SpawnFuzzy(Sim *s, ParticleType type)
{
    if (s->zapped < FUZZY_AFTER) return false;
    if (type == P_ELECTRON) return DRandInt(&s->rng, 100) < 40;
    if (type == P_PHOTON)   return DRandInt(&s->rng, 100) < 25;
    return false;
}

static int SpawnOne(Sim *s, ParticleType type, Vector2 p)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (s->enemies[i].alive) continue;
        s->enemies[i] = EnemyCreate(type, p, &s->rng);
        s->enemies[i].fuzzy = SpawnFuzzy(s, type);
        return i;
    }
    return -1;
}

/* Two electrons a little way apart, sharing one undecided spin. */
static bool SpawnPair(Sim *s, Vector2 p)
{
    for (int tries = 0; tries < 8; tries++) {
        float ang = DRandInt(&s->rng, 628) / 100.0f;
        Vector2 q = Vector2Add(p, (Vector2){ DCos(ang) * PAIR_APART, DSin(ang) * PAIR_APART });
        if (WorldSolidAt(s->world, q.x, q.y) || WorldBlockAt(s->world, q.x, q.y)) continue;
        int a = SpawnOne(s, P_ELECTRON, p);
        if (a < 0) return false;
        int b = SpawnOne(s, P_ELECTRON, q);
        if (b < 0) { s->enemies[a].alive = false; return false; }
        s->enemies[a].fuzzy = s->enemies[b].fuzzy = false;
        s->enemies[a].partner = b;
        s->enemies[b].partner = a;
        return true;
    }
    return false;
}

static Entity *Partner(Sim *s, const Entity *e)
{
    if (e->partner < 0 || e->partner >= MAX_ENEMIES) return NULL;
    Entity *o = &s->enemies[e->partner];
    return o->alive && o->partner == (int)(e - s->enemies) ? o : NULL;
}

static void Measure(Sim *s, Entity *e, int who);

/* Observing: every particle near player `who` gets measured. Its wave function
   collapses: a particle in superposition settles on one spot, an entangled spin is
   decided, and all of them hold still for a while. */
static void Observe(Sim *s, int who)
{
    Entity *p = &s->players[who].e;
    p->observes--;
    int frozen = 0;
    for (int k = 0; k < MAX_ENEMIES; k++) {
        Entity *e = &s->enemies[k];
        if (!e->alive) continue;
        bool near = Vector2Distance(e->pos, p->pos) <= OBSERVE_RADIUS;
        for (int g = 0; g < GHOSTS && e->fuzzy && !near; g++)
            near = Vector2Distance(EnemyGhostPos(e, g), p->pos) <= OBSERVE_RADIUS;
        if (!near) continue;
        if (e->fuzzy) EnemySettle(e, s->world, &s->rng);
        if (e->partner >= 0) Measure(s, e, who);
        e->frozen = OBSERVE_FREEZE;
        e->knock = (Vector2){ 0 };
        frozen++;
    }
    Emit(s, EV_OBSERVE, who, p->pos, frozen, p->observes, 0);
}

/* Measuring one half decides both: a coin flip here, the opposite there. */
static void Measure(Sim *s, Entity *e, int who)
{
    Entity *o = Partner(s, e);
    e->partner = -1;
    if (!o) return;
    e->spin = DRandInt(&s->rng, 2) ? 1 : -1;
    o->spin = -e->spin;
    o->partner = -1;
    o->pairBonus = true;
    Emit(s, EV_MEASURE, who, e->pos, e->spin, (int)(o - s->enemies), 0);
}

static void SpawnParticles(Sim *s, float dt)
{
    s->spawnTimer -= dt;
    if (s->spawnTimer > 0) return;
    s->spawnTimer = 1.2f;

    /* pick a random player, then a spot just outside their view */
    int ids[MAX_PLAYERS], n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) if (s->players[i].active) ids[n++] = i;
    if (n == 0) return;
    Vector2 around = s->players[ids[DRandInt(&s->rng, n)]].e.pos;

    float ang = DRandInt(&s->rng, 628) / 100.0f;
    float dist = 520.0f + DRandInt(&s->rng, 300);
    Vector2 p = Vector2Add(around, (Vector2){ DCos(ang) * dist, DSin(ang) * dist });
    Tile t = WorldTileAt(s->world, (int)(p.x / TILE), (int)(p.y / TILE));
    if (TileSolid(t) || WorldBlockAt(s->world, p.x, p.y)) return;   /* never inside a block */

    ParticleType type = PickParticle(s, t);
    if (DRandInt(&s->rng, 2) == 0) {   /* half the time, spawn something the molecule still needs */
        static const ParticleType PARTS[] = { P_PROTON, P_NEUTRON, P_ELECTRON, P_PHOTON };
        ParticleType need[4];
        int k = 0;
        for (int i = 0; i < 4; i++) if (LabNeed(&s->lab, PARTS[i]) > 0) need[k++] = PARTS[i];
        if (k > 0) type = need[DRandInt(&s->rng, k)];
    } else if (s->zapped >= RARE_AFTER && DRandInt(&s->rng, 100) < RARE_CHANCE * 2) {   /* (half the time already went to parts) */
        type = PickRare(s);
    }
    if (type == P_NEUTRINO) type = AnyNeutrino(s);
    if (type == P_ELECTRON && s->zapped >= ENTANGLE_AFTER && DRandInt(&s->rng, 100) < 30 && SpawnPair(s, p)) {
        /* an entangled pair */
    } else if (type == P_UP) {   /* light quarks are confined: always a trio, 2 up + 1 down or 1 up + 2 down */
        bool proton = DRandInt(&s->rng, 2);
        for (int k = 0; k < 3; k++) {
            Vector2 q = Vector2Add(p, (Vector2){ DCos(k * 2.09f) * 22, DSin(k * 2.09f) * 22 });
            if (!WorldSolidAt(s->world, q.x, q.y) && !WorldBlockAt(s->world, q.x, q.y)) SpawnOne(s, k == 0 || (k == 1 && proton) ? P_UP : P_DOWN, q);
        }
    } else {
        SpawnOne(s, type, p);
    }
}

/* ---------- zapping and building ---------- */

/* The part the current step needs most (used by neutrinos and entangled pairs). */
static ParticleType MostNeeded(const Lab *lab)
{
    ParticleType best = P_PROTON;
    if (LabNeed(lab, P_NEUTRON)  > LabNeed(lab, best)) best = P_NEUTRON;
    if (LabNeed(lab, P_ELECTRON) > LabNeed(lab, best)) best = P_ELECTRON;
    if (LabNeed(lab, P_PHOTON)   > LabNeed(lab, best)) best = P_PHOTON;
    return best;
}

/* Build everything the parts and atoms allow. */
static void BuildAll(Sim *s, int owner)
{
    Vector2 pos = s->players[owner].e.pos;
    for (;;) {
        int atom = LabAtom(&s->lab), molecule = LabMolecule(&s->lab);
        LabEvent ev = LabTryBuild(&s->lab);
        if (ev == LAB_NOTHING) break;
        if (ev == LAB_ATOM) {
            s->atomsMade[atom]++;
            Emit(s, EV_ATOM, owner, pos, atom, 0, 0);
        } else {
            s->made[molecule]++;
            Emit(s, EV_MOLECULE, owner, pos, molecule, SimCollectionCount(s), 0);
        }
    }
}

/* A proton is 2 up quarks and 1 down, a neutron 1 up and 2 down. Returns what was made, or -1. */
static int JoinQuarks(Lab *lab)
{
    int *u = &lab->parts[P_UP], *d = &lab->parts[P_DOWN];
    if (*u >= 2 && *d >= 1) { *u -= 2; *d -= 1; lab->parts[P_PROTON]++;  return P_PROTON; }
    if (*u >= 1 && *d >= 2) { *u -= 1; *d -= 2; lab->parts[P_NEUTRON]++; return P_NEUTRON; }
    return -1;
}

/* A fetched particle arrives at `pos`: count it and build what we can. */
static void Zap(Sim *s, ParticleType type, bool pairBonus, Vector2 pos, int owner)
{
    Entity *p = &s->players[owner].e;
    Lab *lab = &s->lab;
    int gift = -1, count = 1;
    s->zapped++;

    switch (type) {
    case P_PROTON: case P_NEUTRON: case P_ELECTRON: case P_PHOTON:
        gift = type;
        break;
    case P_UP: case P_DOWN:
        lab->parts[type]++;
        gift = JoinQuarks(lab);
        count = 0;   /* already counted */
        break;
    case P_STRANGE: case P_CHARM: case P_BOTTOM: case P_TOP:
        /* it tumbles down to an up quark, and every step lets out a spark of light */
        gift = P_PHOTON;
        count = ParticleDecaySteps(type);
        lab->parts[P_UP]++;
        JoinQuarks(lab);
        break;
    case P_MUON: case P_TAU:   /* an electron in the end, and light for the mass it loses */
        gift = P_ELECTRON;
        lab->parts[P_PHOTON] += ParticleDecaySteps(type);
        break;
    case P_GLUON:
        if (p->alive && p->hp < p->maxHp) p->hp++;
        break;
    case P_NEUTRINO: case P_NU_MU: case P_NU_TAU:
        gift = MostNeeded(lab);
        break;
    case P_W:   /* changes a spare neutron into a proton (and an electron flies out), or a spare proton into a neutron */
        if (LabNeed(lab, P_PROTON) > 0 && LabNeed(lab, P_NEUTRON) == 0 && lab->parts[P_NEUTRON] > 0) {
            lab->parts[P_NEUTRON]--;
            lab->parts[P_ELECTRON]++;
            gift = P_PROTON;
        } else if (LabNeed(lab, P_NEUTRON) > 0 && LabNeed(lab, P_PROTON) == 0 && lab->parts[P_PROTON] > 0) {
            lab->parts[P_PROTON]--;
            gift = P_NEUTRON;
        } else {
            gift = P_ELECTRON;   /* nothing to change: it decays */
        }
        break;
    case P_Z:
        gift = MostNeeded(lab);
        count = 2;
        break;
    case P_HIGGS:   /* two flashes of light, which is how it was found; and it makes you strong */
        gift = P_PHOTON;
        count = 2;
        if (p->alive) p->hp = p->maxHp;
        break;
    default: break;
    }
    if (gift >= 0) lab->parts[gift] += count;
    Emit(s, EV_ZAP, owner, pos, type, gift, type == P_W ? gift != P_ELECTRON : count);
    if (pairBonus) {   /* both halves of an entangled pair: a bonus part */
        int bonus = MostNeeded(lab);
        lab->parts[bonus]++;
        Emit(s, EV_PAIR, owner, pos, bonus, 0, 0);
    }
    BuildAll(s, owner);
}

/* ---------- choosing, and staying alive ---------- */

/* Use one portion of a supply, making a new batch from stock if there's none ready. */
static void UseSupply(Sim *s, int who, int kind)
{
    const SupplyDef *d = &SUPPLIES[kind];
    Vector2 pos = s->players[who].e.pos;
    bool batch = false;
    if (s->supply[kind] == 0) {
        bool ok = true;
        for (int m = 0; m < MOLECULE_COUNT; m++) ok &= SimStock(s, m) >= d->molecules[m];
        for (int e = 0; e < ELEMENT_COUNT; e++)  ok &= s->lab.atoms[e] >= d->atoms[e];
        if (!ok) { Emit(s, EV_NO_SUPPLY, who, pos, kind, 0, 0); return; }
        for (int m = 0; m < MOLECULE_COUNT; m++) s->used[m] += d->molecules[m] - d->gives[m];
        for (int e = 0; e < ELEMENT_COUNT; e++)  s->lab.atoms[e] -= d->atoms[e];
        s->supply[kind] = d->portions;
        batch = true;
    }
    s->supply[kind]--;
    s->need[d->need] += d->fill;
    if (s->need[d->need] > 1.0f) s->need[d->need] = 1.0f;
    Emit(s, EV_SUPPLY, who, pos, kind, batch, 0);
}

static void Pick(Sim *s, int who, int pick)
{
    if (pick <= 0 || pick >= PICK_COUNT) return;
    if (pick >= PICK_SUPPLY(0)) { UseSupply(s, who, pick - PICK_SUPPLY(0)); return; }
    int project = pick - PICK_PROJECT(0);
    if (project == s->lab.project) return;
    LabChoose(&s->lab, project);
    Emit(s, EV_CHOOSE, who, s->players[who].e.pos, project, 0, 0);
    BuildAll(s, who);   /* the parts may already be here */
}

/* The needs run down slowly. While one is empty, everybody loses a heart now and then. */
static void UpdateNeeds(Sim *s, float dt)
{
    int empty = -1;
    for (int k = 0; k < NEED_COUNT; k++) {
        s->need[k] -= dt / (NEEDS[k].minutes * 60.0f);
        if (s->need[k] > 0) continue;
        s->need[k] = 0;
        if (empty < 0) empty = k;
    }
    if (empty < 0) { s->hungerTimer = HUNGER_EVERY; return; }
    s->hungerTimer -= dt;
    if (s->hungerTimer > 0) return;
    s->hungerTimer = HUNGER_EVERY;
    Emit(s, EV_HUNGER, -1, s->spawn, empty, 0, 0);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Entity *p = &s->players[i].e;
        if (!s->players[i].active || !p->alive) continue;
        if (--p->hp > 0) continue;
        p->alive = false;
        Emit(s, EV_BUMPED_OUT, i, p->pos, 0, 0, 0);
    }
}

/* ---------- players ---------- */

static bool BodyFits(const Sim *s, Vector2 at)
{
    for (int c = 0; c < 4; c++)
        if (WorldSolidAt(s->world, at.x + (c % 2 ? 13 : -13), at.y + (c / 2 ? 13 : -13))) return false;
    return true;
}

/* Come back next to the nearest friend who is still playing, so teams stay
   together; with nobody else around, use the shared spawn point. */
static Vector2 RespawnPoint(const Sim *s, int who)
{
    const Vector2 me = s->players[who].e.pos;
    const Entity *friend = NULL;
    float bestD = 1e30f;
    for (int k = 0; k < MAX_PLAYERS; k++) {
        const SimPlayer *o = &s->players[k];
        if (k == who || !o->active || !o->e.alive) continue;
        float d = Vector2Distance(o->e.pos, me);
        if (d < bestD) { bestD = d; friend = &o->e; }
    }
    if (friend) {
        static const Vector2 OFFSET[] = { { 30, 0 }, { -30, 0 }, { 0, 30 }, { 0, -30 },
                                          { 30, 30 }, { -30, 30 }, { 30, -30 }, { -30, -30 } };
        for (size_t k = 0; k < sizeof OFFSET / sizeof OFFSET[0]; k++) {
            Vector2 at = Vector2Add(friend->pos, OFFSET[k]);
            if (BodyFits(s, at)) return at;
        }
    }
    return s->spawn;
}

/* Turning and walking are shared with SimPredictMove, so an online client
   guesses its own movement exactly the way the host will do it. */
static Vector2 PlayerSteer(Entity *p, const PlayerInput *in)
{
    Vector2 mv = in->move;
    float len = Vector2Length(mv);
    p->moving = len > 0.1f;
    if (len > 1.0f) mv = Vector2Scale(mv, 1.0f / len);
    if (p->moving) p->facing = Vector2Normalize(mv);
    if (Vector2Length(in->aim) > 0.5f) p->facing = Vector2Normalize(in->aim);
    return mv;
}

static void PlayerWalk(Entity *p, const World *w, Vector2 mv, float dt)
{
    float speed = p->speed * (p->slowTimer > 0 ? 0.45f : 1.0f);
    EntityMove(p, w, Vector2Add(Vector2Scale(mv, speed * dt), Vector2Scale(p->knock, dt)));
    EntityTick(p, dt);
}

void SimPredictMove(const World *w, Entity *p, const PlayerInput *raw, float rawDt)
{
    if (!p->alive) return;
    PlayerInput in = InputUnpack(InputPack(raw));   /* rounded exactly as the host will */
    float dt = DtUnpack(DtPack(rawDt));
    PlayerWalk(p, w, PlayerSteer(p, &in), dt);
}

/* ---------- building ---------- */

/* Is there room for a block on tile (tx, ty)? Not in rock or gas, not on a beacon,
   pool or eye (they must stay reachable), and not on top of a particle. */
static bool BlockFits(const Sim *s, int tx, int ty)
{
    if (TileSolid(WorldTileAt(s->world, tx, ty))) return false;
    Rectangle r = { tx * (float)TILE, ty * (float)TILE, TILE, TILE };
    Vector2 c = { r.x + TILE / 2.0f, r.y + TILE / 2.0f };
    const World *w = s->world;
    for (int k = 0; k < w->shrineCount; k++) if (Vector2Distance(w->shrines[k].pos, c) < 40) return false;
    for (int k = 0; k < w->poolCount; k++)   if (Vector2Distance(w->pools[k].pos, c) < 44) return false;
    for (int k = 0; k < w->eyeCount; k++)    if (Vector2Distance(w->eyes[k].pos, c) < 40) return false;
    for (int k = 0; k < MAX_ENEMIES; k++) {
        const Entity *e = &s->enemies[k];
        if (e->alive && CheckCollisionCircleRec(e->pos, e->radius, r)) return false;
    }
    return true;
}

/* F: place the chosen block on the tile in front of you, or pick up the block there.
   Blocks come from a shared pile; when it's empty, molecules in stock make a new batch. */
static void Build(Sim *s, int i)
{
    Entity *p = &s->players[i].e;
    Vector2 front = Vector2Add(p->pos, Vector2Scale(p->facing, 30));
    int tx = (int)floorf(front.x / TILE), ty = (int)floorf(front.y / TILE);
    Vector2 c = { tx * TILE + TILE / 2.0f, ty * TILE + TILE / 2.0f };

    int had = WorldRemoveBlock(s->world, tx, ty);
    if (had >= 0) {   /* picking up: it goes back on the pile */
        s->ready[had]++;
        Emit(s, EV_UNBUILD, i, c, had, 0, 0);
        return;
    }
    int kind = p->buildKind;
    if (!BlockFits(s, tx, ty)) { Emit(s, EV_CANT_BUILD, i, c, BUILD_BLOCKED, kind, 0); return; }
    if (s->world->blockCount >= MAX_BLOCKS) { Emit(s, EV_CANT_BUILD, i, c, BUILD_FULL, kind, 0); return; }

    bool batch = false;
    if (s->ready[kind] == 0) {   /* make a new batch from molecules in stock */
        const BlockDef *b = &BLOCKS[kind];
        for (int m = 0; m < MOLECULE_COUNT; m++)
            if (SimStock(s, m) < b->recipe[m]) { Emit(s, EV_CANT_BUILD, i, c, BUILD_NO_MOLECULES, kind, 0); return; }
        for (int m = 0; m < MOLECULE_COUNT; m++) s->used[m] += b->recipe[m];
        s->ready[kind] += b->yield;
        batch = true;
    }
    WorldAddBlock(s->world, tx, ty, kind);
    s->ready[kind]--;
    Emit(s, EV_BUILD, i, c, kind, batch, 0);
}

static void UpdatePlayer(Sim *s, int i, const PlayerInput *in, float dt)
{
    SimPlayer *sp = &s->players[i];
    Entity *p = &sp->e;

    if (!p->alive) {
        if (in->respawn) {
            int maxHp = p->maxHp, observes = p->observes, buildKind = p->buildKind;
            *p = PlayerCreate(RespawnPoint(s, i), sp->character);
            p->maxHp = p->hp = maxHp;
            p->observes = observes;   /* observations are only found, never handed out */
            p->buildKind = buildKind;
            p->hurtTimer = 2.0f;   /* brief grace period */
        }
        return;
    }

    Vector2 mv = PlayerSteer(p, in);

    if (in->observe) {
        if (p->observes > 0) Observe(s, i);
        else Emit(s, EV_NO_OBSERVE, i, p->pos, 0, 0, 0);
    }
    if (in->cycle) {
        p->buildKind = (p->buildKind + 1) % BLOCK_KINDS;
        Emit(s, EV_CYCLE, i, p->pos, p->buildKind, 0, 0);
    }
    if (in->build) Build(s, i);

    if (in->shoot && p->cooldown <= 0 && p->slime <= 0) {   /* empty: time to find a slime pool */
        p->cooldown = 0.7f;
        Emit(s, EV_EMPTY, i, p->pos, 0, 0, 0);
    } else if (in->shoot && p->cooldown <= 0) {
        p->cooldown = p->attackRate;
        for (int k = 0; k < MAX_SHOTS; k++) {
            if (s->shots[k].alive) continue;
            Vector2 start = Vector2Add(p->pos, Vector2Scale(p->facing, 14));
            s->shots[k] = (Shot){ .alive = true, .pos = start, .vel = Vector2Scale(p->facing, SLIME_SPEED),
                                  .life = p->range / SLIME_SPEED, .power = p->damage, .owner = i,
                                  .kind = p->slimeKind, .carry = -1 };
            p->slime--;
            Emit(s, EV_SHOT, i, start, p->slimeKind, 0, 0);
            break;
        }
    }

    PlayerWalk(p, s->world, mv, dt);

    /* observer eyes: one observation each, while there's room to carry it */
    for (int k = 0; k < s->world->eyeCount && p->observes < OBSERVE_MAX; k++) {
        ObserverEye *eye = &s->world->eyes[k];
        if (eye->regrow > 0 || Vector2Distance(eye->pos, p->pos) > 26) continue;
        eye->regrow = EYE_REGROW;
        p->observes++;
        Emit(s, EV_EYE, i, eye->pos, p->observes, 0, 0);
    }

    /* slime pools: fill up with that colour */
    for (int k = 0; k < s->world->poolCount; k++) {
        const SlimePool *pool = &s->world->pools[k];
        if (Vector2Distance(pool->pos, p->pos) > 24) continue;
        if (p->slime == SLIME_TANK && p->slimeKind == pool->kind) continue;
        bool changed = p->slimeKind != pool->kind;
        int added = changed ? SLIME_TANK : SLIME_TANK - p->slime;
        p->slimeKind = pool->kind;
        p->slime = SLIME_TANK;
        Emit(s, EV_REFILL, i, pool->pos, pool->kind, changed, added);
    }

    float regen = CHARACTERS[sp->character].regen;
    if (regen > 0 && p->hp < p->maxHp) {
        sp->regenTimer += dt;
        if (sp->regenTimer >= regen) { sp->regenTimer = 0; p->hp++; }
    } else {
        sp->regenTimer = 0;
    }

    /* beacons are shared: lighting one gives everybody a heart */
    for (int b = 0; b < s->world->shrineCount; b++) {
        Shrine *sh = &s->world->shrines[b];
        if (sh->found || Vector2Distance(sh->pos, p->pos) > 30) continue;
        sh->found = true;
        s->beaconsLit++;
        s->spawn = sh->pos;
        for (int k = 0; k < MAX_PLAYERS; k++) {
            Entity *o = &s->players[k].e;
            if (!s->players[k].active) continue;
            o->maxHp++;
            if (o->alive) o->hp = o->maxHp;
        }
        Emit(s, EV_BEACON, i, sh->pos, s->beaconsLit, s->world->shrineCount, 0);
    }
}

/* ---------- slime and particles ---------- */

/* Pull a slime tongue back to its owner. True once it got there (or must let go). */
static bool PullBack(const Sim *s, Shot *sh, float dt)
{
    const SimPlayer *o = &s->players[sh->owner];
    sh->life -= dt;
    if (!o->active || sh->life <= 0) return true;
    Vector2 to = Vector2Subtract(o->e.pos, sh->pos);
    float d = Vector2Length(to);
    float step = SLIME_PULL * dt;
    if (d <= step + o->e.radius * 0.5f) return true;
    sh->vel = Vector2Scale(to, SLIME_PULL / d);
    sh->pos = Vector2Add(sh->pos, Vector2Scale(sh->vel, dt));
    return false;
}

/* Opposites attract: a charged tongue bends toward the nearest particle with
   the opposite charge, if one is close enough. */
static void Attract(const Sim *s, Shot *sh, float dt)
{
    int want = sh->kind == SLIME_PLUS ? -1 : sh->kind == SLIME_MINUS ? 1 : 0;
    if (!want) return;
    const Entity *best = NULL;
    float bestD = 120;
    for (int k = 0; k < MAX_ENEMIES; k++) {
        const Entity *e = &s->enemies[k];
        if (!e->alive || e->fuzzy || ParticleCharge(e->type) != want) continue;
        float d = Vector2Distance(e->pos, sh->pos);
        if (d < bestD) { bestD = d; best = e; }
    }
    if (!best || bestD < 1) return;
    Vector2 dir = Vector2Normalize(sh->vel);
    Vector2 to = Vector2Scale(Vector2Subtract(best->pos, sh->pos), 1.0f / bestD);
    if (dir.x * to.x + dir.y * to.y < 0) return;   /* only things ahead of it */
    dir = Vector2Normalize(Vector2Add(dir, Vector2Scale(to, 9.0f * dt)));
    sh->vel = Vector2Scale(dir, SLIME_SPEED);
}

static void UpdateShots(Sim *s, float dt)
{
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *sh = &s->shots[i];
        if (!sh->alive) continue;
        if (sh->back) {
            if (!PullBack(s, sh, dt)) continue;
            sh->alive = false;
            if (sh->carry >= 0) {   /* fetched! it counts now */
                const SimPlayer *o = &s->players[sh->owner];
                Zap(s, (ParticleType)sh->carry, sh->carryPair, o->active ? o->e.pos : sh->pos, sh->owner);
            }
            continue;
        }

        Attract(s, sh, dt);
        sh->pos = Vector2Add(sh->pos, Vector2Scale(sh->vel, dt));
        sh->life -= dt;
        bool wall = WorldSolidAt(s->world, sh->pos.x, sh->pos.y);
        bool splat = wall;
        float reach = SLIME_RADIUS + (sh->kind == SLIME_STICKY ? 6 : 0);   /* sticky slime grabs from further */
        for (int k = 0; k < MAX_ENEMIES && !splat; k++) {
            Entity *e = &s->enemies[k];
            if (!e->alive) continue;
            if (e->fuzzy) {
                /* hitting any ghost measures it; the blob only lands if it picked that one */
                int hit = -1;
                for (int g = 0; g < GHOSTS && hit < 0; g++)
                    if (CheckCollisionCircles(sh->pos, reach, EnemyGhostPos(e, g), e->radius + 4)) hit = g;
                if (hit < 0) continue;
                bool lucky = EnemySettle(e, s->world, &s->rng) == hit;
                Emit(s, EV_SETTLE, sh->owner, e->pos, e->type, lucky, 0);
                splat = true;
                if (!lucky) continue;
            } else if (!CheckCollisionCircles(sh->pos, reach, e->pos, e->radius + 2)) continue;
            if (e->partner >= 0) Measure(s, e, sh->owner);
            splat = true;
            SlimeEffect fx = SlimeEffectOn((SlimeKind)sh->kind, e->type);
            if (fx == SLIME_REPELLED) {   /* same charge: it gets pushed away, unharmed */
                Vector2 away = Vector2Subtract(e->pos, sh->pos);
                if (Vector2Length(away) < 0.01f) away = sh->vel;
                e->knock = Vector2Scale(Vector2Normalize(away), 420);
                Emit(s, EV_REPEL, sh->owner, e->pos, e->type, sh->kind, 0);
                continue;
            }
            e->hurtTimer = 0;   /* every blob counts */
            int power = sh->power * (fx == SLIME_GOOD ? SLIME_STRONG : 1);
            EntityHurt(e, power, Vector2Subtract(sh->pos, sh->vel), 260, 0.15f);
            if (!e->alive) {   /* caught: it rides the tongue home */
                sh->carry = e->type;
                sh->carryPair = e->pairBonus;
                sh->pos = e->pos;
                Emit(s, EV_GRAB, sh->owner, e->pos, e->type, fx == SLIME_GOOD, sh->kind);
            }
        }
        if (splat && sh->carry < 0) Emit(s, EV_SPLAT, sh->owner, sh->pos, wall, sh->kind, 0);
        if (splat || sh->life <= 0) {
            sh->back = true;
            sh->life = 3.0f;   /* never stretch forever, even if the owner runs off */
        }
    }
}

/* Unstable particles turn into lighter ones by themselves; neutrinos change kind as they fly. */
static void Decay(Sim *s, Entity *e)
{
    ParticleType from = e->type;
    int to = IsNeutrino(from) ? (int)AnyNeutrino(s) : ParticleDecay(from);
    if (to < 0) { e->life = 0; return; }
    const ParticleDef *d = &PARTICLES[to];
    e->type = (ParticleType)to;
    e->hp = e->maxHp = d->hp;
    e->radius = d->radius;
    e->speed = d->speed;
    e->life = d->life;
    if (to != (int)from) Emit(s, EV_DECAY, -1, e->pos, from, to, 0);
    if (from == P_HIGGS) {   /* it splits into two photons */
        int other = SpawnOne(s, P_PHOTON, e->pos);
        if (other >= 0) s->enemies[other].fuzzy = false;
    }
}

static void UpdateParticles(Sim *s, float dt)
{
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Entity *e = &s->enemies[i];
        if (!e->alive) continue;
        float dist;
        const Entity *target = NearestPlayer(s, e->pos, &dist);
        if (!target || dist > 1400) {   /* too far from everyone: gone, and any link with it */
            Entity *o = Partner(s, e);
            if (o) o->partner = -1;
            e->alive = false;
            continue;
        }
        if (e->frozen > 0) {   /* observed: it holds still and can't bump anyone */
            e->frozen -= dt;
            e->knock = (Vector2){ 0 };
            if (e->hurtTimer > 0) e->hurtTimer -= dt;
            continue;
        }
        if (e->life > 0) {
            e->life -= dt;
            if (e->life <= 0) Decay(s, e);
        }
        EnemyUpdate(e, target, s->world, s->time, dt, &s->rng);

        if (e->fuzzy) {   /* bumping into a ghost measures it too, without getting hurt */
            for (int k = 0; k < MAX_PLAYERS && e->fuzzy; k++) {
                Entity *p = &s->players[k].e;
                if (!s->players[k].active || !p->alive) continue;
                for (int g = 0; g < GHOSTS && e->fuzzy; g++) {
                    if (!CheckCollisionCircles(EnemyGhostPos(e, g), e->radius, p->pos, p->radius)) continue;
                    EnemySettle(e, s->world, &s->rng);
                    e->hurtTimer = 0.6f;   /* dazed for a moment, so it can't bump you straight away */
                    Emit(s, EV_SETTLE, k, e->pos, e->type, 0, 0);
                }
            }
            continue;
        }

        for (int k = 0; k < MAX_PLAYERS; k++) {
            Entity *p = &s->players[k].e;
            if (!s->players[k].active || !p->alive) continue;
            if (!CheckCollisionCircles(e->pos, e->radius, p->pos, p->radius)) continue;
            if (e->hurtTimer > 0.2f) continue;   /* still dazed from settling */
            if (e->type == P_GLUON) p->slowTimer = 1.5f;
            EntityHurt(p, e->damage, e->pos, 380, 1.0f);
            if (!p->alive) Emit(s, EV_BUMPED_OUT, k, p->pos, 0, 0, 0);
        }
    }
}

/* ---------- inputs, rounded ---------- */

PackedInput InputPack(const PlayerInput *in)
{
    PackedInput p = { 0 };
    Vector2 mv = in->move;
    float len = sqrtf(mv.x * mv.x + mv.y * mv.y);
    if (len > 1.0f) mv = (Vector2){ mv.x / len, mv.y / len };
    p.mx = (signed char)lroundf(Clamp(mv.x, -1, 1) * 127.0f);
    p.my = (signed char)lroundf(Clamp(mv.y, -1, 1) * 127.0f);
    if (in->aim.x * in->aim.x + in->aim.y * in->aim.y > 0.25f) {   /* the sim's "aiming" test: length > 0.5 */
        float turns = atan2f(in->aim.y, in->aim.x) / (2.0f * PI);
        if (turns < 0) turns += 1.0f;
        p.aim = (unsigned short)(lroundf(turns * 4096.0f) & 4095);
        p.flags |= IN_AIM;
    }
    if (in->shoot)   p.flags |= IN_SHOOT;
    if (in->respawn) p.flags |= IN_RESPAWN;
    if (in->observe) p.flags |= IN_OBSERVE;
    if (in->build)   p.flags |= IN_BUILD;
    if (in->cycle)   p.flags |= IN_CYCLE;
    p.pick = in->pick < PICK_COUNT ? in->pick : 0;
    return p;
}

PlayerInput InputUnpack(PackedInput p)
{
    PlayerInput in = { .move = { p.mx / 127.0f, p.my / 127.0f } };
    if (p.flags & IN_AIM) {
        float a = (p.aim & 4095) * (2.0f * PI / 4096.0f);
        in.aim = (Vector2){ DCos(a), DSin(a) };
    }
    in.shoot = p.flags & IN_SHOOT;
    in.respawn = p.flags & IN_RESPAWN;
    in.observe = p.flags & IN_OBSERVE;
    in.build = p.flags & IN_BUILD;
    in.cycle = p.flags & IN_CYCLE;
    in.pick = p.pick;
    return in;
}

unsigned short DtPack(float dt)
{
    long q = lroundf(dt * 10000.0f);
    return (unsigned short)(q < 1 ? 1 : q > 500 ? 500 : q);
}

float DtUnpack(unsigned short q) { return q * 0.0001f; }

void SimStep(Sim *s, const PlayerInput inputs[MAX_PLAYERS], float dt)
{
    PackedInput p[MAX_PLAYERS];
    for (int i = 0; i < MAX_PLAYERS; i++) p[i] = InputPack(&inputs[i]);
    SimStepPacked(s, p, DtPack(dt));
}

void SimStepPacked(Sim *s, const PackedInput packed[MAX_PLAYERS], unsigned short dtq)
{
    s->eventCount = 0;
    if (s->rec) ReplayRecStep(s->rec, s, packed, dtq);
    float dt = DtUnpack(dtq);
    s->time += dt;

    PlayerInput inputs[MAX_PLAYERS];
    for (int i = 0; i < MAX_PLAYERS; i++) inputs[i] = InputUnpack(packed[i]);
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (s->players[i].active) Pick(s, i, inputs[i].pick);
    UpdateNeeds(s, dt);
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (s->players[i].active) UpdatePlayer(s, i, &inputs[i], dt);
    for (int k = 0; k < s->world->eyeCount; k++)   /* picked eyes grow back */
        if (s->world->eyes[k].regrow > 0) s->world->eyes[k].regrow -= dt;
    SpawnParticles(s, dt);
    UpdateShots(s, dt);
    UpdateParticles(s, dt);
}
