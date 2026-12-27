#include "glow.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>

const Color GLOW_EYE   = { 22, 26, 44, 255 };
const Color GLOW_BLUSH = { 255, 130, 170, 255 };

Color GlowMix(Color a, Color b, float k)
{
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * k), (unsigned char)(a.g + (b.g - a.g) * k),
                    (unsigned char)(a.b + (b.b - a.b) * k), (unsigned char)(a.a + (b.a - a.a) * k) };
}

/* Multiply by the tint and fade by alpha. */
Color GlowPaint(Color c, Color tint, float alpha)
{
    return (Color){ (unsigned char)(c.r * tint.r / 255), (unsigned char)(c.g * tint.g / 255),
                    (unsigned char)(c.b * tint.b / 255), (unsigned char)(c.a * tint.a / 255 * alpha) };
}

/* A point along the tail, u = 0 at the body to 1 at the tip. It waves more toward the tip. */
Vector2 GlowTailAt(Vector2 base, Vector2 dir, Vector2 side, float len, float u, float t, float phase, float wave)
{
    float sway = sinf(t * 5.0f - u * 6.0f + phase) * wave * u;
    return Vector2Add(base, Vector2Add(Vector2Scale(dir, len * u), Vector2Scale(side, sway)));
}

/* A thin streaming strand, like the wisps behind a ghost. */
void GlowWisp(Vector2 base, Vector2 dir, Vector2 side, float len, float width, float t, float phase,
                 float wave, Color col)
{
    const int N = 14;
    Vector2 prev = GlowTailAt(base, dir, side, len, 0, t, phase, wave);
    for (int i = 1; i <= N; i++) {
        float u = (float)i / N;
        Vector2 p = GlowTailAt(base, dir, side, len, u, t, phase, wave);
        DrawLineEx(prev, p, fmaxf(1.0f, width * (1.0f - u * 0.8f)), ColorAlpha(col, (col.a / 255.0f) * (1.0f - u)));
        prev = p;
    }
}

void GlowArm(Vector2 c, float s, float side, float lift, Color fill, Color edge)
{
    Vector2 a = { c.x + side * s * 0.92f, c.y + s * 0.32f - lift };
    Vector2 b = { c.x + side * s * 1.12f, c.y + s * 0.22f - lift * 1.6f };
    DrawCircleV(a, s * 0.24f + 1, edge);
    DrawCircleV(b, s * 0.17f + 1, edge);
    DrawCircleV(a, s * 0.24f, fill);
    DrawCircleV(b, s * 0.17f, fill);
}

void GlowEye(Vector2 p, float s, bool sleepy, bool lashes, float side, bool blink, Color lid, Color tint, float alpha)
{
    Color dark = GlowPaint(GLOW_EYE, tint, alpha);
    if (blink) {
        DrawLineEx((Vector2){ p.x - s * 0.17f, p.y }, (Vector2){ p.x + s * 0.17f, p.y }, fmaxf(1.5f, s * 0.07f), dark);
        return;
    }
    GlowOval(p, s * 0.19f, s * 0.24f, dark, dark);
    DrawCircleV((Vector2){ p.x - s * 0.06f, p.y - s * 0.09f }, s * 0.075f, GlowPaint(WHITE, tint, alpha));
    DrawCircleV((Vector2){ p.x + s * 0.06f, p.y + s * 0.08f }, s * 0.035f, GlowPaint(WHITE, tint, alpha * 0.8f));
    if (sleepy)   /* a heavy lid over the top half */
        DrawRectangleV((Vector2){ p.x - s * 0.22f, p.y - s * 0.27f }, (Vector2){ s * 0.44f, s * 0.2f }, lid);
    if (lashes) {   /* two little flicks at the outer corner */
        Vector2 o = { p.x + side * s * 0.16f, p.y - s * 0.17f };
        DrawLineEx(o, (Vector2){ o.x + side * s * 0.13f, o.y - s * 0.07f }, fmaxf(1.2f, s * 0.05f), dark);
        DrawLineEx((Vector2){ o.x - side * s * 0.05f, o.y - s * 0.05f },
                   (Vector2){ o.x + side * s * 0.03f, o.y - s * 0.16f }, fmaxf(1.2f, s * 0.05f), dark);
    }
}

void GlowFan(Vector2 mid, const Vector2 *pts, int n, Color inner, Color outer)
{
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < n; i++) {
        Vector2 a = pts[i], b = pts[(i + 1) % n];
        rlColor4ub(inner.r, inner.g, inner.b, inner.a);
        rlVertex2f(mid.x, mid.y);
        rlColor4ub(outer.r, outer.g, outer.b, outer.a);
        rlVertex2f(b.x, b.y);
        rlVertex2f(a.x, a.y);
    }
    rlEnd();
}

void GlowOval(Vector2 c, float rx, float ry, Color inner, Color outer)
{
    enum { N = 36 };
    Vector2 p[N];
    for (int i = 0; i < N; i++) {
        float a = i * (2 * PI / N);
        p[i] = (Vector2){ c.x + cosf(a) * rx, c.y + sinf(a) * ry };
    }
    GlowFan(c, p, N, inner, outer);
}

/* One pass of GlowImage: the drawing over a plain background, straight from the screen card. */
static Image Snap(RenderTexture2D rt, float zoom, Color back, void (*draw)(void *), void *arg)
{
    BeginTextureMode(rt);
    ClearBackground(back);
    BeginMode2D((Camera2D){ .offset = { rt.texture.width / 2.0f, rt.texture.height / 2.0f }, .zoom = zoom });
    draw(arg);
    EndMode2D();
    EndTextureMode();
    Image img = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img);   /* render textures are stored upside down */
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    return img;
}

Image GlowImage(int w, int h, float zoom, void (*draw)(void *), void *arg)
{
    enum { SS = 4 };   /* drawn 4x too big and averaged down, for smooth edges */
    RenderTexture2D rt = LoadRenderTexture(w * SS, h * SS);
    /* See-through pixels are worked out from how the drawing looks on black and
       on white, which also works for the glow (light added to the background). */
    Image onBlack = Snap(rt, zoom * SS, BLACK, draw, arg);
    Image onWhite = Snap(rt, zoom * SS, WHITE, draw, arg);
    UnloadRenderTexture(rt);

    Image out = GenImageColor(w, h, BLANK);
    const Color *kb = onBlack.data, *kw = onWhite.data;
    Color *o = out.data;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float b[3] = { 0 }, v[3] = { 0 };
        for (int j = 0; j < SS; j++) for (int i = 0; i < SS; i++) {
            int at = (y * SS + j) * w * SS + x * SS + i;
            b[0] += kb[at].r; b[1] += kb[at].g; b[2] += kb[at].b;
            v[0] += kw[at].r; v[1] += kw[at].g; v[2] += kw[at].b;
        }
        float a = 0;
        for (int k = 0; k < 3; k++) {
            b[k] /= 255.0f * SS * SS;
            v[k] /= 255.0f * SS * SS;
            a = fmaxf(a, 1.0f - (v[k] - b[k]));
        }
        if (a < 0.004f) continue;
        a = fminf(a, 1.0f);
        o[y * w + x] = (Color){ (unsigned char)(fminf(1, b[0] / a) * 255), (unsigned char)(fminf(1, b[1] / a) * 255),
                                (unsigned char)(fminf(1, b[2] / a) * 255), (unsigned char)(a * 255) };
    }
    UnloadImage(onBlack);
    UnloadImage(onWhite);
    return out;
}
