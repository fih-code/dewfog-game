#ifndef SIM_H
#define SIM_H

/* The game rules, with no input, drawing or sound.
 *
 * Each frame the caller fills in one PlayerInput per player and calls SimStep().
 * The sim moves everything forward and lists what happened in `events`
 * (shots, zaps, atoms built...). The client turns those into sparkles, sounds
 * and messages. Later the sim runs on the server, and only inputs, state
 * snapshots and events travel over the network.
 */

#include "raylib.h"
#include "world.h"
#include "entity.h"
#include "chemistry.h"
#include "supply.h"

#define MAX_PLAYERS   4
#define MAX_ENEMIES   40
#define MAX_SHOTS     48
#define MAX_EVENTS    64
#define SLIME_SPEED   430.0f
#define SLIME_RADIUS  6.0f
#define SLIME_PULL    560.0f   /* how fast the tongue pulls back */
#define OBSERVE_RADIUS 320.0f  /* observing measures every particle this close */
#define OBSERVE_FREEZE 5.0f    /* ...and they hold still this long */
#define OBSERVE_MAX    3       /* observations a player can carry */
#define EYE_REGROW     90.0f   /* seconds before a picked observer eye is back */

typedef struct {
    Vector2 move;       /* desired direction, length 0..1 */
    Vector2 aim;        /* aim direction; zero = shoot where you face */
    bool shoot;         /* held down */
    bool respawn;       /* pressed after being bumped out */
    bool observe;       /* pressed: observe, freezing the particles around you */
    bool build;         /* pressed: place a block in front of you, or pick one up */
    bool cycle;         /* pressed: choose the next kind of block */
    unsigned char pick; /* chosen in the build menu: PICK_PROJECT(..) or PICK_SUPPLY(..), 0 = nothing */
} PlayerInput;

#define PICK_PROJECT(p) (1 + (p))                    /* build this atom or molecule from now on */
#define PICK_SUPPLY(k)  (1 + PROJECT_COUNT + (k))    /* use one portion of a supply (made first if there's none) */
#define PICK_COUNT      (1 + PROJECT_COUNT + SUPPLY_COUNT)

/* What the sim really uses: inputs rounded to whole steps, so a replay stores them
   exactly (and small). Every input passes through this, live or replayed. */
typedef struct {
    signed char mx, my;     /* move, -127..127 */
    unsigned short aim;     /* aim angle in 1/4096 turns (0.09 degrees), 0..4095 */
    unsigned char flags;    /* IN_AIM, IN_SHOOT, IN_RESPAWN, IN_OBSERVE, IN_BUILD, IN_CYCLE */
    unsigned char pick;     /* as in PlayerInput */
} PackedInput;
enum { IN_AIM = 1, IN_SHOOT = 2, IN_RESPAWN = 4, IN_OBSERVE = 8, IN_BUILD = 16, IN_CYCLE = 32 };

PackedInput InputPack(const PlayerInput *in);
PlayerInput InputUnpack(PackedInput p);
unsigned short DtPack(float dt);      /* frame time in 0.1 ms steps, 1..500 */
float          DtUnpack(unsigned short q);

struct Replay;   /* replay.h */

typedef struct {
    bool active;
    int character;      /* index into CHARACTERS */
    Entity e;
    float regenTimer;
} SimPlayer;

/* A slime tongue: it stretches out from its owner, sticks to the first particle it
   touches and pulls back. A particle it zaps rides home on it, and only counts
   once it reaches the owner. */
typedef struct {
    bool alive;
    bool back;          /* pulling back to the owner */
    Vector2 pos, vel;
    float life;         /* time left going out; then time left coming back */
    int power;
    int owner;
    int kind;           /* SlimeKind: its colour */
    int carry;          /* particle being fetched, -1 = none */
    bool carryPair;     /* it completes an entangled pair */
} Shot;

typedef enum {
    EV_SHOT,            /* pos = muzzle; a = slime kind */
    EV_SPLAT,           /* pos = where a slime tongue stuck (a wall, or a particle it didn't zap);
                           a = 1 if a wall, b = slime kind */
    EV_GRAB,            /* a slime tongue zapped and caught a particle: a = particle; b = 1 if its
                           colour was extra good on it; c = slime kind; pos = there */
    EV_REPEL,           /* same charge: the slime pushed the particle away. a = particle, b = slime kind */
    EV_REFILL,          /* filled up at a pool: a = slime kind, b = 1 if the colour changed,
                           c = globs added; pos = pool */
    EV_EMPTY,           /* tried to sling with an empty slime fetcher; pos = player */
    EV_OBSERVE,         /* a player observed: a = particles frozen, b = observations left; pos = player */
    EV_NO_OBSERVE,      /* tried to observe with none left; pos = player */
    EV_EYE,             /* picked up an observer eye: a = observations now; pos = the eye */
    EV_BUILD,           /* placed a block: a = kind, b = 1 if a new batch was made from molecules; pos = tile centre */
    EV_UNBUILD,         /* picked a block back up: a = kind; pos = tile centre */
    EV_CANT_BUILD,      /* a = why: BUILD_NO_MOLECULES, BUILD_BLOCKED or BUILD_FULL; b = kind; pos = tile centre */
    EV_CYCLE,           /* chose a kind of block: a = kind */
    EV_ZAP,             /* a fetched particle reached its owner: a = particle; b = part added
                           to the lab (-1 none); c = how many (for a W: 1 = it changed a spare part); pos = the owner */
    EV_DECAY,           /* a particle turned into another by itself: a = from, b = to; pos = there */
    EV_CHOOSE,          /* a = project the team builds now */
    EV_SUPPLY,          /* used a supply: a = SupplyKind, b = 1 if a new batch was made; pos = player */
    EV_NO_SUPPLY,       /* couldn't make a = SupplyKind; pos = player */
    EV_HUNGER,          /* something ran out and it cost everyone a heart: a = Need */
    EV_ATOM,            /* a = element just built; pos = zapper */
    EV_MOLECULE,        /* a = molecule; b = distinct molecules made so far; pos = zapper */
    EV_BEACON,          /* a = beacons lit; b = total */
    EV_BUMPED_OUT,      /* player ran out of hearts */
    EV_MEASURE,         /* an entangled electron was measured: a = its spin, b = partner's enemy index; pos = it */
    EV_PAIR,            /* both halves of an entangled pair zapped: a = bonus part; pos = second one */
    EV_SETTLE,          /* a fuzzy particle was measured: a = particle, b = 1 if the blob guessed right; pos = where it settled */
} SimEventType;

enum { BUILD_NO_MOLECULES = 1, BUILD_BLOCKED, BUILD_FULL };

typedef struct {
    SimEventType type;
    int player;         /* who caused it, -1 = nobody */
    Vector2 pos;
    int a, b, c;
} SimEvent;

typedef struct {
    World *world;       /* shared terrain; beacons' `found` flags are sim state */
    float time;

    SimPlayer players[MAX_PLAYERS];
    Entity enemies[MAX_ENEMIES];
    Shot shots[MAX_SHOTS];

    Lab lab;            /* what everyone builds together, with the parts and atoms collected */
    float need[NEED_COUNT];        /* air, water, food, warmth: 1 = full, 0 = empty (shared by everyone) */
    float hungerTimer;             /* until something empty costs the next heart */
    int supply[SUPPLY_COUNT];      /* portions made and waiting to be used */
    int made[MOLECULE_COUNT];
    int used[MOLECULE_COUNT];      /* molecules turned into blocks and supplies, minus what the reactions gave back */
    int brought[MOLECULE_COUNT];   /* molecules taken from saved games (stock = brought + made - used) */
    int ready[BLOCK_KINDS];        /* blocks made and waiting to be placed (shared by everyone) */
    int zapped;
    int beaconsLit;
    Vector2 spawn;      /* shared respawn point */
    float spawnTimer;

    SimEvent events[MAX_EVENTS];   /* what happened during the last SimStep */
    int eventCount;

    unsigned rng;                  /* random numbers for the rules (see dmath.h) */
    int atomsMade[ELEMENT_COUNT];  /* every atom built, for the export */
    struct Replay *rec;            /* recording this game, or NULL */
} Sim;

void SimInit(Sim *s, World *w);
int  SimAddPlayer(Sim *s, int character);       /* returns player index, -1 if full */
void SimRemovePlayer(Sim *s, int player);      /* someone left an online game */
/* Add molecules from saved games to the stock. Record it with ReplayRecBring (main does). */
void SimBring(Sim *s, const int molecules[MOLECULE_COUNT]);
int  SimStock(const Sim *s, int molecule);     /* molecules of this kind ready to build with */
void SimStep(Sim *s, const PlayerInput inputs[MAX_PLAYERS], float dt);
/* The same, with inputs and frame time already rounded (what replays call). */
void SimStepPacked(Sim *s, const PackedInput inputs[MAX_PLAYERS], unsigned short dtq);
int  SimCollectionCount(const Sim *s);          /* distinct molecules made */
/* Move one player the way SimStep would, without touching anything else.
   An online client uses it to show its own movement before the host confirms it. */
void SimPredictMove(const World *w, Entity *p, const PlayerInput *in, float dt);

#endif
