#ifndef ENTITY_H
#define ENTITY_H

#include "raylib.h"
#include "world.h"
#include "particles.h"

typedef enum { EN_PLAYER, EN_ENEMY } EntityKind;

typedef struct {
    EntityKind kind;
    int character;          /* player: index into CHARACTERS */
    ParticleType type;      /* enemy: which particle */
    bool alive;
    Vector2 pos;
    Vector2 knock;          /* knockback velocity, decays over time */
    Vector2 facing;         /* unit vector */
    float radius, speed;
    int damage;
    float range;            /* player: how far slime flies, in pixels */
    float attackRate;       /* seconds between slime shots */
    int hp, maxHp;
    float hurtTimer;        /* flash + invulnerability window */
    float cooldown;         /* time until the next attack */
    float slowTimer;        /* player: stuck in gluon goo */
    int slime;              /* player: globs left in the slime fetcher (0..SLIME_TANK) */
    int slimeKind;          /* player: SlimeKind in the fetcher */
    int observes;           /* player: observations left (refilled by observer eyes) */
    int buildKind;          /* player: which BlockKind F places */
    float frozen;           /* particle: observed, so it holds still for this long */
    bool moving;            /* used for the walk bob */

    /* enemy AI */
    float thinkTimer;       /* time until a new wander direction */
    Vector2 wander;
    bool provoked;          /* neutron: only chases after being hit */
    float dashTimer;        /* photon: charge / dash cycle */
    Vector2 dashDir;
    float phase;            /* per-enemy animation offset */
    float life;             /* seconds until it decays (0 = it lasts) */

    /* superposition: a "fuzzy" particle is in GHOSTS places at once until
       something bumps into one of them; then it settles on one spot at random */
    bool fuzzy;
    float fuzzSpin;         /* turns the ghosts slowly around the middle */

    /* entanglement: two electrons share one spin, still undecided. Measuring one
       decides both at once, always opposite, and breaks the link. */
    int partner;            /* enemy index of the other half, -1 = none */
    int spin;               /* 0 undecided, +1 up, -1 down */
    bool pairBonus;         /* its partner was measured: zapping this one completes the pair */
} Entity;

#define GHOSTS 3

Entity PlayerCreate(Vector2 pos, int character);
Entity EnemyCreate(ParticleType type, Vector2 pos, unsigned *rng);

void EntityMove(Entity *e, const World *w, Vector2 delta);
void EntityTick(Entity *e, float dt);   /* timers + knockback decay */
void EntityHurt(Entity *e, int dmg, Vector2 from, float force, float invuln);

/* `rng` is the sim's random number state, so replays come out the same. */
void EnemyUpdate(Entity *e, const Entity *player, const World *w, float time, float dt, unsigned *rng);

Vector2 EnemyGhostPos(const Entity *e, int k);   /* where ghost k of a fuzzy particle is */
/* Make a fuzzy particle pick one of its ghost spots (at random, among open ones).
   Returns which ghost it became. */
int     EnemySettle(Entity *e, const World *w, unsigned *rng);

void EntityDraw(const Entity *e);

#endif
