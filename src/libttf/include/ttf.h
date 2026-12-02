/******************************************************************************
 * @file            ttf.h
 *****************************************************************************/
#ifndef     _TTF_H
#define     _TTF_H

#include    <stddef.h>
#include    <stdint.h>

extern size_t ttf_font_width;
extern size_t ttf_font_height;
extern size_t ttf_font_pitch;

extern uint8_t ttf_font_glyphs[128];
extern uint32_t ttf_font_advances[128];

extern int ttf_font_loaded;

typedef struct ttf_font ttf_font_t;
ttf_font_t *ttf_font_get (const char *path);

void ttf_font_close (ttf_font_t *face);

int ttf_font_is_monospaced (const ttf_font_t *face);
int ttf_font_load (ttf_font_t *face, size_t width, size_t height);

const uint8_t *ttf_font_get_glyph (uintptr_t ch);

#endif      /* _TTF_H */
