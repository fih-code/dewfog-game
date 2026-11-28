#include "sfx.h"
#include "raylib.h"
#include <math.h>
#include <stdlib.h>

#define RATE    44100
#define VOICES  4          /* overlapping copies so rapid fire never cuts itself off */

static Sound shot[SLIME_COUNT][VOICES];
static Sound refill, empty, observe, eye, pop;
static Sound blocks[3];
static Sound fanfare;
static int   nextVoice;
static bool  loaded;

static float Rnd(void) { return (float)rand() / (float)RAND_MAX; }

/* How one slime colour sounds when it is slung. */
typedef struct {
    float dur;
    float f0, rise, curve;      /* pitch: f0 + rise * k^curve over the sound (rise < 0 falls) */
    float wobRate, wobDepth;    /* gooey vibrato */
    float decay;                /* how fast the tone fades */
    float buzz;                 /* 0 = round tone, more = fizzy and electric */
    float squelch, muddy;       /* noise burst: loudness, and low-pass amount (small = muddier) */
} ShotVoice;

static const ShotVoice VOICE[SLIME_COUNT] = {
    [SLIME_GREEN]  = { 0.24f, 210, 620,  0.55f, 26, 0.09f, 13, 0.0f,  2.2f, 0.12f },  /* bloop-splort */
    [SLIME_PLUS]   = { 0.20f, 430, 950,  0.40f, 58, 0.05f, 16, 0.45f, 1.1f, 0.60f },  /* bright fizzy zip */
    [SLIME_MINUS]  = { 0.28f, 420, -250, 0.70f, 14, 0.14f, 10, 0.0f,  1.6f, 0.10f },  /* low bubbly gloop */
    [SLIME_STICKY] = { 0.34f, 150, 330,  1.30f,  9, 0.22f,  7, 0.0f,  3.0f, 0.05f },  /* stretchy squelch-boing */
};

static Wave MakeWave(int frames, short *data)
{
    return (Wave){ .frameCount = (unsigned)frames, .sampleRate = RATE, .sampleSize = 16,
                   .channels = 1, .data = data };
}

/* A wet slime sling: a bubbly tone with a gooey wobble on top of a squelchy noise burst. */
static Wave MakeSlimeShot(const ShotVoice *v)
{
    int frames = (int)(v->dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float phase = 0, lp = 0;

    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE, k = t / v->dur;
        float freq = (v->f0 + v->rise * powf(k, v->curve)) * (1.0f + v->wobDepth * sinf(2 * PI * v->wobRate * t));
        phase += 2 * PI * freq / RATE;
        float env = fminf(1.0f, t / 0.004f) * expf(-t * v->decay);
        float tone = sinf(phase) + 0.35f * sinf(2 * phase) + 0.12f * sinf(3 * phase);
        if (v->buzz > 0) tone += v->buzz * (sinf(phase) > 0 ? 1.0f : -1.0f) * (0.5f + 0.5f * sinf(2 * PI * 90.0f * t));

        lp += v->muddy * ((Rnd() * 2 - 1) - lp);                 /* low-passed noise = squelch */
        float squelch = lp * v->squelch * expf(-t * 38.0f);

        float s = 0.42f * (tone * env + squelch);
        data[i] = (short)(fmaxf(-1, fminf(1, s)) * 32000);
    }
    return MakeWave(frames, data);
}

/* Filling up: three gulping bubbles, each a little higher. */
static Wave MakeRefill(void)
{
    const float dur = 0.5f, gap = 0.13f;
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float ph = 0;
    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE, s = 0;
        int b = (int)(t / gap);
        float lt = t - b * gap;
        if (b < 3) {
            float f = (240.0f + b * 90.0f) * (1.0f + 2.2f * lt / gap);   /* each bubble sweeps up: "blup" */
            ph += 2 * PI * f / RATE;
            s = sinf(ph) * fminf(1.0f, lt / 0.005f) * expf(-lt * 26.0f);
        }
        data[i] = (short)(fmaxf(-1, fminf(1, 0.5f * s)) * 32000);
    }
    return MakeWave(frames, data);
}

/* Empty: a dry little sputter, then a sad droop. */
static Wave MakeEmpty(void)
{
    const float dur = 0.3f;
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float ph = 0, prev = 0;
    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE;
        float n = Rnd() * 2 - 1, hp = n - prev;   /* high-passed noise = a dry puff */
        prev = n;
        float puff = hp * 0.35f * expf(-t * 30.0f) * (sinf(2 * PI * 35.0f * t) > 0 ? 1.0f : 0.3f);
        ph += 2 * PI * (190.0f - 110.0f * t / dur) / RATE;
        float droop = sinf(ph) * 0.35f * fminf(1.0f, t / 0.02f) * expf(-t * 9.0f) * (t > 0.06f);
        data[i] = (short)(fmaxf(-1, fminf(1, puff + droop)) * 32000);
    }
    return MakeWave(frames, data);
}

/* Observing: a wobbly, shimmering cloud of tones (the wave function) sweeps in,
   then snaps into one clear chord (collapsed: everything picks a place). */
static Wave MakeObserve(void)
{
    const float dur = 1.0f, snap = 0.32f;
    static const float CHORD[] = { 392.0f, 587.33f, 783.99f };   /* G, D, G */
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float ph[6] = { 0 };
    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE, s = 0;
        if (t < snap) {   /* many detuned voices wandering about */
            float k = t / snap;
            for (int v = 0; v < 6; v++) {
                float f = 300.0f + 90.0f * v + 60.0f * sinf(2 * PI * (5.0f + v * 1.7f) * t);
                ph[v] += 2 * PI * f * (1.0f + 0.6f * k) / RATE;
                s += sinf(ph[v]) * 0.16f;
            }
            s *= fminf(1.0f, t / 0.05f) * (0.4f + 0.6f * k);
        } else {          /* collapse: one clean, ringing chord */
            float lt = t - snap;
            for (int v = 0; v < 3; v++) s += sinf(2 * PI * CHORD[v] * lt) * 0.22f;
            s += sinf(2 * PI * 1567.98f * lt) * 0.08f * expf(-lt * 12.0f);   /* a glassy "ping" on top */
            s *= expf(-lt * 3.2f);
        }
        data[i] = (short)(fmaxf(-1, fminf(1, s)) * 32000);
    }
    return MakeWave(frames, data);
}

/* An observer eye picked up: a quick rising sparkle of three notes. */
static Wave MakeEye(void)
{
    static const float NOTES[] = { 880.0f, 1174.66f, 1760.0f };
    const float step = 0.07f, dur = 0.5f;
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE, s = 0;
        for (int n = 0; n < 3; n++) {
            float lt = t - n * step;
            if (lt < 0) continue;
            s += (sinf(2 * PI * NOTES[n] * lt) + 0.3f * sinf(4 * PI * NOTES[n] * lt)) * expf(-lt * 9.0f) * fminf(1.0f, lt / 0.004f);
        }
        data[i] = (short)(fmaxf(-1, fminf(1, 0.25f * s)) * 32000);
    }
    return MakeWave(frames, data);
}

/* Placing blocks: ice clinks like glass, stone thuds, a hedge rustles. */
static Wave MakeBlock(int kind)
{
    const float dur = kind == 2 ? 0.32f : 0.22f;
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float lp = 0, ph = 0;
    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE, s = 0;
        float n = Rnd() * 2 - 1;
        if (kind == 0) {          /* ice: two glassy partials, quick and bright */
            s = (sinf(2 * PI * 1850 * t) * 0.5f + sinf(2 * PI * 2770 * t) * 0.35f) * expf(-t * 22.0f);
            s += n * 0.15f * expf(-t * 90.0f);
        } else if (kind == 1) {   /* stone: a low thump with a gritty crunch */
            ph += 2 * PI * (110.0f - 50.0f * t / dur) / RATE;
            lp += 0.2f * (n - lp);
            s = sinf(ph) * 0.9f * expf(-t * 18.0f) + lp * 1.4f * expf(-t * 35.0f);
        } else {                  /* hedge: soft, airy rustling in little bursts */
            lp += 0.45f * (n - lp);
            float bursts = 0.5f + 0.5f * sinf(2 * PI * 38.0f * t);
            s = (n - lp) * 0.8f * bursts * fminf(1.0f, t / 0.02f) * expf(-t * 9.0f);
        }
        data[i] = (short)(fmaxf(-1, fminf(1, 0.6f * s)) * 32000);
    }
    return MakeWave(frames, data);
}

/* Picking a block up: a little upward "pop". */
static Wave MakePop(void)
{
    const float dur = 0.12f;
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float ph = 0;
    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE;
        ph += 2 * PI * (380.0f + 1400.0f * t / dur) / RATE;
        float s = sinf(ph) * fminf(1.0f, t / 0.003f) * expf(-t * 30.0f);
        data[i] = (short)(fmaxf(-1, fminf(1, 0.45f * s)) * 32000);
    }
    return MakeWave(frames, data);
}

/* A bright little "ta-da": C-E-G-C rising, then a shimmering held chord. */
static Wave MakeFanfare(void)
{
    static const float NOTES[] = { 523.25f, 659.25f, 783.99f, 1046.5f };
    const float step = 0.13f, hold = 1.1f, dur = 3 * step + hold;
    int frames = (int)(dur * RATE);
    short *data = MemAlloc(frames * sizeof(short));
    float ph[4] = { 0 };

    for (int i = 0; i < frames; i++) {
        float t = (float)i / RATE, s = 0;
        for (int n = 0; n < 4; n++) {
            float start = n * step;
            if (t < start) continue;
            float lt = t - start;
            bool last = n == 3;
            /* earlier notes ring on quietly under the last one, making a chord */
            float env = fminf(1.0f, lt / 0.01f) * (last ? expf(-lt * 2.2f) : 0.35f + 0.65f * expf(-lt * 9.0f));
            env *= expf(-(t - 3 * step > 0 ? t - 3 * step : 0) * 2.0f);
            float f = NOTES[n] * (1.0f + (last ? 0.006f * sinf(2 * PI * 5.5f * lt) : 0));
            ph[n] += 2 * PI * f / RATE;
            s += env * (sinf(ph[n]) + 0.3f * sinf(2 * ph[n]) + 0.15f * sinf(3 * ph[n]));
        }
        s *= 0.2f;
        data[i] = (short)(fmaxf(-1, fminf(1, s)) * 32000);
    }
    return (Wave){ .frameCount = (unsigned)frames, .sampleRate = RATE, .sampleSize = 16,
                   .channels = 1, .data = data };
}

void SfxLoad(void)
{
    if (!IsAudioDeviceReady()) return;
    Wave w;
    for (int k = 0; k < SLIME_COUNT; k++) {
        w = MakeSlimeShot(&VOICE[k]);
        shot[k][0] = LoadSoundFromWave(w);
        for (int i = 1; i < VOICES; i++) shot[k][i] = LoadSoundAlias(shot[k][0]);
        UnloadWave(w);
    }
    w = MakeRefill();
    refill = LoadSoundFromWave(w);
    UnloadWave(w);
    w = MakeEmpty();
    empty = LoadSoundFromWave(w);
    UnloadWave(w);
    w = MakeObserve();
    observe = LoadSoundFromWave(w);
    UnloadWave(w);
    w = MakeEye();
    eye = LoadSoundFromWave(w);
    UnloadWave(w);
    for (int k = 0; k < 3; k++) {
        w = MakeBlock(k);
        blocks[k] = LoadSoundFromWave(w);
        UnloadWave(w);
    }
    w = MakePop();
    pop = LoadSoundFromWave(w);
    UnloadWave(w);
    w = MakeFanfare();
    fanfare = LoadSoundFromWave(w);
    UnloadWave(w);
    loaded = true;
}

void SfxUnload(void)
{
    if (!loaded) return;
    for (int k = 0; k < SLIME_COUNT; k++) {
        for (int i = 1; i < VOICES; i++) UnloadSoundAlias(shot[k][i]);
        UnloadSound(shot[k][0]);
    }
    UnloadSound(refill);
    UnloadSound(empty);
    UnloadSound(observe);
    UnloadSound(eye);
    for (int k = 0; k < 3; k++) UnloadSound(blocks[k]);
    UnloadSound(pop);
    UnloadSound(fanfare);
    loaded = false;
}

void SfxFanfare(void)
{
    if (loaded) PlaySound(fanfare);
}

void SfxSlimeShot(int kind)
{
    if (!loaded || kind < 0 || kind >= SLIME_COUNT) return;
    Sound s = shot[kind][nextVoice];
    nextVoice = (nextVoice + 1) % VOICES;
    SetSoundPitch(s, 0.88f + 0.3f * Rnd());   /* every blob sounds a little different */
    SetSoundVolume(s, 0.7f);
    PlaySound(s);
}

void SfxRefill(void)
{
    if (loaded) { SetSoundVolume(refill, 0.8f); PlaySound(refill); }
}

void SfxEmpty(void)
{
    if (loaded) { SetSoundVolume(empty, 0.8f); PlaySound(empty); }
}

void SfxObserve(void)
{
    if (loaded) { SetSoundVolume(observe, 0.85f); PlaySound(observe); }
}

void SfxEye(void)
{
    if (loaded) { SetSoundVolume(eye, 0.8f); PlaySound(eye); }
}

void SfxBuild(int kind)
{
    if (!loaded || kind < 0 || kind > 2) return;
    SetSoundPitch(blocks[kind], 0.92f + 0.16f * Rnd());
    PlaySound(blocks[kind]);
}

void SfxUnbuild(void)
{
    if (loaded) PlaySound(pop);
}
