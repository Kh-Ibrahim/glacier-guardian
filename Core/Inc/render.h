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

void Render_Loading(uint16_t *framebuffer, int percent);
void Render_Frame(const Game_t *g, uint16_t *framebuffer);

#endif
