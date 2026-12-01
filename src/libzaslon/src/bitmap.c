/******************************************************************************
 * @file            bitmap.c
 *****************************************************************************/
#include    <stdint.h>
#include    <string.h>
#include    <zaslon.h>

int zaslon_get_window_size (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t *pixels_wide, uint32_t *pixels_high, uint32_t *display_type) {

    uintptr_t data[5];
    int ret;
    
    if (!pixels_wide || !pixels_high || !display_type) {
        return -1;
    }
    
    data[0] = ZASLON_GET_WINDOW_SIZE;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    
    if ((ret = zaslon_request (data, 5, 0))) {
        return ret;
    }
    
    *pixels_wide = (uint32_t) data[1];
    *pixels_high = (uint32_t) data[2];
    *display_type = (uint32_t) data[3];
    
    return 0;

}

int zaslon_draw_bitmap (uint32_t x, uint32_t y, size_t width, size_t height, uint32_t pixel_x, uint32_t pixel_y, uint32_t bitmap_width, uint32_t bitmap_height, uint32_t foreground, uint32_t background, const uint8_t *bitmap, size_t stride) {

    uint8_t buffer[ZASLON_TEXT_MAX];
    
    uint32_t header[4];
    uintptr_t data[7];
    
    size_t capacity, xoffset, yoffset, part_width, part_height;
    size_t row, column, bit_index, pixel_index, bytes;
    
    int ret;
    
    if (!bitmap_width || !bitmap_height) {
        return 0;
    }
    
    if (!bitmap || stride < bitmap_width / 8 + ((bitmap_width & 7) != 0) || (size_t) bitmap_height > SIZE_MAX / stride ||
        bitmap_width > UINT32_MAX - pixel_x || bitmap_height > UINT32_MAX - pixel_y) {
        return -1;
    }
    
    capacity = (sizeof (buffer) - sizeof (header)) * 8;
    
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    
    header[2] = foreground;
    header[3] = background;
    
    for (xoffset = 0; xoffset < bitmap_width;) {
    
        part_width = bitmap_width - xoffset;
        
        if (part_width > capacity) {
            part_width = capacity;
        }
        
        for (yoffset = 0; yoffset < bitmap_height;) {
        
            part_height = capacity / part_width;
            
            if (part_height > bitmap_height - yoffset) {
                part_height = bitmap_height - yoffset;
            }
            
            header[0] = (uint32_t) part_width;
            header[1] = (uint32_t) part_height;
            
            bytes = (part_width * part_height + 7) / 8;
            
            memcpy (buffer, header, sizeof (header));
            memset (buffer + sizeof (header), 0, bytes);
            
            for (row = 0; row < part_height; row++) {
            
                for (column = 0; column < part_width; column++) {
                
                    pixel_index = (yoffset + row) * stride + ((xoffset + column) >> 3);
                    
                    if (bitmap[pixel_index] & (0x80U >> ((xoffset + column) & 7))) {
                    
                        bit_index = row * part_width + column;
                        buffer[sizeof (header) + (bit_index >> 3)] |= (uint8_t) (0x80U >> (bit_index & 7));
                    
                    }
                
                }
            
            }
            
            data[0] = ZASLON_DRAW_BITMAP;
            data[5] = pixel_x + xoffset;
            data[6] = pixel_y + yoffset;
            
            if ((ret = zaslon_request_data (data, 7, buffer, sizeof (header) + bytes))) {
                return ret;
            }
            
            yoffset += part_height;
        
        }
        
        xoffset += part_width;
    
    }
    
    return 0;

}

int zaslon_draw_coverage (uint32_t x, uint32_t y, size_t width, size_t height, uint32_t pixel_x, uint32_t pixel_y, uint32_t bitmap_width, uint32_t bitmap_height, uint32_t foreground, uint32_t background, const uint8_t *coverage, size_t stride) {

    uint8_t buffer[ZASLON_TEXT_MAX];
    
    uint32_t header[4];
    uintptr_t data[7];
    
    size_t capacity, xoffset, yoffset, part_width, part_height;
    size_t row, bytes;
    
    int ret;
    
    if (!bitmap_width || !bitmap_height) {
        return 0;
    }
    
    if (!coverage || stride < bitmap_width || (size_t) bitmap_height > SIZE_MAX / stride ||
        bitmap_width > UINT32_MAX - pixel_x || bitmap_height > UINT32_MAX - pixel_y) {
        return -1;
    }
    
    capacity = sizeof (buffer) - sizeof (header);
    
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    
    header[2] = foreground;
    header[3] = background;
    
    for (xoffset = 0; xoffset < bitmap_width;) {
    
        part_width = bitmap_width - xoffset;
        
        if (part_width > capacity) {
            part_width = capacity;
        }
        
        for (yoffset = 0; yoffset < bitmap_height;) {
        
            part_height = capacity / part_width;
            
            if (part_height > bitmap_height - yoffset) {
                part_height = bitmap_height - yoffset;
            }
            
            header[0] = (uint32_t) part_width;
            header[1] = (uint32_t) part_height;
            
            bytes = part_width * part_height;
            memcpy (buffer, header, sizeof (header));
            
            for (row = 0; row < part_height; row++) {
                memcpy (buffer + sizeof (header) + row * part_width, coverage + (yoffset + row) * stride + xoffset, part_width);
            }
            
            data[0] = ZASLON_DRAW_COVERAGE;
            data[5] = pixel_x + xoffset;
            data[6] = pixel_y + yoffset;
            
            if ((ret = zaslon_request_data (data, 7, buffer, sizeof (header) + bytes))) {
                return ret;
            }
            
            yoffset += part_height;
        
        }
        
        xoffset += part_width;
    
    }
    
    return 0;

}
