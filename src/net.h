#ifndef NET_H
#define NET_H

/* Online play over TCP, with no separate server: one player's game hosts.
 *
 * The host runs the real simulation. Each other computer ("client") sends its
 * player's input every frame; the host sends back snapshots of the game ~30
 * times a second, plus every event that happened since the last one. The
 * client copies the snapshot into its own Sim and draws it, so the drawing
 * code doesn't care where the game is running.
 *
 * Offline games never touch this module. */

#include "sim.h"
#include <stdbool.h>

#define NET_PORT 7777

/* What the host is showing, so clients can follow along. */
typedef enum { NET_VIEW_CHOOSING, NET_VIEW_PLAYING } NetViewScreen;
typedef struct {
    int screen;          /* NetViewScreen */
    int moleculeChoice;  /* highlighted card while choosing */
    int dedicated;       /* 1 = a dedicated server (src/server.c) picks, not a player */
} NetView;

/* ---------- host ---------- */

bool NetHostStart(int port, unsigned worldSeed, char *err, int errLen);
void NetHostStop(void);
/* Accept new players, read their input, notice who left. Adds/removes sim players. */
void NetHostPoll(Sim *s);
/* Fill in the remote players' slots of `inputs`. */
void NetHostInputs(PlayerInput inputs[MAX_PLAYERS]);
/* Call after every SimStep so no event is missed. */
void NetHostQueueEvents(const Sim *s);
/* Send a snapshot to everyone if it's time (about 30 per second). */
void NetHostSend(const Sim *s, const NetView *view, float dt);
int  NetHostClientCount(void);
/* This computer's network addresses, for friends to type in. Returns how many. */
int  NetLocalAddresses(char out[][48], int max);

/* ---------- client ---------- */

typedef enum {
    NETC_NOTHING,     /* nothing new */
    NETC_WELCOME,     /* joined: build the world from `seed`, then keep polling */
    NETC_SNAPSHOT,    /* the sim was updated */
    NETC_FAILED,      /* could not join; reason in the error text */
    NETC_LOST,        /* the host went away */
} NetClientResult;

/* Start connecting to "address" or "address:port". */
bool NetClientConnect(const char *address, int character, char *err, int errLen);
void NetClientStop(void);
bool NetClientConnected(void);   /* welcomed by the host */
/* Read what the host sent. Copies snapshots into `s` and appends events to s->events
   (reset s->eventCount yourself each frame). Call repeatedly until NETC_NOTHING. */
NetClientResult NetClientPoll(Sim *s, char *err, int errLen);
unsigned NetClientSeed(void);
int      NetClientPlayer(void);  /* my index in sim.players */
NetView  NetClientView(void);
/* Send this frame's input and move our own player straight away (prediction).
   Snapshots later correct the guess smoothly if the host saw it differently. */
void     NetClientSendInput(Sim *s, const PlayerInput *in, float dt);
/* Smooth movement between snapshots: call once per frame before drawing. */
void     NetClientInterpolate(Sim *s, float dt);

#endif
