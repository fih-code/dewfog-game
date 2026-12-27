/* Portraits of the particles and the players, as PNGs with a see-through
 * background, drawn by the very same code as the game: make art */
#include "characters.h"
#include "ghost.h"
#include "glow.h"
#include "spark.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define SIZE 512

static void Particle(void *arg)
{
    ParticleType type = *(ParticleType *)arg;
    bool tail = type == P_ELECTRON || type == P_MUON || type == P_TAU;
    Vector2 c = tail ? (Vector2){ 9, 0 } : type == P_TOP || type == P_STRANGE || type == P_CHARM ? (Vector2){ 0, 5 } : type == P_GLUON ? (Vector2){ 0, 4 } : (Vector2){ 0, 0 };
    float s = tail ? 11 : 15;
    SparkDraw(type, c, s, (Vector2){ 0.2f, 0.3f }, IsNeutrino(type) ? (Vector2){ -0.25f, 0.9f } : (Vector2){ -0.95f, 0.2f },
              1.0f, false, WHITE, 1.0f);
}

static void Player(void *arg)
{
    GhostDraw(*(int *)arg, (Vector2){ 5, -5 }, 15, (Vector2){ 0.2f, 0.3f }, (Vector2){ -0.75f, 0.65f }, 1.0f, WHITE, 1.0f);
}

static bool Save(const char *dir, const char *kind, const char *name, void (*draw)(void *), void *arg)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s-%s.png", dir, kind, name);
    for (char *p = path + strlen(dir); *p; p++) *p = *p == ' ' ? '-' : (char)tolower((unsigned char)*p);
    Image img = GlowImage(SIZE, SIZE, SIZE / 88.0f, draw, arg);
    bool ok = ExportImage(img, path);
    UnloadImage(img);
    printf("%s %s\n", ok ? "wrote" : "could not write", path);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: %s FOLDER\n", argv[0]); return 2; }
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(320, 200, "Dewfog portraits");
    if (!IsWindowReady()) return 1;
    bool ok = true;
    for (int i = 0; i < PARTICLE_COUNT; i++) {
        ParticleType type = (ParticleType)i;
        ok &= Save(argv[1], "particle", PARTICLES[i].name, Particle, &type);
    }
    for (int i = 0; i < CHARACTER_COUNT; i++) ok &= Save(argv[1], "soul", CHARACTERS[i].name, Player, &i);
    CloseWindow();
    return ok ? 0 : 1;
}
