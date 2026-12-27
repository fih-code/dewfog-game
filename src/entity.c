#include "entity.h"
#include "characters.h"
#include "slime.h"
#include "raymath.h"
#include "dmath.h"
#include <math.h>
#include <stdlib.h>

#define PHOTON_CYCLE 1.4f   /* seconds per charge + dash */
#define PHOTON_DASH  0.35f  /* last part of the cycle spent dashing */

Entity PlayerCreate(Vector2 pos, int character)
{
    const CharacterDef *c = &CHARACTERS[character];
    return (Entity){ .kind = EN_PLAYER, .character = character, .alive = true,
                     .pos = pos, .facing = { 0, 1 }, .radius = 12, .speed = c->speed,
                     .hp = c->maxHp, .maxHp = c->maxHp, .damage = c->damage,
                     .range = c->reach * 6.0f, .attackRate = c->cooldown,
                     .slime = SLIME_TANK, .slimeKind = SLIME_GREEN,   /* a full tank of green goo */
                     .observes = 1 };                                 /* and one observation to start */
}

Entity EnemyCreate(ParticleType type, Vector2 pos, unsigned *rng)
{
    const ParticleDef *d = &PARTICLES[type];
    return (Entity){ .kind = EN_ENEMY, .type = type, .alive = true, .pos = pos,
                     .facing = { 1, 0 }, .radius = d->radius, .speed = d->speed,
                     .hp = d->hp, .maxHp = d->hp, .damage = 1,
                     .life = d->life, .dashTimer = PHOTON_CYCLE, .phase = DRandInt(rng, 628) / 100.0f, .partner = -1 };
}

static bool SolidFor(const World *w, float x, float y, bool particle)
{
    return WorldSolidAt(w, x, y) || (particle && WorldBlockAt(w, x, y));   /* built blocks stop particles */
}

static bool BlockedFor(const World *w, Vector2 p, float r, bool particle)
{
    return SolidFor(w, p.x - r, p.y - r, particle) || SolidFor(w, p.x + r, p.y - r, particle) ||
           SolidFor(w, p.x - r, p.y + r, particle) || SolidFor(w, p.x + r, p.y + r, particle);
}

static bool Blocked(const World *w, Vector2 p, float r) { return BlockedFor(w, p, r, true); }

void EntityMove(Entity *e, const World *w, Vector2 delta)
{
    /* neutrinos pass through everything; just keep them on the map */
    if (e->kind == EN_ENEMY && IsNeutrino(e->type)) {
        e->pos = Vector2Clamp(Vector2Add(e->pos, delta), (Vector2){ 0, 0 },
                              (Vector2){ MAP_W * TILE, MAP_H * TILE });
        return;
    }
    /* resolve each axis separately so we slide along walls */
    float r = e->radius * 0.8f;
    bool particle = e->kind == EN_ENEMY;
    Vector2 p = e->pos;
    p.x += delta.x;
    if (!BlockedFor(w, p, r, particle)) e->pos.x = p.x;
    p = e->pos;
    p.y += delta.y;
    if (!BlockedFor(w, p, r, particle)) e->pos.y = p.y;
}

void EntityTick(Entity *e, float dt)
{
    if (e->hurtTimer > 0)   e->hurtTimer -= dt;
    if (e->cooldown > 0)    e->cooldown -= dt;
    if (e->slowTimer > 0)   e->slowTimer -= dt;
    e->knock = Vector2Scale(e->knock, DExp(-6.2146080984f * dt));   /* 0.002 ^ dt */
}

void EntityHurt(Entity *e, int dmg, Vector2 from, float force, float invuln)
{
    if (!e->alive || e->hurtTimer > 0) return;
    e->hp -= dmg;
    e->hurtTimer = invuln;
    e->provoked = true;
    Vector2 away = Vector2Subtract(e->pos, from);
    if (Vector2Length(away) < 0.01f) away = (Vector2){ 0, -1 };
    e->knock = Vector2Scale(Vector2Normalize(away), force);
    if (e->hp <= 0) e->alive = false;
}

static Vector2 Wander(Entity *e, float dt, unsigned *rng)
{
    e->thinkTimer -= dt;
    if (e->thinkTimer <= 0) {
        e->thinkTimer = 1.0f + DRandInt(rng, 100) / 50.0f;
        float ang = DRandInt(rng, 628) / 100.0f;
        e->wander = DRandInt(rng, 3) == 0 ? (Vector2){ 0 } : (Vector2){ DCos(ang), DSin(ang) };
    }
    return e->wander;
}

Vector2 EnemyGhostPos(const Entity *e, int k)
{
    float a = e->phase + k * (2.0f * PI / GHOSTS) + e->fuzzSpin;
    float r = 40.0f + 8.0f * DSin(e->fuzzSpin * 2.3f + k * 1.7f);
    return (Vector2){ e->pos.x + DCos(a) * r, e->pos.y + DSin(a) * r * 0.8f };
}

int EnemySettle(Entity *e, const World *w, unsigned *rng)
{
    int open[GHOSTS], n = 0;
    for (int k = 0; k < GHOSTS; k++)
        if (!Blocked(w, EnemyGhostPos(e, k), e->radius * 0.8f)) open[n++] = k;
    int pick = n > 0 ? open[DRandInt(rng, n)] : DRandInt(rng, GHOSTS);   /* a real dice roll */
    if (n > 0) e->pos = EnemyGhostPos(e, pick);
    e->fuzzy = false;
    return pick;
}

void EnemyUpdate(Entity *e, const Entity *player, const World *w, float time, float dt, unsigned *rng)
{
    if (e->fuzzy) {   /* drifts gently, not chasing anyone, until it is measured */
        e->fuzzSpin += dt * 0.9f;
        Vector2 dir = Wander(e, dt, rng);
        EntityMove(e, w, Vector2Add(Vector2Scale(dir, 30.0f * dt), Vector2Scale(e->knock, dt)));
        EntityTick(e, dt);
        return;
    }

    const ParticleDef *d = &PARTICLES[e->type];
    Vector2 toPlayer = Vector2Subtract(player->pos, e->pos);
    float dist = Vector2Length(toPlayer);
    Vector2 toward = dist > 0.01f ? Vector2Scale(toPlayer, 1.0f / dist) : (Vector2){ 0 };
    bool chase = player->alive && dist < d->aggro;
    if (e->type == P_NEUTRON && !e->provoked) chase = false;

    Vector2 dir;
    float speed = e->speed;
    float t = time;

    if (!chase) {
        dir = Wander(e, dt, rng);
        speed = (e->type == P_PHOTON ? 70.0f : e->speed) * 0.4f;
        e->dashTimer = PHOTON_CYCLE;
    } else switch (e->type) {
    case P_ELECTRON: {
        /* zig-zag toward the player */
        Vector2 side = { -toward.y, toward.x };
        dir = Vector2Normalize(Vector2Add(toward, Vector2Scale(side, DSin(t * 10.0f + e->phase))));
    } break;
    case P_PHOTON: {
        /* stand still charging, then dash in a straight line */
        float before = e->dashTimer;
        e->dashTimer -= dt;
        if (e->dashTimer <= 0) e->dashTimer += PHOTON_CYCLE;
        if (e->dashTimer <= PHOTON_DASH) {
            if (before > PHOTON_DASH) e->dashDir = toward;
            dir = e->dashDir;
        } else {
            dir = (Vector2){ 0 };
            e->facing = toward;
        }
    } break;
    case P_NEUTRINO: case P_NU_MU: case P_NU_TAU:
        /* wobbly drift */
        dir = Vector2Normalize(Vector2Add(toward, (Vector2){ DSin(t * 2.0f + e->phase) * 0.7f, 0 }));
        break;
    default:
        dir = toward;
        break;
    }
    if (Vector2Length(dir) > 0) e->facing = dir;

    /* stunned briefly after being hit */
    if (e->hurtTimer > 0) speed *= 0.2f;

    EntityMove(e, w, Vector2Add(Vector2Scale(dir, speed * dt), Vector2Scale(e->knock, dt)));
    EntityTick(e, dt);
}

/* Draw a sprite at 2x with its bottom on the hitbox's feet line, mirrored when facing left. */
static void DrawSprite(Texture2D tex, Vector2 p, float feet, float anchorX, bool mirror, float lift, Color tint)
{
    float sx = mirror ? -1.0f : 1.0f;
    float ax = mirror ? tex.width - anchorX : anchorX;
    Rectangle src = { 0, 0, sx * tex.width, (float)tex.height };
    Rectangle dst = { roundf(p.x - ax * 2), roundf(p.y + feet - tex.height * 2 - lift),
                      tex.width * 2.0f, tex.height * 2.0f };
    DrawTexturePro(tex, src, dst, (Vector2){ 0 }, 0, tint);
}

static void DrawPlayer(const Entity *e, bool flash)
{
    float bob = e->moving ? roundf(fabsf(sinf((float)GetTime() * 12.0f)) * 2.0f) : 0.0f;
    Color tint = e->slowTimer > 0 ? (Color){ 255, 170, 215, 255 } : WHITE;   /* gluon goo */
    if (!flash) DrawSprite(CharacterTexture(e->character), e->pos, e->radius, 10, e->facing.x < -0.1f, bob, tint);
}

static void DrawEnemy(const Entity *e, bool flash)
{
    const ParticleDef *d = &PARTICLES[e->type];
    float t = (float)GetTime() + e->phase;
    float lift = 0;
    Color tint = WHITE;

    switch (e->type) {
    case P_PROTON:
    case P_GLUON:    lift = roundf(fabsf(sinf(t * 7.0f)) * 4.0f); break;   /* hop */
    case P_UP: case P_DOWN: lift = roundf(fabsf(sinf(t * 9.0f)) * 2.0f); break;
    case P_NEUTRINO: lift = roundf(4.0f + sinf(t * 2.5f) * 3.0f);        /* float, half see-through */
                     tint = ColorAlpha(WHITE, 0.75f + 0.15f * sinf(t * 3.0f)); break;
    case P_PHOTON:
        if (e->dashTimer <= PHOTON_DASH) {   /* glowing streak while dashing */
            DrawCircleV(e->pos, e->radius * 2.2f, ColorAlpha(d->color, 0.25f));
            DrawLineEx(e->pos, Vector2Subtract(e->pos, Vector2Scale(e->dashDir, 40)), 10, ColorAlpha(d->color, 0.35f));
        } else if (e->dashTimer < 0.6f) {    /* about to dash: shiver */
            lift = (float)((int)(t * 40) % 2) * 2.0f;
        }
        break;
    default: break;
    }
    bool frozen = e->frozen > 0;
    if (frozen) {   /* observed: perfectly still, a pale "measured" glow, blinking as it wears off */
        lift = 0;
        bool show = e->frozen > 1.0f || fmodf(e->frozen, 0.25f) < 0.15f;
        tint = show ? (Color){ 215, 225, 255, 255 } : WHITE;
        float a = show ? 0.8f : 0.3f;
        DrawCircleV(e->pos, e->radius + 9, ColorAlpha((Color){ 240, 170, 230, 255 }, 0.12f));
        for (int k = 0; k < 8; k++) {   /* a dashed ring, like a measuring frame */
            float a0 = k * (2 * PI / 8) + (float)GetTime() * 0.6f;
            Vector2 p0 = { e->pos.x + cosf(a0) * (e->radius + 8), e->pos.y + sinf(a0) * (e->radius + 8) };
            Vector2 p1 = { e->pos.x + cosf(a0 + 0.45f) * (e->radius + 8), e->pos.y + sinf(a0 + 0.45f) * (e->radius + 8) };
            DrawLineEx(p0, p1, 2, ColorAlpha((Color){ 240, 170, 230, 255 }, a));
        }
    }
    if (e->hurtTimer > 0) tint = flash ? (Color){ 160, 255, 120, 255 } : (Color){ 200, 255, 170, 255 };   /* slimed! */
    DrawSprite(ParticleTexture(e->type), e->pos, e->radius, d->anchorX, e->facing.x < -0.1f, lift, tint);

    if (e->partner >= 0 || e->spin != 0) {   /* spin badge above the head */
        Vector2 c = { e->pos.x, e->pos.y + e->radius - 40 - lift };
        Color ring = e->spin > 0 ? (Color){ 120, 230, 255, 255 } : e->spin < 0 ? (Color){ 255, 120, 200, 255 } : (Color){ 220, 200, 255, 255 };
        DrawCircleV(c, 7, (Color){ 7, 13, 16, 200 });
        DrawCircleLinesV(c, 7, ring);
        if (e->spin == 0) {   /* undecided: a little arrow that keeps turning */
            float a = t * 5.0f;
            Vector2 tip = { c.x + cosf(a) * 5, c.y + sinf(a) * 5 };
            DrawLineEx((Vector2){ c.x - cosf(a) * 4, c.y - sinf(a) * 4 }, tip, 2, ring);
            DrawCircleV(tip, 2, ring);
        } else {
            float dir = (float)-e->spin;   /* up = negative y */
            DrawLineEx((Vector2){ c.x, c.y - dir * 4 }, (Vector2){ c.x, c.y + dir * 4 }, 2, ring);
            DrawTriangle((Vector2){ c.x, c.y + dir * 6 }, (Vector2){ c.x - 4 * dir, c.y + dir * 1 }, (Vector2){ c.x + 4 * dir, c.y + dir * 1 }, ring);
        }
    }

    if (e->hp < e->maxHp) {
        float w = 24, frac = (float)e->hp / e->maxHp;
        int top = (int)(e->pos.y + e->radius - 34);
        DrawRectangle((int)(e->pos.x - w / 2), top, (int)w, 4, (Color){ 7, 13, 16, 200 });
        DrawRectangle((int)(e->pos.x - w / 2), top, (int)(w * frac), 4, d->color);
    }
}

/* Several see-through copies in a soft cloud: the particle is in all of these
   places until something bumps into it. */
static void DrawFuzzy(const Entity *e)
{
    const ParticleDef *d = &PARTICLES[e->type];
    float t = (float)GetTime() + e->phase;
    DrawCircleV(e->pos, 62, ColorAlpha(d->color, 0.05f));
    DrawCircleV(e->pos, 44, ColorAlpha(d->color, 0.06f));
    for (int k = 0; k < GHOSTS; k++) {
        Vector2 g = EnemyGhostPos(e, k);
        Vector2 next = EnemyGhostPos(e, (k + 1) % GHOSTS);
        for (int dot = 1; dot < 6; dot++)   /* dotted link between the possibilities */
            DrawCircleV(Vector2Lerp(g, next, dot / 6.0f), 1.5f, ColorAlpha(d->color, 0.25f));
        float a = 0.38f + 0.22f * sinf(t * 4.0f + k * 2.1f);   /* each ghost shimmers on its own */
        float lift = roundf(2.0f + sinf(t * 3.0f + k) * 2.0f);
        DrawEllipse((int)g.x, (int)(g.y + e->radius * 0.8f), e->radius, e->radius * 0.4f, (Color){ 0, 0, 0, 25 });
        DrawSprite(ParticleTexture(e->type), g, e->radius, d->anchorX, cosf(t + k) < 0, lift, ColorAlpha(WHITE, a));
    }
}

void EntityDraw(const Entity *e)
{
    if (!e->alive) return;
    if (e->kind == EN_ENEMY && e->fuzzy) { DrawFuzzy(e); return; }
    bool flash = e->hurtTimer > 0 && fmodf(e->hurtTimer, 0.12f) < 0.06f;
    DrawEllipse((int)e->pos.x, (int)(e->pos.y + e->radius * 0.8f), e->radius, e->radius * 0.4f, (Color){ 0, 0, 0, 60 });
    if (e->kind == EN_PLAYER) DrawPlayer(e, flash);
    else                      DrawEnemy(e, flash);
}
