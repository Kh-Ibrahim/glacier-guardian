/**
 * sound.h - all sounds are calculated, there are no sound files.
 * Plain C like game.c, so a PC can write the same sound to a file.
 */
#ifndef SOUND_H
#define SOUND_H

#include "game.h"

#define SOUND_RATE 22050                  /* samples per second */

void Sound_Update(const Game_t *g);       /* GameTask, each step */
void Sound_Fill(int16_t *stereo, int frames);      /* SoundTask */

#endif
