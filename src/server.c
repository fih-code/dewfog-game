/* Dewfog dedicated server: runs the game with no window, sound or player of its own,
 * so it can live on a computer nobody sits at (for example a rented cloud server).
 * Friends join it from the game's Online -> Join screen, exactly like joining a
 * friend who is hosting.
 *
 * With no host player to choose, the server picks the next molecule itself: the
 * first one the team hasn't made yet, shown on everyone's screen for a few
 * seconds before building starts. While nobody is connected the game is paused.
 *
 * The whole game is recorded and saved to the exports folder after every atom and
 * molecule, as a .dewfog file for dewfog.com (see replay.h).
 *
 * Usage: dewfog-server [--port N] [--seed N] [--exports DIR]
 * Built with `make server`. It must come from the same source as everyone's game. */

#include "net.h"
#include "sim.h"
#include "chemistry.h"
#include "replay.h"

#include <signal.h>
#include <sys/stat.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TICK          (1.0 / 60.0)   /* the game runs at 60 steps a second, like the client */
#define SHOW_CHOICE   4.0f           /* seconds the next molecule is shown before building */
#define CELEBRATE     8.0f           /* seconds to enjoy a finished molecule */

static volatile sig_atomic_t quit;
static void OnSignal(int sig) { (void)sig; quit = 1; }

static double Now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void SleepUntil(double when)
{
    double left = when - Now();
    if (left <= 0) return;
    struct timespec t = { (time_t)left, (long)((left - (time_t)left) * 1e9) };
    nanosleep(&t, NULL);
}

static void Log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void Log(const char *fmt, ...)
{
    char when[32];
    time_t now = time(NULL);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
    printf("[%s] ", when);
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

/* The first molecule not made yet; once all are made, just go round again. */
static int NextMolecule(const Sim *s, int last)
{
    for (int k = 1; k <= MOLECULE_COUNT; k++) {
        int m = (last + k) % MOLECULE_COUNT;
        if (s->made[m] == 0) return m;
    }
    return (last + 1) % MOLECULE_COUNT;
}

static World world;
static Sim sim;

int main(int argc, char **argv)
{
    int port = NET_PORT;
    unsigned seed = (unsigned)time(NULL);
    const char *exportDir = "exports";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (unsigned)strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--exports") && i + 1 < argc) exportDir = argv[++i];
        else { fprintf(stderr, "usage: %s [--port N] [--seed N] [--exports DIR]\n", argv[0]); return 2; }
    }

    signal(SIGINT, OnSignal);
    signal(SIGTERM, OnSignal);
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);

    srand(seed);
    WorldGenerate(&world, seed);
    SimInit(&sim, &world);
    static Replay rec;
    ReplayBegin(&rec, seed);
    sim.rec = &rec;
    char exportPath[600];
    {
        char when[32];
        time_t t = (time_t)rec.created;
        strftime(when, sizeof when, "%Y%m%d-%H%M%S", localtime(&t));
        snprintf(exportPath, sizeof exportPath, "%s/dewfog-server-%s.dewfog", exportDir, when);
    }

    char err[200];
    if (!NetHostStart(port, seed, err, sizeof err)) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    Log("Dewfog server running on port %d (world %u). Press Ctrl+C to stop.", port, seed);
    Log("Games are saved to %s", exportPath);

    NetView view = { NET_VIEW_CHOOSING, NextMolecule(&sim, MOLECULE_COUNT - 1), 1 };
    float timer = 0;
    int players = 0;
    double next = Now();

    while (!quit) {
        const float dt = (float)TICK;
        NetHostPoll(&sim);

        int now = NetHostClientCount();
        if (now != players) {
            Log("%d player%s connected", now, now == 1 ? "" : "s");
            players = now;
        }

        if (players > 0) {
            if (view.screen == NET_VIEW_CHOOSING) {
                timer += dt;
                if (timer >= SHOW_CHOICE) {
                    SimStartMolecule(&sim, view.moleculeChoice);
                    view.screen = NET_VIEW_PLAYING;
                    timer = 0;
                    Log("Building %s", MOLECULES[view.moleculeChoice].name);
                }
            } else {
                PlayerInput inputs[MAX_PLAYERS] = { 0 };
                NetHostInputs(inputs);
                SimStep(&sim, inputs, dt);
                NetHostQueueEvents(&sim);
                bool made = false;
                for (int e = 0; e < sim.eventCount; e++)
                    made |= sim.events[e].type == EV_ATOM || sim.events[e].type == EV_MOLECULE;
                if (made) {   /* save after every atom and molecule */
                    mkdir(exportDir, 0755);
                    if (!ReplaySave(&rec, &sim, exportPath)) Log("Could not save %s", exportPath);
                }
                if (sim.lab.done) {
                    if (timer == 0) Log("Made %s! Collection %d/%d", MOLECULES[sim.lab.molecule].name,
                                        SimCollectionCount(&sim), MOLECULE_COUNT);
                    timer += dt;
                    if (timer >= CELEBRATE) {
                        view.screen = NET_VIEW_CHOOSING;
                        view.moleculeChoice = NextMolecule(&sim, sim.lab.molecule);
                        timer = 0;
                    }
                }
            }
        }
        NetHostSend(&sim, &view, dt);

        next += TICK;
        if (Now() - next > 0.25) next = Now();   /* fell far behind (paused?): don't race to catch up */
        SleepUntil(next);
    }

    Log("Stopping.");
    NetHostStop();
    return 0;
}
