/* Dewfog dedicated server: runs the game with no window, sound or player of its own,
 * so it can live on a computer nobody sits at (for example a rented cloud server).
 * Friends join it from the game's Online -> Join screen, exactly like joining a
 * friend who is hosting.
 *
 * The players choose what to build themselves, at any time. While nobody is connected
 * the game is paused.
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
            PlayerInput inputs[MAX_PLAYERS] = { 0 };
            NetHostInputs(inputs);
            SimStep(&sim, inputs, dt);
            NetHostQueueEvents(&sim);
            bool made = false;
            for (int e = 0; e < sim.eventCount; e++) {
                const SimEvent *ev = &sim.events[e];
                made |= ev->type == EV_ATOM || ev->type == EV_MOLECULE || ev->type == EV_SUPPLY;
                if (ev->type == EV_MOLECULE)
                    Log("Made %s! Collection %d/%d", MOLECULES[ev->a].name, ev->b, MOLECULE_COUNT);
            }
            if (made) {   /* save after every atom, molecule and supply */
                mkdir(exportDir, 0755);
                if (!ReplaySave(&rec, &sim, exportPath)) Log("Could not save %s", exportPath);
            }
        }
        NetHostSend(&sim, dt);

        next += TICK;
        if (Now() - next > 0.25) next = Now();   /* fell far behind (paused?): don't race to catch up */
        SleepUntil(next);
    }

    Log("Stopping.");
    NetHostStop();
    return 0;
}
