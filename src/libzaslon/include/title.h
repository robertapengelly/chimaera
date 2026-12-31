/******************************************************************************
 * @file            title.h
 *****************************************************************************/
#ifndef     _ZASLON_TITLE_H
#define     _ZASLON_TITLE_H

#include    <stdint.h>
#include    <stdlib.h>
#include    <string.h>

#include    <zaslon.h>
#include    <zaslon_font.h>
#include    <zaslon_raster.h>

struct zaslon_title_style {

    uint32_t default_foreground, default_background;
    uint32_t foreground, background;
    
    int underline, reverse;

};

static const uint32_t zaslon_title_palette[16] = {

    0x000000, 0xAA0000, 0x00AA00, 0xAA5500,
    0x0000AA, 0xAA00AA, 0x00AAAA, 0xAAAAAA,
    0x555555, 0xFF5555, 0x55FF55, 0xFFFF55,
    0x5555FF, 0xFF55FF, 0x55FFFF, 0xFFFFFF

};

static uint32_t zaslon_title_colour (uint32_t index) {

    static const uint8_t levels[6] = { 0, 95, 135, 175, 215, 255 };
    uint32_t value, red, green, blue;
    
    if (index < 16) {
        return zaslon_title_palette[index];
    }
    
    if (index < 232) {
    
        value = index - 16;
        
        red = levels[value / 36];
        green = levels[value / 6 % 6];
        blue = levels[value % 6];
        
        return (red << 16) | (green << 8) | blue;
    
    }
    
    if (index < 256) {
    
        value = 8 + (index - 232) * 10;
        return (value << 16) | (value << 8) | value;
    
    }
    
    return 0;

}

static void zaslon_title_sgr (struct zaslon_title_style *style, const uint32_t *parameters, uint32_t count) {

    uint32_t code, value, red, green, blue;
    uint32_t i;
    
    for (i = 0; i < count; i++) {
    
        code = parameters[i];
        
        if (code == 0) {
            
            style->foreground = style->default_foreground;
            style->background = style->default_background;
            style->underline = 0;
            style->reverse = 0;
        
        } else if (code == 4) {
            style->underline = 1;
        } else if (code == 7) {
            style->reverse = 1;
        } else if (code == 24) {
            style->underline = 0;
        } else if (code == 27) {
            style->reverse = 0;
        } else if (code >= 30 && code <= 37) {
            style->foreground = zaslon_title_palette[code - 30];
        } else if (code == 39) {
            style->foreground = style->default_foreground;
        } else if (code >= 40 && code <= 47) {
            style->background = zaslon_title_palette[code - 40];
        } else if (code == 49) {
            style->background = style->default_background;
        } else if (code >= 90 && code <= 97) {
            style->foreground = zaslon_title_palette[code - 90 + 8];
        } else if (code >= 100 && code <= 107) {
            style->background = zaslon_title_palette[code - 100 + 8];
        } else if (code == 38 || code == 48) {
        
            if (i + 2 < count && parameters[i + 1] == 5 && parameters[i + 2] < 256) {
            
                value = zaslon_title_colour (parameters[i + 2]);
                i += 2;
            
            } else if (i + 4 < count && parameters[i + 1] == 2 && parameters[i + 2] < 256 && parameters[i + 3] < 256 && parameters[i + 4] < 256) {
            
                red = parameters[i + 2];
                green = parameters[i + 3];
                blue = parameters[i + 4];
                
                value = (red << 16) | (green << 8) | blue;
                i += 4;
            
            } else {
                continue;
            }
            
            if (code == 38) {
                style->foreground = value;
            } else {
                style->background = value;
            }
        
        }
    
    }

}

static size_t zaslon_title_sequence (const char *text, struct zaslon_title_style *style) {

    uint32_t parameters[16] = { 0 };
    uint32_t index = 0, value;
    
    size_t offset = 2;
    unsigned char ch;
    
    if ((unsigned char) text[0] != 27 || text[1] != '[') {
        return 0;
    }
    
    while ((ch = (unsigned char) text[offset])) {
    
        if (ch >= '0' && ch <= '9') {
        
            value = parameters[index];
            
            if (value < 100000000) {
                parameters[index] = value * 10 + ch - '0';
            }
        
        } else if (ch == ';') {
        
            if (index == 15) {
                return 0;
            }
            
            index++;
        
        } else if (ch == 'm') {
        
            zaslon_title_sgr (style, parameters, index + 1);
            return offset + 1;
        
        } else {
            return 0;
        }
        
        offset++;
    
    }
    
    return 0;

}

static int zaslon_render_title_internal (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t foreground, uint32_t background, const char *text, int fixed, int present, uint32_t alignment, size_t *length) {

    uint32_t pixels_wide, pixels_high, display_type;
    uint32_t glyph_height, glyph_width, spacing, advance;
    uint32_t source_width, source_height, character_width;
    uint32_t top, column, row, first_row, last_row;
    
    size_t offset, count, stride, bytes, left, text_width = 0;
    
    const uint8_t *glyph;
    const char *scan;
    
    ttf_font_t *face;
    int use_ttf;
    
    struct zaslon_title_style style;
    uint8_t *mask;
    
    unsigned char ch;
    size_t sequence;
    
    uint32_t ink, paper;
    int ret;
    
    if (alignment != ZASLON_ALIGN_LEFT && alignment != ZASLON_ALIGN_CENTER) {
        return -1;
    }
    
    if (length) {
        *length = 0;
    }
    
    if (!text || !*text) {
        return 0;
    }
    
    if ((ret = zaslon_get_window_size (x, y, width, height, &pixels_wide, &pixels_high, &display_type))) {
        return ret;
    }
    
    if (!pixels_wide || !pixels_high) {
        return -1;
    }
    
    glyph_height = pixels_high / 2;
    
    if (!glyph_height) {
        return length ? -1 : 0;
    }
    
    spacing = (glyph_height + 6) / 7;
    glyph_width = (uint32_t) (((uint64_t) glyph_height * 5 + 6) / 7);
    
    if (!glyph_width) {
        glyph_width = 1;
    }
    
    if (glyph_width > UINT32_MAX - spacing) {
        return -1;
    }
    
    face = ttf_font_get ("/usr/share/fonts/truetype/CourierPrime.ttf");
    ttf_font_loaded = 0;
    
    if (face && (!fixed || ttf_font_is_monospaced (face)) && glyph_height <= 64 && glyph_height >= 8 &&
        !ttf_font_load (face, glyph_height, glyph_height)) {
        glyph_width = (uint32_t) (((uint64_t) glyph_height * ttf_font_width + ttf_font_height - 1) / ttf_font_height);
    }
    
    advance = glyph_width + spacing;
    
    first_row = glyph_height + 1;
    last_row = 0;
    
    style.foreground = style.default_foreground = foreground;
    style.background = style.default_background = background;
    style.underline = style.reverse = 0;
    
    left = alignment == ZASLON_ALIGN_CENTER ? 0 : spacing;
    
    for (scan = text, offset = left; *scan;) {
    
        if ((sequence = zaslon_title_sequence (scan, &style))) {
        
            scan += sequence;
            continue;
        
        }
        
        if (offset >= pixels_wide) {
            break;
        }
        
        ch = (unsigned char) *scan++;
        
        if (ch < 32 || ch > 126) {
            ch = '?';
        }
        
        use_ttf = ttf_font_loaded && ttf_font_glyphs[ch];
        
        if (use_ttf) {
        
            if (!(glyph = ttf_font_get_glyph (ch))) {
                return -1;
            }
            
            source_width = ttf_font_advances[ch];
            source_height = ttf_font_height;
            
            character_width = (uint32_t) (((uint64_t) glyph_height * source_width + source_height - 1) / source_height);
        
        } else {
        
            glyph = zaslon_font[ch - 32];
            
            source_width = 5;
            source_height = 7;
            
            character_width = glyph_width;
        
        }
        
        if (!fixed) {
            advance = character_width + spacing;
        }
        
        if (length) {
        
            if (advance > pixels_wide - offset) {
            
                scan--;
                break;
            
            }
            
            offset += advance;
            continue;
        
        }
        
        count = pixels_wide - offset;
        
        if (count > advance) {
            count = advance;
        }
        
        text_width = offset + (count < advance - spacing ? count : advance - spacing);
        
        for (row = 0; row < glyph_height; row++) {
        
            for (column = 0; column < character_width && column < count; column++) {
            
                if ((use_ttf && zaslon_scaled_glyph_coverage (glyph, row, column, source_width, source_height, character_width, glyph_height)) ||
                    (!use_ttf && zaslon_scaled_glyph_pixel (glyph, row, column, source_width, source_height, character_width, glyph_height, 0))) {
                
                    if (row < first_row) {
                        first_row = row;
                    }
                    
                    if (row > last_row) {
                        last_row = row;
                    }
                
                }
            
            }
        
        }
        
        if (style.underline && character_width && count) {
        
            if (glyph_height < first_row) {
                first_row = glyph_height;
            }
            
            if (glyph_height > last_row) {
                last_row = glyph_height;
            }
        
        }
        
        offset += count;
    
    }
    
    if (length) {
    
        *length = scan - text;
        return 0;
    
    }
    
    if (alignment == ZASLON_ALIGN_CENTER && !*scan) {
        left = (pixels_wide - text_width) / 2;
    }
    
    top = (pixels_high - glyph_height) / 2;
    
    if (first_row <= last_row) {
    
        top = (pixels_high - (last_row - first_row + 1)) / 2;
        top = top >= first_row ? top - first_row : 0;
        
        if (top > pixels_high - glyph_height) {
            top = pixels_high - glyph_height;
        }
    
    }
    
    advance = glyph_width + spacing;
    
    style.foreground = style.default_foreground = foreground;
    style.background = style.default_background = background;
    style.underline = style.reverse = 0;
    
    for (offset = left; *text && offset < pixels_wide;) {
    
        if ((sequence = zaslon_title_sequence (text, &style))) {
        
            text += sequence;
            continue;
        
        }
        
        ch = (unsigned char) *text++;
        
        if (ch < 32 || ch > 126) {
            ch = '?';
        }
        
        use_ttf = ttf_font_loaded && ttf_font_glyphs[ch];
        
        if (use_ttf) {
        
            if (!(glyph = ttf_font_get_glyph (ch))) {
                return -1;
            }
            
            source_width = ttf_font_advances[ch];
            source_height = ttf_font_height;
            
            character_width = (uint32_t) (((uint64_t) glyph_height * source_width + source_height - 1) / source_height);
        
        } else {
        
            glyph = zaslon_font[ch - 32];
            
            source_width = 5;
            source_height = 7;
            
            character_width = glyph_width;
        
        }
        
        if (!fixed) {
            advance = character_width + spacing;
        }
        
        count = pixels_wide - offset;
        
        if (count > advance) {
            count = advance;
        }
        
        stride = use_ttf ? count : (count + 7) / 8;
        
        if (pixels_high > ((size_t) -1) / stride) {
            return -1;
        }
        
        bytes = stride * pixels_high;
        
        if (!(mask = calloc (1, bytes))) {
            return -1;
        }
        
        for (row = 0; row < glyph_height; row++) {
        
            for (column = 0; column < character_width && column < count; column++) {
            
                if (use_ttf) {
                    mask[(top + row) * stride + column] = zaslon_scaled_glyph_coverage (glyph, row, column, source_width, source_height, character_width, glyph_height);
                } else if (zaslon_scaled_glyph_pixel (glyph, row, column, source_width, source_height, character_width, glyph_height, 0)) {
                    mask[(top + row) * stride + (column >> 3)] |= (uint8_t) (0x80U >> (column & 7));
                }
            
            }
        
        }
        
        if (style.underline) {
        
            uint32_t underline_row = top + glyph_height;
            
            if (underline_row >= pixels_high) {
                underline_row = pixels_high - 1;
            }
            
            for (column = 0; column < character_width && column < count; column++) {
            
                if (use_ttf) {
                    mask[underline_row * stride + column] = 255;
                } else {
                    mask[underline_row * stride + (column >> 3)] |= (uint8_t) (0x80U >> (column & 7));
                }
            
            }
        
        }
        
        ink = style.reverse ? style.background : style.foreground;
        paper = style.reverse ? style.foreground : style.background;
        
        if (use_ttf) {
            ret = zaslon_draw_coverage (x, y, width, height, (uint32_t) offset, 0, (uint32_t) count, pixels_high, ink, paper, mask, stride);
        } else {
            ret = zaslon_draw_bitmap (x, y, width, height, (uint32_t) offset, 0, (uint32_t) count, pixels_high, ink, paper, mask, stride);
        }
        
        free (mask);
        
        if (ret) {
            return ret;
        }
        
        offset += count;
    
    }
    
    if (present) {
        return zaslon_present ();
    }
    
    return 0;

}

static int zaslon_render_title (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t foreground, uint32_t background, const char *text, int fixed, int present, uint32_t alignment) {
    return zaslon_render_title_internal (x, y, width, height, foreground, background, text, fixed, present, alignment, 0);
}

#endif      /* _ZASLON_TITLE_H */
