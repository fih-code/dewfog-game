#ifndef DMATH_H
#define DMATH_H

/* Deterministic maths for the game rules.
 *
 * Replays are checked on another computer (dewfog.com), so every number the rules
 * compute must come out bit-for-bit the same everywhere. + - * / and sqrt are exact
 * in IEEE floating point, but sinf/cosf/powf and rand() come from the system
 * library and can differ between computers. The rules use these instead.
 * (The Makefile also turns off fused multiply-add for the same reason.) */

/* Small, fast random numbers whose state lives in the Sim (xorshift32). */
static inline unsigned DRand(unsigned *state)
{
    unsigned x = *state ? *state : 0x9e3779b9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

/* 0 .. n-1 */
static inline int DRandInt(unsigned *state, int n) { return (int)(DRand(state) % (unsigned)n); }

float DSin(float x);
float DCos(float x);
float DExp(float x);

#endif
