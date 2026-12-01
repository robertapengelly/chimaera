/******************************************************************************
 * @file            scale.c
 *****************************************************************************/
#include    <stdint.h>
#include    <stdlib.h>
#include    <string.h>
#include    <image.h>

uint8_t *image_scale_aspect (const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t crop_x, uint32_t crop_y, uint32_t crop_width, uint32_t crop_height, uint32_t target_height, uint32_t pixel_width, uint32_t pixel_height, uint32_t *target_width) {

    uint64_t scaled_width, numerator, divisor, remainder;
    uint32_t x, y, source_x, source_y;
    
    uint8_t *result;
    size_t offset;
    
    if (!pixels || !width || !height || width > SIZE_MAX / 4 / height || !target_width || !target_height || !pixel_width || !pixel_height ||
        crop_x >= width || crop_y >= height || !crop_width || !crop_height || crop_width > width - crop_x || crop_height > height - crop_y) {
        return 0;
    }
    
    numerator = (uint64_t) crop_width * target_height;
    divisor = (uint64_t) crop_height * pixel_width;
    
    if (numerator > UINT64_MAX / pixel_height) {
        return 0;
    }
    
    numerator *= pixel_height;
    
    scaled_width = numerator / divisor;
    remainder = numerator % divisor;
    
    if (remainder >= divisor - remainder) {
        scaled_width++;
    }
    
    if (!scaled_width) {
        scaled_width = 1;
    }
    
    if (scaled_width > UINT32_MAX || scaled_width > SIZE_MAX / 4 / target_height || !(result = malloc ((size_t) scaled_width * target_height * 4))) {
        return 0;
    }
    
    for (y = 0; y < target_height; y++) {
    
        source_y = crop_y + (uint32_t) ((uint64_t) y * crop_height / target_height);
        
        for (x = 0; x < scaled_width; x++) {
        
            source_x = crop_x + (uint32_t) ((uint64_t) x * crop_width / scaled_width);
            offset = ((size_t) source_y * width + source_x) * 4;
            
            memcpy (result + ((size_t) y * (size_t) scaled_width + x) * 4, pixels + offset, 4);
        
        }
    
    }
    
    *target_width = (uint32_t) scaled_width;
    return result;

}

int image_get_visible_bounds (const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t *crop_x, uint32_t *crop_y, uint32_t *crop_width, uint32_t *crop_height) {

    uint32_t left, top, right, bottom;
    uint32_t end_x, end_y, x, y;
    
    if (!pixels || !width || !height || width > SIZE_MAX / 4 / height || !crop_x || !crop_y || !crop_width || !crop_height ||
        *crop_x >= width || *crop_y >= height || !*crop_width || !*crop_height || *crop_width > width - *crop_x || *crop_height > height - *crop_y) {
        return 1;
    }
    
    end_x = *crop_x + *crop_width;
    end_y = *crop_y + *crop_height;
    
    left = end_x;
    top = end_y;
    
    right = *crop_x;
    bottom = *crop_y;
    
    for (y = *crop_y; y < end_y; y++) {
    
        for (x = *crop_x; x < end_x; x++) {
        
            if (!pixels[((size_t) y * width + x) * 4 + 3]) {
                continue;
            }
            
            if (x < left) {
                left = x;
            }
            
            if (y < top) {
                top = y;
            }
            
            if (x >= right) {
                right = x + 1;
            }
            
            if (y >= bottom) {
                bottom = y + 1;
            }
        
        }
    
    }
    
    if (left >= right || top >= bottom) {
        return 1;
    }
    
    *crop_x = left;
    *crop_y = top;
    
    *crop_width = right - left;
    *crop_height = bottom - top;
    
    return 0;

}

uint8_t *image_scale (const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t crop_x, uint32_t crop_y, uint32_t crop_width, uint32_t crop_height, uint32_t target_height, uint32_t *target_width) {
    return image_scale_aspect (pixels, width, height, crop_x, crop_y, crop_width, crop_height, target_height, 1, 1, target_width);
}
