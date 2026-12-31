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
 * Players need its join code. It is made the first time the server runs and kept in
 * join-code.txt (or --code-file FILE), so it stays the same after a restart.
 *
 * Usage: dewfog-server [--port N] [--seed N] [--exports DIR] [--code-file FILE]
 * Built with `make server`. It must come from the same source as everyone's game. */

#include "net.h"
#include "sim.h"
#include "chemistry.h"
#include "replay.h"
#include "seal.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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

/* Read the join code from `path`, or make one and keep it there, readable only by us. */
static bool JoinCode(const char *path, char code[CODE_TEXT])
{
    char line[64] = "";
    FILE *f = fopen(path, "r");
    if (f) {
        bool ok = fgets(line, sizeof line, f) != NULL && CodeTidy(line, code);
        fclose(f);
        if (!ok) fprintf(stderr, "%s doesn't hold a join code (16 letters, like BCDF-GHJK-LMNP-QRST). Fix it, or delete it to get a new one.\n", path);
        return ok;
    }
    if (errno != ENOENT) { fprintf(stderr, "Could not read %s: %s\n", path, strerror(errno)); return false; }
    if (!CodeNew(code)) { fprintf(stderr, "This computer couldn't make a safe random code.\n"); return false; }
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    bool ok = fd >= 0 && dprintf(fd, "%s\n", code) > 0;
    if (fd >= 0) ok &= close(fd) == 0;
    if (!ok) fprintf(stderr, "Could not save the join code in %s: %s\n", path, strerror(errno));
    return ok;
}

static World world;
static Sim sim;

int main(int argc, char **argv)
{
    int port = NET_PORT;
    unsigned seed = (unsigned)time(NULL);
    const char *exportDir = "exports", *codeFile = "join-code.txt";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (unsigned)strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--exports") && i + 1 < argc) exportDir = argv[++i];
        else if (!strcmp(argv[i], "--code-file") && i + 1 < argc) codeFile = argv[++i];
        else { fprintf(stderr, "usage: %s [--port N] [--seed N] [--exports DIR] [--code-file FILE]\n", argv[0]); return 2; }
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

    char err[200], code[CODE_TEXT];
    if (!JoinCode(codeFile, code)) return 1;
    if (!NetHostStart(port, seed, code, err, sizeof err)) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    Log("Dewfog server running on port %d (world %u). Press Ctrl+C to stop.", port, seed);
    if (isatty(STDOUT_FILENO)) Log("Join code: %s   (kept in %s)", code, codeFile);
    else Log("The join code is in %s", codeFile);   /* not in a log file others may read */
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
