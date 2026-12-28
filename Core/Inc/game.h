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
#define ORBIT_LEN     1300    /* one orbit                       */
#define DAY_LEN       850     /* first part of an orbit is sunlit */

/* ---- Object pools and resources ----------------------------- */
#define MAX_GLACIERS  5
#define MAX_DEBRIS    8
#define MEM_START     6       /* photo slots at launch           */
#define MEM_MAX       12      /* photo slots with every upgrade  */
#define HULL_MAX      3       /* debris hits before mission loss */
#define SHELTER_HALF  48      /* half width of the flare shelter */
#define MAX_FX        6       /* short visual effects            */
#define NAMED_COUNT   6       /* real glaciers in the album      */

/* ---- Focus shot: seconds that PHOTO is held ----------------- */
#define FOCUS_FROM    0.60f   /* the picture is sharp from here  */
#define FOCUS_TO      1.10f   /* ... to here                     */
#define FOCUS_LATE    1.60f   /* the camera fires by itself      */

/* ---- Reset keys shown while the computer is upset ----------- */
#define KEY_COUNT     4
#define KEY_Y         228
#define KEY_W         74
#define KEY_H         40
#define KEY_X(i)      (31 + (i) * 82)
#define CODE_LEN      3

/* ---- Upgrade cards shown between two orbits (pixels) -------- */
#define CARD_Y        92
#define CARD_W        144
#define CARD_H        130
#define CARD_X(i)     (12 + (i) * 156)

/* ---- Power budget (percent, or percent per second) ---------- */
#define P_SOLAR       3.6f    /* solar panels, sunlight only     */
#define P_IDLE        1.5f    /* onboard computer, always        */
#define P_STEER       1.0f    /* while the satellite is moving   */
#define P_DOWNLINK    2.0f    /* while the radio is sending      */
#define P_PHOTO       6.0f    /* one photo                       */
#define P_SHIELD      10.0f   /* one use of the shield           */
#define P_FLARE       14.0f   /* hit by a solar flare            */
#define SAFE_ENTER    10.0f   /* enter safe mode below this      */
#define SAFE_EXIT     25.0f   /* leave safe mode above this      */

typedef enum { GS_TITLE, GS_PLAY, GS_UPGRADE, GS_OVER,
               GS_INFO } GameScreen_t;
/* The game stops and explains each of these the first time */
typedef enum { INFO_DEBRIS, INFO_LAKE, INFO_BOSS, INFO_FAULT,
               INFO_FLARE, INFO_FOCUS } Info_t;
typedef enum { END_NONE, END_BATTERY, END_HULL } EndCause_t;

/* Last thing that happened; the display turns it into a message */
typedef enum {
    EV_NONE, EV_PHOTO, EV_BLANK, EV_DARK, EV_FULL, EV_SENT,
    EV_HIT, EV_SAFE_ON, EV_SAFE_OFF, EV_NEW_ORBIT, EV_RECYCLED,
    EV_CELL, EV_REPAIR, EV_FLARE, EV_LOST, EV_MISSION,
    EV_SHARP, EV_BLURRED, EV_ALBUM, EV_LAKE, EV_WARN, EV_SAVED,
    EV_FLOODED, EV_BOSS, EV_BOUNCE, EV_BOSS_HIT, EV_BOSS_DOWN,
    EV_FAULT, EV_KEY, EV_WRONG, EV_FIXED, EV_WATCHDOG, EV_COUNT
} GameEvent_t;

/* One goal per orbit */
typedef enum { MI_SEND, MI_PERFECT, MI_POINTS, MI_RECYCLE,
               MI_RESCUE, MI_BOSS, MI_COUNT } MissionType_t;

/* Upgrades the player can choose after an orbit */
typedef enum { UP_SOLAR, UP_MEMORY, UP_ENGINE, UP_LENS, UP_SHIELD,
               UP_REPAIR, UP_COUNT } Upgrade_t;

/* What radiation can do to the onboard computer */
typedef enum { FT_NONE, FT_STEER, FT_CAMERA } Fault_t;
typedef enum { FX_SCORE, FX_BURST, FX_BREAK } FxKind_t;

typedef struct {              /* a glacier on the ground         */
    bool     active, taken;
    bool     urgent;          /* breaking up: worth double       */
    bool     lake;            /* swollen lake above a village    */
    int8_t   name;            /* album number, or -1             */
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
    bool  bounced;            /* thrown back at the rocket stage */
    float x, y, vx, vy, r, rot;
} Debris_t;

typedef struct {              /* the dead rocket stage           */
    bool  active;
    float x, y, rot, t;
    float throw_t;            /* seconds until the next piece    */
    float hurt;               /* flashes after it was hit        */
    int   hp, hp_max;
} Boss_t;

typedef struct {              /* flood rescue                    */
    bool  active;
    bool  warned;             /* the lake is photographed        */
    bool  saved;
    float left, total;        /* countdown in seconds            */
    float show;               /* result stays visible            */
} Flood_t;

typedef struct {              /* a short visual effect           */
    FxKind_t kind;
    float    x, y, left;
    int      val;
} Fx_t;

typedef struct {              /* a floating pickup               */
    bool  active, repair;     /* repair kit or battery cell      */
    float x, y;
} Pickup_t;

typedef struct {              /* one input sample                */
    bool  steer;              /* finger is on the flight area    */
    float target_x, target_y; /* where the finger is             */
    bool  photo;              /* photo button is held down       */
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
    uint16_t mem[MEM_MAX];    /* points waiting in each photo    */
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
    uint32_t event_count;     /* tells the sound code of news    */
    bool     photo_was;
    float    focus;           /* seconds that PHOTO is held      */
    Info_t   info;            /* the card on screen now          */
    uint8_t  seen;            /* one bit for each card shown     */
    uint8_t  album;           /* one bit for each real glacier   */
    int      fact;            /* album line on screen            */
    float    fact_left;
    bool     named_due;       /* one real glacier in each orbit  */
    Fault_t  fault;
    float    fault_left;      /* the watchdog acts at zero       */
    uint8_t  code[CODE_LEN];  /* reset keys in the right order   */
    int      code_pos;
    float    shake;           /* the picture shakes after a hit  */
    int      villages, floods, bosses;
    float    next_glacier_w, next_station_w, next_flare_w;
    float    next_lake_w, next_fault_w, next_boss_w;
    float    next_debris_t, next_pickup_t;
    Glacier_t glacier[MAX_GLACIERS];
    Station_t station;
    Debris_t  debris[MAX_DEBRIS];
    Pickup_t  pickup;
    Boss_t    boss;
    Flood_t   flood;
    Fx_t      fx[MAX_FX];
    uint32_t  rng;
} Game_t;

void  Game_Init(Game_t *g, uint32_t seed);
void  Game_Start(Game_t *g);
void  Game_Update(Game_t *g, const GameInput_t *in, float dt);

bool  Game_IsDay(float w);              /* is this place sunlit? */
float Game_Speed(const Game_t *g);        /* ground, in px/s   */
float Game_ScreenY(const Game_t *g, float w);
int   Game_PhotoPoints(float distance, float radius);
bool  Game_InFocus(const Game_t *g);     /* release PHOTO now?    */

#endif /* GAME_H */
