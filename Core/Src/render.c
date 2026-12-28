/**
 * render.c - draws the game from a copy of its state.
 *
 * Order: ground map, glaciers, ground station, debris, satellite,
 * instrument panel, messages. The ground map is made once at start-up
 * in a day and a night version; each frame only copies rows of it.
 */
#include "render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gfx.h"

#define WHITE  RGB(255, 255, 255)
#define GREY   RGB(150, 160, 175)
#define PANEL  RGB(14, 20, 34)
#define EDGE   RGB(60, 80, 110)
#define GREEN  RGB(70, 220, 120)
#define AMBER  RGB(255, 185, 50)
#define RED    RGB(255, 80, 70)
#define CYAN   RGB(90, 210, 255)

static uint16_t *map_day, *map_night;

/* ---------------- Ground map (value noise) ---------------- */

static uint32_t hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

/* smooth noise 0..1; repeats every MAP_H rows so the map can loop */
static float noise(int x, int y, int cell)
{
    int rows = MAP_H / cell;
    int cx = x / cell, cy = y / cell;
    float fx = (float)(x % cell) / cell, fy = (float)(y % cell) / cell;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
#define N(i, j) ((float)(hash2((i) + cell * 57, (j) % rows) & 1023) / 1023.0f)
    float a = N(cx, cy) + (N(cx + 1, cy) - N(cx, cy)) * fx;
    float b = N(cx, cy + 1) + (N(cx + 1, cy + 1) - N(cx, cy + 1)) * fx;
#undef N
    return a + (b - a) * fy;
}

void Render_BuildMaps(uint16_t *memory)
{
    map_day = memory;
    map_night = memory + PLAY_W * MAP_H;

    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < PLAY_W; x++) {
            float h = 0.55f * noise(x, y, 128) + 0.28f * noise(x, y, 32)
                    + 0.17f * noise(x, y, 8);
            int r, g, b;
            if (h < 0.50f) {                    /* sea, darker when deep */
                float t = h / 0.50f;
                r = (int)(8 + 14 * t);
                g = (int)(34 + 62 * t);
                b = (int)(78 + 72 * t);
            } else if (h < 0.515f) {            /* beach */
                r = 176; g = 164; b = 118;
            } else {                            /* land, brown when high */
                float t = (h - 0.515f) / 0.30f;
                if (t > 1) t = 1;
                r = (int)(52 + 96 * t);
                g = (int)(104 + 8 * t);
                b = (int)(58 + 26 * t);
            }
            map_day[y * PLAY_W + x] = RGB(r, g, b);

            int nr = r / 6, ng = g / 6, nb = b / 5 + 12;
            /* city lights: a few bright points on low land */
            if (h > 0.52f && h < 0.62f && (hash2(x + 9000, y) % 90) == 0) {
                nr = 255; ng = 200; nb = 90;
            }
            map_night[y * PLAY_W + x] = RGB(nr, ng, nb);
        }
    }
}

static void draw_ground(const Game_t *g)
{
    /* 4x4 Bayer pattern: gives a soft edge between day and night */
    static const uint8_t bayer[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const float soft = 40.0f;

    for (int y = 0; y < PLAY_H; y++) {
        float w = g->dist + (float)(SAT_Y - y) + ORBIT_LEN;
        int row = (int)w % MAP_H;
        const uint16_t *day = map_day + row * PLAY_W;
        const uint16_t *night = map_night + row * PLAY_W;
        uint16_t *out = Gfx_Row(y);

        /* light: 0 = night, 16 = day, between = near the edge */
        float p = fmodf(w, ORBIT_LEN);
        float light;
        if (p < DAY_LEN) light = fminf(p, DAY_LEN - p) / soft;
        else light = 0.0f;
        int level = light >= 1.0f ? 16 : (int)(light * 16.0f);

        if (level == 16) memcpy(out, day, PLAY_W * 2);
        else if (level == 0) memcpy(out, night, PLAY_W * 2);
        else
            for (int x = 0; x < PLAY_W; x++)
                out[x] = bayer[(int)w & 3][x & 3] < level ? day[x] : night[x];
    }
}

/* ---------------- Objects ---------------- */

/* a glacier is a jagged 12-sided ice sheet shaped by its seed */
static void draw_glacier(const Game_t *g, const Glacier_t *gl)
{
    enum { N = 12 };
    static const int8_t cs[N] = {64, 55, 32, 0, -32, -55, -64, -55, -32, 0, 32, 55};
    int x = (int)gl->x, y = (int)Game_ScreenY(g, gl->w), r = (int)gl->r;
    bool day = Game_IsDay(gl->w);
    const uint16_t c[4] = {RGB(58, 128, 170), RGB(140, 200, 226),
                           RGB(214, 236, 246), WHITE};
    static const uint8_t size[4] = {100, 90, 76, 48};      /* percent */
    int px[N], py[N];

    for (int pass = 0; pass < 4; pass++) {
        uint16_t col = day ? c[pass] : Gfx_Dim(Gfx_Dim(c[pass]));
        for (int i = 0; i < N; i++) {
            int rough = 74 + (int)((gl->seed >> (i * 2)) & 3) * 11;
            int rr = r * rough * size[pass] / 100;         /* r * 100 */
            px[i] = x - pass + rr * cs[i] / 5800;
            py[i] = y - pass + rr * cs[(i + 9) % N] / 6400;
        }
        Gfx_FillPoly(px, py, N, col);
    }
    /* crevasses: broken blue lines across the ice */
    uint16_t line = day ? RGB(96, 160, 200) : RGB(18, 28, 40);
    for (int i = -1; i <= 1; i++) {
        int yy = y + i * r / 3, k = (int)((gl->seed >> (8 + i * 3)) & 7);
        Gfx_Line(x - r / 2, yy + 3, x - r / 6, yy - 2 + k / 2, line);
        Gfx_Line(x - r / 6, yy - 2 + k / 2, x + r / 5, yy + 4, line);
        Gfx_Line(x + r / 5, yy + 4, x + r / 2, yy - k, line);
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
    int pulse = (int)(g->time * 40.0f) % 85;

    Gfx_Circle(x, y, 85, g->linked ? GREEN : Gfx_Dim(GREEN));
    Gfx_Circle(x, y, pulse, Gfx_Dim(GREEN));
    Gfx_FillRect(x - 9, y + 4, 18, 8, RGB(190, 195, 205));  /* building */
    Gfx_FillRect(x - 2, y - 4, 4, 8, GREY);                 /* mast */
    Gfx_FillCircle(x, y - 8, 7, WHITE);                     /* dish */
    Gfx_FillCircle(x + 2, y - 10, 5, RGB(120, 140, 170));
    Gfx_Line(x, y - 8, x + 7, y - 15, RED);
}

static void draw_debris(const Debris_t *d)
{
    int x = (int)d->x, y = (int)d->y, px[6], py[6];

    /* an uneven six-sided piece that turns */
    Gfx_FillCircle(x, y, (int)(d->r * 0.75f), RGB(125, 118, 112));
    for (int i = 0; i < 6; i++) {
        float a = d->rot + i * 1.0472f;
        float r = d->r * ((i & 1) ? 0.85f : 1.2f);
        px[i] = x + (int)(r * cosf(a));
        py[i] = y + (int)(r * sinf(a));
    }
    for (int i = 0; i < 6; i++) {
        int j = (i + 1) % 6;
        Gfx_Line(px[i], py[i], px[j], py[j], RGB(255, 150, 90));
        Gfx_Line(x, y, px[i], py[i], RGB(85, 80, 78));
    }
}

static void draw_satellite(const Game_t *g)
{
    int x = (int)g->sat_x, y = SAT_Y;
    bool sun = Game_IsDay(g->dist);

    if (g->linked && g->mem_used) {                    /* radio beam */
        int sx = (int)g->station.x, sy = (int)Game_ScreenY(g, g->station.w);
        for (int k = -1; k <= 1; k++) Gfx_Line(x + k, y, sx + k, sy - 8, GREEN);
    }

    /* what the camera sees: four corners around the satellite */
    uint16_t cam = g->flash > 0 ? WHITE : (g->safe_mode ? RED : CYAN);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            int cx = x + sx * 32, cy = y + sy * 27;
            Gfx_HLine(sx < 0 ? cx : cx - 9, cy, 10, cam);
            Gfx_VLine(cx, sy < 0 ? cy : cy - 9, 10, cam);
        }

    /* blink while it cannot be hit again */
    if (g->invuln > 0 && ((int)(g->invuln * 10) & 1)) return;

    if (g->sat_dir != 0) {                             /* thruster */
        int fx = x - (int)g->sat_dir * 11;
        Gfx_FillCircle(fx, y + 13, 3, AMBER);
        Gfx_FillCircle(fx - (int)g->sat_dir * 5, y + 13, 2, RED);
    }
    for (int s = -1; s <= 1; s += 2) {                 /* solar panels */
        int px = s < 0 ? x - 27 : x + 11;
        Gfx_FillRect(px, y - 7, 17, 14, sun ? RGB(45, 95, 205) : RGB(25, 45, 95));
        Gfx_Rect(px, y - 7, 17, 14, RGB(190, 200, 215));
        Gfx_VLine(px + 5, y - 7, 14, RGB(120, 150, 210));
        Gfx_VLine(px + 11, y - 7, 14, RGB(120, 150, 210));
    }
    if (g->shield > 0) {                               /* shield bubble */
        Gfx_Circle(x, y, 32, RGB(190, 150, 255));
        Gfx_Circle(x, y, 31 - ((int)(g->time * 12) & 3), RGB(140, 90, 230));
    }
    Gfx_FillRect(x - 10, y - 10, 21, 21, RGB(205, 165, 70));  /* body */
    Gfx_Rect(x - 10, y - 10, 21, 21, RGB(255, 225, 150));
    Gfx_FillCircle(x, y, 5, RGB(30, 34, 48));                 /* camera */
    Gfx_FillCircle(x - 1, y - 1, 2, CYAN);
    Gfx_VLine(x, y - 18, 8, WHITE);                           /* antenna */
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

/* ---------------- Instrument panel ---------------- */

static void draw_panel(const Game_t *g)
{
    char s[24];
    const int x = PLAY_W;

    Gfx_FillRect(x, 0, LCD_W - x, LCD_H, PANEL);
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
    Gfx_FillRect(x + 9, 45, 78 * pct / 100, 11, bc);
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
    } else if (g->linked) {
        Gfx_FillRect(x + 4, 138, 88, 15, RGB(20, 110, 60));
        Gfx_TextCentred(x + 48, 140, "LINK UP", &Font12, WHITE);
    }

    /* SHIELD button: the bar shows the time left */
    bool can = !g->safe_mode;
    Gfx_FillRect(BTN_X, SHIELD_Y, BTN_W, SHIELD_H, can ? RGB(90, 60, 150) : RGB(45, 52, 66));
    if (g->shield > 0) {
        int len = (int)(BTN_W * g->shield / (2.5f + g->level[UP_SHIELD]));
        Gfx_FillRect(BTN_X, SHIELD_Y, len > BTN_W ? BTN_W : len, SHIELD_H, RGB(165, 110, 250));
    }
    Gfx_Rect(BTN_X, SHIELD_Y, BTN_W, SHIELD_H, can ? RGB(200, 170, 255) : GREY);
    Gfx_TextCentred(BTN_X + BTN_W / 2, SHIELD_Y + 15, "SHIELD", &Font16, WHITE);

    /* PHOTO button: grey when the camera cannot be used */
    bool ready = !g->safe_mode && sun && g->mem_used < g->mem_size;
    uint16_t face = g->flash > 0 ? WHITE : (ready ? RGB(20, 105, 160) : RGB(45, 52, 66));
    int cx = BTN_X + BTN_W / 2;
    Gfx_FillRect(BTN_X, PHOTO_Y, BTN_W, PHOTO_H, face);
    Gfx_Rect(BTN_X, PHOTO_Y, BTN_W, PHOTO_H, ready ? CYAN : GREY);
    Gfx_FillRect(cx - 16, PHOTO_Y + 13, 32, 20, WHITE);    /* camera icon */
    Gfx_FillRect(cx - 6, PHOTO_Y + 9, 12, 5, WHITE);
    Gfx_FillCircle(cx, PHOTO_Y + 23, 7, face == WHITE ? CYAN : face);
    Gfx_TextCentred(cx, PHOTO_Y + 41, "PHOTO", &Font16, face == WHITE ? PANEL : WHITE);
}

static void draw_mission(const Game_t *g)
{
    static const char *const text[MI_COUNT] = {
        "Send photos", "Perfect shots", "Send points", "Recycle debris"};
    char s[48];
    bool won = g->done >= g->goal;

    if (won) snprintf(s, sizeof s, "MISSION COMPLETE");
    else snprintf(s, sizeof s, "MISSION: %s %d/%d", text[g->mission], g->done, g->goal);
    int w = (int)strlen(s) * Font12.Width + 12;
    Gfx_Shade(4, PLAY_H - 20, w, 16);
    Gfx_Text(10, PLAY_H - 18, s, &Font12, won ? GREEN : WHITE);
}

static void draw_message(const Game_t *g)
{
    char s[40] = "";
    uint16_t c = WHITE;

    switch (g->event) {
    case EV_PHOTO:
        snprintf(s, sizeof s, "%s +%d IN MEMORY",
                 g->event_val >= 30 ? "GREAT" : "PHOTO", g->event_val);
        c = CYAN; break;
    case EV_BLANK:     strcpy(s, "BLANK PHOTO"); c = AMBER; break;
    case EV_DARK:      strcpy(s, "TOO DARK FOR PHOTOS"); c = AMBER; break;
    case EV_FULL:      strcpy(s, "MEMORY FULL"); c = AMBER; break;
    case EV_SENT:      snprintf(s, sizeof s, "SENT TO EARTH +%d", g->event_val);
                       c = GREEN; break;
    case EV_HIT:       strcpy(s, "DEBRIS HIT!"); c = RED; break;
    case EV_SAFE_ON:   strcpy(s, "LOW POWER: SAFE MODE"); c = RED; break;
    case EV_SAFE_OFF:  strcpy(s, "POWER RESTORED"); c = GREEN; break;
    case EV_NEW_ORBIT: snprintf(s, sizeof s, "ORBIT %d: ICE IS SHRINKING", g->event_val);
                       break;
    case EV_RECYCLED:  strcpy(s, "DEBRIS RECYCLED +10"); c = GREEN; break;
    case EV_CELL:      strcpy(s, "BATTERY CELL +25%"); c = GREEN; break;
    case EV_REPAIR:    strcpy(s, "HULL REPAIRED"); c = GREEN; break;
    case EV_FLARE:     strcpy(s, "SOLAR FLARE! FIND SHELTER"); c = AMBER; break;
    case EV_LOST:      strcpy(s, "RADIATION: PHOTO LOST"); c = RED; break;
    case EV_MISSION:   snprintf(s, sizeof s, "MISSION COMPLETE +%d", g->event_val);
                       c = GREEN; break;
    default: return;
    }
    int w = (int)strlen(s) * Font16.Width + 16;
    Gfx_Shade(PLAY_W / 2 - w / 2, 8, w, 22);
    Gfx_TextCentred(PLAY_W / 2, 12, s, &Font16, c);
}

static void draw_title(const Game_t *g)
{
    Gfx_Shade(0, 0, LCD_W, LCD_H);
    Gfx_TextCentred(240, 30, "GLACIER GUARDIAN", &Font24, WHITE);
    Gfx_TextCentred(240, 58, "A CubeSat mission on STM32F746", &Font12, CYAN);
    Gfx_TextCentred(240, 92, "Touch the map to steer", &Font16, WHITE);
    Gfx_TextCentred(240, 114, "Photograph ice in daylight", &Font16, WHITE);
    Gfx_TextCentred(240, 136, "Send photos at a ground station", &Font16, WHITE);
    Gfx_TextCentred(240, 158, "Shield turns debris into points", &Font16, WHITE);
    if (((int)(g->time * 2) & 1) == 0)
        Gfx_TextCentred(240, 226, "TAP TO LAUNCH", &Font20, AMBER);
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
        Gfx_FillRect(x, CARD_Y, CARD_W, CARD_H, PANEL);
        Gfx_Rect(x, CARD_Y, CARD_W, CARD_H, col[u]);
        Gfx_Rect(x + 1, CARD_Y + 1, CARD_W - 2, CARD_H - 2, col[u]);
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
    Gfx_TextCentred(240, 240, "TAP A CARD", &Font20, AMBER);
}

static void draw_over(const Game_t *g)
{
    char s[40];
    Gfx_Shade(0, 0, LCD_W, LCD_H);
    Gfx_TextCentred(240, 36, "MISSION OVER", &Font24, RED);
    Gfx_TextCentred(240, 66, g->end_cause == END_BATTERY ?
                    "The battery ran empty" : "Too many debris hits", &Font16, WHITE);
    snprintf(s, sizeof s, "SCORE %d", g->score);
    Gfx_TextCentred(240, 102, s, &Font24, WHITE);
    snprintf(s, sizeof s, "BEST %d", g->best);
    Gfx_TextCentred(240, 130, s, &Font16, AMBER);
    snprintf(s, sizeof s, "Photos sent %d   Lost in memory %d", g->photos_sent, g->mem_used);
    Gfx_TextCentred(240, 158, s, &Font12, GREY);
    snprintf(s, sizeof s, "Orbits %d   Missions won %d", g->orbit - 1, g->missions_won);
    Gfx_TextCentred(240, 174, s, &Font12, GREY);
    Gfx_TextCentred(240, 222, "TAP TO FLY AGAIN", &Font20, AMBER);
}

void Render_Frame(const Game_t *g, uint16_t *framebuffer)
{
    Gfx_SetTarget(framebuffer);
    Gfx_SetClip(0, PLAY_W);              /* keep objects off the panel */
    draw_ground(g);
    for (int i = 0; i < MAX_GLACIERS; i++)
        if (g->glacier[i].active) draw_glacier(g, &g->glacier[i]);
    if (g->station.active) draw_station(g);
    if (g->screen == GS_PLAY) {
        draw_flare(g);
        if (g->pickup.active) draw_pickup(g);
        draw_satellite(g);
        for (int i = 0; i < MAX_DEBRIS; i++)
            if (g->debris[i].active) draw_debris(&g->debris[i]);
        draw_mission(g);
        draw_message(g);
    }
    Gfx_SetClip(0, LCD_W);
    draw_panel(g);
    if (g->screen == GS_TITLE) draw_title(g);
    if (g->screen == GS_UPGRADE) draw_upgrades(g);
    if (g->screen == GS_OVER) draw_over(g);
}
