/*
 * test_game.c - tests of the game rules on a PC ("make test").
 * The file under test, game.c, is the same one that runs on the board.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game.h"

static int passed, failed;

static void check(const char *what, bool ok)
{
    printf("%-4s %s\n", ok ? "PASS" : "FAIL", what);
    if (ok) passed++;
    else failed++;
}

/* a running mission with an empty sky */
static Game_t fresh(void)
{
    Game_t g;
    Game_Init(&g, 1234);
    Game_Start(&g);
    g.next_glacier_w = g.next_station_w = g.next_flare_w = 1e9f;
    g.next_lake_w = g.next_fault_w = g.next_boss_w = 1e9f;
    g.seen = 0xFF;                         /* no explanation cards */
    g.next_debris_t = g.next_pickup_t = 1e9f;
    return g;
}

static void run(Game_t *g, GameInput_t in, float seconds)
{
    int steps = (int)lroundf(seconds / 0.02f);
    for (int i = 0; i < steps; i++) {
        Game_Update(g, &in, 0.02f);
        in.photo = in.shield = in.tap = false;
    }
}

/* hold PHOTO for a time, then let go */
static void shoot(Game_t *g, float hold)
{
    GameInput_t in = {.photo = true};
    int steps = (int)lroundf(hold / 0.02f);
    for (int i = 0; i < steps; i++) Game_Update(g, &in, 0.02f);
    in.photo = false;
    Game_Update(g, &in, 0.02f);
}

static void add_glacier(Game_t *g, float x, float w)
{
    g->glacier[0] = (Glacier_t){.active = true, .name = -1,
                               .x = x, .w = w, .r = 34};
}

int main(void)
{
    const GameInput_t none = {0};
    GameInput_t shield = {.shield = true};
    Game_t g;

    /* start */
    Game_Init(&g, 5);
    check("game opens on the title screen", g.screen == GS_TITLE);
    run(&g, none, 1.0f);
    GameInput_t tap = {.tap = true};
    run(&g, tap, 0.02f);
    check("a tap starts the mission", g.screen == GS_PLAY);

    /* steering */
    g = fresh();
    GameInput_t right = {.steer = true, .target_x = 380};
    run(&g, right, 5.0f);
    check("satellite follows the finger and stops at the edge",
          fabsf(g.sat_x - (PLAY_W - SAT_MARGIN)) < 0.5f);

    /* camera */
    check("points are 30, 20, 10 and 0 with growing distance",
          Game_PhotoPoints(5, 34) == 30 && Game_PhotoPoints(20, 34) == 20 &&
          Game_PhotoPoints(38, 34) == 10 && Game_PhotoPoints(60, 34) == 0);
    g = fresh();
    add_glacier(&g, g.sat_x, g.dist);
    shoot(&g, 0.02f);
    check("a centred photo stores 30 points", g.mem_used == 1 && g.mem[0] == 30);
    check("the score waits until the photo is sent", g.score == 0);
    shoot(&g, 0.02f);
    check("the same glacier does not count twice",
          g.mem_used == 2 && g.mem[1] == 0);
    g = fresh();
    g.combo = 2;
    add_glacier(&g, g.sat_x, g.dist);
    g.glacier[0].urgent = true;
    shoot(&g, 0.02f);
    check("combo x3 and a breaking glacier x2 give 180", g.mem[0] == 180);
    g = fresh();
    g.dist = DAY_LEN + 50;
    shoot(&g, 0.02f);
    check("no photo at night", g.mem_used == 0 && g.event == EV_DARK);
    g = fresh();
    g.mem_used = g.mem_size;
    shoot(&g, 0.02f);
    check("no photo when the memory is full",
          g.mem_used == g.mem_size && g.event == EV_FULL);

    /* focus shot */
    g = fresh();
    add_glacier(&g, g.sat_x, g.dist + 20);
    shoot(&g, 0.80f);
    check("a focus shot of centred ice stores 40 points",
          g.mem_used == 1 && g.mem[0] == 40 && g.event == EV_SHARP);
    g = fresh();
    add_glacier(&g, g.sat_x + 22, g.dist + 20);
    shoot(&g, 0.80f);
    check("a focus shot is perfect even when not centred", g.mem[0] == 30);
    g = fresh();
    add_glacier(&g, g.sat_x, g.dist + 44);
    shoot(&g, 1.8f);
    check("holding too long gives a blurred 10 points",
          g.mem_used == 1 && g.mem[0] == 10);

    /* album of real glaciers */
    g = fresh();
    add_glacier(&g, g.sat_x, g.dist);
    g.glacier[0].name = 3;
    shoot(&g, 0.02f);
    check("a real glacier enters the album for 50 points",
          g.album == 1 << 3 && g.score == 50);
    Game_Start(&g);
    check("the album survives a new mission", g.album == 1 << 3);

    /* radio */
    g = fresh();
    g.mem_used = 2; g.mem[0] = 30; g.mem[1] = 20;
    g.station = (Station_t){true, g.sat_x, g.dist + 20};
    run(&g, none, 1.0f);
    check("a ground station receives the photos", g.score == 50 && g.mem_used == 0);
    g = fresh();
    g.mem_used = 1; g.mem[0] = 30;
    g.station = (Station_t){true, g.sat_x + 120, g.dist};
    run(&g, none, 1.0f);
    check("nothing is sent out of range", g.score == 0 && g.mem_used == 1);

    /* power */
    g = fresh(); g.battery = 50;
    run(&g, none, 4.0f);
    float day = g.battery;
    g = fresh(); g.battery = 50; g.dist = DAY_LEN + 10;
    run(&g, none, 4.0f);
    printf("     after 4 s from 50 %%: day %.1f %%, night %.1f %%\n", day, g.battery);
    check("battery charges by day and drains by night",
          fabsf(day - 58.4f) < 0.2f && fabsf(g.battery - 44.0f) < 0.2f);
    g = fresh(); g.battery = 9.9f; g.dist = DAY_LEN + 10;
    run(&g, none, 0.1f);
    check("safe mode starts below 10 %", g.safe_mode);
    shoot(&g, 0.02f);
    check("the camera is off in safe mode", g.mem_used == 0);
    g.battery = 20; run(&g, none, 0.02f);
    bool still = g.safe_mode;
    g.battery = 26; run(&g, none, 0.02f);
    check("safe mode ends above 25 %, not before", still && !g.safe_mode);
    g = fresh(); g.battery = 1; g.dist = DAY_LEN + 10;
    run(&g, none, 1.0f);
    check("an empty battery ends the mission",
          g.screen == GS_OVER && g.end_cause == END_BATTERY);

    /* debris, shield, pickups */
    g = fresh();
    g.debris[0] = g.debris[1] =
        (Debris_t){.active = true, .x = g.sat_x, .y = SAT_Y, .r = 8};
    run(&g, none, 0.2f);
    check("debris costs one hull point, then a short protection", g.hull == 2);
    g = fresh();
    g.hull = 1;
    g.debris[0] = (Debris_t){.active = true, .x = g.sat_x, .y = SAT_Y, .r = 8};
    run(&g, none, 0.1f);
    check("the last hull point ends the mission",
          g.screen == GS_OVER && g.end_cause == END_HULL);
    g = fresh();
    run(&g, shield, 0.02f);
    g.debris[0] = (Debris_t){.active = true, .x = g.sat_x, .y = SAT_Y, .r = 8};
    run(&g, none, 0.04f);
    check("the shield recycles debris for 10 points", g.hull == 3 && g.score == 10);
    g = fresh(); g.battery = 40;
    g.pickup = (Pickup_t){true, false, g.sat_x, SAT_Y};
    run(&g, none, 0.02f);
    check("a battery cell adds 25 %", fabsf(g.battery - 65) < 0.5f);

    /* solar flare */
    g = fresh();
    g.flare = 2.0f; g.flare_x = 300; g.sat_x = 100; g.mem_used = 1;
    run(&g, none, 1.0f);
    bool hurt = g.battery < 80 && g.mem_used == 0;
    g = fresh();
    g.flare = 2.0f; g.flare_x = 300; g.sat_x = 300; g.mem_used = 1;
    run(&g, none, 1.0f);
    check("a flare hurts outside the safe zone only",
          hurt && g.battery > 80 && g.mem_used == 1);

    /* flood rescue */
    g = fresh();
    g.next_lake_w = g.dist + 100;
    run(&g, none, 0.02f);
    check("a lake starts a countdown", g.flood.active && g.flood.left > 10);
    g.sat_x = g.glacier[0].x;
    g.dist = g.glacier[0].w;
    g.mem_used = g.mem_size;
    shoot(&g, 0.02f);
    check("the lake photo needs no memory slot",
          g.flood.warned && g.mem_used == g.mem_size);
    g.mem_used = 0;
    g.station = (Station_t){true, g.sat_x, g.dist + 60};
    run(&g, none, 0.02f);
    check("the warning at a station saves the village for 150 points",
          g.villages == 1 && g.score == 150 && !g.flood.active);
    g = fresh();
    g.next_lake_w = g.dist + 100;
    run(&g, none, 8.0f);
    check("a lake without a photo floods the village",
          g.floods == 1 && g.villages == 0);

    /* rocket stage */
    g = fresh();
    g.orbit = 3; g.dist = 2 * ORBIT_LEN + 350;
    g.next_boss_w = g.dist;
    run(&g, none, 0.02f);
    check("the rocket stage arrives", g.boss.active && g.boss.hp == 3);
    g.sat_x = 60;                          /* out of its way */
    run(&g, none, 2.5f);
    g.boss.throw_t = 1e9f;
    g.shield = 2.0f;
    g.debris[0] = (Debris_t){.active = true, .x = g.sat_x, .y = SAT_Y, .r = 8};
    run(&g, none, 0.02f);
    check("the shield bounces a piece back", g.debris[0].bounced);
    run(&g, none, 1.5f);
    check("a bounced piece damages the stage", g.boss.hp == 2);
    g.boss.hp = 1;
    g.debris[0] = (Debris_t){.active = true, .bounced = true,
                             .x = g.boss.x, .y = g.boss.y, .r = 8};
    int before = g.score;
    run(&g, none, 0.02f);
    check("the last hit breaks it up for 200 points",
          !g.boss.active && g.bosses == 1 && g.score == before + 200);

    /* system failure */
    g = fresh();
    g.next_fault_w = g.dist;
    run(&g, none, 0.02f);
    check("radiation upsets the computer", g.fault != FT_NONE);
    g.fault = FT_STEER; g.sat_x = 192;
    right.target_y = 100;
    run(&g, right, 0.2f);
    check("reversed steering moves the wrong way", g.sat_x < 180);
    for (int i = 0; i < CODE_LEN; i++) {
        GameInput_t key = {.tap = true, .tap_x = KEY_X(g.code[i]) + 5,
                           .tap_y = KEY_Y + 5};
        run(&g, key, 0.02f);
    }
    check("the right keys recover the computer", g.fault == FT_NONE);
    g = fresh();
    g.next_fault_w = g.dist;
    run(&g, none, 0.02f);
    GameInput_t key = {.tap = true, .tap_x = KEY_X(g.code[0]) + 5,
                       .tap_y = KEY_Y + 5};
    run(&g, key, 0.02f);
    bool one = g.code_pos == 1;
    key.tap_x = KEY_X((g.code[1] + 1) % KEY_COUNT) + 5;
    run(&g, key, 0.02f);
    check("a wrong key starts the sequence again", one && g.code_pos == 0);
    run(&g, none, 15.1f);
    check("without help the watchdog restarts the computer",
          g.fault == FT_NONE && g.screen == GS_PLAY);

    /* explanation cards */
    g = fresh();
    g.seen = 0;
    g.next_fault_w = g.dist;
    run(&g, none, 0.02f);
    bool stopped = g.screen == GS_INFO;
    float left = g.fault_left;
    run(&g, none, 3.0f);
    check("a new event stops the game and shows a card",
          stopped && g.info == INFO_FAULT && g.fault_left == left);
    run(&g, tap, 0.02f);
    check("a tap continues the game", g.screen == GS_PLAY);
    g.fault = FT_NONE;
    g.next_fault_w = g.dist;
    run(&g, none, 0.02f);
    check("the same card is not shown again", g.screen == GS_PLAY);

    /* events of one orbit never overlap: fly 12 orbits untouched */
    g = fresh();
    Game_Start(&g);
    bool clash = false;
    g.seen = 0xFF;
    while (g.orbit < 12) {
        GameInput_t pick = {.tap = true, .tap_x = CARD_X(0) + 5,
                            .tap_y = CARD_Y + 5};
        g.hull = HULL_MAX; g.battery = 80;
        Game_Update(&g, g.screen == GS_UPGRADE ? &pick : &none, 0.02f);
        int busy = g.flood.active + g.boss.active + (g.fault != FT_NONE) +
                   (g.flare_warn > 0 || g.flare > 0);
        if (busy > 1) clash = true;
    }
    check("two special events never happen at the same time", !clash);

    /* orbits, missions, upgrades */
    g = fresh();
    g.dist = ORBIT_LEN - 0.1f;
    run(&g, none, 0.04f);
    check("a finished orbit opens the upgrade screen",
          g.screen == GS_UPGRADE && g.orbit == 2);
    check("three different cards are offered",
          g.offer[0] != g.offer[1] && g.offer[1] != g.offer[2] &&
          g.offer[0] != g.offer[2]);
    run(&g, none, 1.0f);
    g.offer[1] = UP_MEMORY;
    tap.tap_x = CARD_X(1) + 10; tap.tap_y = CARD_Y + 10;
    run(&g, tap, 0.02f);
    check("the memory card adds two photo slots",
          g.screen == GS_PLAY && g.mem_size == MEM_START + 2);
    g = fresh();
    g.done = g.goal - 1;
    g.mem_used = 1; g.mem[0] = 30;
    g.station = (Station_t){true, g.sat_x, g.dist};
    run(&g, none, 0.6f);
    check("a completed mission pays its bonus", g.missions_won == 1 && g.score == 80);

    printf("\n%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
