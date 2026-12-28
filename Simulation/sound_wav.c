/*
 * sound_wav.c - writes the sound of a simulated run to a file.
 * The simulator has no audio output, so player.py notes the state every
 * 40 ms and this program feeds it to the same sound.c as on the board.
 * gcc -ICore/Inc Simulation/sound_wav.c Core/Src/sound.c Core/Src/game.c -lm
 * ./a.out < sound.txt > sound.raw       (16 bit, stereo, 22050 Hz)
 */
#include <stdio.h>

#include "sound.h"

int main(void)
{
    enum { STEP = SOUND_RATE / 25 };
    static int16_t out[STEP * 2];
    Game_t g = {0};
    int screen, event, fault, flood, boss;

    while (scanf("%d %d %u %f %f %f %d %d %f %d %f", &screen, &event,
                 &g.event_count, &g.focus, &g.shield, &g.flare_warn,
                 &fault, &flood, &g.flood.left, &boss, &g.dist) == 11) {
        g.screen = (GameScreen_t)screen;
        g.event = (GameEvent_t)event;
        g.fault = (Fault_t)fault;
        g.flood.active = flood;
        g.boss.active = boss;
        Sound_Update(&g);
        Sound_Fill(out, STEP);
        fwrite(out, sizeof out, 1, stdout);
    }
    return 0;
}
