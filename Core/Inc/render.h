/** render.h - draws one frame of the game. */
#ifndef RENDER_H
#define RENDER_H

#include "game.h"

/* buttons on the touch screen (same column, two rows) */
#define BTN_X    388
#define BTN_W    88
#define SHIELD_Y 158
#define SHIELD_H 44
#define PHOTO_Y  208
#define PHOTO_H  60

/* two 384 x 512 ground maps (day and night) of 16-bit pixels */
#define MAP_H 512
#define MAP_BYTES (2u * PLAY_W * MAP_H * 2u)

void Render_BuildMaps(uint16_t *memory);  /* once, at start-up */
void Render_Frame(const Game_t *g, uint16_t *framebuffer);

#endif
