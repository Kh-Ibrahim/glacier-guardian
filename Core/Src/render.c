/**
 * render.c - draws the game from a copy of its state.
 *
 * Order: ground map, glaciers, ground station, satellite, rocket stage,
 * debris, messages, instrument panel, menus. The ground was drawn once
 * at start-up (earth.c); each frame only copies rows of it.
 */
#include "render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "earth.h"
#include "gfx.h"

#define WHITE  RGB(255, 255, 255)
#define GREY   RGB(150, 160, 175)
#define PANEL  RGB(14, 20, 34)
#define EDGE   RGB(60, 80, 110)
#define GREEN  RGB(70, 220, 120)
#define AMBER  RGB(255, 185, 50)
#define RED    RGB(255, 80, 70)
#define CYAN   RGB(90, 210, 255)


/* the album: real glaciers of the Karakoram */
static const struct { const char *name, *fact; } album[NAMED_COUNT] = {
    {"SIACHEN", "76 km, longest of the Karakoram"},
    {"BIAFO",   "With Hispar a 120 km ice route"},
    {"BALTORO", "Source of the Braldo river"},
    {"BATURA",  "57 km long, in upper Hunza"},
    {"PASSU",   "Ends beside Passu village"},
    {"SHISPER", "Its 2022 flood broke a bridge"}};

/* ---------------- Ground ---------------- */

static void draw_ground(const Game_t *g)
{
    const float soft = 56.0f;           /* width of the twilight */
    /* behind the title the Earth turns slowly, by day */
    float dist = g->screen == GS_TITLE ? 350.0f + fmodf(g->time * 9.0f, 400.0f) : g->dist;
    /* after a hit the ground jumps a few pixels */
    float shake = g->shake > 0 ? 6.0f * g->shake * sinf(g->shake * 70.0f) : 0.0f;

    for (int y = 0; y < PLAY_H; y++) {
        float w = dist + (float)(SAT_Y - y) + ORBIT_LEN + shake;
        const uint16_t *day = Earth_Row((int)w % MAP_H, 0);
        const uint16_t *night = Earth_Row((int)w % MAP_H, 1);
        uint16_t *out = Gfx_Row(y);

        /* light: 0 = night, 32 = day, between = sunrise or sunset */
        float p = fmodf(w, ORBIT_LEN);
        float light = p < DAY_LEN ? fminf(p, DAY_LEN - p) / soft : 0.0f;
        int level = light >= 1.0f ? 32 : (int)(light * 32.0f);

        if (level == 32) memcpy(out, day, PLAY_W * 2);
        else if (level == 0) memcpy(out, night, PLAY_W * 2);
        else {
            /* the low sun colours the ground orange */
            int warm = (level < 16 ? level : 32 - level) * 5 / 8;
            for (int x = 0; x < PLAY_W; x++)
                out[x] = Gfx_Mix(Gfx_Mix(night[x], day[x], level), RGB(255, 120, 50), warm);
        }
    }
}

/* ---------------- Objects ---------------- */

/* A glacier is an ice mountain with 12 corners, shaped by its seed.
   Each side is lit by its direction, with the sun in the upper left. */
static void draw_glacier(const Game_t *g, const Glacier_t *gl)
{
    enum { N = 12 };
    static const int8_t cs[N] = {64, 55, 32, 0, -32, -55, -64, -55, -32, 0, 32, 55};
    int x = (int)gl->x, y = (int)Game_ScreenY(g, gl->w), r = (int)gl->r;
    bool day = Game_IsDay(gl->w);
    int px[N], py[N], qx[N], qy[N], sx[N], sy[N];

    for (int i = 0; i < N; i++) {
        int rr = r * (74 + (int)((gl->seed >> (i * 2)) & 3) * 11);
        int dx = rr * cs[i] / 5800, dy = rr * cs[(i + 9) % N] / 6400;
        px[i] = x + dx;                                    /* foot */
        py[i] = y + dy;
        qx[i] = x - 2 + dx * 46 / 100;                     /* edge of the top */
        qy[i] = y - 3 + dy * 46 / 100;
        sx[i] = x + 5 + dx * 108 / 100;                    /* shadow */
        sy[i] = y + 6 + dy * 108 / 100;
    }
    if (day) Gfx_ShadowPoly(sx, sy, N);
    for (int i = 0; i < N; i++) {
        int j = (i + 1) % N;
        /* -20 (away from the sun) .. 20 (facing it) */
        int facing = -(cs[i] + cs[j] + cs[(i + 9) % N] + cs[(j + 9) % N]) * 20 / 180;
        int t = 16 + facing + (int)((gl->seed >> (i + 5)) & 3) * 2 - 3;
        uint16_t c = Gfx_Mix(RGB(62, 126, 176), RGB(236, 248, 255), t < 0 ? 0 : (t > 32 ? 32 : t));
        int fx[4] = {px[i], px[j], qx[j], qx[i]}, fy[4] = {py[i], py[j], qy[j], qy[i]};
        Gfx_FillPoly(fx, fy, 4, day ? c : Gfx_Mix(c, RGB(8, 16, 44), 23));
    }
    Gfx_FillPoly(qx, qy, N, day ? RGB(240, 250, 255) : RGB(74, 90, 122));
    /* crevasses: blue cracks on the shaded side of the top */
    uint16_t line = day ? RGB(120, 184, 222) : RGB(40, 56, 88);
    for (int i = 0; i < 3; i++) {
        int k = (int)((gl->seed >> (8 + i * 3)) & 7), yy = y - r / 4 + i * r / 5;
        Gfx_Line(x - r / 4, yy + k / 2, x, yy - 1, line);
        Gfx_Line(x, yy - 1, x + r / 5, yy + 3 - k / 3, line);
    }
    if (gl->lake) {                          /* swollen lake and village */
        bool on = gl->taken || ((int)(g->time * 6) & 1);
        uint16_t ring = gl->taken ? GREEN : (on ? RED : AMBER);
        Gfx_FillCircle(x + 3, y + 5, r / 2, day ? RGB(20, 110, 150) : RGB(5, 28, 40));
        Gfx_FillCircle(x + 2, y + 4, r / 2 - 3, day ? RGB(50, 190, 210) : RGB(12, 48, 54));
        for (int i = 0; i < 3; i++) {
            int hx = x - 22 + i * 18, hy = y + r + 7 + (i & 1) * 5;
            Gfx_FillRect(hx, hy, 9, 7, RGB(235, 220, 190));
            for (int k = 0; k < 4; k++) Gfx_HLine(hx + 3 - k, hy - 4 + k, 3 + 2 * k, RGB(200, 70, 50));
        }
        Gfx_Circle(x, y, r + 5, ring);
        Gfx_Circle(x, y, r + 6, ring);
        if (!gl->taken) {
            Gfx_Shade(x - 32, y - r - 24, 64, 17);
            Gfx_TextCentred(x, y - r - 22, "LAKE!", &Font16, on ? WHITE : AMBER);
        }
    }
    if (gl->name >= 0) {                                   /* real glacier */
        const uint16_t gold = RGB(255, 210, 70);
        int k = (int)(g->time * 4) & 1;
        Gfx_Circle(x, y, r + 4 + k, gold);
        Gfx_Circle(x, y, r + 5 + k, gold);
        const char *name = album[gl->name].name;
        int w = (int)strlen(name) * Font12.Width + 8;
        Gfx_Shade(x - w / 2, y - r - 20, w, 14);
        Gfx_TextCentred(x, y - r - 19, name, &Font12, gold);
    }
    if (gl->urgent && !gl->taken) {                        /* breaking up */
        uint16_t w = ((int)(g->time * 6) & 1) ? RED : AMBER;
        Gfx_Circle(x, y, r + 5, w);
        Gfx_Circle(x, y, r + 6, w);
        Gfx_TextCentred(x, y - 5, "x2", &Font16, day ? RGB(200, 40, 30) : w);
    }
    if (gl->taken) {                                       /* tick mark */
        for (int k = 0; k < 3; k++) {
            Gfx_Line(x - 9, y + k, x - 3, y + 6 + k, RGB(0, 140, 70));
            Gfx_Line(x - 3, y + 6 + k, x + 10, y - 8 + k, RGB(0, 140, 70));
        }
    }
}

static void draw_station(const Game_t *g)
{
    int x = (int)g->station.x, y = (int)Game_ScreenY(g, g->station.w);

    Gfx_Circle(x, y, 85, g->linked ? GREEN : Gfx_Dim(GREEN));
    Gfx_Circle(x, y, 84, g->linked ? GREEN : Gfx_Dim(GREEN));
    int sx[4] = {x - 12, x + 14, x + 24, x - 2}, sy[4] = {y + 12, y + 12, y + 20, y + 20};
    Gfx_ShadowPoly(sx, sy, 4);
    Gfx_FillRect(x - 13, y + 3, 26, 10, RGB(206, 210, 216));       /* house */
    Gfx_FillRect(x - 13, y + 3, 26, 3, RGB(240, 244, 248));
    Gfx_FillRect(x + 5, y + 6, 8, 7, RGB(150, 156, 168));
    for (int i = 0; i < 3; i++) Gfx_FillRect(x - 10 + i * 5, y + 8, 3, 3, RGB(60, 120, 170));
    Gfx_FillRect(x - 2, y - 5, 4, 9, GREY);                        /* mast */
    Gfx_FillCircle(x, y - 10, 10, RGB(150, 160, 176));             /* dish */
    Gfx_FillCircle(x - 1, y - 11, 9, WHITE);
    Gfx_FillCircle(x + 1, y - 10, 7, RGB(196, 206, 220));
    Gfx_FillCircle(x + 2, y - 9, 4, RGB(160, 174, 196));
    Gfx_Line(x, y - 10, x + 6, y - 17, RED);
    Gfx_FillCircle(x + 6, y - 17, 1, RED);
}

static void draw_debris(const Debris_t *d)
{
    int x = (int)d->x, y = (int)d->y, px[6], py[6];

    if (d->bounced) {                                      /* on its way back */
        Gfx_FillCircle(x, y, (int)d->r + 4, RGB(120, 70, 220));
        Gfx_Line(x, y, x - (int)(d->vx / 8), y - (int)(d->vy / 8), RGB(200, 160, 255));
        Gfx_Line(x + 2, y, x + 2 - (int)(d->vx / 8), y - (int)(d->vy / 8), RGB(200, 160, 255));
    }

    /* an uneven six-sided piece that turns, brighter to the upper left */
    for (int i = 0; i < 6; i++) {
        float a = d->rot + i * 1.0472f;
        float r = d->r * ((i & 1) ? 0.9f : 1.25f);
        px[i] = x + (int)(r * cosf(a));
        py[i] = y + (int)(r * sinf(a));
    }
    for (int i = 0; i < 6; i++) {
        int j = (i + 1) % 6;
        int fx[3] = {x, px[i], px[j]}, fy[3] = {y, py[i], py[j]};
        int t = 16 - (px[i] + px[j] - 2 * x + py[i] + py[j] - 2 * y) * 6 / (int)d->r;
        Gfx_FillPoly(fx, fy, 3, Gfx_Mix(RGB(66, 58, 60), RGB(214, 204, 196), t < 0 ? 0 : (t > 32 ? 32 : t)));
    }
    for (int i = 0; i < 6; i++)                            /* warning rim */
        Gfx_Line(px[i], py[i], px[(i + 1) % 6], py[(i + 1) % 6], RGB(255, 140, 70));
}

static void draw_satellite(const Game_t *g)
{
    int x = (int)g->sat_x, y = SAT_Y;
    bool sun = Game_IsDay(g->dist);

    if (g->linked && (g->mem_used || g->flood.show > 2.5f)) {   /* radio */
        int sx = (int)g->station.x, sy = (int)Game_ScreenY(g, g->station.w);
        for (int k = -1; k <= 1; k++) Gfx_Line(x + k, y, sx + k, sy - 8, GREEN);
    }

    /* four corners appear when a photo of the ice would be good */
    bool aim = g->flash > 0;
    for (int i = 0; i < MAX_GLACIERS && sun; i++) {
        const Glacier_t *gl = &g->glacier[i];
        float dx = gl->x - g->sat_x, dy = gl->w - g->dist;
        if (gl->active && !gl->taken &&
            dx * dx + dy * dy < gl->r * gl->r * 0.6f) aim = true;
    }
    uint16_t cam = g->flash > 0 ? WHITE : GREEN;
    for (int sx = -1; aim && sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            int cx = x + sx * 40, cy = y + sy * 30;
            Gfx_HLine(sx < 0 ? cx : cx - 9, cy, 10, cam);
            Gfx_VLine(cx, sy < 0 ? cy : cy - 9, 10, cam);
        }

    if (g->focus > 0.12f) {                            /* focus ring */
        float f = g->focus / FOCUS_LATE;
        int fr = 24 + (int)(56.0f * (1.0f - f));
        bool sharp = Game_InFocus(g);
        uint16_t c = sharp ? GREEN : WHITE;
        for (int k = 0; k < (sharp ? 4 : 2); k++) Gfx_Circle(x, y, fr + k, c);
        if (sharp) {
            Gfx_Shade(x - 42, y - 62, 84, 18);
            Gfx_TextCentred(x, y - 60, "LET GO!", &Font16, GREEN);
        }
    }

    if (sun) {                                         /* shadow on the ground */
        int hx[4] = {x - 15, x + 39, x + 39, x - 15}, hy[4] = {y + 13, y + 13, y + 24, y + 24};
        int bx[4] = {x + 3, x + 21, x + 21, x + 3}, by[4] = {y + 25, y + 25, y + 30, y + 30};
        Gfx_ShadowPoly(hx, hy, 4);
        Gfx_ShadowPoly(bx, by, 4);
    }

    /* blink while it cannot be hit again */
    if (g->invuln > 0 && ((int)(g->invuln * 10) & 1)) return;

    if (g->sat_dir != 0) {                             /* thruster */
        int fx = x - (int)g->sat_dir * 11;
        Gfx_FillCircle(fx, y + 13, 3, AMBER);
        Gfx_FillCircle(fx - (int)g->sat_dir * 5, y + 13, 2, RED);
    }
    for (int s = -1; s <= 1; s += 2) {                 /* solar panels */
        int px = s < 0 ? x - 33 : x + 13;
        Gfx_FillRect(s < 0 ? x - 13 : x + 10, y - 1, 4, 3, RGB(200, 205, 215));
        Gfx_FillRect(px, y - 8, 21, 16, RGB(214, 222, 234));
        for (int i = 0; i < 6; i++) {                  /* six cells, one glint */
            int cx = px + 1 + i % 3 * 7 - i % 3 / 2, cy = y - 7 + i / 3 * 7;
            uint16_t c = sun ? RGB(34, 82, 190) : RGB(22, 40, 92);
            Gfx_FillRect(cx, cy, 6, 6 + i / 3, c);
            Gfx_Line(cx, cy + 4, cx + 4, cy, sun ? RGB(96, 160, 245) : RGB(44, 70, 130));
        }
    }
    if (g->shield > 0) {                               /* shield bubble */
        Gfx_Circle(x, y, 38, RGB(210, 180, 255));
        Gfx_Circle(x, y, 37 - ((int)(g->time * 12) & 3), RGB(140, 90, 230));
    }
    Gfx_Button(x - 11, y - 11, 23, 23, RGB(255, 222, 130), RGB(170, 118, 40), RGB(110, 76, 30));
    Gfx_Line(x - 8, y - 4, x - 3, y - 9, RGB(255, 246, 204));       /* gold foil */
    Gfx_Line(x + 4, y + 9, x + 9, y + 3, RGB(228, 178, 84));
    Gfx_FillCircle(x, y, 6, RGB(210, 214, 222));                    /* camera */
    Gfx_FillCircle(x, y, 5, RGB(18, 24, 44));
    Gfx_FillCircle(x, y, 3, RGB(30, 90, 160));
    Gfx_FillCircle(x - 1, y - 1, 1, WHITE);
    Gfx_VLine(x, y - 19, 8, WHITE);                                 /* antenna */
    Gfx_FillCircle(x, y - 20, 1, ((int)(g->time * 2) & 1) ? RED : WHITE);
}

static void draw_pickup(const Game_t *g)
{
    int x = (int)g->pickup.x, y = (int)g->pickup.y;
    uint16_t c = g->pickup.repair ? GREEN : AMBER;

    Gfx_FillCircle(x, y, 12, PANEL);
    Gfx_Circle(x, y, 12, c);
    Gfx_Circle(x, y, 13 + ((int)(g->time * 8) & 3), c);
    if (g->pickup.repair) {                            /* cross */
        Gfx_FillRect(x - 6, y - 2, 13, 5, c);
        Gfx_FillRect(x - 2, y - 6, 5, 13, c);
    } else {                                           /* battery */
        Gfx_FillRect(x - 6, y - 4, 11, 9, c);
        Gfx_FillRect(x + 5, y - 2, 2, 5, c);
    }
}

static void draw_flare(const Game_t *g)
{
    if (g->flare_warn <= 0 && g->flare <= 0) return;
    int l = (int)g->flare_x - SHELTER_HALF, r = (int)g->flare_x + SHELTER_HALF;

    if (g->flare > 0) {                 /* hot streaks outside the zone */
        int shift = (int)(g->flare * 60);
        for (int y = 0; y < PLAY_H; y++) {
            uint16_t *row = Gfx_Row(y);
            for (int x = 0; x < PLAY_W; x++) {
                if (x == l) x = r;
                if (((x + y * 2 + shift * 5) & 15) < 5) row[x] = RGB(255, 170, 60);
                else row[x] |= RGB(120, 30, 0);
            }
        }
    }
    uint16_t c = ((int)(g->time * 8) & 1) ? GREEN : WHITE;
    for (int k = 0; k < 2; k++) {
        Gfx_VLine(l + k, 0, PLAY_H, c);
        Gfx_VLine(r - k, 0, PLAY_H, c);
    }
    Gfx_TextCentred((int)g->flare_x, 60, "SAFE", &Font20, c);
    Gfx_TextCentred((int)g->flare_x, 80, "ZONE", &Font20, c);
}

/* four corners given along (a) and across (b) the rocket stage */
static void stage_part(int x, int y, float c, float s, const int8_t *ab, uint16_t col)
{
    int px[4], py[4];
    for (int i = 0; i < 4; i++) {
        float a = ab[i * 2], b = ab[i * 2 + 1];
        px[i] = x + (int)(a * c - b * s);
        py[i] = y + (int)(a * s + b * c);
    }
    Gfx_FillPoly(px, py, 4, col);
}

static void draw_boss(const Game_t *g)
{
    const Boss_t *b = &g->boss;
    static const int8_t body[8] = {-42, -15, 36, -15, 36, 15, -42, 15},
                        lit[8]  = {-42, -11, 36, -11, 36, -3, -42, -3},
                        dome[8] = {36, -15, 48, -7, 48, 7, 36, 15},
                        band[8] = {-8, -15, 2, -15, 2, 15, -8, 15},
                        flag[8] = {14, -15, 20, -15, 20, 15, 14, 15},
                        bell[8] = {-42, -7, -58, -14, -58, 14, -42, 7};
    int x = (int)b->x, y = (int)b->y;
    float c = cosf(b->rot), s = sinf(b->rot);
    bool hurt = b->hurt > 0 && ((int)(b->hurt * 20) & 1);

    stage_part(x, y, c, s, bell, RGB(90, 84, 84));
    stage_part(x, y, c, s, body, hurt ? RED : RGB(176, 180, 190));
    stage_part(x, y, c, s, dome, hurt ? RED : RGB(120, 124, 136));
    if (!hurt) {
        stage_part(x, y, c, s, lit, RGB(228, 232, 238));
        stage_part(x, y, c, s, band, RGB(70, 74, 88));
        stage_part(x, y, c, s, flag, RGB(200, 90, 50));
    }
    /* strength left */
    for (int i = 0; i < b->hp_max; i++)
        Gfx_FillRect(PLAY_W / 2 - b->hp_max * 11 + i * 22, 34, 19, 6, i < b->hp ? RED : EDGE);
}

static void draw_effects(const Game_t *g)
{
    char s[12];
    for (int i = 0; i < MAX_FX; i++) {
        const Fx_t *f = &g->fx[i];
        if (f->left <= 0) continue;
        float age = 1.0f - f->left;
        int x = (int)f->x, y = (int)f->y;
        if (f->kind == FX_SCORE) {
            snprintf(s, sizeof s, "+%d", f->val);
            Gfx_TextCentred(x, y - 16 - (int)(age * 30), s, &Font20, f->val >= 60 ? AMBER : WHITE);
            continue;
        }
        if (age > 0.6f) continue;
        bool hot = f->kind == FX_BREAK;
        int far = (int)(age * (hot ? 90 : 60));
        for (int k = 0; k < (hot ? 10 : 6); k++) {     /* flying sparks */
            float a = k * 0.628f + i;
            int d = far * (6 + (k * 5 & 3)) / 8;
            Gfx_FillCircle(x + (int)(d * cosf(a)), y + (int)(d * sinf(a)), hot ? 3 : 2,
                           hot ? (k & 1 ? AMBER : RED) : RGB(190, 150, 255));
        }
        if (!hot) Gfx_Circle(x, y, far, RGB(190, 150, 255));
    }
}

/* small picture of the village under the lake; the water rises */
static void draw_flood(const Game_t *g)
{
    const Flood_t *f = &g->flood;
    if (!f->active && f->show <= 0) return;
    enum { X = 268, Y = 40, W = 110, H = 62 };
    char s[24];
    float full = f->active ? 1.0f - f->left / f->total : (f->saved ? 0.35f : 1.0f);
    bool gone = !f->active && !f->saved;

    Gfx_FillRect(X, Y, W, H, RGB(120, 176, 214));                      /* sky */
    for (int i = 0; i < 40; i++) Gfx_VLine(X + 1 + i, Y + 6 + i / 2, H - 7 - i / 2, RGB(96, 104, 120));
    for (int i = 0; i < 12; i++) Gfx_VLine(X + 1 + i, Y + 6 + i / 2, 10 - i / 2, WHITE);   /* ice */
    Gfx_FillRect(X + 1, Y + H - 14, W - 2, 13, RGB(70, 130, 70));      /* meadow */
    int level = (int)(20 * full);                                      /* lake */
    if (!gone) {
        Gfx_FillRect(X + 14, Y + 40 - level, 26, level + 4, RGB(40, 150, 200));
        Gfx_FillRect(X + 40, Y + 18, 5, H - 32, RGB(150, 130, 110));   /* dam */
    }
    for (int i = 0; i < 3; i++) {                                      /* houses */
        int hx = X + 54 + i * 18, hy = Y + 38 + (i & 1) * 4;
        Gfx_FillRect(hx, hy, 12, 10, RGB(240, 224, 190));
        Gfx_FillRect(hx + 4, hy + 4, 4, 6, RGB(110, 70, 50));
        for (int k = 0; k < 6; k++) Gfx_HLine(hx + 5 - k, hy - 6 + k, 2 + 2 * k, RGB(200, 70, 50));
    }
    if (gone)
        for (int x = 1; x < W - 1; x++) {                              /* flood */
            int top = 42 + (int)(3 * sinf(x * 0.2f + g->time * 9));
            Gfx_VLine(X + x, Y + top, H - 1 - top, RGB(40, 120, 180));
        }
    uint16_t c = f->active ? (f->left < 6 && ((int)(g->time * 6) & 1) ? RED : AMBER)
                           : (f->saved ? GREEN : RED);
    Gfx_Rect(X, Y, W, H, c);
    Gfx_Rect(X + 1, Y + 1, W - 2, H - 2, c);
    if (f->active) snprintf(s, sizeof s, "FLOOD IN %d s", (int)f->left + 1);
    else strcpy(s, f->saved ? "SAVED" : "FLOODED");
    Gfx_Shade(X, Y + H, W, 15);
    Gfx_TextCentred(X + W / 2, Y + H + 2, s, &Font12, c);
}

/* the reset keys; the next one to press is lit in the order line */
static void draw_fault(const Game_t *g)
{
    static const uint16_t key[KEY_COUNT] = {
        RGB(200, 60, 60), RGB(40, 140, 70), RGB(50, 90, 200), RGB(190, 130, 20)};
    char s[24];

    Gfx_Shade(62, 36, 260, 62);
    Gfx_Rect(62, 36, 260, 62, RED);
    Gfx_TextCentred(192, 41, g->fault == FT_STEER ? "STEERING IS REVERSED" : "CAMERA IS FROZEN",
                    &Font16, RED);
    Gfx_Text(74, 66, "TAP:", &Font16, WHITE);
    for (int i = 0; i < CODE_LEN; i++) {
        int x = 134 + i * 36;
        bool done = i < g->code_pos;
        Gfx_FillRect(x, 60, 28, 26, done ? EDGE : key[g->code[i]]);
        if (i == g->code_pos) {
            Gfx_Rect(x - 2, 58, 32, 30, WHITE);
            Gfx_Rect(x - 3, 57, 34, 32, WHITE);
        }
        snprintf(s, sizeof s, "%d", g->code[i] + 1);
        Gfx_TextCentred(x + 14, 63, s, &Font20, done ? GREY : WHITE);
    }
    snprintf(s, sizeof s, "%d s", (int)g->fault_left + 1);
    Gfx_Text(262, 66, s, &Font16, AMBER);

    for (int i = 0; i < KEY_COUNT; i++) {
        Gfx_Button(KEY_X(i), KEY_Y, KEY_W, KEY_H, Gfx_Mix(key[i], WHITE, 8), key[i], WHITE);
        snprintf(s, sizeof s, "%d", i + 1);
        Gfx_TextCentred(KEY_X(i) + KEY_W / 2, KEY_Y + 9, s, &Font24, WHITE);
    }
}

/* the player's next step, or NULL if there is nothing to say */
static const char *next_step(const Game_t *g)
{
    if (g->flood.active)
        return g->flood.warned ? "Now reach a ground station" : "Photograph the lake";
    if (g->boss.active) return "SHIELD bounces the pieces back";
    if (g->flare_warn > 0 || g->flare > 0) return "Stay in the safe zone";
    if (g->orbit != 1 || g->photos_sent >= 3 || g->focus > 0.12f) return NULL;

    /* the first orbit explains itself, one step at a time */
    if (g->station.active && g->mem_used && fabsf(g->station.w - g->dist) < 170)
        return g->linked ? "Sending photos, stay close" : "Fly into the green circle";
    if (!Game_IsDay(g->dist)) return "Night: no sun, no photos";
    if (g->mem_used >= g->mem_size) return NULL;
    for (int i = 0; i < MAX_GLACIERS; i++) {
        const Glacier_t *gl = &g->glacier[i];
        float ahead = gl->w - g->dist;
        if (!gl->active || gl->taken || ahead < -15 || ahead > 190) continue;
        if (fabsf(gl->x - g->sat_x) > 14) return "Touch the map under the ice";
        return ahead > 14 ? "Good, wait for the ice" : "Press PHOTO now!";
    }
    return NULL;
}

/* one row of the album; names that are still missing stay hidden */
static void draw_album(const Game_t *g, int y)
{
    int n = 0;
    for (int i = 0; i < NAMED_COUNT; i++) {
        bool have = g->album >> i & 1;
        int x = 12 + i * 77;
        n += have;
        Gfx_Button(x, y, 71, 18, have ? RGB(44, 110, 150) : RGB(26, 36, 58),
                   have ? RGB(24, 64, 96) : PANEL, have ? RGB(255, 210, 70) : EDGE);
        Gfx_TextCentred(x + 35, y + 4, have ? album[i].name : "?", &Font12, have ? WHITE : GREY);
    }
    char s[32];
    snprintf(s, sizeof s, "KARAKORAM ALBUM %d/%d", n, NAMED_COUNT);
    Gfx_TextCentred(240, y - 15, s, &Font12, RGB(255, 210, 70));
}

/* ---------------- Instrument panel ---------------- */

static void draw_panel(const Game_t *g)
{
    char s[24];
    const int x = PLAY_W;

    for (int y = 0; y < LCD_H; y++)
        Gfx_HLine(x, y, LCD_W - x, Gfx_Mix(RGB(30, 42, 68), RGB(10, 14, 26), y * 32 / LCD_H));
    Gfx_VLine(x, 0, LCD_H, EDGE);

    snprintf(s, sizeof s, "%d", g->score);
    Gfx_Text(x + 7, 5, s, &Font24, WHITE);
    if (g->combo > 1) {
        snprintf(s, sizeof s, "x%d", g->combo > 3 ? 3 : g->combo);
        Gfx_Text(x + 67, 28, s, &Font16, AMBER);
    }

    Gfx_Text(x + 7, 30, "BATTERY", &Font12, GREY);
    int pct = (int)(g->battery + 0.5f);
    uint16_t bc = pct < 10 ? RED : (pct < 30 ? AMBER : GREEN);
    Gfx_Rect(x + 7, 43, 82, 15, GREY);
    Gfx_FillRect(x + 9, 45, 78 * pct / 100, 11, Gfx_Mix(bc, PANEL, 8));
    Gfx_FillRect(x + 9, 45, 78 * pct / 100, 4, Gfx_Mix(bc, WHITE, 10));
    snprintf(s, sizeof s, "%d%%", pct);
    Gfx_TextCentred(x + 48, 45, s, &Font12, pct > 58 ? PANEL : WHITE);

    snprintf(s, sizeof s, "PHOTOS %d/%d", g->mem_used, g->mem_size);
    Gfx_Text(x + 7, 63, s, &Font12, GREY);
    for (int i = 0; i < g->mem_size; i++) {
        int bx = x + 7 + (i % 6) * 14, by = 77 + (i / 6) * 12;
        if (i < g->mem_used)
            Gfx_FillRect(bx, by, 12, 10, g->mem[i] ? CYAN : EDGE);
        Gfx_Rect(bx, by, 12, 10, GREY);
    }

    Gfx_Text(x + 7, 104, "HULL", &Font12, GREY);
    for (int i = 0; i < HULL_MAX; i++)
        Gfx_FillRect(x + 43 + i * 16, 104, 13, 10, i < g->hull ? GREEN : EDGE);

    snprintf(s, sizeof s, "ORBIT %d", g->orbit);
    Gfx_Text(x + 7, 121, s, &Font12, GREY);
    bool sun = Game_IsDay(g->dist);
    Gfx_FillCircle(x + 80, 126, 6, sun ? AMBER : RGB(200, 205, 225));
    if (!sun) Gfx_FillCircle(x + 83, 124, 5, PANEL);       /* moon */

    if (g->safe_mode) {
        Gfx_FillRect(x + 4, 138, 88, 15, RED);
        Gfx_TextCentred(x + 48, 140, "SAFE MODE", &Font12, WHITE);
    }

    /* SHIELD button: the bar shows the time left */
    bool can = !g->safe_mode;
    Gfx_Button(BTN_X, SHIELD_Y, BTN_W, SHIELD_H, can ? RGB(132, 92, 214) : RGB(58, 66, 82),
               can ? RGB(66, 40, 122) : RGB(38, 44, 56), can ? RGB(200, 170, 255) : GREY);
    if (g->shield > 0) {
        int len = (int)((BTN_W - 12) * g->shield / (2.5f + g->level[UP_SHIELD]));
        Gfx_FillRect(BTN_X + 6, SHIELD_Y + 34, len > BTN_W - 12 ? BTN_W - 12 : len, 5, WHITE);
    }
    Gfx_TextCentred(BTN_X + BTN_W / 2, SHIELD_Y + 15, "SHIELD", &Font16, WHITE);

    /* PHOTO button: grey when the camera cannot be used */
    bool ready = !g->safe_mode && sun && g->fault != FT_CAMERA && g->mem_used < g->mem_size;
    uint16_t face = g->flash > 0 ? WHITE : (ready ? RGB(24, 116, 180) : RGB(48, 56, 70));
    int cx = BTN_X + BTN_W / 2;
    Gfx_Button(BTN_X, PHOTO_Y, BTN_W, PHOTO_H, Gfx_Mix(face, WHITE, ready ? 9 : 3),
               Gfx_Mix(face, PANEL, 12), ready ? CYAN : GREY);
    Gfx_FillRect(cx - 16, PHOTO_Y + 13, 32, 20, WHITE);    /* camera icon */
    Gfx_FillRect(cx - 6, PHOTO_Y + 9, 12, 5, WHITE);
    Gfx_FillCircle(cx, PHOTO_Y + 23, 7, face == WHITE ? CYAN : face);
    Gfx_TextCentred(cx, PHOTO_Y + 41, "PHOTO", &Font16, face == WHITE ? PANEL : WHITE);
}

static void draw_mission(const Game_t *g)
{
    static const char *const text[MI_COUNT] = {
        "Send photos", "Perfect shots", "Send points", "Recycle debris",
        "Save the village", "Break the rocket stage"};
    char s[48];
    bool won = g->done >= g->goal;

    if (g->flood.active || g->boss.active) return;     /* the event says it all */
    if (won) snprintf(s, sizeof s, "MISSION COMPLETE");
    else snprintf(s, sizeof s, "MISSION: %s %d/%d", text[g->mission], g->done, g->goal);
    int w = (int)strlen(s) * Font12.Width + 12;
    Gfx_Shade(4, PLAY_H - 20, w, 16);
    Gfx_Text(10, PLAY_H - 18, s, &Font12, won ? GREEN : WHITE);
}

/* the game has one text line. News comes first, then the album,
   then the next step. Small events only make a sound. */
static void draw_message(const Game_t *g)
{
    char s[64] = "";
    uint16_t c = WHITE;
    const uint16_t gold = RGB(255, 210, 70);

    switch (g->event) {
    case EV_BLANK:     strcpy(s, "No ice in this photo"); c = AMBER; break;
    case EV_BLURRED:   strcpy(s, "Blurred: let go earlier"); c = AMBER; break;
    case EV_DARK:      strcpy(s, "Too dark for photos"); c = AMBER; break;
    case EV_FULL:      strcpy(s, "Photo memory is full"); c = AMBER; break;
    case EV_HIT:       strcpy(s, "Debris hit!"); c = RED; break;
    case EV_LOST:      strcpy(s, "Radiation: photo lost"); c = RED; break;
    case EV_SAFE_ON:   strcpy(s, "Low power: safe mode"); c = RED; break;
    case EV_SAFE_OFF:  strcpy(s, "Power is back"); c = GREEN; break;
    case EV_SAVED:     strcpy(s, "Village saved!"); c = GREEN; break;
    case EV_FLOODED:   strcpy(s, "Too late for the village"); c = RED; break;
    case EV_BOSS_DOWN: strcpy(s, "Rocket stage broken!"); c = GREEN; break;
    case EV_FIXED:     strcpy(s, "Computer recovered"); c = GREEN; break;
    case EV_WATCHDOG:  strcpy(s, "Watchdog restart: -15% power"); c = AMBER; break;
    case EV_NEW_ORBIT:
        snprintf(s, sizeof s, "Orbit %d: a little faster", g->orbit);
        c = CYAN;
        break;
    case EV_MISSION:   strcpy(s, "Mission complete!"); c = GREEN; break;
    default: break;
    }
    const sFONT *f = &Font16;
    if (!s[0] && g->fact_left > 0 && !g->flood.active) {
        snprintf(s, sizeof s, "%s: %s", album[g->fact].name, album[g->fact].fact);
        c = gold;
        f = &Font12;
    }
    if (!s[0]) {
        const char *step = next_step(g);
        if (!step) return;
        strcpy(s, step);
    }
    int w = (int)strlen(s) * f->Width + 16;
    Gfx_Shade(PLAY_W / 2 - w / 2, 8, w, 22);
    Gfx_TextCentred(PLAY_W / 2, f == &Font16 ? 12 : 14, s, f, c);
}

/* the game waits while this card explains something new */
static void draw_info(const Game_t *g)
{
    static const struct { const char *title, *a, *b; } card[] = {
        [INFO_DEBRIS] = {"SPACE DEBRIS", "Fly around it, or tap SHIELD", "to turn it into points"},
        [INFO_LAKE] = {"FLOOD RISK", "1. Photograph the lake", "2. Fly to a ground station"},
        [INFO_BOSS] = {"DEAD ROCKET STAGE", "It throws pieces at you", "SHIELD bounces them back"},
        [INFO_FAULT] = {"COMPUTER FAULT", "Radiation upset the computer", "Tap the keys in order"},
        [INFO_FLARE] = {"SOLAR FLARE", "Fly between the two lines", "and stay there"},
        [INFO_FOCUS] = {"FOCUS SHOT", "Hold PHOTO above the ice", "Let go when the ring is green"}};

    Gfx_Shade(0, 0, LCD_W, LCD_H);
    Gfx_FillRect(50, 56, 380, 160, PANEL);
    Gfx_Rect(50, 56, 380, 160, AMBER);
    Gfx_Rect(51, 57, 378, 158, AMBER);
    Gfx_TextCentred(240, 72, card[g->info].title, &Font24, AMBER);
    Gfx_TextCentred(240, 112, card[g->info].a, &Font16, WHITE);
    Gfx_TextCentred(240, 134, card[g->info].b, &Font16, WHITE);
    if (g->time > 0.5f) Gfx_TextCentred(240, 182, "TAP TO CONTINUE", &Font16, CYAN);
}

static void draw_title(const Game_t *g)
{
    const int cx[4] = {0, LCD_W, LCD_W, 0}, cy[4] = {0, 0, LCD_H, LCD_H};
    Gfx_ShadowPoly(cx, cy, 4);                 /* the Earth stays visible */
    Gfx_Shade(PLAY_W, 0, LCD_W - PLAY_W, LCD_H);
    Gfx_Shade(60, 74, 360, 82);
    Gfx_TextCentred(242, 20, "GLACIER GUARDIAN", &Font24, PANEL);
    Gfx_TextCentred(240, 18, "GLACIER GUARDIAN", &Font24, WHITE);
    Gfx_TextCentred(240, 44, "A CubeSat mission on STM32F746", &Font12, CYAN);
    Gfx_TextCentred(240, 80, "1. Touch the map to steer", &Font16, WHITE);
    Gfx_TextCentred(240, 106, "2. Tap PHOTO above the ice", &Font16, WHITE);
    Gfx_TextCentred(240, 132, "3. Fly to a ground station", &Font16, WHITE);
    draw_album(g, 196);
    if (((int)(g->time * 2) & 1) == 0)
        Gfx_TextCentred(240, 236, "TAP TO LAUNCH", &Font20, AMBER);
}

static void draw_upgrades(const Game_t *g)
{
    static const char *const name[UP_COUNT] = {
        "SOLAR", "MEMORY", "ENGINE", "LENS", "SHIELD", "REPAIR"};
    static const char *const l1[UP_COUNT] = {
        "More power from", "Two more photo", "Steer faster", "Easier perfect",
        "One more second", "Full hull and"};
    static const char *const l2[UP_COUNT] = {
        "every sunrise", "slots", "past debris", "photos", "of shield", "full battery"};
    static const uint16_t col[UP_COUNT] = {
        AMBER, CYAN, RED, WHITE, RGB(180, 130, 255), GREEN};
    char s[40];

    Gfx_Shade(0, 0, LCD_W, LCD_H);
    snprintf(s, sizeof s, "ORBIT %d COMPLETE", g->orbit - 1);
    Gfx_TextCentred(240, 14, s, &Font24, WHITE);
    bool won = g->done >= g->goal;
    Gfx_TextCentred(240, 42, won ? "Mission complete, well flown" : "Mission missed, try the next one",
                    &Font16, won ? GREEN : AMBER);
    Gfx_TextCentred(240, 66, "Choose one upgrade", &Font16, WHITE);

    for (int i = 0; i < 3; i++) {
        Upgrade_t u = g->offer[i];
        int x = CARD_X(i), cx = x + CARD_W / 2;
        Gfx_Button(x, CARD_Y, CARD_W, CARD_H, RGB(48, 64, 98), PANEL, col[u]);
        Gfx_FillCircle(cx, CARD_Y + 28, 16, col[u]);
        s[0] = name[u][0]; s[1] = 0;
        Gfx_TextCentred(cx, CARD_Y + 17, s, &Font24, PANEL);
        Gfx_TextCentred(cx, CARD_Y + 52, name[u], &Font20, WHITE);
        Gfx_TextCentred(cx, CARD_Y + 78, l1[u], &Font12, GREY);
        Gfx_TextCentred(cx, CARD_Y + 92, l2[u], &Font12, GREY);
        if (u != UP_REPAIR) {
            snprintf(s, sizeof s, "LEVEL %d", g->level[u] + 1);
            Gfx_TextCentred(cx, CARD_Y + 111, s, &Font12, col[u]);
        }
    }
    /* what waits in the next orbit */
    static const char *const next[4] = {"Next orbit: a lake may burst", "Next orbit: a dead rocket stage",
                                        "Next orbit: a computer fault", "Next orbit: a solar flare"};
    Gfx_TextCentred(240, 230, next[(g->orbit + 2) % 4], &Font12, CYAN);
    if (((int)(g->time * 2) & 1) == 0)
        Gfx_TextCentred(240, 248, "TAP A CARD", &Font16, AMBER);
}

static void draw_over(const Game_t *g)
{
    char s[64];
    Gfx_Shade(0, 0, LCD_W, LCD_H);
    Gfx_TextCentred(240, 14, "MISSION OVER", &Font24, RED);
    Gfx_TextCentred(240, 40, g->end_cause == END_BATTERY ?
                    "The battery ran empty" : "Too many debris hits", &Font16, WHITE);
    snprintf(s, sizeof s, "SCORE %d", g->score);
    Gfx_TextCentred(240, 68, s, &Font24, WHITE);
    snprintf(s, sizeof s, "BEST %d", g->best);
    Gfx_TextCentred(240, 94, s, &Font16, AMBER);
    snprintf(s, sizeof s, "Orbits %d   Photos sent %d   Missions won %d",
             g->orbit - 1, g->photos_sent, g->missions_won);
    Gfx_TextCentred(240, 122, s, &Font12, GREY);
    snprintf(s, sizeof s, "Villages saved %d of %d   Rocket stages broken %d",
             g->villages, g->villages + g->floods, g->bosses);
    Gfx_TextCentred(240, 140, s, &Font12, GREY);
    draw_album(g, 184);
    Gfx_TextCentred(240, 228, "TAP TO FLY AGAIN", &Font20, AMBER);
}

/* shown while earth.c makes the map */
void Render_Loading(uint16_t *framebuffer, int percent)
{
    Gfx_SetTarget(framebuffer);
    Gfx_SetClip(0, LCD_W);
    if (percent == 0) {
        Gfx_FillRect(0, 0, LCD_W, LCD_H, PANEL);
        Gfx_TextCentred(240, 90, "GLACIER GUARDIAN", &Font24, WHITE);
        Gfx_TextCentred(240, 124, "Drawing the Earth...", &Font16, CYAN);
        Gfx_Rect(118, 156, 244, 14, EDGE);
    }
    Gfx_FillRect(120, 158, 240 * percent / 100, 10, CYAN);
}

void Render_Frame(const Game_t *g, uint16_t *framebuffer)
{
    Gfx_SetTarget(framebuffer);
    Gfx_SetClip(0, PLAY_W);              /* keep objects off the panel */
    draw_ground(g);
    for (int i = 0; i < MAX_GLACIERS; i++)
        if (g->glacier[i].active) draw_glacier(g, &g->glacier[i]);
    if (g->station.active) draw_station(g);
    if (g->screen == GS_PLAY || g->screen == GS_INFO) {
        draw_flare(g);
        if (g->boss.active) draw_boss(g);
        if (g->pickup.active) draw_pickup(g);
        draw_satellite(g);
        for (int i = 0; i < MAX_DEBRIS; i++)
            if (g->debris[i].active) draw_debris(&g->debris[i]);
        draw_effects(g);
        if (g->fault) draw_fault(g);
        else {
            draw_mission(g);
            draw_flood(g);
            draw_message(g);
        }
    }
    Gfx_SetClip(0, LCD_W);
    draw_panel(g);
    if (g->screen == GS_TITLE) draw_title(g);
    if (g->screen == GS_INFO) draw_info(g);
    if (g->screen == GS_UPGRADE) draw_upgrades(g);
    if (g->screen == GS_OVER) draw_over(g);
}
