/** board.h - everything that depends on the STM32F746G-DISCO board. */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { int x, y; } BoardTouch_t;

void Board_Init(void);
uint16_t *Board_FrameBuffer(int index);     /* 0 or 1 */
uint16_t *Board_MapMemory(void);            /* SDRAM for the ground map */
void Board_ShowBuffer(int index);           /* swap at the next VSYNC */
void Board_EnableVSync(void);
int  Board_ReadTouch(BoardTouch_t out[2]);  /* number of fingers */
bool Board_ButtonPressed(void);             /* blue USER button */
void Board_Led(bool on);
void Board_LedToggle(void);

/* sound: a buffer of two halves; one plays while one is filled */
#define SOUND_FRAMES 512                    /* in each half, stereo */
void Board_StartSound(void);
int16_t *Board_SoundHalf(void);             /* the half that is free */
void Board_SoundReady(int16_t *half);

void Board_Print(const char *text);         /* USART1, ST-LINK COM port */

#endif
