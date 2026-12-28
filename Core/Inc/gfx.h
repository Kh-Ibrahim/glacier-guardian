/** gfx.h - small RGB565 drawing library (software rendering). */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include "fonts.h"

#define LCD_W 480
#define LCD_H 272
#define RGB(r, g, b) \
    ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

void Gfx_SetTarget(uint16_t *framebuffer);   /* buffer to draw into */
void Gfx_SetClip(int x0, int x1);            /* limit drawing to columns */
uint16_t *Gfx_Row(int y);
void Gfx_Pixel(int x, int y, uint16_t c);
void Gfx_HLine(int x, int y, int w, uint16_t c);
void Gfx_VLine(int x, int y, int h, uint16_t c);
void Gfx_Line(int x0, int y0, int x1, int y1, uint16_t c);
void Gfx_Rect(int x, int y, int w, int h, uint16_t c);
void Gfx_FillRect(int x, int y, int w, int h, uint16_t c);
void Gfx_FillCircle(int cx, int cy, int r, uint16_t c);
void Gfx_Circle(int cx, int cy, int r, uint16_t c);
void Gfx_FillPoly(const int *x, const int *y, int n, uint16_t c); /* n <= 16 */
void Gfx_ShadowPoly(const int *x, const int *y, int n); /* half light */
/* rounded box, colour a at the top changing to b at the bottom */
void Gfx_Button(int x, int y, int w, int h, uint16_t a, uint16_t b, uint16_t edge);
uint16_t Gfx_Mix(uint16_t a, uint16_t b, int t);  /* t: 0 = a, 32 = b */
void Gfx_Shade(int x, int y, int w, int h);  /* darken to 1/4 */
void Gfx_Text(int x, int y, const char *s, const sFONT *f, uint16_t c);
void Gfx_TextCentred(int cx, int y, const char *s, const sFONT *f, uint16_t c);
uint16_t Gfx_Dim(uint16_t c);                /* half brightness */

#endif
