/******************************************************************************
 * @file            zaslon_raster.h
 *****************************************************************************/
#ifndef     _ZASLON_RASTER_H
#define     _ZASLON_RASTER_H

#include    <stdint.h>
#include    <stddef.h>

#include    <ttf.h>

static int zaslon_glyph_pixel (const uint8_t *glyph, uint32_t row, uint32_t col, int use_ttf) {

    if (use_ttf) {
        return glyph[(size_t) row * ttf_font_pitch + col] >= 128;
    }
    
    return (glyph[col] & (1U << row)) != 0;

}

static int zaslon_scaled_glyph_pixel (const uint8_t *glyph, uint32_t row, uint32_t col, size_t source_width, size_t source_height, size_t width, size_t height, int use_ttf) {

    uint32_t source_row, source_col;
    uint64_t x0, x1, y0, y1, covered = 0;
    
    if (!source_width || !source_height || !width || !height || row >= height || col >= width) {
        return 0;
    }
    
    x0 = (uint64_t) col * source_width;
    x1 = ((uint64_t) col + 1) * source_width;
    y0 = (uint64_t) row * source_height;
    y1 = ((uint64_t) row + 1) * source_height;
    
    for (source_row = (uint32_t) (y0 / height); source_row < (uint32_t) ((y1 - 1) / height + 1); source_row++) {
    
        uint64_t sy0 = (uint64_t) source_row * height;
        uint64_t sy1 = sy0 + height;
        uint64_t overlap_y = (sy1 < y1 ? sy1 : y1) - (sy0 > y0 ? sy0 : y0);
        
        for (source_col = (uint32_t) (x0 / width); source_col < (uint32_t) ((x1 - 1) / width + 1); source_col++) {
        
            uint64_t sx0 = (uint64_t) source_col * width;
            uint64_t sx1 = sx0 + width;
        
            if (zaslon_glyph_pixel (glyph, source_row, source_col, use_ttf)) {
                covered += overlap_y * ((sx1 < x1 ? sx1 : x1) - (sx0 > x0 ? sx0 : x0));
            }
        
        }
    
    }
    
    return covered > ((uint64_t) source_width * source_height) / 2;

}

static uint8_t zaslon_scaled_glyph_coverage (const uint8_t *glyph, uint32_t row, uint32_t col, size_t source_width, size_t source_height, size_t width, size_t height) {

    uint32_t source_row, source_col;
    uint64_t x0, x1, y0, y1, covered = 0;
    
    if (!source_width || !source_height || !width || !height || row >= height || col >= width) {
        return 0;
    }
    
    x0 = (uint64_t) col * source_width;
    x1 = ((uint64_t) col + 1) * source_width;
    
    y0 = (uint64_t) row * source_height;
    y1 = ((uint64_t) row + 1) * source_height;
    
    for (source_row = (uint32_t) (y0 / height); source_row < (uint32_t) ((y1 - 1) / height + 1); source_row++) {
    
        uint64_t sy0 = (uint64_t) source_row * height;
        uint64_t sy1 = sy0 + height;
        uint64_t overlap_y = (sy1 < y1 ? sy1 : y1) - (sy0 > y0 ? sy0 : y0);
        
        for (source_col = (uint32_t) (x0 / width); source_col < (uint32_t) ((x1 - 1) / width + 1); source_col++) {
        
            uint64_t sx0 = (uint64_t) source_col * width;
            uint64_t sx1 = sx0 + width;
            uint64_t overlap_x = (sx1 < x1 ? sx1 : x1) - (sx0 > x0 ? sx0 : x0);
            
            covered += (uint64_t) glyph[(size_t) source_row * ttf_font_pitch + source_col] * overlap_x * overlap_y;
        
        }
    
    }
    
    return (uint8_t) ((covered + (uint64_t) source_width * source_height / 2) / ((uint64_t) source_width * source_height));

}

#endif      /* _ZASLON_RASTER_H */
