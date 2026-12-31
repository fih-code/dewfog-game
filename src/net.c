#include "net.h"
#include "characters.h"
#include "replay.h"   /* DEWFOG_RULES: everyone online must play by the same rules */
#include "raymath.h"
#include "slime.h"
#include "seal.h"

#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <math.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ---------- wire format ----------
 * Every message: u32 length (of what follows), u8 type, payload.
 * Structs are sent as raw bytes, so both computers must run the same build of the
 * game; NET_VERSION mixes in the struct sizes so a mismatch is caught at hello.
 *
 * Joining: HELLO (friend's greeting) -> GREET (host's greeting) -> from here on every
 * message is sealed -> JOIN -> WELCOME, then INPUT one way and SNAPSHOT the other.
 * REJECT carries one byte, a reason; it is only sent unsealed before the greetings. */

#define NET_MAGIC    0x444e4c57u   /* "WLND" */
#define NET_VERSION  (DEWFOG_RULES ^ 3u ^ ((unsigned)sizeof(Entity) << 8) ^ ((unsigned)sizeof(SimPlayer) << 16) \
                        ^ ((unsigned)sizeof(Shot) << 4) ^ ((unsigned)sizeof(Lab) << 20) ^ ((unsigned)sizeof(SimEvent) << 24))

enum { MSG_HELLO = 1, MSG_WELCOME, MSG_REJECT, MSG_INPUT, MSG_SNAPSHOT, MSG_GREET, MSG_JOIN };
enum { NO_VERSION = 1, NO_CODE, NO_ROOM };   /* why someone can't join */

#define IN_CAP        (64 * 1024)
#define OUT_CAP       (256 * 1024)
#define BACKLOG_SKIP  (64 * 1024)   /* skip snapshots for a client this far behind */
#define SNAP_INTERVAL (1.0f / 30.0f)
#define MAX_QUEUED    255
#define MAX_MSG       (60 * 1024)   /* before sealing */
#define HELLO_WAIT    5.0    /* seconds a new connection gets to say hello, so strangers can't sit on the places */
#define ANSWER_WAIT   10.0   /* seconds a host gets to answer us */
#define SILENCE_MAX   60.0   /* a game sends input every frame: this long without any means it's gone */

/* Inputs are numbered so the client knows which ones a snapshot already includes. */
typedef struct { unsigned seq; PlayerInput in; } InputMsg;
#define INPUT_QUEUE 8   /* more waiting than this: the oldest are skipped to catch up */

typedef struct {
    int fd;
    bool used, welcomed;
    unsigned char in[IN_CAP];
    int inLen;
    unsigned char out[OUT_CAP];
    int outLen;
    int player;              /* sim index, -1 before hello */
    PlayerInput input;
    bool respawn;            /* latched until the sim uses it */
    bool observe, build, cycle;   /* likewise */
    unsigned char pick;           /* likewise */
    InputMsg queue[INPUT_QUEUE];   /* inputs waiting to be used, one per sim step */
    int queued;
    unsigned appliedSeq;     /* newest input the sim has used, told back in snapshots */
    bool rejected;           /* told why it can't join: close once that is sent */
    bool sealed;             /* the greetings are done: everything is encrypted from here on */
    SealKey sending, receiving;
    double heard;            /* host: when it connected, or last sent something valid */
} Conn;

static double Now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void SetNonBlocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

static void ConnClose(Conn *c)
{
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
    c->used = false;
    SealForget(&c->sending, sizeof c->sending);
    SealForget(&c->receiving, sizeof c->receiving);
}

/* Queue a message. Returns false if the connection's buffer is full. */
static bool ConnQueue(Conn *c, int type, const void *data, int len)
{
    int extra = c->sealed ? SEAL_EXTRA : 0;
    if (c->outLen + 5 + len + extra > OUT_CAP) return false;
    unsigned n = (unsigned)(len + 1 + extra);
    memcpy(c->out + c->outLen, &n, 4);
    c->out[c->outLen + 4] = (unsigned char)type;
    if (len) memcpy(c->out + c->outLen + 5, data, (size_t)len);
    if (c->sealed) Seal(&c->sending, c->out + c->outLen + 4, len + 1);   /* the type too */
    c->outLen += 5 + len + extra;
    return true;
}

/* Send what we can. Returns false if the connection broke. */
static bool ConnFlush(Conn *c)
{
    while (c->outLen > 0) {
        ssize_t n = send(c->fd, c->out, (size_t)c->outLen, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        memmove(c->out, c->out + n, (size_t)(c->outLen - n));
        c->outLen -= (int)n;
    }
    return true;
}

/* Read what has arrived. Returns false if the other side closed or broke. */
static bool ConnRead(Conn *c)
{
    for (;;) {
        if (c->inLen == IN_CAP) return false;   /* a message larger than we allow */
        ssize_t n = recv(c->fd, c->in + c->inLen, (size_t)(IN_CAP - c->inLen), MSG_DONTWAIT);
        if (n > 0) { c->inLen += (int)n; continue; }
        if (n == 0) return false;
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
    }
}

/* Take the next whole message, if there is one, and open it if it's sealed. Returns its
   type, 0 if none, -1 if garbage or tampered with. `*data` stays valid until ConnConsume,
   which must come before the next ConnNext. */
static int ConnNext(Conn *c, const unsigned char **data, int *len)
{
    if (c->inLen < 5) return 0;
    unsigned n;
    memcpy(&n, c->in, 4);
    if (n < 1 || n > MAX_MSG + SEAL_EXTRA) return -1;
    if ((unsigned)c->inLen < 4 + n) return 0;
    if (c->sealed) {
        if (n < 1 + SEAL_EXTRA || !Unseal(&c->receiving, c->in + 4, (int)n)) return -1;
        n -= SEAL_EXTRA;
    }
    *data = c->in + 5;
    *len = (int)n - 1;
    return c->in[4] ? c->in[4] : -1;
}

static void ConnConsume(Conn *c)
{
    unsigned n;
    memcpy(&n, c->in, 4);
    memmove(c->in, c->in + 4 + n, (size_t)(c->inLen - 4 - (int)n));
    c->inLen -= 4 + (int)n;
}

typedef struct { unsigned magic, version; Greeting greeting; } Hello;
typedef struct { unsigned magic, version; int character; } OldHello;   /* before join codes */
typedef struct { int character; } Join;
typedef struct { unsigned seed; int player; } Welcome;

/* ---------- snapshots ---------- */

typedef struct {
    float time;
    SimPlayer players[MAX_PLAYERS];
    Lab lab;
    float need[NEED_COUNT];
    int supply[SUPPLY_COUNT];
    int made[MOLECULE_COUNT], used[MOLECULE_COUNT], brought[MOLECULE_COUNT], ready[BLOCK_KINDS], zapped, beaconsLit;
    Vector2 spawn;
    unsigned shrinesFound;   /* bit per beacon */
    unsigned eyesGone;       /* bit per observer eye that is growing back */
    unsigned ack[MAX_PLAYERS];   /* per player: last input number already applied */
} SnapHeader;

typedef struct { unsigned char *p; int len, cap; } Writer;

static void Put(Writer *w, const void *data, int len)
{
    if (w->len + len > w->cap) return;   /* sized so this can't happen */
    memcpy(w->p + w->len, data, (size_t)len);
    w->len += len;
}

typedef struct { const unsigned char *p; int len, pos; bool bad; } Reader;

static void Get(Reader *r, void *out, int len)
{
    if (r->bad || r->pos + len > r->len) { r->bad = true; memset(out, 0, (size_t)len); return; }
    memcpy(out, r->p + r->pos, (size_t)len);
    r->pos += len;
}

/* ---------- never trust the other computer ----------
 * What arrives may be broken, or made up by someone who wants to do harm. The rest of
 * the game uses these numbers to look things up in lists and to decide how much to draw,
 * so every one is brought into its real range here, before anything else sees it. */

/* A bool must be exactly 0 or 1; the byte that arrived can be anything. */
static void FixBool(bool *b)
{
    unsigned char raw;
    memcpy(&raw, b, 1);
    *b = raw != 0;
}

/* Out of range becomes the nearest allowed value. */
static void FixInt(int *v, int lo, int hi) { *v = *v < lo ? lo : *v > hi ? hi : *v; }

/* A kind of something: the nearest one would be a wrong guess, so use the first. */
static int FixKind(int v, int count) { return v >= 0 && v < count ? v : 0; }

static void FixFloat(float *v, float lo, float hi)
{
    if (!isfinite(*v)) *v = 0;
    *v = *v < lo ? lo : *v > hi ? hi : *v;
}

static void FixVec(Vector2 *v, float lo, float hi) { FixFloat(&v->x, lo, hi); FixFloat(&v->y, lo, hi); }

#define COUNT_MAX  1000000    /* far more of anything than a real game has */
#define TIMER_MAX  10000.0f
#define HEARTS_MAX 64
#define WORLD_SIZE ((float)(MAP_W * TILE))
#define OUTSIDE    2000.0f    /* particles and slime may be a little outside the map */
_Static_assert(MAP_W == MAP_H, "FixVec uses one size for both directions");

static void FixCounts(int *v, int n) { for (int i = 0; i < n; i++) FixInt(&v[i], -COUNT_MAX, COUNT_MAX); }

static void FixEntity(Entity *e, EntityKind kind)
{
    e->kind = kind;
    e->character = FixKind(e->character, CHARACTER_COUNT);
    e->type = (ParticleType)FixKind((int)e->type, PARTICLE_COUNT);
    FixBool(&e->alive);
    if (kind == EN_PLAYER) FixVec(&e->pos, 0, WORLD_SIZE - 1);
    else                   FixVec(&e->pos, -OUTSIDE, WORLD_SIZE + OUTSIDE);
    FixVec(&e->knock, -5000, 5000);
    FixVec(&e->facing, -1, 1);
    FixFloat(&e->radius, 1, 100);
    FixFloat(&e->speed, 0, 5000);
    FixInt(&e->damage, 0, 1000);
    FixFloat(&e->range, 0, 5000);
    FixFloat(&e->attackRate, 0, TIMER_MAX);
    FixInt(&e->maxHp, 1, HEARTS_MAX);
    FixInt(&e->hp, -1000, e->maxHp);
    FixFloat(&e->hurtTimer, -TIMER_MAX, TIMER_MAX);
    FixFloat(&e->cooldown, -TIMER_MAX, TIMER_MAX);
    FixFloat(&e->slowTimer, -TIMER_MAX, TIMER_MAX);
    FixInt(&e->slime, 0, SLIME_TANK);
    e->slimeKind = FixKind(e->slimeKind, SLIME_COUNT);
    FixInt(&e->observes, 0, OBSERVE_MAX);
    e->buildKind = FixKind(e->buildKind, BLOCK_KINDS);
    FixFloat(&e->frozen, -TIMER_MAX, TIMER_MAX);
    FixBool(&e->moving);
    FixFloat(&e->thinkTimer, -TIMER_MAX, TIMER_MAX);
    FixVec(&e->wander, -1, 1);
    FixBool(&e->provoked);
    FixFloat(&e->dashTimer, -TIMER_MAX, TIMER_MAX);
    FixVec(&e->dashDir, -1, 1);
    FixFloat(&e->phase, -TIMER_MAX, TIMER_MAX);
    FixFloat(&e->life, -TIMER_MAX, TIMER_MAX);
    FixBool(&e->fuzzy);
    FixFloat(&e->fuzzSpin, -TIMER_MAX, TIMER_MAX);
    if (e->partner < 0 || e->partner >= MAX_ENEMIES) e->partner = -1;
    FixInt(&e->spin, -1, 1);
    FixBool(&e->pairBonus);
}

static void FixShot(Shot *s)
{
    FixBool(&s->alive);
    FixBool(&s->back);
    FixVec(&s->pos, -OUTSIDE, WORLD_SIZE + OUTSIDE);
    FixVec(&s->vel, -5000, 5000);
    FixFloat(&s->life, -TIMER_MAX, TIMER_MAX);
    FixInt(&s->power, 0, 1000);
    s->owner = FixKind(s->owner, MAX_PLAYERS);
    s->kind = FixKind(s->kind, SLIME_COUNT);
    if (s->carry < 0 || s->carry >= PARTICLE_COUNT) s->carry = -1;
    FixBool(&s->carryPair);
}

static void FixHeader(SnapHeader *h)
{
    FixFloat(&h->time, 0, 1e9f);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        SimPlayer *p = &h->players[i];
        FixBool(&p->active);
        p->character = FixKind(p->character, CHARACTER_COUNT);
        FixFloat(&p->regenTimer, 0, TIMER_MAX);
        FixEntity(&p->e, EN_PLAYER);
    }
    h->lab.project = FixKind(h->lab.project, PROJECT_COUNT);
    FixCounts(h->lab.parts, PARTICLE_COUNT);
    FixCounts(h->lab.atoms, ELEMENT_COUNT);
    for (int k = 0; k < NEED_COUNT; k++) FixFloat(&h->need[k], 0, 1);
    FixCounts(h->supply, SUPPLY_COUNT);
    FixCounts(h->made, MOLECULE_COUNT);
    FixCounts(h->used, MOLECULE_COUNT);
    for (int m = 0; m < MOLECULE_COUNT; m++) FixInt(&h->brought[m], 0, MAX_BRING * COUNT_MAX);
    FixCounts(h->ready, BLOCK_KINDS);
    FixInt(&h->zapped, 0, COUNT_MAX);
    FixInt(&h->beaconsLit, 0, MAX_SHRINES);
    FixVec(&h->spawn, 0, WORLD_SIZE - 1);
}

/* Tidy an event. False if it makes no sense: then it is left out. */
static bool FixEvent(SimEvent *ev)
{
    #define IS(v, count) ((v) >= 0 && (v) < (count))
    FixVec(&ev->pos, -OUTSIDE, WORLD_SIZE + OUTSIDE);
    if (ev->player < -1 || ev->player >= MAX_PLAYERS) return false;
    switch (ev->type) {
    case EV_SHOT: case EV_REFILL:                           return IS(ev->a, SLIME_COUNT);
    case EV_SPLAT:                                          return IS(ev->b, SLIME_COUNT);
    case EV_GRAB:                                           return IS(ev->a, PARTICLE_COUNT) && IS(ev->c, SLIME_COUNT);
    case EV_REPEL:                                          return IS(ev->a, PARTICLE_COUNT) && IS(ev->b, SLIME_COUNT);
    case EV_BUILD: case EV_UNBUILD: case EV_CYCLE:          return IS(ev->a, BLOCK_KINDS);
    case EV_CANT_BUILD:                                     return IS(ev->b, BLOCK_KINDS);
    case EV_ZAP:   /* b = the part it gave; only a few kinds may give none (-1) */
        if (!IS(ev->a, PARTICLE_COUNT) || ev->b < -1 || ev->b >= PARTICLE_COUNT) return false;
        return ev->b >= 0 || !(IsNeutrino((ParticleType)ev->a) || ev->a == P_Z);
    case EV_DECAY:                                          return IS(ev->a, PARTICLE_COUNT) && IS(ev->b, PARTICLE_COUNT);
    case EV_PAIR: case EV_SETTLE:                           return IS(ev->a, PARTICLE_COUNT);
    case EV_CHOOSE:                                         return IS(ev->a, PROJECT_COUNT);
    case EV_SUPPLY: case EV_NO_SUPPLY:                      return IS(ev->a, SUPPLY_COUNT);
    case EV_HUNGER:                                         return IS(ev->a, NEED_COUNT);
    case EV_ATOM:                                           return IS(ev->a, ELEMENT_COUNT);
    case EV_MOLECULE:                                       return IS(ev->a, MOLECULE_COUNT);
    case EV_OBSERVE: case EV_NO_OBSERVE: case EV_EYE: case EV_EMPTY:
    case EV_BEACON: case EV_BUMPED_OUT: case EV_MEASURE:    return true;
    }
    return false;   /* not a kind of event we know */
    #undef IS
}

static void FixInput(PlayerInput *in)
{
    FixVec(&in->move, -1, 1);
    FixVec(&in->aim, -1e6f, 1e6f);
    FixBool(&in->shoot);
    FixBool(&in->respawn);
    FixBool(&in->observe);
    FixBool(&in->build);
    FixBool(&in->cycle);
    if (in->pick >= PICK_COUNT) in->pick = 0;
}

/* ================= host ================= */

static struct {
    bool on;
    int listenFd;
    unsigned seed;
    unsigned char codeKey[SEAL_KEY];
    Conn conns[MAX_PLAYERS];
    SimEvent queued[MAX_QUEUED];
    int queuedCount;
    float sendTimer;
} host = { .listenFd = -1 };

bool NetHostStart(int port, unsigned worldSeed, const char *code, char *err, int errLen)
{
    NetHostStop();
    char tidy[CODE_TEXT];
    if (!CodeTidy(code, tidy)) { snprintf(err, (size_t)errLen, "Could not make a join code."); return false; }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { snprintf(err, (size_t)errLen, "Could not open a network socket."); return false; }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((unsigned short)port), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, 4) < 0) {
        snprintf(err, (size_t)errLen, "Port %d is busy. Is another game already hosting?", port);
        close(fd);
        return false;
    }
    SetNonBlocking(fd);
    host.on = true;
    host.listenFd = fd;
    host.seed = worldSeed;
    SealCodeKey(tidy, host.codeKey);
    host.queuedCount = 0;
    host.sendTimer = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) host.conns[i] = (Conn){ .fd = -1, .player = -1 };
    return true;
}

void NetHostStop(void)
{
    if (!host.on) return;
    for (int i = 0; i < MAX_PLAYERS; i++) if (host.conns[i].used) ConnClose(&host.conns[i]);
    close(host.listenFd);
    host.listenFd = -1;
    host.on = false;
    SealForget(host.codeKey, sizeof host.codeKey);
}

int NetHostClientCount(void)
{
    int n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) n += host.conns[i].used && host.conns[i].welcomed;
    return n;
}

static void HostDrop(Sim *s, Conn *c)
{
    if (c->player >= 0) SimRemovePlayer(s, c->player);
    ConnClose(c);
}

static void HostReject(Conn *c, unsigned char why)
{
    ConnQueue(c, MSG_REJECT, &why, 1);
    c->rejected = true;
}

static void HostHandle(Sim *s, Conn *c, int type, const unsigned char *data, int len)
{
    if (c->rejected) return;   /* on its way out */
    if (type == MSG_HELLO && !c->sealed && len == (int)sizeof(OldHello)) {
        /* a game from before join codes: tell it in the way it understands */
        const char *why = "Your game is a different version from the host's. Use the same version on both computers.";
        ConnQueue(c, MSG_REJECT, why, (int)strlen(why) + 1);
        c->rejected = true;
    } else if (type == MSG_HELLO && !c->sealed && len == (int)sizeof(Hello)) {
        Hello h;
        memcpy(&h, data, sizeof h);
        if (h.magic != NET_MAGIC || h.version != NET_VERSION) { HostReject(c, NO_VERSION); return; }
        if (!GreetingCheck(host.codeKey, false, NULL, NET_VERSION, &h.greeting)) { HostReject(c, NO_CODE); return; }
        Handshake hs;
        Greeting mine;
        if (!HandshakeStart(&hs, host.codeKey)) { HostReject(c, NO_CODE); return; }
        GreetingMake(&hs, true, &h.greeting, NET_VERSION, &mine);
        ConnQueue(c, MSG_GREET, &mine, sizeof mine);
        if (!HandshakeFinish(&hs, true, &h.greeting, &mine, &c->sending, &c->receiving)) { HostReject(c, NO_CODE); return; }
        c->sealed = true;
    } else if (type == MSG_JOIN && c->sealed && !c->welcomed && len == (int)sizeof(Join)) {
        /* sealed with the new keys, so it really is someone who knows the code, here and now
           (a copy of an old HELLO gets no further than the greeting) */
        Join j;
        memcpy(&j, data, sizeof j);
        int id = SimAddPlayer(s, FixKind(j.character, CHARACTER_COUNT));
        if (id < 0) { HostReject(c, NO_ROOM); return; }
        c->player = id;
        c->welcomed = true;
        c->heard = Now();
        Welcome w = { host.seed, id };
        ConnQueue(c, MSG_WELCOME, &w, sizeof w);
    } else if (type == MSG_INPUT && c->welcomed && len == (int)sizeof(InputMsg)) {
        InputMsg m;
        memcpy(&m, data, sizeof m);
        FixInput(&m.in);
        c->heard = Now();
        if (Vector2Length(m.in.move) > 1) m.in.move = Vector2Normalize(m.in.move);
        if (m.in.respawn) c->respawn = true;
        if (m.in.observe) c->observe = true;
        if (m.in.build) c->build = true;
        if (m.in.cycle) c->cycle = true;
        if (m.in.pick) c->pick = m.in.pick;
        if (c->queued == INPUT_QUEUE) {   /* host running slower than the client: drop the oldest */
            memmove(c->queue, c->queue + 1, sizeof c->queue[0] * (INPUT_QUEUE - 1));
            c->queued--;
        }
        c->queue[c->queued++] = m;
    }
}

void NetHostPoll(Sim *s)
{
    if (!host.on) return;
    double now = Now();
    for (;;) {   /* new arrivals */
        int fd = accept(host.listenFd, NULL, NULL);
        if (fd < 0) break;
        Conn *slot = NULL;
        for (int i = 0; i < MAX_PLAYERS && !slot; i++) if (!host.conns[i].used) slot = &host.conns[i];
        if (!slot) { close(fd); continue; }
        SetNonBlocking(fd);
        *slot = (Conn){ .fd = fd, .used = true, .player = -1, .heard = now };
    }
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Conn *c = &host.conns[i];
        if (!c->used) continue;
        if (!ConnRead(c)) { HostDrop(s, c); continue; }
        const unsigned char *data;
        int len, type;
        while ((type = ConnNext(c, &data, &len)) > 0) {
            HostHandle(s, c, type, data, len);
            ConnConsume(c);
        }
        if (type < 0 || !ConnFlush(c)) { HostDrop(s, c); continue; }
        if (c->rejected && c->outLen == 0) { HostDrop(s, c); continue; }
        if (now - c->heard > (c->welcomed ? SILENCE_MAX : HELLO_WAIT)) HostDrop(s, c);
    }
}

void NetHostInputs(PlayerInput inputs[MAX_PLAYERS])
{
    if (!host.on) return;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Conn *c = &host.conns[i];
        if (!c->used || !c->welcomed) continue;
        /* one input per step, the same steps the client predicted with; if none
           arrived this frame, keep doing the last one */
        if (c->queued > 0) {
            c->input = c->queue[0].in;
            c->appliedSeq = c->queue[0].seq;
            memmove(c->queue, c->queue + 1, sizeof c->queue[0] * (size_t)(c->queued - 1));
            c->queued--;
        }
        inputs[c->player] = c->input;
        inputs[c->player].respawn = c->respawn;
        c->respawn = false;
        inputs[c->player].observe = c->observe;
        inputs[c->player].build = c->build;
        inputs[c->player].cycle = c->cycle;
        inputs[c->player].pick = c->pick;
        c->observe = c->build = c->cycle = false;
        c->pick = 0;
    }
}

void NetHostQueueEvents(const Sim *s)
{
    if (!host.on) return;
    for (int i = 0; i < s->eventCount && host.queuedCount < MAX_QUEUED; i++)
        host.queued[host.queuedCount++] = s->events[i];
}

void NetHostSend(const Sim *s, float dt)
{
    if (!host.on) return;
    host.sendTimer -= dt;
    if (host.sendTimer > 0) return;
    host.sendTimer += SNAP_INTERVAL;
    if (host.sendTimer < 0) host.sendTimer = 0;

    static unsigned char buf[MAX_MSG];
    Writer w = { buf, 0, sizeof buf };
    SnapHeader h;
    memset(&h, 0, sizeof h);   /* the gaps between fields are sent too: no leftover memory in them */
    h.time = s->time;
    h.lab = s->lab;
    h.zapped = s->zapped;
    h.beaconsLit = s->beaconsLit;
    h.spawn = s->spawn;
    memcpy(h.players, s->players, sizeof h.players);
    memcpy(h.need, s->need, sizeof h.need);
    memcpy(h.supply, s->supply, sizeof h.supply);
    memcpy(h.made, s->made, sizeof h.made);
    memcpy(h.used, s->used, sizeof h.used);
    memcpy(h.brought, s->brought, sizeof h.brought);
    memcpy(h.ready, s->ready, sizeof h.ready);
    for (int i = 0; i < s->world->shrineCount; i++) if (s->world->shrines[i].found) h.shrinesFound |= 1u << i;
    for (int i = 0; i < s->world->eyeCount; i++) if (s->world->eyes[i].regrow > 0) h.eyesGone |= 1u << i;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (host.conns[i].used && host.conns[i].welcomed) h.ack[host.conns[i].player] = host.conns[i].appliedSeq;
    Put(&w, &h, sizeof h);

    unsigned char n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) n += s->enemies[i].alive;
    Put(&w, &n, 1);
    for (unsigned char i = 0; i < MAX_ENEMIES; i++) {
        if (!s->enemies[i].alive) continue;
        Put(&w, &i, 1);
        Put(&w, &s->enemies[i], sizeof(Entity));
    }
    n = 0;
    for (int i = 0; i < MAX_SHOTS; i++) n += s->shots[i].alive;
    Put(&w, &n, 1);
    for (unsigned char i = 0; i < MAX_SHOTS; i++) {
        if (!s->shots[i].alive) continue;
        Put(&w, &i, 1);
        Put(&w, &s->shots[i], sizeof(Shot));
    }
    n = (unsigned char)host.queuedCount;
    Put(&w, &n, 1);
    Put(&w, host.queued, host.queuedCount * (int)sizeof(SimEvent));
    host.queuedCount = 0;

    unsigned short nb = (unsigned short)s->world->blockCount;   /* built blocks: a few bytes each */
    Put(&w, &nb, 2);
    Put(&w, s->world->blocks, nb * (int)sizeof(Block));

    for (int i = 0; i < MAX_PLAYERS; i++) {
        Conn *c = &host.conns[i];
        if (!c->used || !c->welcomed || c->outLen > BACKLOG_SKIP) continue;
        ConnQueue(c, MSG_SNAPSHOT, buf, w.len);
        ConnFlush(c);   /* a broken connection is noticed by the next poll */
    }
}

int NetLocalAddresses(char out[][48], int max)
{
    struct ifaddrs *list, *a;
    int n = 0;
    if (getifaddrs(&list) < 0) return 0;
    for (a = list; a && n < max; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
        struct in_addr ip = ((struct sockaddr_in *)a->ifa_addr)->sin_addr;
        if ((ntohl(ip.s_addr) >> 24) == 127) continue;   /* skip "this computer only" */
        inet_ntop(AF_INET, &ip, out[n], 48);
        n++;
    }
    freeifaddrs(list);
    return n;
}

/* ================= client ================= */

#define HIST 256              /* about 4 seconds of inputs at 60 frames a second */
#define SNAP_FIX_DIST 120.0f  /* further off than this: jump instead of sliding */

static struct {
    bool on, connecting, welcomed;
    Conn conn;
    double connectStarted;
    unsigned char codeKey[SEAL_KEY];
    Handshake shake;
    Greeting greeting;       /* what we sent */
    int character;
    unsigned seed;
    int player;
    /* interpolation: draw positions slide from `from` to `to` over one snapshot */
    Vector2 fromP[MAX_PLAYERS], toP[MAX_PLAYERS];
    Vector2 fromE[MAX_ENEMIES], toE[MAX_ENEMIES];
    Vector2 fromS[MAX_SHOTS], toS[MAX_SHOTS];
    float blend;
    /* prediction: our own player moves the moment we press a key. Inputs the host
       hasn't used yet are kept and replayed on top of every snapshot. */
    struct { unsigned seq; PlayerInput in; float dt; } hist[HIST];
    unsigned nextSeq;
    Entity pred;          /* where we think we are */
    bool predValid;
    Vector2 smooth;       /* leftover correction, faded out so fixes don't jump */
} cl = { .conn = { .fd = -1 } };

bool NetClientConnect(const char *address, const char *code, int character, char *err, int errLen)
{
    NetClientStop();
    char hostName[128];
    int port = NET_PORT;
    snprintf(hostName, sizeof hostName, "%s", address);
    char *colon = strrchr(hostName, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); }
    if (!hostName[0] || port <= 0 || port > 65535) {
        snprintf(err, (size_t)errLen, "Type the host's address, like 192.168.1.20");
        return false;
    }
    char tidy[CODE_TEXT];
    if (!CodeTidy(code, tidy)) {
        snprintf(err, (size_t)errLen, "The join code has %d letters, like BCDF-GHJK-LMNP-QRST.", CODE_LEN);
        return false;
    }

    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res;
    char portText[16];
    snprintf(portText, sizeof portText, "%d", port);
    if (getaddrinfo(hostName, portText, &hints, &res) != 0) {
        snprintf(err, (size_t)errLen, "Couldn't find a computer called \"%s\".", hostName);
        return false;
    }
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); snprintf(err, (size_t)errLen, "Could not open a network socket."); return false; }
    SetNonBlocking(fd);
    int r = connect(fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (r < 0 && errno != EINPROGRESS) {
        close(fd);
        snprintf(err, (size_t)errLen, "Couldn't reach %s.", address);
        return false;
    }
    SealCodeKey(tidy, cl.codeKey);
    cl.on = true;
    cl.connecting = true;
    cl.welcomed = false;
    cl.conn = (Conn){ .fd = fd, .used = true, .player = -1 };
    cl.connectStarted = Now();
    cl.character = character;
    cl.nextSeq = 1;
    cl.predValid = false;
    cl.smooth = (Vector2){ 0 };
    return true;
}

void NetClientStop(void)
{
    if (!cl.on) return;
    ConnClose(&cl.conn);
    SealForget(cl.codeKey, sizeof cl.codeKey);
    SealForget(&cl.shake, sizeof cl.shake);
    cl.on = cl.connecting = cl.welcomed = false;
}

bool     NetClientConnected(void) { return cl.on && cl.welcomed; }
unsigned NetClientSeed(void)      { return cl.seed; }
int      NetClientPlayer(void)    { return cl.player; }

void NetClientSendInput(Sim *s, const PlayerInput *in, float dt)
{
    if (!cl.welcomed) return;
    InputMsg m = { cl.nextSeq++, *in };
    ConnQueue(&cl.conn, MSG_INPUT, &m, sizeof m);
    ConnFlush(&cl.conn);
    cl.hist[m.seq % HIST].seq = m.seq;
    cl.hist[m.seq % HIST].in = *in;
    cl.hist[m.seq % HIST].dt = dt;
    if (cl.predValid) SimPredictMove(s->world, &cl.pred, in, dt);
}

/* Start from where the host says we are, then redo every input it hasn't used yet. */
static void Repredict(Sim *s, unsigned ack)
{
    int me = cl.player;
    if (me < 0 || me >= MAX_PLAYERS) return;
    const Entity *auth = &s->players[me].e;
    Vector2 shown = Vector2Add(cl.pred.pos, cl.smooth);
    bool hadPrediction = cl.predValid && cl.pred.alive;

    cl.pred = *auth;
    cl.predValid = true;
    unsigned first = ack + 1;
    if ((int)(cl.nextSeq - first) > HIST) first = cl.nextSeq - HIST;
    for (unsigned q = first; (int)(cl.nextSeq - q) > 0; q++)
        if (cl.hist[q % HIST].seq == q) SimPredictMove(s->world, &cl.pred, &cl.hist[q % HIST].in, cl.hist[q % HIST].dt);

    cl.smooth = Vector2Subtract(shown, cl.pred.pos);
    if (!hadPrediction || !auth->alive || Vector2Length(cl.smooth) > SNAP_FIX_DIST) cl.smooth = (Vector2){ 0 };
}

static void ApplySnapshot(Sim *s, const unsigned char *data, int len)
{
    Reader r = { data, len, 0, false };
    SnapHeader h;
    Get(&r, &h, sizeof h);
    if (r.bad) return;
    FixHeader(&h);

    /* where things are drawn right now becomes the start of the slide */
    for (int i = 0; i < MAX_PLAYERS; i++) cl.fromP[i] = s->players[i].e.pos;
    for (int i = 0; i < MAX_ENEMIES; i++) cl.fromE[i] = s->enemies[i].pos;
    for (int i = 0; i < MAX_SHOTS; i++)   cl.fromS[i] = s->shots[i].pos;

    s->time = h.time;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        bool wasHere = s->players[i].active && s->players[i].e.alive;
        s->players[i] = h.players[i];
        cl.toP[i] = s->players[i].e.pos;
        if (!wasHere || Vector2Distance(cl.fromP[i], cl.toP[i]) > 200) cl.fromP[i] = cl.toP[i];   /* just arrived: no slide */
    }
    s->lab = h.lab;
    memcpy(s->need, h.need, sizeof s->need);
    memcpy(s->supply, h.supply, sizeof s->supply);
    memcpy(s->made, h.made, sizeof s->made);
    memcpy(s->used, h.used, sizeof s->used);
    memcpy(s->brought, h.brought, sizeof s->brought);
    memcpy(s->ready, h.ready, sizeof s->ready);
    s->zapped = h.zapped;
    s->beaconsLit = h.beaconsLit;
    s->spawn = h.spawn;
    for (int i = 0; i < s->world->shrineCount; i++) s->world->shrines[i].found = (h.shrinesFound >> i) & 1;
    for (int i = 0; i < s->world->eyeCount; i++) s->world->eyes[i].regrow = (h.eyesGone >> i) & 1 ? 1.0f : 0.0f;

    Entity oldE[MAX_ENEMIES];
    memcpy(oldE, s->enemies, sizeof oldE);
    for (int i = 0; i < MAX_ENEMIES; i++) s->enemies[i].alive = false;
    unsigned char n = 0, idx;
    Get(&r, &n, 1);
    for (int k = 0; k < n && !r.bad; k++) {
        Get(&r, &idx, 1);
        Entity e;
        Get(&r, &e, sizeof e);
        if (r.bad || idx >= MAX_ENEMIES) { r.bad = true; break; }
        FixEntity(&e, EN_ENEMY);
        s->enemies[idx] = e;
        cl.toE[idx] = e.pos;
        bool same = oldE[idx].alive && oldE[idx].type == e.type && Vector2Distance(cl.fromE[idx], e.pos) < 200;
        if (!same) cl.fromE[idx] = e.pos;
    }

    Shot oldS[MAX_SHOTS];
    memcpy(oldS, s->shots, sizeof oldS);
    for (int i = 0; i < MAX_SHOTS; i++) s->shots[i].alive = false;
    Get(&r, &n, 1);
    for (int k = 0; k < n && !r.bad; k++) {
        Get(&r, &idx, 1);
        Shot sh;
        Get(&r, &sh, sizeof sh);
        if (r.bad || idx >= MAX_SHOTS) { r.bad = true; break; }
        FixShot(&sh);
        s->shots[idx] = sh;
        cl.toS[idx] = sh.pos;
        if (!oldS[idx].alive || Vector2Distance(cl.fromS[idx], sh.pos) > 60) cl.fromS[idx] = sh.pos;
    }

    Repredict(s, h.ack[cl.player >= 0 && cl.player < MAX_PLAYERS ? cl.player : 0]);

    Get(&r, &n, 1);
    for (int k = 0; k < n && !r.bad; k++) {
        SimEvent ev;
        Get(&r, &ev, sizeof ev);
        if (!r.bad && s->eventCount < MAX_EVENTS && FixEvent(&ev)) s->events[s->eventCount++] = ev;
    }

    unsigned short nb = 0;   /* built blocks: replace ours with the host's */
    Get(&r, &nb, 2);
    if (!r.bad && nb <= MAX_BLOCKS) {
        static Block got[MAX_BLOCKS];
        Get(&r, got, nb * (int)sizeof(Block));
        if (!r.bad) {
            World *w = s->world;
            for (int i = 0; i < w->blockCount; i++) w->blockAt[w->blocks[i].ty][w->blocks[i].tx] = 0;
            w->blockCount = 0;
            for (int i = 0; i < nb; i++)
                if (got[i].kind < BLOCK_KINDS) WorldAddBlock(w, got[i].tx, got[i].ty, got[i].kind);
        }
    }
    cl.blend = 0;
    NetClientInterpolate(s, 0);
}

void NetClientInterpolate(Sim *s, float dt)
{
    if (!cl.welcomed) return;
    cl.blend = fminf(cl.blend + dt / SNAP_INTERVAL, 1.0f);
    for (int i = 0; i < MAX_PLAYERS; i++) if (s->players[i].active) s->players[i].e.pos = Vector2Lerp(cl.fromP[i], cl.toP[i], cl.blend);
    int me = cl.player;
    if (cl.predValid && me >= 0 && me < MAX_PLAYERS && s->players[me].e.alive) {
        cl.smooth = Vector2Scale(cl.smooth, expf(-12.0f * dt));   /* fade a correction out over ~0.2s */
        Entity *p = &s->players[me].e;
        p->pos = Vector2Add(cl.pred.pos, cl.smooth);
        p->facing = cl.pred.facing;
        p->moving = cl.pred.moving;
    }
    for (int i = 0; i < MAX_ENEMIES; i++) if (s->enemies[i].alive)   s->enemies[i].pos   = Vector2Lerp(cl.fromE[i], cl.toE[i], cl.blend);
    for (int i = 0; i < MAX_SHOTS; i++)   if (s->shots[i].alive)     s->shots[i].pos     = Vector2Lerp(cl.fromS[i], cl.toS[i], cl.blend);
}

static NetClientResult ClientFail(char *err, int errLen, const char *why)
{
    snprintf(err, (size_t)errLen, "%s", why);
    NetClientStop();
    return NETC_FAILED;
}

NetClientResult NetClientPoll(Sim *s, char *err, int errLen)
{
    if (!cl.on) return NETC_NOTHING;
    Conn *c = &cl.conn;

    if (cl.connecting) {
        struct pollfd p = { .fd = c->fd, .events = POLLOUT };
        if (poll(&p, 1, 0) <= 0) {
            if (Now() - cl.connectStarted > 6.0) {
                snprintf(err, (size_t)errLen, "Nobody answered. Is the host's game open and hosting?");
                NetClientStop();
                return NETC_FAILED;
            }
            return NETC_NOTHING;
        }
        int e = 0;
        socklen_t el = sizeof e;
        getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &e, &el);
        if (e != 0) {
            snprintf(err, (size_t)errLen, e == ECONNREFUSED ? "That computer isn't hosting a game right now."
                                                            : "Couldn't reach the host (%s).", strerror(e));
            NetClientStop();
            return NETC_FAILED;
        }
        cl.connecting = false;
        cl.connectStarted = Now();
        if (!HandshakeStart(&cl.shake, cl.codeKey)) return ClientFail(err, errLen, "This computer couldn't make a safe key.");
        GreetingMake(&cl.shake, false, NULL, NET_VERSION, &cl.greeting);
        Hello h = { NET_MAGIC, NET_VERSION, cl.greeting };
        ConnQueue(c, MSG_HELLO, &h, sizeof h);
    }

    bool alive = ConnRead(c) && ConnFlush(c);
    const unsigned char *data;
    int len, type;
    while ((type = ConnNext(c, &data, &len)) > 0) {
        if (type == MSG_REJECT && !cl.welcomed) {
            int why = len == 1 ? data[0] : NO_VERSION;   /* our own words, never text from the other computer */
            return ClientFail(err, errLen, why == NO_CODE ? "That join code isn't right. Check it with the host and try again."
                                         : why == NO_ROOM ? "That game is full (4 players)."
                                         : "Your game is a different version from the host's. Use the same version on both computers.");
        }
        if (type == MSG_GREET && !c->sealed && len == (int)sizeof(Greeting)) {
            Greeting g;
            memcpy(&g, data, sizeof g);
            ConnConsume(c);
            if (!GreetingCheck(cl.codeKey, true, &cl.greeting, NET_VERSION, &g) ||   /* does the host know the code too? */
                !HandshakeFinish(&cl.shake, false, &cl.greeting, &g, &c->sending, &c->receiving))
                return ClientFail(err, errLen, "That computer doesn't know the join code, so it isn't your friend's game.");
            c->sealed = true;
            Join j = { cl.character };
            ConnQueue(c, MSG_JOIN, &j, sizeof j);
            ConnFlush(c);
            continue;
        }
        if (type == MSG_WELCOME && c->sealed && !cl.welcomed && len == (int)sizeof(Welcome)) {
            Welcome w;
            memcpy(&w, data, sizeof w);
            ConnConsume(c);
            if (w.player < 0 || w.player >= MAX_PLAYERS)
                return ClientFail(err, errLen, "That computer's answer made no sense. Is it really hosting Dewfog?");
            cl.welcomed = true;
            cl.seed = w.seed;
            cl.player = w.player;
            return NETC_WELCOME;   /* the caller builds the world before any snapshot is applied */
        }
        if (type == MSG_SNAPSHOT && cl.welcomed) {
            ApplySnapshot(s, data, len);
            ConnConsume(c);
            return NETC_SNAPSHOT;
        }
        ConnConsume(c);   /* unknown: skip */
    }
    if (type < 0 || !alive) {
        bool wasIn = cl.welcomed;
        snprintf(err, (size_t)errLen, wasIn ? (type < 0 ? "The connection was disturbed." : "The host left the game.") : "The host closed the connection.");
        NetClientStop();
        return wasIn ? NETC_LOST : NETC_FAILED;
    }
    if (!cl.welcomed && Now() - cl.connectStarted > ANSWER_WAIT)
        return ClientFail(err, errLen, "The host didn't answer. It may have an older version of the game.");
    return NETC_NOTHING;
}
