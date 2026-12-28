/**
 * sound.c - a small synthesizer with three voices:
 *   1. effects: a short list of notes for each game event
 *   2. background: shield hum, alarm, or the rocket stage's rumble
 *   3. music: a quiet tune that follows day, night and danger
 *
 * GameTask only writes a few flags; SoundTask reads them while it
 * fills the next piece of the DMA buffer. No locks are needed.
 */
#include "sound.h"

#include <stddef.h>

typedef struct { uint16_t hz, ms; } Note_t;     /* 0 ms ends a list */

static const Note_t
    s_photo[]  = {{1760, 30}, {1320, 45}, {0, 0}},
    s_sharp[]  = {{1318, 60}, {1760, 60}, {2637, 140}, {0, 0}},
    s_bad[]    = {{220, 90}, {165, 150}, {0, 0}},
    s_sent[]   = {{988, 60}, {1318, 110}, {0, 0}},
    s_hit[]    = {{110, 70}, {82, 90}, {55, 220}, {0, 0}},
    s_good[]   = {{784, 70}, {988, 70}, {1175, 120}, {0, 0}},
    s_win[]    = {{523, 90}, {659, 90}, {784, 90}, {1047, 260}, {0, 0}},
    s_lose[]   = {{440, 140}, {370, 140}, {311, 140}, {233, 380}, {0, 0}},
    s_album[]  = {{784, 70}, {1175, 70}, {1568, 70}, {1976, 200}, {0, 0}},
    s_bounce[] = {{660, 25}, {880, 25}, {1175, 60}, {0, 0}},
    s_boss[]   = {{98, 180}, {92, 180}, {87, 360}, {0, 0}},
    s_crash[]  = {{196, 50}, {147, 50}, {98, 120}, {0, 0}},
    s_key[]    = {{1047, 50}, {0, 0}},
    s_warn[]   = {{880, 110}, {587, 110}, {880, 110}, {587, 160}, {0, 0}};

static const Note_t *const effect[EV_COUNT] = {
    [EV_PHOTO] = s_photo,   [EV_BLANK] = s_bad,     [EV_DARK] = s_bad,
    [EV_FULL] = s_bad,      [EV_SENT] = s_sent,     [EV_HIT] = s_hit,
    [EV_SAFE_ON] = s_lose,  [EV_SAFE_OFF] = s_good,
    [EV_NEW_ORBIT] = s_good, [EV_RECYCLED] = s_bounce,
    [EV_CELL] = s_good,     [EV_REPAIR] = s_good,   [EV_FLARE] = s_warn,
    [EV_LOST] = s_bad,      [EV_MISSION] = s_win,   [EV_SHARP] = s_sharp,
    [EV_BLURRED] = s_bad,   [EV_ALBUM] = s_album,   [EV_LAKE] = s_warn,
    [EV_WARN] = s_sharp,    [EV_SAVED] = s_win,     [EV_FLOODED] = s_lose,
    [EV_BOSS] = s_boss,     [EV_BOUNCE] = s_bounce, [EV_BOSS_HIT] = s_crash,
    [EV_BOSS_DOWN] = s_win, [EV_FAULT] = s_warn,    [EV_KEY] = s_key,
    [EV_WRONG] = s_bad,     [EV_FIXED] = s_good,    [EV_WATCHDOG] = s_bad,
};

/* tunes: 16 steps each, 0 = rest (notes in Hz) */
static const uint16_t tune[3][16] = {
    {330, 0, 392, 0, 494, 0, 440, 392, 294, 0, 370, 0, 440, 0, 392, 0},
    {165, 0, 0, 247, 0, 0, 196, 0, 147, 0, 0, 220, 0, 0, 185, 0},
    {110, 110, 0, 131, 110, 0, 147, 131, 110, 110, 0, 165, 156, 0, 131, 0}};
static const uint16_t step_ms[3] = {260, 340, 170};

typedef enum { BG_NONE, BG_SHIELD, BG_ALARM, BG_FOCUS } Background_t;

/* written by GameTask, read by SoundTask */
static volatile uint8_t want_effect, want_bg, want_tune;
static volatile uint16_t focus_hz;

void Sound_Update(const Game_t *g)
{
    static uint32_t seen;
    static GameScreen_t screen;

    if (g->event_count != seen) {
        seen = g->event_count;
        want_effect = (uint8_t)g->event;
    }
    if (g->screen == GS_OVER && screen == GS_PLAY) want_effect = EV_FLOODED;
    screen = g->screen;

    bool play = screen == GS_PLAY;
    uint8_t bg = BG_NONE;
    if (play && g->focus > 0.15f) {
        /* the pitch rises until the picture is sharp */
        float f = g->focus < FOCUS_FROM ? g->focus / FOCUS_FROM : 1.0f;
        focus_hz = Game_InFocus(g) ? 1318 : (uint16_t)(440.0f + 440.0f * f);
        bg = BG_FOCUS;
    } else if (play && g->shield > 0.0f) {
        bg = BG_SHIELD;
    } else if (play && (g->flare_warn > 0.0f || g->fault ||
               (g->flood.active && g->flood.left < 6.0f))) {
        bg = BG_ALARM;
    }
    want_bg = bg;
    want_tune = play && g->boss.active ? 2 : (Game_IsDay(g->dist) ? 0 : 1);
}

/* triangle wave, -4096..4096, from a 32-bit phase */
static int32_t triangle(uint32_t phase)
{
    int32_t v = (int32_t)(phase >> 18);              /* 0..16383 */
    return v < 8192 ? v - 4096 : 12288 - v;
}

static uint32_t pitch(uint32_t hz)
{
    return hz * (uint32_t)(4294967296.0 / SOUND_RATE);
}

void Sound_Fill(int16_t *out, int frames)
{
    static const Note_t *note;                  /* effect voice */
    static uint32_t ph1, ph2, ph3, clock, len, left;
    static uint32_t m_left, m_len = 1, m_step, m_hz;

    if (want_effect) {
        note = effect[want_effect];
        want_effect = 0;
        left = 0;
        if (note) left = len = note->ms * SOUND_RATE / 1000u;
    }
    uint8_t bg = want_bg, t = want_tune;

    while (frames-- > 0) {
        int32_t mix = 0;
        clock++;

        if (note && left == 0) {                /* next note */
            note++;
            if (note->ms == 0) note = NULL;
            else left = len = note->ms * SOUND_RATE / 1000u;
        }
        if (note && left > 0) {
            ph1 += pitch(note->hz);
            mix += triangle(ph1) * (int32_t)(left * 256u / len) / 110;
            left--;
        }

        if (bg == BG_SHIELD) {                  /* 116 Hz, trembling */
            ph2 += pitch(116);
            int32_t beat = triangle(clock * pitch(7)) / 64 + 128;
            mix += triangle(ph2) * beat / 420;
        } else if (bg == BG_ALARM) {            /* beep, beep */
            uint32_t p = clock % (SOUND_RATE / 2);
            ph2 += pitch(740);
            if (p < SOUND_RATE / 10) mix += triangle(ph2) / 3;
        } else if (bg == BG_FOCUS) {
            ph2 += pitch(focus_hz);
            mix += triangle(ph2) / 4;
        }

        if (m_left == 0) {                      /* next music step */
            m_step = (m_step + 1) & 15;
            m_len = m_left = step_ms[t] * SOUND_RATE / 1000u;
            m_hz = tune[t][m_step];
        }
        if (m_hz) {
            ph3 += pitch(m_hz);
            mix += triangle(ph3) * (int32_t)(m_left * 256u / m_len) / 900;
        }
        m_left--;

        *out++ = (int16_t)mix;                  /* left and right */
        *out++ = (int16_t)mix;
    }
}
