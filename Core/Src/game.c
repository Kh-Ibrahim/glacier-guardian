/**
 * game.c - Glacier Guardian: rules of the game.
 *
 * GameTask calls Game_Update() every 20 ms. Each call moves the
 * world by dt seconds, applies the player's input and settles the
 * three budgets: battery, photo memory and hull. Between two orbits
 * the player picks one upgrade, so every mission plays differently.
 */
#include "game.h"

#include <math.h>
#include <string.h>

#define SAT_SPEED     150.0f  /* px/s                            */
#define SHIELD_TIME   2.5f    /* seconds per use                 */
#define FLARE_WARNING 3.5f    /* seconds to reach the shelter    */
#define FLARE_TIME    2.5f    /* seconds a flare lasts           */
#define SAT_RADIUS    13.0f   /* collision circle of the body    */
#define LEVEL_MAX     3       /* each upgrade can grow this far  */
#define LINK_RANGE    85.0f   /* px from the ground station      */
#define LINK_TIME     0.45f   /* seconds to send one photo       */
#define EVENT_TIME    1.3f    /* seconds a message stays visible */

/* ---- Small helpers ------------------------------------------ */

/* xorshift32: small, fast, and repeatable for the same seed */
static uint32_t rnd(Game_t *g)
{
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 17;
    g->rng ^= g->rng << 5;
    return g->rng;
}

/* random number between lo and hi */
static float rnd_range(Game_t *g, float lo, float hi)
{
    return lo + (hi - lo) * ((float)(rnd(g) & 0xFFFF) / 65535.0f);
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void set_event(Game_t *g, GameEvent_t ev, int val)
{
    g->event = ev;
    g->event_val = val;
    g->event_timer = EVENT_TIME;
}

static void end_mission(Game_t *g, EndCause_t cause)
{
    g->screen = GS_OVER;
    g->end_cause = cause;
    if (g->score > g->best) g->best = g->score;
}

bool Game_IsDay(float w)
{
    return fmodf(w, ORBIT_LEN) < DAY_LEN;
}

/* convert a position along the orbit to a row on the LCD */
float Game_ScreenY(const Game_t *g, float w)
{
    return SAT_Y - (w - g->dist);
}

/* 30, 20 or 10 points: the better centred, the higher; 0 = miss */
int Game_PhotoPoints(float distance, float radius)
{
    if (distance < radius * 0.35f) return 30;
    if (distance < radius * 0.75f) return 20;
    if (distance < radius * 1.20f) return 10;
    return 0;
}

/* ---- Missions and upgrades ---------------------------------- */

static void new_mission(Game_t *g)
{
    static const int first[MI_COUNT] = {4, 2, 100, 2};
    static const int step[MI_COUNT]  = {1, 1, 50, 1};

    /* the first orbit always teaches the basic loop */
    g->mission = g->orbit == 1 ? MI_SEND
                               : (MissionType_t)(rnd(g) % MI_COUNT);
    g->goal = first[g->mission] + step[g->mission] * (g->orbit - 1);
    g->done = 0;
}

static void progress(Game_t *g, MissionType_t type, int amount)
{
    if (g->mission != type || g->done >= g->goal) return;
    g->done += amount;
    if (g->done < g->goal) return;
    g->done = g->goal;
    g->missions_won++;
    g->score += 50 * g->orbit;
    set_event(g, EV_MISSION, 50 * g->orbit);
}

static void offer_upgrades(Game_t *g)
{
    /* collect the upgrades that can still grow, then shuffle */
    Upgrade_t list[UP_COUNT];
    int n = 0;
    for (int u = 0; u < UP_COUNT; u++)
        if (u == UP_REPAIR || g->level[u] < LEVEL_MAX)
            list[n++] = (Upgrade_t)u;
    for (int i = n - 1; i > 0; i--) {
        int k = (int)(rnd(g) % (uint32_t)(i + 1));
        Upgrade_t swap = list[i];
        list[i] = list[k];
        list[k] = swap;
    }
    for (int i = 0; i < 3; i++)
        g->offer[i] = i < n ? list[i] : UP_REPAIR;
    g->screen = GS_UPGRADE;
    g->time = 0.0f;
}

static void apply_upgrade(Game_t *g, Upgrade_t up)
{
    if (g->level[up] < LEVEL_MAX) g->level[up]++;
    if (up == UP_MEMORY && g->mem_size < MEM_MAX) g->mem_size += 2;
    if (up == UP_REPAIR) {
        g->hull = HULL_MAX;
        g->battery = 100.0f;
    }
    new_mission(g);
    g->screen = GS_PLAY;
    g->time = 0.0f;
    set_event(g, EV_NEW_ORBIT, g->orbit);
}

/* ---- Start-up ----------------------------------------------- */

void Game_Init(Game_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 1u;     /* xorshift must not be zero */
    g->screen = GS_TITLE;
    g->sat_x = PLAY_W / 2;
    g->battery = 100.0f;
    g->hull = HULL_MAX;
    g->orbit = 1;
    g->mem_size = MEM_START;
}

void Game_Start(Game_t *g)
{
    int best = g->best;            /* these two survive a restart */
    uint32_t rng = g->rng;

    Game_Init(g, rng);
    g->best = best;
    g->battery = 80.0f;
    g->next_glacier_w = SAT_Y + 40.0f;
    g->next_station_w = 620.0f;
    g->next_flare_w = 500.0f;
    g->next_debris_t = 3.0f;
    g->next_pickup_t = 9.0f;
    new_mission(g);
    g->screen = GS_PLAY;
}

/* ---- World: new objects, movement, removal ------------------ */

static void spawn_objects(Game_t *g, float dt)
{
    float horizon = g->dist + SAT_Y + 40.0f; /* just off the top */

    if (horizon >= g->next_glacier_w) {
        for (int i = 0; i < MAX_GLACIERS; i++) {
            Glacier_t *gl = &g->glacier[i];
            if (gl->active) continue;
            gl->active = true;
            gl->taken = false;
            gl->urgent = rnd(g) % 4 == 0;
            gl->x = rnd_range(g, 55, PLAY_W - 55);
            gl->w = g->next_glacier_w;
            /* glaciers melt: they get smaller every orbit */
            gl->r = 34.0f - 3.0f * (float)(g->orbit - 1);
            if (gl->r < 18.0f) gl->r = 18.0f;
            gl->seed = rnd(g);
            break;
        }
        g->next_glacier_w += rnd_range(g, 120, 190);
    }

    if (horizon >= g->next_station_w && !g->station.active) {
        g->station.active = true;
        g->station.x = rnd_range(g, 70, PLAY_W - 70);
        g->station.w = g->next_station_w;
        g->next_station_w += rnd_range(g, 600, 800);
    }

    g->next_debris_t -= dt;
    if (g->next_debris_t <= 0.0f) {
        for (int i = 0; i < MAX_DEBRIS; i++) {
            Debris_t *d = &g->debris[i];
            if (d->active) continue;
            d->active = true;
            d->x = rnd_range(g, 20, PLAY_W - 20);
            d->y = -15.0f;
            d->vx = rnd_range(g, -25, 25);
            d->vy = rnd_range(g, 75, 115) + 8.0f * g->orbit;
            d->r = rnd_range(g, 6, 11);
            d->rot = 0.0f;
            break;
        }
        /* debris becomes denser with every orbit */
        float gap = 2.4f / (1.0f + 0.22f * (float)(g->orbit - 1));
        g->next_debris_t = rnd_range(g, 0.7f * gap, 1.3f * gap);
    }

    g->next_pickup_t -= dt;
    if (g->next_pickup_t <= 0.0f && !g->pickup.active) {
        g->pickup.active = true;
        g->pickup.repair = g->hull < HULL_MAX && (rnd(g) & 1);
        g->pickup.x = rnd_range(g, 30, PLAY_W - 30);
        g->pickup.y = -12.0f;
        g->next_pickup_t = rnd_range(g, 11, 17);
    }
}

static void move_world(Game_t *g, float dt)
{
    float speed = 40.0f + 4.0f * (float)(g->orbit - 1);
    g->dist += clampf(speed, 40.0f, 80.0f) * dt;

    int orbit = 1 + (int)(g->dist / ORBIT_LEN);
    if (orbit != g->orbit) {
        g->orbit = orbit;
        offer_upgrades(g);
    }

    for (int i = 0; i < MAX_GLACIERS; i++) {
        Glacier_t *gl = &g->glacier[i];
        if (gl->active && Game_ScreenY(g, gl->w) > PLAY_H + 45)
            gl->active = false;
    }
    if (g->station.active &&
        Game_ScreenY(g, g->station.w) > PLAY_H + 45)
        g->station.active = false;

    for (int i = 0; i < MAX_DEBRIS; i++) {
        Debris_t *d = &g->debris[i];
        if (!d->active) continue;
        d->x += d->vx * dt;
        d->y += d->vy * dt;
        d->rot += 2.5f * dt;
        if (d->x < 10 || d->x > PLAY_W - 10) d->vx = -d->vx;
        d->x = clampf(d->x, 10, PLAY_W - 10);
        if (d->y > PLAY_H + 15) d->active = false;
    }

    if (g->pickup.active) {
        g->pickup.y += 65.0f * dt;
        if (g->pickup.y > PLAY_H + 12) g->pickup.active = false;
    }
}

/* ---- Satellite: steering, camera, radio, power, damage ------ */

static void steer(Game_t *g, const GameInput_t *in, float dt)
{
    g->sat_dir = 0.0f;
    if (!in->steer) return;

    float speed = SAT_SPEED + 40.0f * g->level[UP_ENGINE];
    if (g->safe_mode) speed *= 0.5f;
    float diff = in->target_x - g->sat_x;
    if (fabsf(diff) < 3.0f) return;       /* close enough */

    g->sat_dir = diff > 0 ? 1.0f : -1.0f;
    float step = clampf(diff, -speed * dt, speed * dt);
    g->sat_x = clampf(g->sat_x + step, SAT_MARGIN,
                      PLAY_W - SAT_MARGIN);
}

static void take_photo(Game_t *g)
{
    if (g->safe_mode) {                   /* camera is off */
        set_event(g, EV_SAFE_ON, 0);
        return;
    }
    if (g->mem_used >= g->mem_size) {
        set_event(g, EV_FULL, 0);
        return;
    }
    if (!Game_IsDay(g->dist)) {           /* optical camera */
        set_event(g, EV_DARK, 0);
        return;
    }

    g->battery -= P_PHOTO;
    g->flash = 0.25f;

    /* find the best glacier under the camera */
    int points = 0;
    Glacier_t *hit = NULL;
    for (int i = 0; i < MAX_GLACIERS; i++) {
        Glacier_t *gl = &g->glacier[i];
        if (!gl->active || gl->taken) continue;
        float dx = gl->x - g->sat_x;
        float dy = gl->w - g->dist;
        /* a better lens accepts a less exact position */
        float r = gl->r * (1.0f + 0.25f * g->level[UP_LENS]);
        int p = Game_PhotoPoints(sqrtf(dx * dx + dy * dy), r);
        if (p > points) {
            points = p;
            hit = gl;
        }
    }
    /* good photos in a row multiply the points by up to 3 */
    g->combo = points >= 20 ? g->combo + 1 : 0;
    bool perfect = points == 30;
    if (g->combo > 1) points *= g->combo > 3 ? 3 : g->combo;
    if (hit) {
        hit->taken = true;
        if (hit->urgent) points *= 2;
    }
    /* a blank photo still costs power and one memory slot */
    g->mem[g->mem_used++] = (uint8_t)points;
    set_event(g, hit ? EV_PHOTO : EV_BLANK, points);
    if (perfect) progress(g, MI_PERFECT, 1);
}

static void downlink(Game_t *g, float dt)
{
    g->linked = false;
    if (g->station.active && !g->safe_mode) {
        float dx = g->station.x - g->sat_x;
        float dy = g->station.w - g->dist;
        g->linked = dx * dx + dy * dy < LINK_RANGE * LINK_RANGE;
    }
    if (!g->linked || g->mem_used == 0) {
        g->link_timer = 0.0f;
        return;
    }
    g->battery -= P_DOWNLINK * dt;
    g->link_timer += dt;
    if (g->link_timer < LINK_TIME) return;

    /* one photo sent: points count only once it is on Earth */
    g->link_timer = 0.0f;
    int points = g->mem[0];
    g->mem_used--;
    memmove(&g->mem[0], &g->mem[1], (size_t)g->mem_used);
    g->score += points;
    g->photos_sent++;
    set_event(g, EV_SENT, points);
    progress(g, MI_SEND, points > 0 ? 1 : 0);
    progress(g, MI_POINTS, points);
}

static void update_power(Game_t *g, float dt)
{
    g->battery -= P_IDLE * dt;
    if (g->sat_dir != 0.0f) g->battery -= P_STEER * dt;
    if (Game_IsDay(g->dist))
        g->battery += (P_SOLAR + 1.0f * g->level[UP_SOLAR]) * dt;
    g->battery = clampf(g->battery, 0.0f, 100.0f);

    /* two thresholds, so the mode does not flicker at the limit */
    if (!g->safe_mode && g->battery < SAFE_ENTER) {
        g->safe_mode = true;
        set_event(g, EV_SAFE_ON, 0);
    } else if (g->safe_mode && g->battery > SAFE_EXIT) {
        g->safe_mode = false;
        set_event(g, EV_SAFE_OFF, 0);
    }
    if (g->battery <= 0.0f) end_mission(g, END_BATTERY);
}

/* the shield costs power, but turns debris into points */
static void use_shield(Game_t *g)
{
    if (g->shield > 0.0f || g->safe_mode) return;
    g->battery -= P_SHIELD;
    g->shield = SHIELD_TIME + 1.0f * g->level[UP_SHIELD];
}

/* solar flare: a warning, then damage outside the safe zone */
static void update_flare(Game_t *g, float dt)
{
    if (g->dist >= g->next_flare_w) {
        g->next_flare_w += ORBIT_LEN;     /* once per orbit ...  */
        if (g->orbit > 1) {               /* ... from the second */
            g->flare_warn = FLARE_WARNING;
            g->flare_x = rnd_range(g, 80, PLAY_W - 80);
            set_event(g, EV_FLARE, 0);
        }
    }
    if (g->flare_warn > 0.0f) {
        g->flare_warn -= dt;
        if (g->flare_warn <= 0.0f) {
            g->flare = FLARE_TIME;
            g->flare_tick = 0.0f;
        }
        return;
    }
    if (g->flare <= 0.0f) return;

    g->flare -= dt;
    bool safe = g->shield > 0.0f ||
                fabsf(g->sat_x - g->flare_x) < SHELTER_HALF;
    if (safe) return;
    g->battery -= P_FLARE * dt;
    g->flare_tick += dt;
    if (g->flare_tick > 0.8f && g->mem_used > 0) {
        g->flare_tick = 0.0f;
        g->mem_used--;                    /* newest photo is lost */
        set_event(g, EV_LOST, 0);
    }
}

static bool touches(const Game_t *g, float x, float y, float r)
{
    float dx = x - g->sat_x, dy = y - SAT_Y;
    return dx * dx + dy * dy < r * r;
}

static void check_collisions(Game_t *g, float dt)
{
    bool shielded = g->shield > 0.0f;
    if (shielded) g->shield -= dt;
    if (g->invuln > 0.0f) g->invuln -= dt;

    if (g->pickup.active &&
        touches(g, g->pickup.x, g->pickup.y, 26.0f)) {
        g->pickup.active = false;
        if (g->pickup.repair) g->hull++;
        else g->battery = clampf(g->battery + 25.0f, 0, 100);
        set_event(g, g->pickup.repair ? EV_REPAIR : EV_CELL, 0);
    }

    for (int i = 0; i < MAX_DEBRIS; i++) {
        Debris_t *d = &g->debris[i];
        if (!d->active) continue;
        float reach = d->r + (shielded ? 32.0f : SAT_RADIUS);
        if (!touches(g, d->x, d->y, reach)) continue;

        if (shielded) {                   /* recycled for points */
            d->active = false;
            g->score += 10;
            set_event(g, EV_RECYCLED, 10);
            progress(g, MI_RECYCLE, 1);
        } else if (g->invuln <= 0.0f) {
            d->active = false;
            g->invuln = 1.5f;
            g->combo = 0;
            set_event(g, EV_HIT, 0);
            if (--g->hull <= 0) {
                end_mission(g, END_HULL);
                return;
            }
        }
    }
}

/* ---- One step of the game ----------------------------------- */

void Game_Update(Game_t *g, const GameInput_t *in, float dt)
{
    g->time += dt;

    /* short pause, so a held finger does not skip a screen */
    bool tap = in->tap && g->time > 0.5f;
    if (g->screen == GS_TITLE || g->screen == GS_OVER) {
        if (tap) Game_Start(g);
        return;
    }
    if (g->screen == GS_UPGRADE) {
        for (int i = 0; tap && i < 3; i++)
            if (in->tap_x >= CARD_X(i) &&
                in->tap_x < CARD_X(i) + CARD_W &&
                in->tap_y >= CARD_Y && in->tap_y < CARD_Y + CARD_H) {
                apply_upgrade(g, g->offer[i]);
                break;
            }
        return;
    }

    if (g->event_timer > 0.0f) {
        g->event_timer -= dt;
        if (g->event_timer <= 0.0f) g->event = EV_NONE;
    }
    if (g->flash > 0.0f) g->flash -= dt;

    move_world(g, dt);
    if (g->screen != GS_PLAY) return;     /* the orbit is done */
    spawn_objects(g, dt);
    steer(g, in, dt);
    if (in->photo) take_photo(g);
    if (in->shield) use_shield(g);
    downlink(g, dt);
    update_flare(g, dt);
    update_power(g, dt);
    if (g->screen == GS_PLAY) check_collisions(g, dt);

    if (g->screen == GS_OVER) g->time = 0.0f;
}
