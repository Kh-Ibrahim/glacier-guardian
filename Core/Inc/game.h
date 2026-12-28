/**
 * game.h - Glacier Guardian: rules of the game.
 *
 * This module is plain C. It never touches a register, the LCD or
 * FreeRTOS, so the same file runs on the STM32F746 and in the unit
 * tests on a PC.
 */
#ifndef GAME_H
#define GAME_H

#include <stdbool.h>
#include <stdint.h>

/* ---- Screen geometry (pixels) ------------------------------- */
#define PLAY_W        384     /* flight area, left part of LCD   */
#define PLAY_H        272     /* full LCD height                 */
#define SAT_Y         200     /* the satellite stays on this row */
#define SAT_MARGIN    30

/* ---- Orbit: distances are pixels flown over the ground ------ */
#define ORBIT_LEN     1600    /* one orbit                       */
#define DAY_LEN       1000    /* first part of an orbit is sunlit */

/* ---- Object pools and resources ----------------------------- */
#define MAX_GLACIERS  4
#define MAX_DEBRIS    8
#define MEM_START     6       /* photo slots at launch           */
#define MEM_MAX       12      /* photo slots with every upgrade  */
#define HULL_MAX      3       /* debris hits before mission loss */
#define SHELTER_HALF  48      /* half width of the flare shelter */

/* ---- Upgrade cards shown between two orbits (pixels) -------- */
#define CARD_Y        92
#define CARD_W        144
#define CARD_H        130
#define CARD_X(i)     (12 + (i) * 156)

/* ---- Power budget (percent, or percent per second) ---------- */
#define P_SOLAR       5.0f    /* solar panels, sunlight only     */
#define P_IDLE        2.2f    /* onboard computer, always        */
#define P_STEER       1.5f    /* while the satellite is moving   */
#define P_DOWNLINK    3.0f    /* while the radio is sending      */
#define P_PHOTO       6.0f    /* one photo                       */
#define P_SHIELD      10.0f   /* one use of the shield           */
#define P_FLARE       14.0f   /* hit by a solar flare            */
#define SAFE_ENTER    10.0f   /* enter safe mode below this      */
#define SAFE_EXIT     25.0f   /* leave safe mode above this      */

typedef enum { GS_TITLE, GS_PLAY, GS_UPGRADE, GS_OVER } GameScreen_t;
typedef enum { END_NONE, END_BATTERY, END_HULL } EndCause_t;

/* Last thing that happened; the display turns it into a message */
typedef enum {
    EV_NONE, EV_PHOTO, EV_BLANK, EV_DARK, EV_FULL, EV_SENT,
    EV_HIT, EV_SAFE_ON, EV_SAFE_OFF, EV_NEW_ORBIT, EV_RECYCLED,
    EV_CELL, EV_REPAIR, EV_FLARE, EV_LOST, EV_MISSION
} GameEvent_t;

/* One goal per orbit */
typedef enum { MI_SEND, MI_PERFECT, MI_POINTS, MI_RECYCLE,
               MI_COUNT } MissionType_t;

/* Upgrades the player can choose after an orbit */
typedef enum { UP_SOLAR, UP_MEMORY, UP_ENGINE, UP_LENS, UP_SHIELD,
               UP_REPAIR, UP_COUNT } Upgrade_t;

typedef struct {              /* a glacier on the ground         */
    bool     active, taken;
    bool     urgent;          /* breaking up: worth double       */
    float    x, w;            /* w = position along the orbit    */
    float    r;
    uint32_t seed;            /* gives every glacier its shape   */
} Glacier_t;

typedef struct {              /* a ground station                */
    bool  active;
    float x, w;
} Station_t;

typedef struct {              /* a piece of space debris         */
    bool  active;
    float x, y, vx, vy, r, rot;
} Debris_t;

typedef struct {              /* a floating pickup               */
    bool  active, repair;     /* repair kit or battery cell      */
    float x, y;
} Pickup_t;

typedef struct {              /* one input sample                */
    bool  steer;              /* finger is on the flight area    */
    float target_x;           /* where the finger is             */
    bool  photo;              /* photo button was just pressed   */
    bool  shield;             /* shield button was just pressed  */
    bool  tap;                /* a finger has just come down ... */
    float tap_x, tap_y;       /* ... at this place               */
} GameInput_t;

typedef struct {
    GameScreen_t screen;
    EndCause_t   end_cause;
    float    time;            /* seconds since the mission began */
    float    dist;            /* ground distance flown           */
    float    sat_x;
    float    sat_dir;         /* -1, 0, +1: thruster flame       */
    float    battery;         /* 0..100 %                        */
    bool     safe_mode;
    bool     linked;          /* ground station in range         */
    float    link_timer;
    int      mem_used, mem_size;
    uint8_t  mem[MEM_MAX];    /* points waiting in each photo    */
    int      hull;
    float    invuln;          /* no damage for a while after hit */
    int      orbit;           /* starts at 1                     */
    int      score, best;
    int      combo;           /* good photos in a row            */
    float    shield;          /* seconds of shield left          */
    float    flare_warn;      /* seconds until the flare hits    */
    float    flare;           /* seconds of flare left           */
    float    flare_x;         /* centre of the safe zone         */
    float    flare_tick;
    MissionType_t mission;
    int      goal, done;      /* mission target and progress     */
    int      missions_won;
    uint8_t  level[UP_COUNT]; /* how often each was chosen       */
    Upgrade_t offer[3];       /* the three cards on screen       */
    int      photos_sent;
    float    flash;           /* camera flash animation          */
    GameEvent_t event;
    int      event_val;
    float    event_timer;
    float    next_glacier_w, next_station_w, next_flare_w;
    float    next_debris_t, next_pickup_t;
    Glacier_t glacier[MAX_GLACIERS];
    Station_t station;
    Debris_t  debris[MAX_DEBRIS];
    Pickup_t  pickup;
    uint32_t  rng;
} Game_t;

void  Game_Init(Game_t *g, uint32_t seed);
void  Game_Start(Game_t *g);
void  Game_Update(Game_t *g, const GameInput_t *in, float dt);

bool  Game_IsDay(float w);              /* is this place sunlit? */
float Game_ScreenY(const Game_t *g, float w);
int   Game_PhotoPoints(float distance, float radius);

#endif /* GAME_H */
