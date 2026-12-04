/******************************************************************************
 * @file            ega.c
 *****************************************************************************/
#include    <corazon/utils/misc.h>

#include    <corazon/console.h>
#include    <corazon/video/ega.h>

#include    <stddef.h>
#include    <stdint.h>

/**
 * 8x8 bitmap font.
 *
 * Each character consists of 8 bytes.
 * Each byte represents one row.
 *
 * Bit 7 = left-most pixel.
 * Bit 0 = right-most pixel.
 */
extern const uint8_t font8x8[256][8];

#define     FONT_HEIGHT                 8
#define     FONT_WIDTH                  8

#define     EGA_SEQ_INDEX               0x3C4
#define     EGA_SEQ_DATA                0x3C5
#define     EGA_GC_INDEX                0x3CE
#define     EGA_GC_DATA                 0x3CF

#define     EGA_SEQ_MAP_MASK            0x02
#define     EGA_GC_READ_MAP_SELECT      0x04

static volatile uint8_t *buffer = 0;

static uint32_t width = 0;
static uint32_t height = 0;

static uint32_t bytes_per_line = 0;

static console_t *dirty_console = 0, *displayed_console = 0;
static uint8_t *displayed_buffer = 0;

static uint32_t dirty_left, dirty_top, dirty_right, dirty_bottom;
static int dirty_valid = 0;

/******************************************************************************
 * Write a byte to an I/O port.
 *****************************************************************************/
static void outb (uint16_t port, uint8_t value) {
    __asm__ volatile ( "outb %0, %1" : : "a" (value), "Nd" (port) );
}

/******************************************************************************
 * Select which EGA plane is writable.
 *****************************************************************************/
static void select_write_plane (uint8_t plane) {

    outb (EGA_SEQ_INDEX, EGA_SEQ_MAP_MASK);
    outb (EGA_SEQ_DATA, (uint8_t) (1U << plane));

}

/******************************************************************************
 * Select which EGA plane is visible to CPU reads.
 *****************************************************************************/
static void select_read_plane (uint8_t plane) {

    outb (EGA_GC_INDEX, EGA_GC_READ_MAP_SELECT);
    outb (EGA_GC_DATA, plane);

}

static size_t plane_size (void) {
    return (size_t) bytes_per_line * height;
}

static void ega_dirty_region (console_t *console, uint32_t x, uint32_t y, uint32_t region_width, uint32_t region_height) {

    if (!region_width || !region_height || x >= width || y >= height) {
        return;
    }
    
    if (region_width > width - x) {
        region_width = width - x;
    }
    
    if (region_height > height - y) {
        region_height = height - y;
    }
    
    if (!console->buffer) {
    
        if (console->active) {
            displayed_console = 0;
        }
        
        return;
    
    }
    
    if (!dirty_valid || dirty_console != console) {
    
        dirty_console = console;
        dirty_left = x;
        dirty_top = y;
        dirty_right = x + region_width;
        dirty_bottom = y + region_height;
        dirty_valid = 1;
    
    } else {
    
        if (x < dirty_left) {
            dirty_left = x;
        }
        
        if (y < dirty_top) {
            dirty_top = y;
        }
        
        if (x + region_width > dirty_right) {
            dirty_right = x + region_width;
        }
        
        if (y + region_height > dirty_bottom) {
            dirty_bottom = y + region_height;
        }
    
    }

}

/******************************************************************************
 * Write one pixel.
 *
 * EGA mode 0x10 is planar. Each byte describes eight horizontal pixels in one
 * plane. The four corresponding plane bits together form the 4-bit colour.
 *****************************************************************************/
static void ega_putpixel (console_t *console, uint32_t x, uint32_t y, uint32_t colour) {

    volatile uint8_t *pixel;
    
    uint8_t mask;
    uint8_t plane;
    
    uint8_t value;
    size_t size, offset;
    
    if (x >= width || y >= height) {
        return;
    }
    
    size = plane_size ();
    
    offset = ((size_t) y * bytes_per_line) + (x >> 3);
    mask = (uint8_t) (0x80 >> (x & 7));
    
    if (console->buffer) {
    
        for (plane = 0; plane < 4; plane++) {
        
            pixel = console->buffer + ((size_t) plane * size) + offset;
            value = *pixel;
            
            if (colour & (1U << plane)) {
                value |= mask;
            } else {
                value &= (uint8_t) ~mask;
            }
            
            *pixel = value;
        
        }
    
    }
    
    if (console->active) {
    
        pixel = buffer + offset;
        
        for (plane = 0; plane < 4; plane++) {
        
            select_read_plane (plane);
            select_write_plane (plane);
            
            value = *pixel;
            
            if (colour & (1U << plane)) {
                value |= mask;
            } else {
                value &= (uint8_t) ~mask;
            }
            
            *pixel = value;
        
        }
    
    }
    
    ega_dirty_region (console, x, y, 1, 1);

}

void ega_fill_rect (console_t *console, uint32_t x, uint32_t y, uint32_t rect_width, uint32_t rect_height, uint32_t colour) {

    volatile uint8_t *pixel;
    uint8_t *memory;
    
    uint32_t row, column, last;
    uint8_t plane, value, mask;
    
    size_t size, offset;
    
    if (!rect_width || !rect_height || x >= width || y >= height || rect_width > width - x || rect_height > height - y) {
        return;
    }
    
    size = plane_size ();
    last = x + rect_width - 1;
    
    for (plane = 0; plane < 4; plane++) {
    
        value = (colour & (1U << plane)) ? 0xFF : 0x00;
        
        if (console->active) {
        
            select_read_plane (plane);
            select_write_plane (plane);
        
        }
        
        for (row = y; row < y + rect_height; row++) {
        
            offset = (size_t) row * bytes_per_line;
            
            for (column = x >> 3; column <= last >> 3; column++) {
            
                mask = 0xFF;
                
                if (column == x >> 3) {
                    mask &= (uint8_t) (0xFF >> (x & 7));
                }
                
                if (column == last >> 3) {
                    mask &= (uint8_t) (0xFF << (7 - (last & 7)));
                }
                
                if (console->buffer) {
                
                    memory = console->buffer + ((size_t) plane * size) + offset + column;
                    
                    if (mask == 0xFF) {
                        *memory = value;
                    } else {
                        *memory = (uint8_t) ((*memory & (uint8_t) ~mask) | (value & mask));
                    }
                
                }
                
                if (console->active) {
                
                    pixel = buffer + offset + column;
                    
                    if (mask == 0xFF) {
                        *pixel = value;
                    } else {
                        *pixel = (uint8_t) ((*pixel & (uint8_t) ~mask) | (value & mask));
                    }
                
                }
            
            }
        
        }
    
    }
    
    ega_dirty_region (console, x, y, rect_width, rect_height);

}

/******************************************************************************
 * Draw one character at a pixel coordinate.
 *****************************************************************************/
static void draw_char (console_t *console, uint32_t x, uint32_t y, unsigned char ch) {

    uint32_t column, row;
    
    uint8_t bits, plane, value;
    uint8_t foreground, background;
    
    size_t size, offset;
    
    if ((x & 7) || x >= width || y >= height || width - x < FONT_WIDTH || height - y < FONT_HEIGHT) {
    
        for (row = 0; row < FONT_HEIGHT; row++) {
        
            for (column = 0; column < FONT_WIDTH; column++) {
            
                bits = font8x8[ch][row];
                
                if (bits & (0x80 >> (column & 7))) {
                    ega_putpixel (console, x + column, y + row, console->foreground);
                } else {
                    ega_putpixel (console, x + column, y + row, console->background);
                }
            
            }
        
        }
        
        return;
    
    }
    
    size = plane_size ();
    offset = ((size_t) y * bytes_per_line) + (x >> 3);
    
    for (plane = 0; plane < 4; plane++) {
    
        foreground = (console->foreground & (1U << plane)) ? 0xFF : 0;
        background = (console->background & (1U << plane)) ? 0xFF : 0;
        
        if (console->active) {
            select_write_plane (plane);
        }
        
        for (row = 0; row < FONT_HEIGHT; row++) {
        
            bits = font8x8[ch][row];
            
            value = (bits & foreground) | ((uint8_t) ~bits & background);
            
            if (console->buffer) {
                console->buffer[((size_t) plane * size) + offset + ((size_t) row * bytes_per_line)] = value;
            }
            
            if (console->active) {
                buffer[offset + ((size_t) row * bytes_per_line)] = value;
            }
        
        }
    
    }
    
    ega_dirty_region (console, x, y, FONT_WIDTH, FONT_HEIGHT);

}

/******************************************************************************
 * Clear one EGA graphics scanline.
 *****************************************************************************/
static void clear_scanline (console_t *console, uint32_t y) {

    volatile uint8_t *line;
    
    uint8_t plane, value;
    uint32_t x;
    
    size_t size = plane_size ();
    size_t offset = (size_t) y * bytes_per_line;
    
    for (plane = 0; plane < 4; plane++) {
    
        value = (console->background & (1U << plane)) ? 0xFF : 0x00;
        
        if (console->buffer) {
            line = console->buffer + ((size_t) plane * size) + offset;
        } else if (console->active) {
        
            select_read_plane (plane);
            select_write_plane (plane);
            
            line = buffer + offset;
        
        } else {
            continue;
        }
        
        for (x = 0; x < bytes_per_line; x++) {
            line[x] = value;
        }
    
    }
    
    ega_dirty_region (console, 0, y, FONT_WIDTH, FONT_HEIGHT);

}

/******************************************************************************
 * Scroll the display upward by one character row.
 *****************************************************************************/
static void scroll (console_t *console) {

    volatile uint8_t *destination, *source;
    uint32_t y;
    
    size_t i, size = plane_size ();
    uint8_t plane;
    
    size_t offset;
    
    for (y = 0; y < console->usable_height - FONT_HEIGHT; y += FONT_HEIGHT) {
    
        offset = (size_t) y * bytes_per_line;
        
        for (plane = 0; plane < 4; plane++) {
        
            if (console->buffer) {
                destination = console->buffer + ((size_t) plane * size) + offset;
            } else if (console->active) {
           
                select_read_plane (plane);
                select_write_plane (plane);
                
                destination = buffer + offset;
            
            } else {
                continue;
            }
            
            source = destination + ((size_t) FONT_HEIGHT * bytes_per_line);
            
            for (i = 0; i < (size_t) FONT_HEIGHT * bytes_per_line; i++) {
                destination[i] = source[i];
            }
        
        }
    
    }
    
    for (y = console->usable_height - FONT_HEIGHT; y < console->usable_height; y++) {
        clear_scanline (console, y);
    }
    
    if (console->active && console->buffer) {
    
        for (y = 0; y < console->usable_height; y += FONT_HEIGHT) {
        
            offset = (size_t) y * bytes_per_line;
            
            for (plane = 0; plane < 4; plane++) {
            
                select_read_plane (plane);
                select_write_plane (plane);
                
                source = console->buffer + ((size_t) plane * size) + offset;
                destination = buffer + offset;
                
                for (i = 0; i < (size_t) FONT_HEIGHT * bytes_per_line; i++) {
                    destination[i] = source[i];
                }
            
            }
        
        }
    
    }
    
    ega_dirty_region (console, 0, 0, width, console->usable_height);

}

/******************************************************************************
 * Move to the beginning of the next line.
 *****************************************************************************/
static void newline (console_t *console) {

    console->cursor_x = 0;
    console->cursor_y += FONT_HEIGHT;
    
    if (console->cursor_y + FONT_HEIGHT > console->usable_height) {
    
        scroll (console);
        console->cursor_y = console->usable_height - FONT_HEIGHT;
    
    }

}

/******************************************************************************
 * Convert an RGB colour to the nearest EGA colour.
 *****************************************************************************/
static uint32_t ega_rgb_to_colour (uint8_t r, uint8_t g, uint8_t b) {

    static const uint8_t ega_palette[16][3] = {
    
        {   0,   0,   0 },
        {   0,   0, 170 },
        {   0, 170,   0 },
        {   0, 170, 170 },
        { 170,   0,   0 },
        { 170,   0, 170 },
        { 170,  85,   0 },
        { 170, 170, 170 },
        {  85,  85,  85 },
        {  85,  85, 255 },
        {  85, 255,  85 },
        {  85, 255, 255 },
        { 255,  85,  85 },
        { 255,  85, 255 },
        { 255, 255,  85 },
        { 255, 255, 255 }
    
    };
    
    uint32_t best_distance = UINT32_MAX;
    
    uint8_t best_colour = 0;
    uint8_t i;
    
    for (i = 0; i < 16; i++) {
    
        int32_t dr = (int32_t) r - ega_palette[i][0];
        int32_t dg = (int32_t) g - ega_palette[i][1];
        int32_t db = (int32_t) b - ega_palette[i][2];
        
        uint32_t distance = (uint32_t) ((dr * dr) + (dg * dg) + (db * db));
        
        if (distance < best_distance) {
        
            best_distance = distance;
            best_colour = i;
        
        }
    
    }
    
    return best_colour;

}

/******************************************************************************
 * Clear the complete EGA graphics screen.
 *****************************************************************************/
static void ega_clear (console_t *console) {

    volatile uint8_t *line;
    
    uint8_t plane, value;
    uint32_t y;
    
    size_t i, size, offset, length;
    size = plane_size ();
    
    for (y = 0; y < height; y += FONT_HEIGHT) {
    
        offset = (size_t) y * bytes_per_line;
        length = (height - y < FONT_HEIGHT ? height - y : FONT_HEIGHT) * bytes_per_line;
        
        for (plane = 0; plane < 4; plane++) {
        
            value = (console->background & (1U << plane)) ? 0xFF : 0x00;
            
            if (console->buffer) {
                line = console->buffer + ((size_t) plane * size) + offset;
            } else if (console->active) {
            
                select_read_plane (plane);
                select_write_plane (plane);
                
                line = buffer + offset;
            
            } else {
                continue;
            }
            
            for (i = 0; i < length; i++) {
                line[i] = value;
            }
        
        }
    
    }
    
    ega_dirty_region (console, 0, 0, width, height);
    
    console->cursor_x = 0;
    console->cursor_y = 0;

}

/******************************************************************************
 * Print one character.
 *****************************************************************************/
static void ega_putchar (console_t *console, char ch) {

    switch (ch) {
    
        case '\n':
        
            newline (console);
            break;
        
        case '\r':
        
            console->cursor_x = 0;
            break;
        
        case '\t':
        
            do {
                ega_putchar (console, ' ');
            } while ((console->cursor_x / FONT_WIDTH) % 4);
            
            break;
        
        case '\b':
        
            if (console->cursor_x >= FONT_WIDTH) {
            
                console->cursor_x -= FONT_WIDTH;
                draw_char (console, console->cursor_x, console->cursor_y, ' ');
            
            }
            
            break;
        
        default:
        
            if (console->cursor_x + FONT_WIDTH > width) {
                newline (console);
            }
            
            draw_char (console, console->cursor_x, console->cursor_y, (unsigned char) ch);
            console->cursor_x += FONT_WIDTH;
            
            break;
    
    }

}

/* Erase a range of character cells without moving the cursor. */
static void ega_erase_line (console_t *console, uint32_t row, uint32_t first, uint32_t last) {

    uint32_t column;
    
    for (column = first; column <= last; column++) {
        draw_char (console, column * FONT_WIDTH, row * FONT_HEIGHT, ' ');
    }

}

/******************************************************************************
 * Print a null-terminated string.
 *****************************************************************************/
/*static void ega_puts (console_t *console, const char *str) {

    while (*str != '\0') {
    
        ega_putchar (console, *str);
        str++;
    
    }

}*/

/******************************************************************************
 * Return width.
 *****************************************************************************/
static uint32_t ega_get_width (void) {
    return width / FONT_WIDTH;
}

/******************************************************************************
 * Return height.
 *****************************************************************************/
static uint32_t ega_get_height (void) {
    return height / FONT_HEIGHT;
}

/******************************************************************************
 * Set cursor position.
 *****************************************************************************/
static void ega_move_cursor (console_t *console, uint32_t x, uint32_t y) {

    console->cursor_x = x * FONT_WIDTH;
    console->cursor_y = y * FONT_HEIGHT;

}

static uint32_t ega_exchange_pixel (uint32_t x, uint32_t y, uint32_t colour) {

    volatile uint8_t *pixel = buffer + (size_t) y * bytes_per_line + (x >> 3);
    uint8_t mask = (uint8_t) (0x80U >> (x & 7));
    
    uint8_t plane, value;
    uint32_t previous = 0;
    
    for (plane = 0; plane < 4; plane++) {
    
        select_read_plane (plane);
        select_write_plane (plane);
        
        value = *pixel;
        
        if (value & mask) {
            previous |= 1U << plane;
        }
        
        if (colour & (1U << plane)) {
            value |= mask;
        } else {
            value &= (uint8_t) ~mask;
        }
        
        *pixel = value;
    
    }
    
    return previous;

}

static void ega_cursor (console_t *console, int show) {

    volatile uint8_t *pixel;
    
    size_t offset;
    uint8_t plane;
    
    uint32_t row;
    
    if (!console->active || console->cursor_x + FONT_WIDTH > width || console->cursor_y + FONT_HEIGHT > console->usable_height) {
        return;
    }
    
    for (plane = 0; plane < 4; plane++) {
    
        select_read_plane (plane);
        select_write_plane (plane);
        
        for (row = 0; row < CONSOLE_CURSOR_HEIGHT; row++) {
        
            offset = (size_t) (console->cursor_y + FONT_HEIGHT - CONSOLE_CURSOR_HEIGHT + row) * bytes_per_line + (console->cursor_x >> 3);
            pixel = buffer + offset;
            
            if (show) {
            
                console->cursor_saved[plane * CONSOLE_CURSOR_HEIGHT + row] = *pixel;
                *pixel = (console->foreground & (1U << plane)) ? 0xFF : 0x00;
            
            } else {
                *pixel = (uint8_t) console->cursor_saved[plane * CONSOLE_CURSOR_HEIGHT + row];
            }
        
        }
    
    }
    
    displayed_console = 0;

}

/****************************************************************************
 * Refresh the screen so that the contents are updated.
 ****************************************************************************/
static void ega_refresh (console_t *console) {

    volatile uint8_t *destination;
    
    uint8_t *source;
    uint8_t plane;
    
    uint32_t y, row, first, last, top, bottom;
    size_t i, size, offset, length;
    
    if (console->active && console->buffer) {
    
        size = plane_size ();
        
        if (displayed_console == console && displayed_buffer == console->buffer) {
        
            if (!dirty_valid) {
                return;
            }
            
            if (dirty_console == console) {
            
                first = dirty_left >> 3;
                last = ((dirty_right - 1) >> 3) + 1;
                top = dirty_top;
                bottom = dirty_bottom;
            
            } else {
            
                first = 0;
                last = bytes_per_line;
                top = 0;
                bottom = height;
            
            }
        
        } else {
        
            first = 0;
            last = bytes_per_line;
            top = 0;
            bottom = height;
        
        }
        
        for (y = top; y < bottom; y += FONT_HEIGHT) {
        
            length = bottom - y < FONT_HEIGHT ? bottom - y : FONT_HEIGHT;
            
            for (plane = 0; plane < 4; plane++) {
            
                select_read_plane (plane);
                select_write_plane (plane);
                
                for (row = 0; row < length; row++) {
                
                    offset = (size_t) (y + row) * bytes_per_line + first;
                    source = console->buffer + ((size_t) plane * size) + offset;
                    
                    destination = buffer + offset;
                    
                    for (i = 0; i < last - first; i++) {
                        destination[i] = source[i];
                    }
                
                }
            
            }
        
        }
        
        displayed_console = console;
        displayed_buffer = console->buffer;
        
        dirty_valid = 0;
        dirty_console = 0;
    
    }

}

/******************************************************************************
 * Initialize EGA graphics output.
 *****************************************************************************/
int ega_initialize (console_t *console, int need_buffer, const ega_info_t *info) {

    buffer = (volatile uint8_t *) (uintptr_t) info->address;
    
    width = info->width;
    height = info->height;
    
    console->usable_height = height - (height % FONT_HEIGHT);
    bytes_per_line = width / 8;
    
    displayed_console = 0;
    dirty_valid = 0;
    dirty_console = 0;
    
    console->cursor_x = 0;
    console->cursor_y = 0;
    
    console->foreground = 0x07;
    console->background = 0x00;
    
    if (need_buffer) {
    
        console->buffer_size = plane_size () * 4;
        
        if (!(console->buffer = kmalloc (console->buffer_size))) {
            return 1;
        }
    
    }
    
    ega_clear (console);
    ega_refresh (console);
    
    console->erase_line = ega_erase_line;
    console->cell_width = FONT_WIDTH;
    console->cell_height = FONT_HEIGHT;
    
    console->move_cursor = ega_move_cursor;
    console->cursor = ega_cursor;
    
    console->exchange_pixel = ega_exchange_pixel;
    console->fill_rect = ega_fill_rect;
    
    console->clear = ega_clear;
    console->putchar = ega_putchar;
    console->putpixel = ega_putpixel;
    
    console->get_width = ega_get_width;
    console->get_height = ega_get_height;
    
    console->make_colour = ega_rgb_to_colour;
    console->refresh = ega_refresh;
    
    return 0;

}
