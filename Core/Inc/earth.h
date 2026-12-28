/** earth.h - the pictures of the ground, made once at start-up. */
#ifndef EARTH_H
#define EARTH_H

#include <stdint.h>
#include "game.h"

/* Day and night picture, 384 x 768 pixels of 16 bits, and a height
   map of the same size that is needed only while they are made. */
#define MAP_H     768
#define MAP_BYTES (3u * PLAY_W * MAP_H * 2u)

/* calls progress(0..100) now and then, for the loading screen */
void Earth_Build(uint16_t *memory, void (*progress)(int percent));
const uint16_t *Earth_Row(int row, int night);

#endif
