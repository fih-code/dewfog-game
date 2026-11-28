#include "dmath.h"
#include <math.h>

/* Only + - * / and floor (all exact) on doubles, so every computer agrees. */

#define D_PI      3.14159265358979323846
#define D_TWO_PI  6.28318530717958647692
#define D_HALF_PI 1.57079632679489661923

float DSin(float xf)
{
    double x = xf;
    double k = floor(x / D_TWO_PI + 0.5);
    double r = x - k * D_TWO_PI;              /* -pi .. pi */
    if (r > D_HALF_PI)  r = D_PI - r;         /* fold onto -pi/2 .. pi/2 */
    if (r < -D_HALF_PI) r = -D_PI - r;
    double r2 = r * r;
    /* Taylor series to r^13: error below 1e-9 on this range */
    double p = 1.0 / 6227020800.0;
    p = p * r2 - 1.0 / 39916800.0;
    p = p * r2 + 1.0 / 362880.0;
    p = p * r2 - 1.0 / 5040.0;
    p = p * r2 + 1.0 / 120.0;
    p = p * r2 - 1.0 / 6.0;
    return (float)(r + r * r2 * p);
}

float DCos(float x) { return DSin((float)((double)x + D_HALF_PI)); }

float DExp(float xf)
{
    double x = xf;
    if (x < -80) return 0;
    if (x > 80) x = 80;
    double t = x * 1.44269504088896340736;    /* x / ln 2 */
    double n = floor(t);
    double f = (t - n) * 0.69314718055994530942;   /* 0 .. ln 2 */
    double s = 1, term = 1;
    for (int i = 1; i <= 14; i++) {           /* e^f */
        term = term * f / i;
        s += term;
    }
    return (float)ldexp(s, (int)n);           /* times 2^n: exact */
}
