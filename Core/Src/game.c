/**
 * game.c - Glacier Guardian: rules of the game.
 *
 * GameTask calls Game_Update() every 20 ms. Each call moves the
 * world by dt seconds, applies the player's input and settles the
 * three budgets: battery, photo memory and hull. Between two orbits
 * the player picks one upgrade, so every mission plays differently.
 * plan_orbit() gives each orbit one special event at most, and the
 * game stops to explain every event the first time it happens.
 */
#include "game.h"

#include <math.h>
#include <string.h>

#define SAT_SPEED     150.0f  /* px/s                            */
#define SHIELD_TIME   2.5f    /* seconds per use                 */
#define FLARE_WARNING 5.0f    /* seconds to reach the shelter    */
#define FLARE_TIME    2.5f    /* seconds a flare lasts           */
#define SAT_RADIUS    13.0f   /* collision circle of the body    */
#define LEVEL_MAX     3       /* each upgrade can grow this far  */
#define LINK_RANGE    85.0f   /* px from the ground station      */
#define LINK_TIME     0.45f   /* seconds to send one photo       */
#define EVENT_TIME    1.8f    /* seconds a message stays visible */
#define FACT_TIME     5.0f    /* seconds an album line is shown  */
#define NEVER         1e9f    /* place that is never reached     */
#define LAKE_TO_LINK  420.0f  /* px from a lake to its station   */
#define WATCHDOG_TIME 15.0f   /* seconds to type the reset keys  */
#define BOSS_REACH    36.0f   /* collision circle of the stage   */
#define BOSS_Y        72.0f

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
    g->event_count++;
}

/* start a visual effect in the oldest slot */
static void add_fx(Game_t *g, FxKind_t kind, float x, float y,
                   int val)
{
    Fx_t *f = &g->fx[0];
    for (int i = 1; i < MAX_FX; i++)
        if (g->fx[i].left < f->left) f = &g->fx[i];
    *f = (Fx_t){kind, x, y, 1.0f, val};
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

/* the ground speed grows slowly, up to a limit */
float Game_Speed(const Game_t *g)
{
    /* the whole flight long, a little faster all the time */
    return clampf(27.0f + 3.0f * g->dist / ORBIT_LEN, 27, 51);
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

/* stop the game and show a card, but only the first time */
static void explain(Game_t *g, Info_t what)
{
    if (g->seen >> what & 1) return;
    g->seen |= (uint8_t)(1u << what);
    g->info = what;
    g->screen = GS_INFO;
    g->time = 0.0f;
}

/* a better lens also keeps the picture sharp for longer */
bool Game_InFocus(const Game_t *g)
{
    return g->focus >= FOCUS_FROM &&
           g->focus <= FOCUS_TO + 0.05f * g->level[UP_LENS];
}

/* ---- Missions and upgrades ---------------------------------- */

/* choose where the special events of this orbit take place */
static void plan_orbit(Game_t *g)
{
    float start = ORBIT_LEN * (float)(g->orbit - 1);
    /* orbit 1 is quiet; then the four events take turns */
    int turn = g->orbit > 1 ? (g->orbit - 2) % 4 : -1;

    g->next_lake_w = turn == 0 ? start + 260.0f : NEVER;
    g->next_boss_w = turn == 1 ? start + 350.0f : NEVER;
    g->next_fault_w = turn == 2 ? start + 300.0f : NEVER;
    g->next_flare_w = turn == 3 ? start + 880.0f : NEVER;
    g->named_due = true;
}

static void new_mission(Game_t *g)
{
    static const int first[MI_COUNT] = {4, 2, 100, 2, 1, 1};
    static const int step[MI_COUNT]  = {1, 1, 50, 1, 0, 0};

    /* the mission is the special event, if the orbit has one */
    if (g->orbit == 1) g->mission = MI_SEND;
    else if (g->next_lake_w < NEVER) g->mission = MI_RESCUE;
    else if (g->next_boss_w < NEVER) g->mission = MI_BOSS;
    else g->mission = (MissionType_t)(rnd(g) % MI_RESCUE);
    g->goal = first[g->mission] + step[g->mission] * (g->orbit / 3);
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
    if (g->hull < HULL_MAX) g->hull++;    /* a small repair      */
    plan_orbit(g);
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
    int best = g->best;            /* these survive a restart */
    uint8_t album = g->album, seen = g->seen;
    uint32_t rng = g->rng, count = g->event_count;

    Game_Init(g, rng);
    g->best = best;
    g->album = album;
    g->seen = seen;
    g->event_count = count;
    g->battery = 80.0f;
    g->next_glacier_w = SAT_Y + 40.0f;
    g->next_station_w = 560.0f;
    g->next_debris_t = 10.0f;
    g->next_pickup_t = 9.0f;
    plan_orbit(g);
    new_mission(g);
    g->screen = GS_PLAY;
}

/* ---- World: new objects, movement, removal ------------------ */

/* put a glacier (or a lake) in a free slot */
static Glacier_t *add_glacier(Game_t *g, float w)
{
    for (int i = 0; i < MAX_GLACIERS; i++) {
        Glacier_t *gl = &g->glacier[i];
        if (gl->active) continue;
        *gl = (Glacier_t){.active = true, .name = -1, .w = w};
        gl->x = rnd_range(g, 55, PLAY_W - 55);
        /* glaciers melt: they get smaller every orbit */
        gl->r = 34.0f - 1.5f * (float)(g->orbit - 1);
        if (gl->r < 24.0f) gl->r = 24.0f;
        gl->seed = rnd(g);
        return gl;
    }
    return NULL;
}

/* one glacier in each orbit is a real one, new ones first */
static void name_glacier(Game_t *g, Glacier_t *gl)
{
    int n = (int)(rnd(g) % NAMED_COUNT);
    for (int i = 0; i < NAMED_COUNT && (g->album >> n & 1); i++)
        n = (n + 1) % NAMED_COUNT;
    gl->name = (int8_t)n;
    gl->urgent = false;
    gl->r += 4.0f;
    g->named_due = false;
}

/* the lake, and a station that can be reached just in time */
static void start_flood(Game_t *g)
{
    float w = g->next_lake_w;
    Glacier_t *gl = add_glacier(g, w);
    g->next_lake_w = NEVER;
    if (!gl) return;
    gl->lake = true;
    gl->r = 34.0f;
    g->next_glacier_w = w + 180.0f;
    g->next_station_w = w + LAKE_TO_LINK;
    g->flood = (Flood_t){.active = true};
    g->flood.total = (w + LAKE_TO_LINK + 60.0f - g->dist) /
                     Game_Speed(g);
    g->flood.left = g->flood.total;
    set_event(g, EV_LAKE, 0);
    explain(g, INFO_LAKE);
}

static Debris_t *add_debris(Game_t *g, float x, float y)
{
    for (int i = 0; i < MAX_DEBRIS; i++) {
        Debris_t *d = &g->debris[i];
        if (d->active) continue;
        *d = (Debris_t){.active = true, .x = x, .y = y};
        d->r = rnd_range(g, 6, 11);
        return d;
    }
    return NULL;
}

static void spawn_objects(Game_t *g, float dt)
{
    float horizon = g->dist + SAT_Y + 40.0f; /* just off the top */

    if (horizon >= g->next_lake_w) start_flood(g);

    if (horizon >= g->next_glacier_w) {
        float w = g->next_glacier_w;
        /* keep the ground around a lake free */
        Glacier_t *gl = NULL;
        if (fabsf(w - g->next_lake_w) > 90.0f)
            gl = add_glacier(g, w);
        if (gl) {
            gl->urgent = rnd(g) % 4 == 0;
            float p = fmodf(w, ORBIT_LEN);
            if (g->named_due && p > 150.0f && p < DAY_LEN - 60.0f &&
                (p > 450.0f || rnd(g) % 3 == 0))
                name_glacier(g, gl);
        }
        g->next_glacier_w += rnd_range(g, 160, 230);
    }

    if (horizon >= g->next_station_w && !g->station.active) {
        g->station.active = true;
        g->station.x = rnd_range(g, 70, PLAY_W - 70);
        g->station.w = g->next_station_w;
        g->next_station_w += rnd_range(g, 600, 800);
    }

    /* no new debris during a special event: one thing at a time */
    if (!g->fault && !g->boss.active && !g->flood.active &&
        g->flare_warn <= 0.0f && g->flare <= 0.0f)
        g->next_debris_t -= dt;
    if (g->next_debris_t <= 0.0f) {
        Debris_t *d = add_debris(g, rnd_range(g, 20, PLAY_W - 20),
                                 -15.0f);
        if (d) {
            d->vx = rnd_range(g, -15, 15);
            d->vy = rnd_range(g, 50, 70) + 5.0f * (float)g->orbit;
        }
        /* debris becomes denser with every orbit */
        float gap = 4.4f / (1.0f + 0.18f * (float)(g->orbit - 1));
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
    g->dist += Game_Speed(g) * dt;

    int orbit = 1 + (int)(g->dist / ORBIT_LEN);
    if (orbit != g->orbit) {
        g->orbit = orbit;
        g->boss.active = g->flood.active = false;
        g->flare_warn = g->flare = 0.0f;
        g->fault = FT_NONE;
        g->focus = 0.0f;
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
        if (d->y > 50.0f && !g->boss.active) explain(g, INFO_DEBRIS);
        if (d->y > PLAY_H + 15 || d->y < -40) d->active = false;
    }

    if (g->pickup.active) {
        g->pickup.y += 45.0f * dt;
        if (g->pickup.y > PLAY_H + 12) g->pickup.active = false;
    }
}

/* ---- Satellite: steering, camera, radio, power, damage ------ */

static void steer(Game_t *g, const GameInput_t *in, float dt)
{
    g->sat_dir = 0.0f;
    if (!in->steer) return;
    /* a finger on the reset keys does not steer */
    if (g->fault && in->target_y >= KEY_Y) return;

    float speed = SAT_SPEED + 40.0f * g->level[UP_ENGINE];
    if (g->safe_mode) speed *= 0.5f;
    float target = in->target_x;
    if (g->fault == FT_STEER) target = PLAY_W - target;
    float diff = target - g->sat_x;
    if (fabsf(diff) < 3.0f) return;       /* close enough */

    g->sat_dir = diff > 0 ? 1.0f : -1.0f;
    float step = clampf(diff, -speed * dt, speed * dt);
    g->sat_x = clampf(g->sat_x + step, SAT_MARGIN,
                      PLAY_W - SAT_MARGIN);
}

/* can the camera work now? If not, tell the player why */
static bool camera_ready(Game_t *g)
{
    GameEvent_t why = EV_NONE;
    bool lake = false;
    for (int i = 0; i < MAX_GLACIERS; i++) {
        const Glacier_t *gl = &g->glacier[i];
        if (gl->active && gl->lake && !gl->taken &&
            fabsf(gl->w - g->dist) < 60.0f) lake = true;
    }
    if (g->safe_mode) why = EV_SAFE_ON;
    else if (g->fault == FT_CAMERA) why = EV_FAULT;
    else if (!Game_IsDay(g->dist)) why = EV_DARK;
    else if (g->mem_used >= g->mem_size && !lake) why = EV_FULL;
    if (why != EV_NONE) set_event(g, why, g->fault);
    return why == EV_NONE;
}

static void photo_lake(Game_t *g, Glacier_t *gl)
{
    gl->taken = true;                     /* uses no memory slot */
    g->flood.warned = true;
    add_fx(g, FX_BURST, g->sat_x, SAT_Y, 0);
    set_event(g, EV_WARN, 0);
}

static void add_to_album(Game_t *g, int name)
{
    bool is_new = !(g->album >> name & 1);
    g->album |= (uint8_t)(1u << name);
    g->fact = name;
    g->fact_left = FACT_TIME;
    int bonus = is_new ? 50 : 20;
    g->score += bonus;
    set_event(g, EV_ALBUM, bonus);
}

static void take_photo(Game_t *g, bool sharp, bool blurred)
{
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
    if (hit && hit->lake) {
        photo_lake(g, hit);
        return;
    }
    if (g->mem_used >= g->mem_size) return;
    /* in focus: always perfect, and 40 if it is centred too */
    if (hit && sharp) points = points == 30 ? 40 : 30;
    if (hit && blurred) points = 10;
    /* good photos in a row multiply the points by up to 3 */
    g->combo = points >= 20 ? g->combo + 1 : 0;
    bool perfect = points >= 30;
    if (g->combo > 1) points *= g->combo > 3 ? 3 : g->combo;
    if (hit) {
        hit->taken = true;
        if (hit->urgent) points *= 2;
        add_fx(g, FX_SCORE, g->sat_x, SAT_Y - 34, points);
    }
    /* a blank photo still costs power and one memory slot */
    g->mem[g->mem_used++] = (uint16_t)points;
    GameEvent_t ev = sharp ? EV_SHARP : EV_PHOTO;
    if (blurred) ev = EV_BLURRED;
    set_event(g, hit ? ev : EV_BLANK, points);
    if (perfect) progress(g, MI_PERFECT, 1);
    if (hit && hit->name >= 0) add_to_album(g, hit->name);
}

/* a short press takes a photo at once; holding PHOTO starts the
   focus ring, and letting go inside the green part is perfect */
static void camera(Game_t *g, const GameInput_t *in, float dt)
{
    bool pressed = in->photo && !g->photo_was;
    g->photo_was = in->photo;
    if (pressed && camera_ready(g)) {
        g->focus = dt;
        return;
    }
    if (g->focus <= 0.0f) return;
    g->focus += dt;
    bool late = g->focus >= FOCUS_LATE;
    if (in->photo && !late) return;
    bool sharp = !late && Game_InFocus(g);
    g->focus = 0.0f;
    if (camera_ready(g)) take_photo(g, sharp, late);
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
    memmove(&g->mem[0], &g->mem[1],
            (size_t)g->mem_used * sizeof(g->mem[0]));
    g->score += points;
    g->photos_sent++;
    set_event(g, EV_SENT, points);
    progress(g, MI_SEND, points > 0 ? 1 : 0);
    progress(g, MI_POINTS, points);
    /* the basics are learned: time for the focus shot */
    if (g->photos_sent == 3) explain(g, INFO_FOCUS);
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

/* ---- Special events ----------------------------------------- */

/* flood: photograph the lake, then reach a station in time */
static void update_flood(Game_t *g, float dt)
{
    Flood_t *f = &g->flood;
    if (f->show > 0.0f) f->show -= dt;
    if (!f->active) return;
    f->left -= dt;

    if (f->warned && g->station.active) {
        /* the emergency radio works in safe mode too */
        float dx = g->station.x - g->sat_x;
        float dy = g->station.w - g->dist;
        if (dx * dx + dy * dy < LINK_RANGE * LINK_RANGE) {
            f->active = false;
            f->saved = true;
            f->show = 3.0f;
            g->villages++;
            g->score += 150;
            progress(g, MI_RESCUE, 1);
            set_event(g, EV_SAVED, 150);
            return;
        }
    }
    bool missed = false;                  /* lake is behind us   */
    for (int i = 0; i < MAX_GLACIERS; i++) {
        const Glacier_t *gl = &g->glacier[i];
        if (gl->active && gl->lake && !gl->taken &&
            g->dist - gl->w > 60.0f) missed = true;
    }
    if (!missed && f->left > 0.0f) return;
    f->active = false;
    f->saved = false;
    f->show = 3.0f;
    g->floods++;
    g->combo = 0;
    set_event(g, EV_FLOODED, 0);
}

/* the dead rocket stage tumbles in and throws pieces at us */
static void update_boss(Game_t *g, float dt)
{
    Boss_t *b = &g->boss;
    if (!b->active) {
        if (g->dist < g->next_boss_w || g->fault) return;
        g->next_boss_w = NEVER;
        int hp = g->orbit < 16 ? 2 + (g->orbit + 1) / 4 : 6;
        *b = (Boss_t){.active = true, .x = PLAY_W / 2, .y = -60,
                      .throw_t = 3.0f,
                      .hp = hp, .hp_max = hp};
        set_event(g, EV_BOSS, 0);
        explain(g, INFO_BOSS);
        return;
    }
    b->t += dt;
    b->rot += 0.9f * dt;
    if (b->hurt > 0.0f) b->hurt -= dt;
    if (b->y < BOSS_Y) b->y += 55.0f * dt;
    b->x = PLAY_W / 2 + 115.0f * sinf(b->t * 0.7f);

    b->throw_t -= dt;
    if (b->throw_t > 0.0f) return;
    /* the first stage is slow, later ones throw faster */
    float gap = g->orbit < 16 ? 3.9f - 0.15f * (float)g->orbit : 1.5f;
    b->throw_t = rnd_range(g, 0.8f * gap, 1.2f * gap);
    Debris_t *d = add_debris(g, b->x, b->y + 20.0f);
    if (!d) return;
    /* aim at the place where the satellite is now */
    d->vy = 62.0f + 3.0f * (float)g->orbit;
    d->vx = (g->sat_x - b->x) * d->vy / (SAT_Y - d->y);
    d->r = 9.0f;
}

/* pieces thrown back by the shield fly home to the stage */
static void update_bounced(Game_t *g)
{
    Boss_t *b = &g->boss;
    for (int i = 0; i < MAX_DEBRIS; i++) {
        Debris_t *d = &g->debris[i];
        if (!d->active || !d->bounced) continue;
        if (!b->active) {
            d->bounced = false;           /* nothing left to hit */
            d->active = false;
            continue;
        }
        float dx = b->x - d->x, dy = b->y - d->y;
        float len = sqrtf(dx * dx + dy * dy);
        if (len > BOSS_REACH) {
            d->vx = 260.0f * dx / len;
            d->vy = 260.0f * dy / len;
            continue;
        }
        d->active = false;
        b->hurt = 0.4f;
        add_fx(g, FX_BREAK, d->x, d->y, 0);
        if (--b->hp > 0) {
            set_event(g, EV_BOSS_HIT, b->hp);
            continue;
        }
        b->active = false;
        g->bosses++;
        g->shake = 0.6f;
        int bonus = 200 + 50 * ((g->orbit + 1) / 4 - 1);
        g->score += bonus;
        g->battery = clampf(g->battery + 30.0f, 0, 100);
        for (int k = 0; k < 4; k++)
            add_fx(g, FX_BREAK, b->x + rnd_range(g, -40, 40),
                   b->y + rnd_range(g, -25, 25), 0);
        progress(g, MI_BOSS, 1);
        set_event(g, EV_BOSS_DOWN, bonus);
    }
}

/* radiation upsets the computer until the reset keys are typed */
static void start_fault(Game_t *g)
{
    g->next_fault_w = NEVER;
    g->fault = rnd(g) & 1 ? FT_STEER : FT_CAMERA;
    g->fault_left = WATCHDOG_TIME;
    g->code_pos = 0;
    for (int i = 0; i < CODE_LEN; i++) {
        g->code[i] = (uint8_t)(rnd(g) % KEY_COUNT);
        if (i && g->code[i] == g->code[i - 1])
            g->code[i] = (uint8_t)((g->code[i] + 1) % KEY_COUNT);
    }
    g->focus = 0.0f;
    set_event(g, EV_FAULT, g->fault);
    explain(g, INFO_FAULT);
}

static void update_fault(Game_t *g, const GameInput_t *in, float dt)
{
    if (!g->fault) {
        if (g->dist >= g->next_fault_w && !g->flood.active)
            start_fault(g);
        return;
    }
    if (in->tap && in->tap_y >= KEY_Y) {
        for (int i = 0; i < KEY_COUNT; i++) {
            if (in->tap_x < KEY_X(i) || in->tap_x >= KEY_X(i) + KEY_W)
                continue;
            if (i != g->code[g->code_pos]) {
                g->code_pos = 0;          /* start again */
                set_event(g, EV_WRONG, 0);
            } else if (++g->code_pos < CODE_LEN) {
                set_event(g, EV_KEY, 0);
            } else {
                g->fault = FT_NONE;
                g->score += 40;
                set_event(g, EV_FIXED, 40);
                return;
            }
        }
    }
    g->fault_left -= dt;
    if (g->fault_left > 0.0f) return;
    g->fault = FT_NONE;                   /* watchdog restart    */
    g->battery = clampf(g->battery - 15.0f, 1, 100);
    set_event(g, EV_WATCHDOG, 0);
}

/* solar flare: a warning, then damage outside the safe zone */
static void update_flare(Game_t *g, float dt)
{
    if (g->dist >= g->next_flare_w && !g->fault) {
        g->next_flare_w = NEVER;          /* once per orbit      */
        g->flare_warn = FLARE_WARNING;
        g->flare_x = rnd_range(g, 80, PLAY_W - 80);
        set_event(g, EV_FLARE, 0);
        explain(g, INFO_FLARE);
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
        if (!d->active || d->bounced) continue;
        float reach = d->r + (shielded ? 32.0f : SAT_RADIUS);
        if (!touches(g, d->x, d->y, reach)) continue;

        if (shielded && g->boss.y > 20.0f && g->boss.active) {
            /* back to the sender */
            d->bounced = true;
            g->score += 10;
            g->battery = clampf(g->battery + 5.0f, 0, 100);
            add_fx(g, FX_BURST, d->x, d->y, 0);
            set_event(g, EV_BOUNCE, 10);
            progress(g, MI_RECYCLE, 1);
        } else if (shielded) {            /* recycled for points */
            d->active = false;
            g->score += 10;
            add_fx(g, FX_BURST, d->x, d->y, 0);
            set_event(g, EV_RECYCLED, 10);
            progress(g, MI_RECYCLE, 1);
        } else if (g->invuln <= 0.0f) {
            d->active = false;
            g->invuln = 3.0f;
            g->combo = 0;
            g->shake = 0.4f;
            add_fx(g, FX_BREAK, d->x, d->y, 0);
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
    if (g->screen == GS_INFO) {
        if (tap) g->screen = GS_PLAY;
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
    if (g->shake > 0.0f) g->shake -= dt;
    if (g->fact_left > 0.0f) g->fact_left -= dt;
    for (int i = 0; i < MAX_FX; i++)
        if (g->fx[i].left > 0.0f) g->fx[i].left -= dt;

    move_world(g, dt);
    if (g->screen != GS_PLAY) return;     /* a menu has opened */
    spawn_objects(g, dt);
    steer(g, in, dt);
    camera(g, in, dt);
    if (in->shield) use_shield(g);
    update_flood(g, dt);
    downlink(g, dt);
    update_boss(g, dt);
    update_bounced(g);
    update_fault(g, in, dt);
    update_flare(g, dt);
    update_power(g, dt);
    if (g->screen == GS_PLAY) check_collisions(g, dt);

    if (g->screen == GS_OVER) g->time = 0.0f;
}
