#include "ground.h"
#include "build.h"
#include "glow.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---- the ground itself, painted by the graphics card ----
 * It gets the tile map as a tiny picture and works out every pixel: the coast is
 * rounded off between tiles but stays within a few pixels of what is solid.
 * That is a lot of work per pixel, so it is done once for each square piece of
 * the world and kept, and walking around only paints the new pieces. */

static const char *GROUND_FS =
"#version 330\n"
"in vec2 fragTexCoord; in vec4 fragColor; out vec4 finalColor;\n"
"uniform sampler2D texture0; uniform sampler2D bumps; uniform vec2 offset;\n"
"const int VOID=0, NEBULA=1, DUST=2, REGOLITH=3, CRYSTAL=4, METEOR=5;\n"
/* smooth random hills, looked up in a small picture of random numbers that repeats */
"float noise(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.0-2.0*f); return textureLod(bumps,(i+f+0.5)/256.0,0.0).r; }\n"
"float fbm(vec2 p){ return noise(p)*0.55+noise(p*2.1+17.0)*0.3+noise(p*4.3+41.0)*0.15; }\n"
"int tile(ivec2 p){ if(any(lessThan(p,ivec2(0)))||any(greaterThanEqual(p,textureSize(texture0,0)))) return VOID;\n"
"  return int(texelFetch(texture0,p,0).r*255.0+0.5); }\n"
/* how much each kind of tile counts at a point; the coast is where ground reaches one half */
"vec2 bend(vec2 p){ return p+(vec2(noise(p*1.6+offset),noise(p*1.6+offset+71.0))-0.5)*0.22; }\n"
"float land(vec2 p){ vec2 q=bend(p)-0.5, f=fract(q); ivec2 i=ivec2(floor(q)); f=f*f*(3.0-2.0*f);\n"
"  vec4 g=vec4(tile(i)>NEBULA,tile(i+ivec2(1,0))>NEBULA,tile(i+ivec2(0,1))>NEBULA,tile(i+ivec2(1,1))>NEBULA);\n"
"  return mix(mix(g.x,g.y,f.x),mix(g.z,g.w,f.x),f.y); }\n"
"void main(){\n"
"  vec2 p=fragTexCoord*vec2(textureSize(texture0,0)), n=p+offset;\n"
"  float g=land(p), aa=max(fwidth(g),0.002);\n"
"  float ground=smoothstep(0.5-aa,0.5+aa,g);\n"
"  vec4 back=vec4(0.0);\n"
"  if(ground<1.0){\n"
"  ivec2 here=ivec2(floor(p)); bool rock_near=false;\n"
"  for(int k=0;k<9;k++) if(tile(here+ivec2(k%3-1,1-k/3))>NEBULA) rock_near=true;\n"
"  for(int k=0;k<3;k++) if(tile(here+ivec2(k-1,-2))>NEBULA) rock_near=true;\n"
     /* gas around the asteroid */
"    vec2 q=p-0.5, f=fract(q); ivec2 i=ivec2(floor(q)); float gas=0.0;\n"
"    for(int k=0;k<4;k++){ ivec2 c=ivec2(k&1,k>>1); vec2 w=mix(1.0-f,f,vec2(c)); if(tile(i+c)!=VOID) gas+=w.x*w.y; }\n"
"    if(gas<=0.0&&!rock_near) discard;\n"
"    float puff=fbm(n*0.45+3.0), wisp=fbm(n*0.9+puff*2.0);\n"
"    vec3 gc=mix(vec3(0.20,0.62,0.62),vec3(0.72,0.38,0.70),smoothstep(0.5,0.72,noise(n*0.16+9.0)));\n"
"    back=vec4(gc*(0.7+0.6*wisp),gas*(0.10+0.5*smoothstep(0.3,0.75,wisp*0.6+puff*0.4)));\n"
"    back.rgb+=vec3(0.3,0.5,0.48)*smoothstep(0.15,0.5,g)*0.5; back.a=max(back.a,smoothstep(0.1,0.5,g)*0.4);\n"
     /* the cliff hanging below the edge */
"    float tall=0.62+0.42*noise(vec2(n.x*1.9,3.0))+0.28*noise(vec2(n.x*5.0,8.0)), hit=2.0;\n"
"    if(rock_near) for(int s=1;s<=8;s++){ float d=float(s)*0.16; if(d>tall+0.16) break; if(land(p-vec2(0.0,d))>0.5){ hit=d; break; } }\n"
"    if(hit<2.0){ float lo=hit-0.16, hi=hit;\n"
"      for(int s=0;s<4;s++){ float m=(lo+hi)*0.5; if(land(p-vec2(0.0,m))>0.5) hi=m; else lo=m; }\n"
"      float u=hi/tall;\n"
"      float facet=noise(vec2(n.x*3.2,hi*1.2+n.x*0.4)), layer=smoothstep(0.35,0.65,noise(vec2(n.x*0.8,hi*7.0+facet)));\n"
"      vec3 rock=mix(vec3(0.21,0.30,0.35),vec3(0.07,0.10,0.15),smoothstep(0.0,0.9,u))*(0.72+0.45*facet)*(0.86+0.2*layer);\n"
"      rock*=mix(0.45,1.0,smoothstep(0.0,0.12,hi));\n"          /* shade right under the edge */
"      rock+=vec3(0.10,0.24,0.24)*smoothstep(0.75,1.0,u);\n"     /* gas light from below */
"      float a=1.0-smoothstep(0.86,1.0,u);\n"
"      back=vec4(mix(back.rgb,rock,a),max(back.a,a)); }\n"
"  }\n"
"  vec3 col=vec3(0.0);\n"
"  if(ground>0.0){\n"
     /* what the ground is made of here, melting into each other in soft blotches */
"    vec2 q=bend(p)-0.5, f=fract(q); ivec2 i=ivec2(floor(q)); f=f*f*(3.0-2.0*f); vec4 w=vec4(0.0); float sum=0.0;\n"
"    for(int k=0;k<4;k++){ ivec2 c=ivec2(k&1,k>>1); vec2 m=mix(1.0-f,f,vec2(c)); int t=tile(i+c); if(t>NEBULA){ w[t-DUST]+=m.x*m.y; sum+=m.x*m.y; } }\n"
"    w/=max(sum,0.001); float ragged=(noise(n*2.3)-0.5)*0.5;\n"
"    col=vec3(0.118,0.180,0.208);\n"
"    col=mix(col,vec3(0.250,0.335,0.345),smoothstep(0.25,0.75,w.x+ragged));\n"
"    col=mix(col,vec3(0.080,0.225,0.240),smoothstep(0.25,0.75,w.z+ragged));\n"
"    col=mix(col,vec3(0.135,0.110,0.180),smoothstep(0.15,0.70,w.w+ragged*0.6));\n"
     /* gentle hills: painted light and dark patches, lit from the top left */
"    float h=fbm(n*0.24), slope=fbm(n*0.24+0.09)-h, fine=fbm(n*1.5+5.0);\n"
"    col*=0.84+0.17*smoothstep(0.42,0.47,h)+0.17*smoothstep(0.55,0.60,h);\n"
"    col*=1.0-slope*2.6; col*=0.93+0.16*fine;\n"
"    col+=vec3(0.02,0.06,0.06)*smoothstep(0.62,0.8,fbm(n*0.4+90.0));\n"   /* a hint of dew */
     /* the edge: starlight on the rim facing up, a dark line where it drops off */
"    if(g<0.999){ float up=land(p-vec2(0.0,0.2)), left=land(p-vec2(0.2,0.0)), d=(g-0.5)/1.5;\n"
"    float facing=clamp((g-up)*3.0+(g-left)*1.2,-1.0,1.0);\n"
"    float rim=1.0-smoothstep(0.05,0.10,d), soft=1.0-smoothstep(0.0,0.33,d);\n"
"    vec3 mint=vec3(0.62,0.91,0.86);\n"
"    col=mix(col,mint,soft*0.16*max(facing,0.0));\n"
"    col=mix(col,mix(vec3(0.30,0.46,0.48),mint,max(facing,0.0)),rim*(0.45+0.45*max(facing,0.0))); }\n"
"  }\n"
"  float a=mix(back.a,1.0,ground);\n"
"  finalColor=vec4(mix(back.rgb*back.a,col,ground),a);\n"
"}\n";

static Shader shader;
static bool ready;
static int locOffset;
static int locBumps;
static Texture2D bumpTex;
static Texture2D tileTex;
static bool haveTiles;

#define PIECE 16         /* tiles along a side */
#define MAX_PIECES 256
typedef struct { Texture2D tex; int x, y; unsigned used; } Piece;   /* tex.id 0 = empty */
static Piece pieces[MAX_PIECES];
static unsigned canvas, frame;   /* the framebuffer the pieces are painted through */
static unsigned tilesSeed;

/* ---- the things standing on it, painted once into one big picture ---- */

#define CELL 64          /* world pixels per picture */
#define SHARP 2          /* picture pixels per world pixel */
#define COLS 8
#define ROWS 4

enum {
    PIC_CRYSTAL = 0,  /* 6: big to small */
    PIC_BOULDER = 6,  /* 4 */
    PIC_CRATER = 10,  /* 3 */
    PIC_PEBBLE = 13,  /* 2 */
    PIC_GLOW = 15,
    PIC_ICE = 16, PIC_STONE = 18, PIC_HEDGE = 20,   /* 2, 2, 4 */
    PIC_COUNT = 24
};

static Texture2D atlas;

static unsigned Hash2(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static Color Rgb(int r, int g, int b) { return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 }; }

/* A filled shape with an outline, points clockwise on screen. */
static void Poly(const Vector2 *p, int n, Vector2 mid, Color inner, Color outer, Color edge, float line)
{
    Vector2 e[48];
    for (int i = 0; i < n; i++) {
        Vector2 a = Vector2Normalize(Vector2Subtract(p[i], p[(i + n - 1) % n]));
        Vector2 b = Vector2Normalize(Vector2Subtract(p[(i + 1) % n], p[i]));
        Vector2 m = Vector2Normalize(Vector2Add(a, b));
        float wide = line / fmaxf(0.55f, Vector2DotProduct(m, a));
        e[i] = (Vector2){ p[i].x + m.y * wide, p[i].y - m.x * wide };
    }
    GlowFan(mid, e, n, edge, edge);
    GlowFan(mid, p, n, inner, outer);
}

static void Tri(Vector2 a, Vector2 b, Vector2 c, Color col)
{
    Vector2 p[3] = { a, b, c };
    GlowFan(Vector2Scale(Vector2Add(Vector2Add(a, b), c), 1 / 3.0f), p, 3, col, col);
}

/* One crystal: a long gem with a light side, a dark side and a bright edge between. */
static void Gem(Vector2 base, float lean, float len, float wide, bool pink)
{
    Color lite = pink ? Rgb(255, 214, 246) : Rgb(214, 255, 246), body = pink ? Rgb(232, 142, 214) : Rgb(116, 222, 206);
    Color dark = pink ? Rgb(158, 80, 160) : Rgb(48, 142, 148), edge = pink ? Rgb(92, 38, 104) : Rgb(18, 78, 90);
    Vector2 up = { sinf(lean), -cosf(lean) }, side = { cosf(lean), sinf(lean) };
    #define AT(u, v) (Vector2){ base.x + up.x * len * (u) + side.x * wide * (v), base.y + up.y * len * (u) + side.y * wide * (v) }
    Vector2 l0 = AT(0, -0.42f), l1 = AT(0.68f, -0.55f), tip = AT(1, 0.05f), r1 = AT(0.6f, 0.55f), r0 = AT(0, 0.42f), m0 = AT(-0.05f, 0.05f), m1 = AT(0.62f, 0.05f);
    Vector2 out[6] = { l0, l1, tip, r1, r0, m0 };
    Poly(out, 6, AT(0.4f, 0), body, body, edge, 1.3f);
    Vector2 left[4] = { l0, l1, m1, m0 }, right[4] = { m0, m1, r1, r0 };
    GlowFan(AT(0.45f, -0.25f), left, 4, body, GlowMix(body, lite, 0.35f));
    GlowFan(AT(0.35f, 0.3f), right, 4, GlowMix(body, dark, 0.55f), dark);
    Tri(l1, tip, m1, lite);
    Tri(tip, r1, m1, GlowMix(body, lite, 0.25f));
    DrawLineEx(AT(0.08f, 0.05f), m1, 0.9f, ColorAlpha(lite, 0.75f));
    DrawLineEx(AT(0.2f, -0.3f), AT(0.5f, -0.36f), 1.3f, ColorAlpha(WHITE, 0.6f));
    #undef AT
}

static void Shade(Vector2 c, float rx, float ry, float a) { GlowOval(c, rx, ry, (Color){ 0, 0, 0, (unsigned char)(a * 255) }, (Color){ 0, 0, 0, 0 }); }

static void PaintCrystals(Vector2 c, int k)   /* standing at c.y + 14 */
{
    float y = c.y + 14;
    Shade((Vector2){ c.x + 2, y }, k < 3 ? 20 : 12, 6, 0.6f);
    GlowOval((Vector2){ c.x, y - (k < 3 ? 6 : 4) }, k < 3 ? 26 : 18, k < 3 ? 20 : 10, ColorAlpha(k == 2 ? Rgb(240, 110, 210) : Rgb(80, 230, 210), 0.2f), BLANK);
    switch (k) {
    case 0:
        Gem((Vector2){ c.x - 7, y - 1 }, -0.42f, 19, 8, false);
        Gem((Vector2){ c.x + 8, y - 1 }, 0.4f, 21, 8, false);
        Gem((Vector2){ c.x, y }, -0.04f, 32, 11, false);
        Gem((Vector2){ c.x + 5, y + 2 }, 0.55f, 11, 6, false);
        break;
    case 1:
        Gem((Vector2){ c.x + 4, y - 1 }, 0.22f, 26, 9, false);
        Gem((Vector2){ c.x - 5, y }, -0.3f, 21, 9, false);
        Gem((Vector2){ c.x + 9, y + 1 }, 0.7f, 12, 6, false);
        break;
    case 2:
        Gem((Vector2){ c.x - 5, y - 1 }, -0.35f, 20, 8, false);
        Gem((Vector2){ c.x + 3, y }, 0.12f, 27, 10, true);
        Gem((Vector2){ c.x + 9, y + 1 }, 0.6f, 12, 6, false);
        break;
    case 3:
        Gem((Vector2){ c.x - 3, y }, -0.25f, 14, 7, false);
        Gem((Vector2){ c.x + 4, y + 1 }, 0.35f, 11, 6, false);
        break;
    case 4:
        Gem((Vector2){ c.x, y }, 0.15f, 13, 7, false);
        Gem((Vector2){ c.x - 8, y + 1 }, -0.5f, 8, 5, false);
        break;
    default:
        Gem((Vector2){ c.x - 6, y }, -0.2f, 8, 5, false);
        Gem((Vector2){ c.x + 5, y + 2 }, 0.4f, 7, 5, false);
        break;
    }
}

static void PaintBoulder(Vector2 c, int k)
{
    Color body = k == 3 ? Rgb(104, 92, 132) : Rgb(92, 80, 116), lite = Rgb(158, 142, 186), dark = Rgb(56, 46, 78), edge = Rgb(30, 23, 46);
    Vector2 p[30];
    float R = 18.5f - (k % 2) * 1.5f;
    for (int i = 0; i < 30; i++) {   /* lumpy, flatter at the bottom */
        float a = i * (2 * PI / 30), lump = 1 + 0.07f * sinf(a * 3 + k * 1.9f) + 0.045f * sinf(a * 5 + k * 3.1f);
        p[i] = (Vector2){ c.x + cosf(a) * R * lump, c.y + sinf(a) * R * lump * (sinf(a) > 0 ? 0.88f : 1.0f) };
    }
    Shade((Vector2){ c.x + 3, c.y + 13 }, 24, 13, 0.7f);
    Poly(p, 30, (Vector2){ c.x - 5, c.y - 7 }, GlowMix(body, lite, 0.55f), dark, edge, 1.5f);
    GlowOval((Vector2){ c.x - 6, c.y - 8 }, 11, 8, ColorAlpha(lite, 0.55f), ColorAlpha(lite, 0));
    for (int i = 0; i < 3; i++) {    /* pits, their lower lip catching light */
        unsigned h = Hash2(i, k, 77);
        Vector2 q = { c.x - 9 + i * 8 + h % 4, c.y - 3 + (i * 7 + k * 5) % 11 + (h >> 8) % 3 };
        float r = 2.2f + (h >> 16) % 3 * 0.8f;
        GlowOval((Vector2){ q.x + 0.5f, q.y + 0.9f }, r + 0.5f, r * 0.8f + 0.5f, ColorAlpha(lite, 0.5f), ColorAlpha(lite, 0.5f));
        GlowOval(q, r, r * 0.8f, edge, dark);
    }
    if (k == 0) {                    /* a vein of magenta light */
        Vector2 a = { c.x + 3, c.y - 11 }, b = { c.x + 7, c.y - 5 }, d = { c.x + 5, c.y }, e = { c.x + 10, c.y + 5 };
        for (int pass = 0; pass < 2; pass++) {
            Color v = pass ? Rgb(255, 176, 236) : ColorAlpha(Rgb(222, 90, 196), 0.45f);
            float w = pass ? 1.1f : 3.4f;
            DrawLineEx(a, b, w, v); DrawLineEx(b, d, w, v); DrawLineEx(d, e, w * 0.8f, v);
        }
    }
}

static void PaintCrater(Vector2 c, int k)
{
    float r = 5.5f + k * 2.8f;
    GlowOval(c, r * 1.7f, r * 1.25f, ColorAlpha(Rgb(110, 150, 158), 0.32f), BLANK);                                     /* thrown-up dust */
    GlowOval((Vector2){ c.x, c.y + 0.9f }, r + 1.6f, r * 0.72f + 1.5f, Rgb(74, 102, 110), Rgb(74, 102, 110));            /* lit lip */
    GlowOval(c, r, r * 0.72f, Rgb(23, 35, 42), Rgb(9, 16, 21));
    GlowOval((Vector2){ c.x + r * 0.1f, c.y + r * 0.25f }, r * 0.72f, r * 0.4f, ColorAlpha(Rgb(52, 76, 84), 0.9f), ColorAlpha(Rgb(30, 46, 54), 0));
}

static void PaintPebble(Vector2 c, int k)
{
    static const float AT[2][3][3] = { { { -5, 0, 3.4f }, { 3, 2, 2.4f }, { 0, -4, 1.8f } }, { { 2, 0, 4.2f }, { -5, 2, 2.2f }, { 0, 0, 0 } } };
    for (int i = 0; i < 3; i++) {
        float r = AT[k][i][2];
        Vector2 p = { c.x + AT[k][i][0], c.y + AT[k][i][1] };
        if (r <= 0) continue;
        Shade((Vector2){ p.x + 1, p.y + r * 0.6f }, r * 1.7f, r * 0.9f, 0.6f);
        GlowOval(p, r + 1, r * 0.8f + 1, Rgb(14, 24, 30), Rgb(14, 24, 30));
        GlowOval(p, r, r * 0.8f, Rgb(96, 122, 130), Rgb(56, 78, 86));
        GlowOval((Vector2){ p.x - r * 0.3f, p.y - r * 0.3f }, r * 0.35f, r * 0.25f, ColorAlpha(WHITE, 0.45f), ColorAlpha(WHITE, 0.2f));
    }
}

/* A block's top (25 high) and front (7 high), filling its whole tile so walls join up. */
static void Slab(float x, float y, Color top, Color topLow, Color front, Color low)
{
    DrawRectangleGradientV((int)x, (int)y, TILE, TILE - 7, top, topLow);
    DrawRectangleGradientV((int)x, (int)y + TILE - 7, TILE, 7, front, low);
    DrawRectangleRec((Rectangle){ x, y + TILE - 7.6f, TILE, 1.2f }, ColorAlpha(WHITE, 0.4f));
}

static void Frame(float x, float y, Color edge) { DrawRectangleLinesEx((Rectangle){ x, y, TILE, TILE }, 1.3f, edge); }

static void PaintBlock(int kind, Vector2 c, int k)
{
    float x = c.x - TILE / 2, y = c.y - TILE / 2;
    if (kind == BLOCK_ICE) {
        Slab(x, y, Rgb(224, 248, 255), Rgb(150, 214, 242), Rgb(104, 176, 216), Rgb(66, 128, 178));
        Vector2 a[4] = { { x + 4, y + 21 }, { x + 15, y + 3 }, { x + 20, y + 3 }, { x + 9, y + 21 } };
        GlowFan((Vector2){ x + 12, y + 12 }, a, 4, ColorAlpha(WHITE, 0.75f), ColorAlpha(WHITE, 0.55f));
        DrawLineEx((Vector2){ x + 13, y + 21 }, (Vector2){ x + 23.5f, y + 4 }, 1.5f, ColorAlpha(WHITE, 0.6f));
        if (k) {
            Color crack = ColorAlpha(Rgb(70, 140, 185), 0.7f);
            DrawLineEx((Vector2){ x + 28, y + 6 }, (Vector2){ x + 24, y + 12 }, 1, crack);
            DrawLineEx((Vector2){ x + 24, y + 12 }, (Vector2){ x + 26, y + 18 }, 1, crack);
            DrawLineEx((Vector2){ x + 24, y + 12 }, (Vector2){ x + 20, y + 14 }, 1, crack);
        }
        DrawCircleV((Vector2){ x + 25, y + 20 }, 1.3f, ColorAlpha(WHITE, 0.8f));
        Frame(x, y, Rgb(62, 128, 176));
    } else if (kind == BLOCK_STONE) {
        Color gap = Rgb(64, 64, 80);
        Slab(x, y, gap, gap, Rgb(98, 98, 116), Rgb(66, 66, 84));
        static const float B[5][4] = { { 1.4f, 1.4f, 13.4f, 10.4f }, { 16.2f, 1.4f, 14.4f, 10.4f }, { 1.4f, 13.2f, 6.2f, 10.6f }, { 9, 13.2f, 13.6f, 10.6f }, { 24, 13.2f, 6.6f, 10.6f } };
        for (int i = 0; i < 5; i++) {
            int v = (int)(Hash2(i, k, 5) % 22) - 8;
            Rectangle r = { x + B[i][0], y + B[i][1], B[i][2], B[i][3] };
            DrawRectangleRounded(r, 0.4f, 6, Rgb(124 + v, 124 + v, 138 + v));
            r.height -= 2.4f;
            DrawRectangleRounded(r, 0.4f, 6, Rgb(160 + v, 160 + v, 174 + v));
            DrawLineEx((Vector2){ r.x + 2, r.y + 1.4f }, (Vector2){ r.x + r.width - 2.4f, r.y + 1.4f }, 1.2f, ColorAlpha(WHITE, 0.4f));
        }
        if (k) {   /* a little moss */
            GlowOval((Vector2){ x + 24, y + 12.5f }, 4.5f, 2.4f, Rgb(126, 196, 120), Rgb(84, 156, 92));
            DrawCircleV((Vector2){ x + 28, y + 14 }, 1.6f, Rgb(110, 180, 108));
        }
        Frame(x, y, Rgb(50, 50, 66));
    } else {
        Color deep = Rgb(24, 74, 42);
        for (int pass = 0; pass < 3; pass++)   /* outline, dark leaves, light leaves */
            for (int i = 0; i < 18; i++) {
                unsigned h = Hash2(i, k, 91);
                float lx = x + 4 + (i % 6) * 4.8f + h % 3, ly = y + 5 + (i / 6) * 8.4f + (h >> 6) % 3, r = 5.2f + (h >> 10) % 2;
                if (pass == 0) DrawCircleV((Vector2){ lx, ly + 1 }, r + 1.6f, deep);
                else if (pass == 1) GlowOval((Vector2){ lx, ly }, r, r, Rgb(82, 172, 88), Rgb(50, 128, 66));
                else GlowOval((Vector2){ lx - 1.2f, ly - 1.8f }, r * 0.6f, r * 0.45f, ColorAlpha(Rgb(168, 236, 140), 0.85f), ColorAlpha(Rgb(112, 200, 104), 0));
            }
        if (k < 2) {
            Vector2 f = { x + (k ? 21 : 11), y + (k ? 10 : 15) };
            Color petal = k ? Rgb(255, 190, 225) : Rgb(255, 240, 160);
            for (int i = 0; i < 5; i++) DrawCircleV((Vector2){ f.x + cosf(i * 1.257f) * 2.5f, f.y + sinf(i * 1.257f) * 2.5f }, 1.9f, petal);
            DrawCircleV(f, 1.5f, Rgb(240, 140, 80));
        }
    }
}

static void PaintAtlas(void *arg)
{
    (void)arg;
    for (int i = 0; i < PIC_COUNT; i++) {
        Vector2 c = { (i % COLS - COLS / 2 + 0.5f) * CELL, (i / COLS - ROWS / 2 + 0.5f) * CELL };
        if      (i >= PIC_HEDGE)   PaintBlock(BLOCK_HEDGE, c, i - PIC_HEDGE);
        else if (i >= PIC_STONE)   PaintBlock(BLOCK_STONE, c, i - PIC_STONE);
        else if (i >= PIC_ICE)     PaintBlock(BLOCK_ICE, c, i - PIC_ICE);
        else if (i == PIC_GLOW)    { for (int k = 1; k <= 3; k++) GlowOval(c, k * 10.0f, k * 10.0f, ColorAlpha(WHITE, 0.33f), ColorAlpha(WHITE, 0)); }
        else if (i >= PIC_PEBBLE)  PaintPebble(c, i - PIC_PEBBLE);
        else if (i >= PIC_CRATER)  PaintCrater(c, i - PIC_CRATER);
        else if (i >= PIC_BOULDER) PaintBoulder(c, i - PIC_BOULDER);
        else                       PaintCrystals(c, i);
    }
}

/* Drawn with BLEND_ALPHA_PREMULTIPLY: a tint with no alpha adds light instead of covering. */
static void Pic(int i, Vector2 at, float scale, bool flip, Color tint)
{
    /* small things only cover the middle of their cell: skip the empty edges, which cost time too */
    int half = i >= PIC_ICE || i == PIC_GLOW || i < 3 ? CELL / 2 : i >= PIC_PEBBLE ? 14 : i >= PIC_CRATER ? 20 : i >= PIC_BOULDER ? 28 : 21;
    float cx = (i % COLS + 0.5f) * CELL * SHARP, cy = (i / COLS + 0.5f) * CELL * SHARP, s = half * SHARP - 0.5f, d = s / SHARP * scale;
    DrawTexturePro(atlas, (Rectangle){ cx - s, cy - s, flip ? -s * 2 : s * 2, s * 2 }, (Rectangle){ at.x - d, at.y - d, d * 2, d * 2 },
                   (Vector2){ 0 }, 0, tint);
}

static Color Light(Color c, float k) { return (Color){ (unsigned char)(c.r * k), (unsigned char)(c.g * k), (unsigned char)(c.b * k), 0 }; }

void GroundLoad(void)
{
    shader = LoadShaderFromMemory(NULL, GROUND_FS);
    ready = IsShaderValid(shader) && shader.id != rlGetShaderIdDefault();
    if (ready) {
        locOffset = GetShaderLocation(shader, "offset");
        locBumps = GetShaderLocation(shader, "bumps");
        static float bumps[256 * 256];
        for (int i = 0; i < 256 * 256; i++) bumps[i] = (Hash2(i % 256, i / 256, 9) & 0xffff) / 65535.0f;
        Image img = { .data = bumps, .width = 256, .height = 256, .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R32 };
        bumpTex = LoadTextureFromImage(img);
        SetTextureFilter(bumpTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(bumpTex, TEXTURE_WRAP_REPEAT);
        canvas = rlLoadFramebuffer();
    }
    Image img = GlowImage(COLS * CELL * SHARP, ROWS * CELL * SHARP, SHARP, PaintAtlas, NULL);
    ImageAlphaPremultiply(&img);
    atlas = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&atlas);
    SetTextureFilter(atlas, TEXTURE_FILTER_TRILINEAR);
}

static void ForgetPieces(void)
{
    for (int i = 0; i < MAX_PIECES; i++) if (pieces[i].tex.id) UnloadTexture(pieces[i].tex);
    memset(pieces, 0, sizeof pieces);
}

void GroundUnload(void)
{
    ForgetPieces();
    if (ready) { rlUnloadFramebuffer(canvas); UnloadShader(shader); UnloadTexture(bumpTex); }
    if (haveTiles) UnloadTexture(tileTex);
    UnloadTexture(atlas);
    ready = haveTiles = false;
}

/* The tile map only changes when a new world is made. */
static void SendTiles(const World *w)
{
    if (haveTiles && tilesSeed == w->seed) return;
    ForgetPieces();
    if (!haveTiles) {
        Image img = { .data = (void *)w->tiles, .width = MAP_W, .height = MAP_H, .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_GRAYSCALE };
        tileTex = LoadTextureFromImage(img);
    } else {
        UpdateTexture(tileTex, w->tiles);
    }
    haveTiles = true;
    tilesSeed = w->seed;
}

/* The piece at (x, y), painted `px` pixels wide if it isn't there yet. `painted` says if it had to be. */
static const Piece *GetPiece(const World *w, int x, int y, int px, bool *painted)
{
    Piece *old = &pieces[0];
    *painted = false;
    for (int i = 0; i < MAX_PIECES; i++) {
        Piece *p = &pieces[i];
        if (p->tex.id && p->x == x && p->y == y && p->tex.width == px) { p->used = frame; return p; }
        if (old->tex.id && (!p->tex.id || p->used < old->used)) old = p;
    }
    *painted = true;
    if (old->tex.id && old->tex.width != px) { UnloadTexture(old->tex); old->tex.id = 0; }
    if (!old->tex.id) {
        old->tex = (Texture2D){ rlLoadTexture(NULL, px, px, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1), px, px, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        SetTextureFilter(old->tex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(old->tex, TEXTURE_WRAP_CLAMP);
    }
    old->x = x; old->y = y; old->used = frame;

    rlFramebufferAttach(canvas, old->tex.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    BeginTextureMode((RenderTexture2D){ .id = canvas, .texture = old->tex });
    ClearBackground(BLANK);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    BeginShaderMode(shader);
    Vector2 offset = { (float)(w->seed % 499u), (float)((w->seed / 499u) % 499u) };
    SetShaderValue(shader, locOffset, &offset, SHADER_UNIFORM_VEC2);
    SetShaderValueTexture(shader, locBumps, bumpTex);
    DrawTexturePro(tileTex, (Rectangle){ x * PIECE, y * PIECE, PIECE, PIECE }, (Rectangle){ 0, 0, px, px }, (Vector2){ 0 }, 0, WHITE);
    EndShaderMode();
    EndBlendMode();
    EndTextureMode();
    return old;
}

/* Which pieces the camera sees, and how sharp they should be. */
static void View(Camera2D cam, int sw, int sh, int *x0, int *y0, int *x1, int *y1, int *px)
{
    const float side = PIECE * TILE;
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam), br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    *x0 = (int)floorf(tl.x / side); *y0 = (int)floorf(tl.y / side);
    *x1 = (int)floorf(br.x / side); *y1 = (int)floorf(br.y / side);
    *px = cam.zoom > 0.8f ? PIECE * TILE * 3 / 2 : PIECE * TILE * 3 / 4;
}

void GroundPrepare(const World *w, Camera2D cam, int sw, int sh)
{
    if (!ready) return;
    SendTiles(w);
    frame++;
    int x0, y0, x1, y1, px;
    bool painted, busy = false;
    View(cam, sw, sh, &x0, &y0, &x1, &y1, &px);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) { GetPiece(w, x, y, px, &painted); busy |= painted; }
    if ((x1 - x0 + 3) * (y1 - y0 + 3) > MAX_PIECES) return;
    /* one piece just out of sight each frame, so it is ready before anyone gets there */
    for (int y = y0 - 1; y <= y1 + 1 && !busy; y++) for (int x = x0 - 1; x <= x1 + 1 && !busy; x++) GetPiece(w, x, y, px, &busy);
}

bool GroundShowsSpace(const World *w, Camera2D cam, int sw, int sh)
{
    if (!ready) return true;
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam), br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    int x1 = (int)floorf(br.x / TILE) + 1, y1 = (int)floorf(br.y / TILE) + 1;
    for (int y = (int)floorf(tl.y / TILE) - 1; y <= y1; y++)
        for (int x = (int)floorf(tl.x / TILE) - 1; x <= x1; x++)
            if (WorldTileAt(w, x, y) <= T_NEBULA) return true;
    return false;
}

/* A beacon: a carved stone with a floating light that goes quiet once you've found it. */
static void DrawBeacon(Vector2 p, bool found, float t)
{
    const Color mint = { 159, 232, 219, 255 }, edge = { 22, 40, 48, 255 };
    Color lite = found ? Rgb(104, 128, 132) : Rgb(186, 214, 212), dark = found ? Rgb(58, 76, 82) : Rgb(98, 130, 134);
    float pulse = 0.6f + 0.4f * sinf(t * 3.0f);
    Vector2 orb = { p.x, p.y - 31 + (found ? 3 : sinf(t * 2.0f) * 2.0f) };
    Shade((Vector2){ p.x + 2, p.y + 9 }, 26, 10, 0.7f);
    if (!found) {
        BeginBlendMode(BLEND_ADDITIVE);
        GlowOval((Vector2){ p.x, p.y + 4 }, 46, 24, ColorAlpha(mint, 0.16f * pulse), BLANK);   /* light on the ground */
        GlowOval(orb, 34, 34, ColorAlpha(mint, 0.45f * pulse), BLANK);
        BeginBlendMode(BLEND_ALPHA);
    }
    Vector2 foot[8] = { { p.x - 14, p.y + 8 }, { p.x - 14, p.y + 1 }, { p.x - 11, p.y - 2 }, { p.x + 11, p.y - 2 }, { p.x + 14, p.y + 1 }, { p.x + 14, p.y + 8 }, { p.x + 11, p.y + 11 }, { p.x - 11, p.y + 11 } };
    Poly(foot, 8, (Vector2){ p.x - 3, p.y + 1 }, GlowMix(lite, dark, 0.35f), dark, edge, 1.4f);
    Vector2 post[6] = { { p.x - 8, p.y + 3 }, { p.x - 6, p.y - 18 }, { p.x - 3, p.y - 22 }, { p.x + 3, p.y - 22 }, { p.x + 6, p.y - 18 }, { p.x + 8, p.y + 3 } };
    Poly(post, 6, (Vector2){ p.x - 3, p.y - 10 }, lite, dark, edge, 1.4f);
    Color rune = found ? Rgb(66, 88, 92) : ColorAlpha(Rgb(60, 176, 164), 0.6f + 0.4f * pulse);
    DrawRing((Vector2){ p.x, p.y - 11 }, 2.2f, 3.6f, 0, 360, 20, rune);   /* a carved drop of dew */
    DrawLineEx((Vector2){ p.x, p.y - 6 }, (Vector2){ p.x, p.y - 1 }, 1.4f, rune);
    DrawCircleV(orb, 7.2f, found ? edge : Rgb(48, 130, 126));
    GlowOval((Vector2){ orb.x - 1, orb.y - 1 }, 6, 6, found ? Rgb(120, 146, 148) : WHITE, found ? Rgb(82, 106, 110) : mint);
    DrawCircleV((Vector2){ orb.x - 2.2f, orb.y - 2.4f }, 1.5f, ColorAlpha(WHITE, found ? 0.35f : 0.95f));
    if (!found)
        for (int k = 0; k < 3; k++) {
            float a = t * 1.3f + k * 2.1f;
            DrawCircleV((Vector2){ orb.x + cosf(a) * 13, orb.y + sinf(a) * 5 }, 1.2f, ColorAlpha(WHITE, 0.8f));
        }
}

void GroundDraw(const World *w, Camera2D cam, int sw, int sh)
{
    if (!ready) { WorldDraw(w, cam, sw, sh); return; }   /* a graphics card that can't: the plain ground */
    Vector2 tl = GetScreenToWorld2D((Vector2){ 0, 0 }, cam);
    Vector2 br = GetScreenToWorld2D((Vector2){ (float)sw, (float)sh }, cam);
    int x0 = (int)floorf(tl.x / TILE) - 1, y0 = (int)floorf(tl.y / TILE) - 1;
    int x1 = (int)floorf(br.x / TILE) + 1, y1 = (int)floorf(br.y / TILE) + 2;
    float t = (float)GetTime();

    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    const Color mint = { 120, 235, 215, 255 }, pink = { 240, 130, 215, 255 };
    int px0, py0, px1, py1, px;
    View(cam, sw, sh, &px0, &py0, &px1, &py1, &px);
    for (int i = 0; i < MAX_PIECES; i++) {
        const Piece *p = &pieces[i];
        if (!p->tex.id || p->tex.width != px || p->x < px0 || p->x > px1 || p->y < py0 || p->y > py1) continue;
        const float side = PIECE * TILE;
        DrawTexturePro(p->tex, (Rectangle){ 0, 0, (float)px, (float)-px }, (Rectangle){ p->x * side, p->y * side, side, side }, (Vector2){ 0 }, 0, WHITE);
    }
    for (int pass = 0; pass < 2; pass++)   /* flat things first, then what stands up, back to front */
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                Tile tile = WorldTileAt(w, x, y);
                if (tile == T_VOID) continue;
                unsigned h = Hash2(x, y, w->seed);
                Vector2 mid = { x * TILE + 16.0f, y * TILE + 16.0f };
                if (tile == T_NEBULA) {   /* light breathing in the gas */
                    if (pass == 0 && h % 5 == 0)
                        Pic(PIC_GLOW, (Vector2){ mid.x + sinf(t * 0.3f + h % 31) * 10, mid.y }, 1.6f, false,
                            Light(h % 3 ? mint : pink, 0.05f + 0.05f * sinf(t * 0.7f + h % 31)));
                    continue;
                }
                Vector2 at = { mid.x + (float)((h >> 8) % 13) - 6, mid.y + (float)((h >> 16) % 11) - 5 };
                bool flip = (h >> 5) & 1;
                if (pass == 0) {
                    if (tile == T_REGOLITH && h % 9 == 0) Pic(PIC_CRATER + (h >> 24) % 3, at, 1, flip, WHITE);
                    else if ((tile == T_REGOLITH || tile == T_DUST) && h % 11 == 1) Pic(PIC_PEBBLE + (h >> 24) % 2, at, 1, flip, WHITE);
                    else if (tile != T_METEOR && h % 8 == 2) {   /* a drop of dew, twinkling */
                        float tw = 0.5f + 0.5f * sinf(t * 1.7f + (h % 63) * 0.1f);
                        Pic(PIC_GLOW, at, 0.22f, false, Light(mint, 0.35f + 0.5f * tw));
                        Pic(PIC_GLOW, at, 0.06f, false, Light(WHITE, 0.6f + 0.4f * tw));
                    }
                    continue;
                }
                if (tile == T_METEOR) {
                    unsigned char v = (unsigned char)(205 + (h >> 12) % 51);   /* no two quite alike */
                    int k = (h >> 24) % 9 == 0 ? 0 : 1 + (h >> 24) % 3;
                    Pic(PIC_BOULDER + k, (Vector2){ mid.x + (at.x - mid.x) * 0.8f, mid.y + (at.y - mid.y) * 0.7f - 2 },
                        0.95f + (float)((h >> 18) % 32) / 90.0f, flip, (Color){ v, v, v, 255 });
                } else if (tile == T_CRYSTAL) {
                    unsigned roll = (h >> 20) % 16;
                    int k = roll < 2 ? 0 : roll < 4 ? 1 : roll < 5 ? 2 : roll < 8 ? 3 : roll < 11 ? 4 : 5;
                    Pic(PIC_CRYSTAL + k, (Vector2){ at.x, at.y - 6 }, 1, flip, k < 3 ? (Color){ 205, 205, 205, 255 } : (Color){ 180, 180, 180, 255 });
                    if (k > 2) continue;
                    float pulse = 0.5f + 0.5f * sinf(t * 2.0f + (h % 53));
                    Pic(PIC_GLOW, (Vector2){ at.x, at.y - 8 }, 1.0f, false, Light(k == 2 ? pink : mint, 0.08f + 0.2f * pulse));
                    float tw = fmodf(t * 0.35f + (h % 97) / 97.0f, 1.0f);   /* now and then a glint at the tip */
                    if (tw < 0.12f) Pic(PIC_GLOW, (Vector2){ at.x, at.y - 20 }, 0.3f, false, Light(WHITE, sinf(tw / 0.12f * PI)));
                }
            }
    EndBlendMode();

    for (int i = 0; i < w->shrineCount; i++) {
        const Shrine *s = &w->shrines[i];
        if (s->pos.x < tl.x - 50 || s->pos.x > br.x + 50 || s->pos.y < tl.y - 50 || s->pos.y > br.y + 70) continue;
        DrawBeacon(s->pos, s->found, t + i);
    }
}

void GroundDrawBlock(int kind, float x, float y, unsigned h, float alpha)
{
    static const int FIRST[BLOCK_KINDS] = { PIC_ICE, PIC_STONE, PIC_HEDGE }, COUNT[BLOCK_KINDS] = { 2, 2, 4 };
    if (kind < 0 || kind >= BLOCK_KINDS) return;
    unsigned char a = (unsigned char)(Clamp(alpha, 0, 1) * 255);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    Pic(FIRST[kind] + (int)(h % (unsigned)COUNT[kind]), (Vector2){ x + TILE / 2, y + TILE / 2 }, 1, false, (Color){ a, a, a, a });
    EndBlendMode();
}
