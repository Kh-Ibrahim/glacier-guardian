/**
 * earth.c - draws an Earth-like map from random noise.
 *
 * 1. Height: several layers of smooth noise, from continents down to
 *    small hills. Ridged noise adds mountain chains.
 * 2. Day picture: colour from height and moisture, then light from
 *    the upper left, so that mountains get a bright and a dark side.
 * 3. Night picture: moonlit ground with clusters of city lights.
 * The map repeats every MAP_H rows, so it can scroll for ever.
 */
#include "earth.h"

#include <math.h>
#include <stddef.h>
#include "gfx.h"

#define SEA 0.50f                       /* water below this height */

static uint16_t *day, *night;
static int16_t *height;                 /* height x 16384 */

static uint32_t hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float corner(int cx, int cy, int cell)
{
    int rows = MAP_H / cell;
    return (float)(hash2(cx + cell * 57, cy % rows) & 1023) / 1023.0f;
}

/* smooth noise 0..1; "cell" is the size of its shapes in pixels */
static float noise(float x, float y, int cell)
{
    x = x / (float)cell + 4.0f;         /* + 4: stay positive */
    y = y / (float)cell + (float)(MAP_H / cell);
    int cx = (int)x, cy = (int)y;
    float fx = x - (float)cx, fy = y - (float)cy;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    float a = corner(cx, cy, cell), b = corner(cx + 1, cy, cell);
    float c = corner(cx, cy + 1, cell), d = corner(cx + 1, cy + 1, cell);
    a += (b - a) * fx;
    c += (d - c) * fx;
    return a + (c - a) * fy;
}

/* sharp crests where the noise crosses its middle value */
static float ridge(float x, float y, int cell)
{
    float v = 1.0f - fabsf(2.0f * noise(x, y, cell) - 1.0f);
    return v * v;
}

static float make_height(int px, int py)
{
    /* bend the coordinates a little: coasts look less regular */
    float x = (float)px, y = (float)py;
    float wx = noise(x + 90.0f, y, 64) - 0.5f;
    float wy = noise(x + 300.0f, y, 64) - 0.5f;
    x += 46.0f * wx;
    y += 46.0f * wy;

    float h = 0.62f * noise(x, y, 128) + 0.22f * noise(x, y, 48) +
              0.10f * noise(x, y, 16) + 0.06f * noise(x, y, 8);
    float land = (h - SEA - 0.02f) * 7.0f;     /* no peaks at the coast */
    if (land > 0.0f) {
        if (land > 1.0f) land = 1.0f;
        h += land * (0.22f * ridge(x, y, 64) * ridge(x + 40, y, 32) +
                     0.06f * ridge(x, y, 16));
    }
    return h;
}

typedef struct { float r, g, b; } Colour_t;

static Colour_t mix(Colour_t a, Colour_t b, float t)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return (Colour_t){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                      a.b + (b.b - a.b) * t};
}

/* 16-bit colour; the pattern hides the steps between two shades */
static uint16_t pack(Colour_t c, int x, int y)
{
    static const uint8_t bayer[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    float d = (float)bayer[y & 3][x & 3] * 0.5f;
    int r = (int)(c.r + d), g = (int)(c.g + d * 0.5f), b = (int)(c.b + d);
    if (r < 0) r = 0;
    if (g < 0) g = 0;
    if (b < 0) b = 0;
    return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

static Colour_t surface(float h, float wet)
{
    static const Colour_t deep = {6, 26, 66}, sea = {14, 62, 116},
        shelf = {44, 136, 156}, sand = {188, 172, 128},
        forest = {40, 86, 44}, grass = {92, 118, 56}, dry = {166, 140, 92},
        rock = {118, 98, 80}, peak = {164, 160, 158};

    if (h < SEA) {
        float depth = (SEA - h) / 0.30f;
        Colour_t c = mix(sea, deep, depth * 1.4f);
        return mix(shelf, c, depth * 9.0f);    /* shallow water */
    }
    float up = (h - SEA) / 0.36f;
    Colour_t low = wet > 0.5f ? mix(grass, forest, (wet - 0.5f) * 5.0f)
                              : mix(grass, dry, (0.5f - wet) * 5.0f);
    Colour_t c = mix(sand, low, up * 28.0f);
    c = mix(c, rock, (up - 0.34f) * 3.2f);
    return mix(c, peak, (up - 0.84f) * 4.0f);
}

/* add a warm light to the night picture */
static void glow(int x, int y, int r, int g, int b)
{
    if (x < 0 || x >= PLAY_W) return;
    uint16_t *p = &night[(y + MAP_H) % MAP_H * PLAY_W + x];
    r += (*p >> 11) << 3;
    g += (*p >> 5 & 63) << 2;
    b += (*p & 31) << 3;
    *p = RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

/* one place in each 56 x 48 field may hold a city, on low land */
static void city(int cx, int cy)
{
    uint32_t s = hash2(cx + 700, cy);
    int x = cx * 56 + (int)(s % 56), y = cy * 48 + (int)(s / 64 % 48);
    if (x >= PLAY_W) return;
    float h = (float)height[y * PLAY_W + x] / 16384.0f;
    if (h < SEA + 0.01f || h > SEA + 0.16f) return;

    int size = 5 + (int)(s >> 20 & 7);
    for (int j = -2 * size; j <= 2 * size; j++)
        for (int i = -2 * size; i <= 2 * size; i++) {
            float d = sqrtf((float)(i * i + j * j)) / (float)(2 * size);
            if (d >= 1.0f) continue;
            float v = (1.0f - d) * (1.0f - d);
            glow(x + i, y + j, (int)(46 * v), (int)(28 * v), (int)(6 * v));
        }
    for (int k = 0; k < size * 9; k++) {        /* streets and houses */
        uint32_t q = hash2(x + k, y + 5000);
        float a = (float)(q & 1023) * 0.006136f;
        float d = (float)(q >> 10 & 1023) / 1023.0f;
        d = d * d * 1.9f * (float)size;
        int lx = x + (int)(d * cosf(a)), ly = y + (int)(d * sinf(a));
        if (lx < 0 || lx >= PLAY_W) continue;
        int row = (ly + MAP_H) % MAP_H;
        if (height[row * PLAY_W + lx] < (int)(SEA * 16384)) continue;
        glow(lx, ly, 190, 140, 60);
    }
}

void Earth_Build(uint16_t *memory, void (*progress)(int percent))
{
    day = memory;
    night = day + PLAY_W * MAP_H;
    height = (int16_t *)(night + PLAY_W * MAP_H);

    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < PLAY_W; x++)
            height[y * PLAY_W + x] = (int16_t)(make_height(x, y) * 16384);
        if (progress && y % 32 == 0) progress(y * 75 / MAP_H);
    }
    for (int y = 0; y < MAP_H; y++) {
        const int16_t *h0 = &height[y * PLAY_W];
        const int16_t *h1 = &height[(y + MAP_H - 2) % MAP_H * PLAY_W];
        for (int x = 0; x < PLAY_W; x++) {
            float h = (float)h0[x] / 16384.0f;
            float wet = 0.65f * noise((float)x + 500.0f, (float)y, 96) +
                        0.35f * noise((float)x, (float)y, 32);
            Colour_t c = surface(h, wet);
            if (h >= SEA) {                     /* light from upper left */
                float slope = (float)(h0[x] - h1[x < 2 ? 0 : x - 2]) / 16384.0f;
                float light = 0.96f + 7.0f * slope;
                if (light < 0.45f) light = 0.45f;
                if (light > 1.45f) light = 1.45f;
                c.r *= light;
                c.g *= light;
                c.b *= light;
            }
            day[y * PLAY_W + x] = pack(c, x, y);
            c = (Colour_t){c.r * 0.13f + 2, c.g * 0.16f + 4, c.b * 0.22f + 12};
            night[y * PLAY_W + x] = pack(c, x, y);
        }
        if (progress && y % 32 == 0) progress(75 + y * 25 / MAP_H);
    }
    for (int cy = 0; cy < MAP_H / 48; cy++)
        for (int cx = 0; cx < 7; cx++) city(cx, cy);
}

const uint16_t *Earth_Row(int row, int at_night)
{
    return (at_night ? night : day) + row * PLAY_W;
}
