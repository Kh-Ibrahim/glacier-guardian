/**
 * gfx.c - small RGB565 drawing library.
 *
 * Everything is drawn by the CPU into the hidden frame buffer in
 * SDRAM. Every function clips, so objects may be partly off screen.
 */
#include "gfx.h"

#include <stdlib.h>
#include <string.h>

static uint16_t *fb;
static int clip_x0 = 0, clip_x1 = LCD_W;

void Gfx_SetTarget(uint16_t *framebuffer) { fb = framebuffer; }
void Gfx_SetClip(int x0, int x1) { clip_x0 = x0; clip_x1 = x1; }
uint16_t *Gfx_Row(int y) { return fb + y * LCD_W; }

void Gfx_Pixel(int x, int y, uint16_t c)
{
    if (x >= clip_x0 && x < clip_x1 && y >= 0 && y < LCD_H)
        fb[y * LCD_W + x] = c;
}

void Gfx_HLine(int x, int y, int w, uint16_t c)
{
    if (y < 0 || y >= LCD_H) return;
    int x1 = x + w;
    if (x < clip_x0) x = clip_x0;
    if (x1 > clip_x1) x1 = clip_x1;
    for (uint16_t *p = fb + y * LCD_W + x; x < x1; x++) *p++ = c;
}

void Gfx_VLine(int x, int y, int h, uint16_t c)
{
    while (h-- > 0) Gfx_Pixel(x, y++, c);
}

/* Bresenham line */
void Gfx_Line(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        Gfx_Pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void Gfx_Rect(int x, int y, int w, int h, uint16_t c)
{
    Gfx_HLine(x, y, w, c);
    Gfx_HLine(x, y + h - 1, w, c);
    Gfx_VLine(x, y, h, c);
    Gfx_VLine(x + w - 1, y, h, c);
}

void Gfx_FillRect(int x, int y, int w, int h, uint16_t c)
{
    while (h-- > 0) Gfx_HLine(x, y++, w, c);
}

/* circle as a stack of horizontal lines */
void Gfx_FillCircle(int cx, int cy, int r, uint16_t c)
{
    int x = r;
    for (int y = 0; y <= r; y++) {
        while (x * x + y * y > r * r + r) x--;
        Gfx_HLine(cx - x, cy + y, 2 * x + 1, c);
        if (y) Gfx_HLine(cx - x, cy - y, 2 * x + 1, c);
    }
}

/* midpoint circle */
void Gfx_Circle(int cx, int cy, int r, uint16_t c)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        Gfx_Pixel(cx + x, cy + y, c); Gfx_Pixel(cx - x, cy + y, c);
        Gfx_Pixel(cx + x, cy - y, c); Gfx_Pixel(cx - x, cy - y, c);
        Gfx_Pixel(cx + y, cy + x, c); Gfx_Pixel(cx - y, cy + x, c);
        Gfx_Pixel(cx + y, cy - x, c); Gfx_Pixel(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

/* polygon: on every row, fill between pairs of edge crossings */
static void fill_poly(const int *x, const int *y, int n, uint16_t c,
                      void (*line)(int x, int y, int w, uint16_t c))
{
    int top = y[0], bottom = y[0];
    for (int i = 1; i < n; i++) {
        if (y[i] < top) top = y[i];
        if (y[i] > bottom) bottom = y[i];
    }
    for (int row = top; row <= bottom; row++) {
        int cross[16], k = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            if ((y[i] <= row) == (y[j] <= row)) continue;
            int cx = x[i] + (row - y[i]) * (x[j] - x[i]) / (y[j] - y[i]);
            int m = k++;                     /* insert in order */
            for (; m > 0 && cross[m - 1] > cx; m--) cross[m] = cross[m - 1];
            cross[m] = cx;
        }
        for (int i = 0; i + 1 < k; i += 2)
            line(cross[i], row, cross[i + 1] - cross[i] + 1, c);
    }
}

void Gfx_FillPoly(const int *x, const int *y, int n, uint16_t c)
{
    fill_poly(x, y, n, c, Gfx_HLine);
}

/* a row of shadow: every pixel gets half its brightness */
static void dark_line(int x, int y, int w, uint16_t c)
{
    (void)c;
    if (y < 0 || y >= LCD_H) return;
    int x1 = x + w < clip_x1 ? x + w : clip_x1;
    if (x < clip_x0) x = clip_x0;
    for (uint16_t *p = fb + y * LCD_W + x; x < x1; x++, p++)
        *p = Gfx_Dim(*p);
}

void Gfx_ShadowPoly(const int *x, const int *y, int n)
{
    fill_poly(x, y, n, 0, dark_line);
}

/* mix two colours; green is moved up so that one multiply does all */
uint16_t Gfx_Mix(uint16_t a, uint16_t b, int t)
{
    uint32_t p = (a | (uint32_t)a << 16) & 0x07E0F81Fu;
    uint32_t q = (b | (uint32_t)b << 16) & 0x07E0F81Fu;
    p = ((p * (uint32_t)(32 - t) + q * (uint32_t)t) >> 5) & 0x07E0F81Fu;
    return (uint16_t)(p | p >> 16);
}

void Gfx_Button(int x, int y, int w, int h, uint16_t a, uint16_t b, uint16_t edge)
{
    static const uint8_t corner[5] = {5, 3, 2, 1, 1};
    for (int i = 0; i < h; i++) {
        int k = i < h - 1 - i ? i : h - 1 - i;       /* rows to the rim */
        int in = k < 5 ? corner[k] : 0;
        Gfx_HLine(x + in, y + i, w - 2 * in, edge);
        if (k == 0) continue;
        in += k < 3 ? 2 : 1;
        Gfx_HLine(x + in, y + i, w - 2 * in, Gfx_Mix(a, b, i * 32 / h));
    }
}

uint16_t Gfx_Dim(uint16_t c) { return (c >> 1) & 0x7BEF; }

/* darken an area, used behind the title and mission reports */
void Gfx_Shade(int x, int y, int w, int h)
{
    int x1 = x + w < clip_x1 ? x + w : clip_x1;
    int y1 = y + h < LCD_H ? y + h : LCD_H;
    if (x < clip_x0) x = clip_x0;
    if (y < 0) y = 0;
    for (int j = y; j < y1; j++)
        for (int i = x; i < x1; i++) {
            uint16_t *p = &fb[j * LCD_W + i];
            *p = (*p >> 2) & 0x39E7;
        }
}

/* ST font tables: one bit per pixel, rows padded to whole bytes */
void Gfx_Text(int x, int y, const char *s, const sFONT *f, uint16_t c)
{
    int bytes = (f->Width + 7) / 8;
    for (; *s; s++, x += f->Width) {
        if (*s < ' ' || *s > '~') continue;
        const uint8_t *g = f->table + (*s - ' ') * f->Height * bytes;
        for (int row = 0; row < f->Height; row++, g += bytes)
            for (int col = 0; col < f->Width; col++)
                if (g[col / 8] & (0x80 >> (col % 8)))
                    Gfx_Pixel(x + col, y + row, c);
    }
}

void Gfx_TextCentred(int cx, int y, const char *s, const sFONT *f, uint16_t c)
{
    Gfx_Text(cx - (int)strlen(s) * f->Width / 2, y, s, f, c);
}
