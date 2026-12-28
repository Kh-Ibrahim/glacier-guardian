/*
 * test_draw.c - the drawing code must never write outside the picture.
 * On the board such a write would stop the program with a bus fault.
 * The frame buffer lies between two guard areas, and random scenes
 * with objects on and beyond every edge are drawn into it.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "earth.h"
#include "gfx.h"
#include "render.h"

#define GUARD (LCD_W * 200)
static uint16_t memory[GUARD + LCD_W * LCD_H + GUARD], maps[MAP_BYTES / 2];

static float any(float lo, float hi)
{
    return lo + (hi - lo) * (float)rand() / (float)RAND_MAX;
}

int main(void)
{
    enum { SCENES = 4000 };
    int bad = 0;
    for (int i = 0; i < GUARD; i++)
        memory[i] = memory[GUARD + LCD_W * LCD_H + i] = 0xA5C3;
    Earth_Build(maps, NULL);

    for (int n = 0; n < SCENES; n++) {
        Game_t g;
        Game_Init(&g, (uint32_t)n + 1);
        Game_Start(&g);
        g.screen = (GameScreen_t)(n % 5);
        g.info = (Info_t)(rand() % (INFO_FOCUS + 1));
        g.orbit = 1 + rand() % 12;
        g.dist = any(0, 9000);
        g.time = any(0, 60);
        g.sat_x = any(SAT_MARGIN, PLAY_W - SAT_MARGIN);
        g.event = (GameEvent_t)(rand() % EV_COUNT);
        g.focus = any(-1, FOCUS_LATE);
        g.shield = any(-2, 5);
        g.flash = any(-1, 0.25f);
        g.shake = any(-1, 0.6f);
        g.linked = rand() & 1;
        g.mem_used = rand() % 7;
        g.album = (uint8_t)(rand() & 63);
        g.fact = rand() % NAMED_COUNT;
        g.fact_left = any(-5, 5);
        for (int i = 0; i < MAX_GLACIERS; i++)
            g.glacier[i] = (Glacier_t){
                .active = true, .taken = rand() & 1, .urgent = rand() & 1,
                .lake = i == 0, .name = (int8_t)(rand() % 7 - 1),
                .x = any(55, PLAY_W - 55), .w = g.dist + any(-130, 260),
                .r = any(20, 38), .seed = (uint32_t)rand()};
        g.station = (Station_t){true, any(70, PLAY_W - 70),
                                g.dist + any(-130, 260)};
        for (int i = 0; i < MAX_DEBRIS; i++)
            g.debris[i] = (Debris_t){.active = true, .bounced = i & 1,
                .x = any(0, PLAY_W), .y = any(-50, 300),
                .vx = any(-260, 260), .vy = any(-260, 260),
                .r = any(6, 11), .rot = any(0, 6)};
        g.pickup = (Pickup_t){true, rand() & 1, any(20, 360), any(-20, 290)};
        g.boss = (Boss_t){.active = rand() & 1, .x = any(60, 320),
                          .y = any(-70, 90), .rot = any(0, 7), .hp = 2,
                          .hp_max = 5, .hurt = any(-1, 0.4f)};
        g.flood = (Flood_t){.active = rand() & 1, .warned = rand() & 1,
                            .saved = rand() & 1, .left = any(0, 20),
                            .total = 20, .show = any(-2, 3)};
        for (int i = 0; i < MAX_FX; i++)
            g.fx[i] = (Fx_t){(FxKind_t)(i % 3), any(0, PLAY_W),
                             any(-50, 290), any(-0.5f, 1), 120};
        if (rand() & 1) g.flare = any(0, 2.5f);
        g.flare_x = any(80, PLAY_W - 80);
        g.fault = (Fault_t)(rand() % 3);
        Render_Frame(&g, memory + GUARD);
    }
    for (int i = 0; i < GUARD; i++) {
        if (memory[i] != 0xA5C3) bad++;
        if (memory[GUARD + LCD_W * LCD_H + i] != 0xA5C3) bad++;
    }
    printf("%s %d random scenes stay inside the frame buffer\n",
           bad ? "FAIL" : "PASS", SCENES);
    return bad != 0;
}
