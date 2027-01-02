/******************************************************************************
 * @file            fb.c
 *****************************************************************************/
#include    <corazon/utils/misc.h>
#include    <corazon/mmu.h>

#include    <corazon/console.h>
#include    <corazon/video/fb.h>

#include    <errno.h>
#include    <stddef.h>
#include    <stdint.h>
#include    <string.h>

extern const uint8_t font8x14[256][14];
extern const uint8_t font8x16[256][16];

#define     FONT_HEIGHT                 16
#define     FONT_WIDTH                  8

#define     BGA_INDEX                   0x01CE
#define     BGA_DATA                    0x01CF

#define     BGA_ID                      0x00
#define     BGA_XRES                    0x01
#define     BGA_YRES                    0x02
#define     BGA_BPP                     0x03
#define     BGA_ENABLE                  0x04
#define     BGA_VIRT_WIDTH              0x06
#define     BGA_X_OFFSET                0x08
#define     BGA_Y_OFFSET                0x09
#define     BGA_VIDEO_MEMORY            0x0A

#define     BGA_ENABLED                 0x01U
#define     BGA_GETCAPS                 0x02U
#define     BGA_LFB_ENABLED             0x40U
#define     BGA_NOCLEARMEM              0x80U

#define     PCI_CONFIG_ADDRESS          0xCF8
#define     PCI_CONFIG_DATA             0xCFC
#define     PCI_CONFIG_ENABLE           0x80000000U

#define     PCI_COMMAND                 0x04
#define     PCI_HEADER                  0x0C
#define     PCI_BAR0                    0x10

#define     BGA_VBOX_PCI_ID             0xBEEF80EEU
#define     BGA_QEMU_PCI_ID             0x11111234U

static framebuffer_info_t framebuffer = { 0 };

static void outw (uint16_t port, uint16_t value) {
    __asm__ volatile ("outw %0, %1" : : "a" (value), "Nd" (port) : "memory");
}

static uint16_t inw (uint16_t port) {

    uint16_t value;
    
    __asm__ volatile (
        "inw %1, %0"
        : "=a" (value)
        : "Nd" (port) : "memory"
    );
    
    return value;

}

static void outl (uint16_t port, uint32_t value) {
   __asm__ volatile ("outl %0, %1" : : "a" (value), "Nd" (port) : "memory");
}

static uint32_t inl (uint16_t port) {

    uint32_t value;
    
    __asm__ volatile (
        "inl %1, %0"
        : "=a" (value)
        : "Nd" (port) : "memory"
    );
    
    return value;

}

static uint16_t bga_read (uint16_t index) {

    outw (BGA_INDEX, index);
    return inw (BGA_DATA);

}

static void bga_write (uint16_t index, uint16_t value) {

    outw (BGA_INDEX, index);
    outw (BGA_DATA, value);

}

static uint32_t framebuffer_pci_read (uint32_t device, uint8_t field) {

    outl (PCI_CONFIG_ADDRESS, device | field);
    return inl (PCI_CONFIG_DATA);

}

static int framebuffer_bga_detect (void) {

    uint32_t address, bus, slot, function, device, id, bar, functions;
    uint64_t base = framebuffer.address;
    
    uint16_t version;
    int found = 0;
    
    version = bga_read (BGA_ID);
    
    if ((version < 0xB0C0 || version > 0xB0C6) && version != 0xBE00 && version != 0xBE01) {
        return 0;
    }
    
    address = inl (PCI_CONFIG_ADDRESS);
    outl (PCI_CONFIG_ADDRESS, PCI_CONFIG_ENABLE);
    
    if (inl (PCI_CONFIG_ADDRESS) == PCI_CONFIG_ENABLE) {
    
        for (bus = 0; bus < 256 && !found; bus++) {
        
            for (slot = 0; slot < 32 && !found; slot++) {
            
                device = PCI_CONFIG_ENABLE | (bus << 16) | (slot << 11);
                
                if ((framebuffer_pci_read (device, 0) & 0xFFFF) == 0xFFFF) {
                    continue;
                }
                
                functions = (framebuffer_pci_read (device, PCI_HEADER) & 0x00800000) ? 8 : 1;
                
                for (function = 0; function < functions && !found; function++) {
                
                    device = PCI_CONFIG_ENABLE | (bus << 16) | (slot << 11) | (function << 8);
                    id = framebuffer_pci_read (device, 0);
                    
                    if (id == BGA_VBOX_PCI_ID || id == BGA_QEMU_PCI_ID) {
                    
                        bar = framebuffer_pci_read (device, PCI_BAR0);
                        
                        if (!(bar & 7) && (bar & 0xFFFFFFF0U) && base == (uint64_t) (bar & 0xFFFFFFF0U) && (framebuffer_pci_read (device, PCI_COMMAND) & 2)) {
                            found = 1;
                        }
                    
                    }
                
                }
            
            }
        
        }
    
    }
    
    outl (PCI_CONFIG_ADDRESS, address);
    return found;

}

static int framebuffer_bga_mode (uint16_t width, uint16_t height, uint16_t virtual_width, uint16_t enable) {

    bga_write (BGA_ENABLE, 0);
    bga_write (BGA_XRES, width);
    bga_write (BGA_YRES, height);
    bga_write (BGA_BPP, 32);
    bga_write (BGA_ENABLE, enable | BGA_NOCLEARMEM);
    bga_write (BGA_VIRT_WIDTH, virtual_width);
    bga_write (BGA_X_OFFSET, 0);
    bga_write (BGA_Y_OFFSET, 0);
    
    return bga_read (BGA_XRES) == width && bga_read (BGA_YRES) == height && bga_read (BGA_BPP) == 32 &&
           bga_read (BGA_VIRT_WIDTH) == virtual_width && !bga_read (BGA_X_OFFSET) && !bga_read (BGA_Y_OFFSET) &&
           (bga_read (BGA_ENABLE) & (BGA_ENABLED | BGA_LFB_ENABLED)) == (BGA_ENABLED | BGA_LFB_ENABLED);

}

/******************************************************************************
 * Convert an RGB colour into the actual framebuffer pixel format.
 *****************************************************************************/
static uint32_t framebuffer_colour (uint8_t red, uint8_t green, uint8_t blue) {

    uint32_t colour = 0;
    
    /**
     * This simple implementation assumes 8-bit RGB masks, which covers
     * normal GOP RGB/BGR framebuffer modes.
     */
    if (framebuffer.red_mask == 0x000000FF) {
        colour |= (uint32_t) red;
    } else if (framebuffer.red_mask == 0x00FF0000) {
        colour |= (uint32_t) red << 16;
    }
    
    if (framebuffer.green_mask == 0x0000FF00) {
        colour |= (uint32_t) green << 8;
    }
    
    if (framebuffer.blue_mask == 0x000000FF) {
        colour |= (uint32_t) blue;
    } else if (framebuffer.blue_mask == 0x00FF0000) {
        colour |= (uint32_t) blue << 16;
    }
    
    return colour;

}

/******************************************************************************
 * Write one pixel.
 *****************************************************************************/
static void framebuffer_putpixel (console_t *console, uint32_t x, uint32_t y, uint32_t colour) {

    uint8_t *base;
    uint32_t *pixel;
    
    if (x >= framebuffer.width) {
        return;
    }
    
    if (y >= framebuffer.height) {
        return;
    }
    
    if (console->buffer) {
    
        pixel = (uint32_t *) (console->buffer + ((size_t) y * framebuffer.pitch) + ((size_t) x * sizeof (uint32_t)));
        *pixel = colour;
    
    }
    
    if (console->active) {
    
        base = (uint8_t *) (uintptr_t) framebuffer.address;
        
        pixel = (uint32_t *) (base + ((size_t) y * framebuffer.pitch) + ((size_t) x * sizeof (uint32_t)));
        *pixel = colour;
    
    }

}

/******************************************************************************
 * Draw one character at a pixel coordinate.
 *****************************************************************************/
static void framebuffer_draw_char (console_t *console, uint32_t x, uint32_t y, unsigned char ch) {

    uint32_t column, row;
    uint8_t bits;
    
    for (row = 0; row < FONT_HEIGHT; row++) {
    
        for (column = 0; column < FONT_WIDTH; column++) {
        
            bits = (FONT_HEIGHT == 16 ? font8x16[ch][row] : font8x14[ch][row]);
            
            if (bits & (0x80 >> (column & 7))) {
                framebuffer_putpixel (console, x + column, y + row, console->foreground);
            } else {
                framebuffer_putpixel (console, x + column, y + row, console->background);
            }
        
        }
    
    }

}

/* Erase a range of character cells without moving the cursor. */
static void framebuffer_erase_line (console_t *console, uint32_t row, uint32_t first, uint32_t last) {

    uint32_t column;
    
    for (column = first; column <= last; column++) {
        framebuffer_draw_char (console, column * FONT_WIDTH, row * FONT_HEIGHT, ' ');
    }

}

/******************************************************************************
 * Scroll framebuffer upward by one character row.
 *****************************************************************************/
static void framebuffer_scroll (console_t *console) {

    size_t offset = (size_t) framebuffer.pitch * FONT_HEIGHT;
    
    uint32_t *destination;
    uint32_t *source;
    
    uint32_t x;
    uint32_t y;
    
    uint8_t *base = console->buffer;
    
    if (!base) {
    
        if (!console->active) {
            return;
        }
        
        base = (uint8_t *) (uintptr_t) framebuffer.address;
    
    }
    
    for (y = 0; y < console->usable_height - FONT_HEIGHT; ++y) {
    
        destination = (uint32_t *) (base + ((size_t) y * framebuffer.pitch));
        source = (uint32_t *) (base + ((size_t) y * framebuffer.pitch) + offset);
        
        for (x = 0; x < framebuffer.width; ++x) {
            destination[x] = source[x];
        }
    
    }
    
    for (y = console->usable_height - FONT_HEIGHT; y < console->usable_height; ++y) {
    
        destination = (uint32_t *) (base + ((size_t) y * framebuffer.pitch));
        
        for (x = 0; x < framebuffer.width; ++x) {
            destination[x] = console->background;
        }
    
    }
    
    if (console->active && console->buffer) {
    
        base = (uint8_t *) (uintptr_t) framebuffer.address;
        
        for (y = 0; y < console->usable_height; ++y) {
        
            destination = (uint32_t *) (base + ((size_t) y * framebuffer.pitch));
            source = (uint32_t *) (console->buffer + ((size_t) y * framebuffer.pitch));
            
            for (x = 0; x < framebuffer.width; ++x) {
                destination[x] = source[x];
            }
        
        }
    
    }

}

/******************************************************************************
 * Advance to next line.
 *****************************************************************************/
static void framebuffer_newline (console_t *console) {

    console->cursor_x = 0;
    console->cursor_y += FONT_HEIGHT;
    
    if (console->cursor_y + FONT_HEIGHT > console->usable_height) {
        
        framebuffer_scroll (console);
        console->cursor_y = console->usable_height - FONT_HEIGHT;
    
    }

}

/******************************************************************************
 * Clear framebuffer.
 *****************************************************************************/
static void framebuffer_clear (console_t *console) {

    uint32_t x;
    uint32_t y;
    
    for (y = 0; y < framebuffer.height; y++) {
    
        for (x = 0; x < framebuffer.width; x++) {
            framebuffer_putpixel (console, x, y, console->background);
        }
    
    }
    
    console->cursor_x = 0;
    console->cursor_y = 0;

}

/******************************************************************************
 * Print one character.
 *****************************************************************************/
static void framebuffer_putchar (console_t *console, char ch) {

    switch (ch) {
    
        case '\n':
        
            framebuffer_newline (console);
            break;
        
        case '\r':
        
            console->cursor_x = 0;
            break;
        
        case '\t':
        
            /* Simple four-character tab. */
            do {
                framebuffer_putchar (console, ' ');
            } while ((console->cursor_x / FONT_WIDTH) % 4);
            
            break;
        
        case '\b':
        
            if (console->cursor_x >= FONT_WIDTH) {
            
                console->cursor_x -= FONT_WIDTH;
                framebuffer_draw_char (console, console->cursor_x, console->cursor_y, ' ');
            
            }
            
            break;
        
        default:
        
            if (console->cursor_x + FONT_WIDTH > framebuffer.width) {
                framebuffer_newline (console);
            }
            
            framebuffer_draw_char (console, console->cursor_x, console->cursor_y, (unsigned char) ch);
            console->cursor_x += FONT_WIDTH;
            
            break;
    
    }

}

/******************************************************************************
 * Print a string.
 *****************************************************************************/
/*static void framebuffer_puts (console_t *console, const char *str) {

    while (*str) {
    
        framebuffer_putchar (console, *str);
        str++;
    
    }

}*/

/******************************************************************************
 * Return width.
 *****************************************************************************/
static uint32_t framebuffer_get_width (void) {
    return framebuffer.width / FONT_WIDTH;
}

/******************************************************************************
 * Return height.
 *****************************************************************************/
static uint32_t framebuffer_get_height (void) {
    return framebuffer.height / FONT_HEIGHT;
}

/******************************************************************************
 * Set cursor position.
 *****************************************************************************/
static void framebuffer_move_cursor (console_t *console, uint32_t x, uint32_t y) {

    console->cursor_x = x * FONT_WIDTH;
    console->cursor_y = y * FONT_HEIGHT;

}

static uint32_t framebuffer_exchange_pixel (uint32_t x, uint32_t y, uint32_t colour) {

    uint32_t *pixel, previous;
    
    pixel = (uint32_t *) ((uint8_t *) (uintptr_t) framebuffer.address + (size_t) y * framebuffer.pitch + (size_t) x * sizeof (uint32_t));
    previous = *pixel;
    
    *pixel = colour;
    return previous;

}

static void framebuffer_cursor (console_t *console, int show) {

    uint32_t *pixel, *saved_pixel, x, row;
    uint8_t *base;
    
    if (!console->active || !console->buffer || console->cursor_x + FONT_WIDTH > framebuffer.width || console->cursor_y + FONT_HEIGHT > console->usable_height) {
        return;
    }
    
    base = (uint8_t *) (uintptr_t) framebuffer.address;
    
    for (row = 0; row < CONSOLE_CURSOR_HEIGHT; row++) {
    
        pixel = (uint32_t *) (base + ((size_t) (console->cursor_y + FONT_HEIGHT - CONSOLE_CURSOR_HEIGHT + row) * framebuffer.pitch) + ((size_t) console->cursor_x * sizeof (uint32_t)));
        saved_pixel = (uint32_t *) (console->buffer + ((size_t) (console->cursor_y + FONT_HEIGHT - CONSOLE_CURSOR_HEIGHT + row) * framebuffer.pitch) + ((size_t) console->cursor_x * sizeof (uint32_t)));
        
        for (x = 0; x < FONT_WIDTH; x++) {
        
            if (show) {
            
                console->cursor_saved[row * FONT_WIDTH + x] = saved_pixel[x];
                pixel[x] = saved_pixel[x] ^ (framebuffer.red_mask | framebuffer.green_mask | framebuffer.blue_mask);
            
            } else {
                pixel[x] = console->cursor_saved[row * FONT_WIDTH + x];
            }
        
        }
    
    }

}

/****************************************************************************
 * Refresh the screen so that the contents are updated.
 ****************************************************************************/
static void framebuffer_refresh (console_t *console) {

    uint8_t *source, *destination;
    size_t i;
    
    if (console->active && console->buffer) {
    
        source = (uint8_t *) (uintptr_t) console->buffer;
        destination = (uint8_t *) (uintptr_t) framebuffer.address;
        
        for (i = 0; i < (size_t) framebuffer.pitch * framebuffer.height; ++i) {
            destination[i] = source[i];
        }
    
    }

}

/******************************************************************************
 * Initialize framebuffer console.
 *****************************************************************************/
int framebuffer_initialize (console_t *console, int need_buffer, framebuffer_info_t *info) {

    framebuffer.address       = info->address;
    framebuffer.size          = info->size;

    framebuffer.width         = info->width;
    framebuffer.height        = info->height;
    framebuffer.pitch         = info->pitch;

    framebuffer.red_mask      = info->red_mask;
    framebuffer.green_mask    = info->green_mask;
    framebuffer.blue_mask     = info->blue_mask;
    framebuffer.reserved_mask = info->reserved_mask;
    
    console->cursor_x = 0;
    console->cursor_y = 0;

    console->foreground = framebuffer_colour (170, 170, 170);
    console->background = framebuffer_colour (0, 0, 0);
    
    console->usable_height = framebuffer.height - (framebuffer.height % FONT_HEIGHT);
    
    if (need_buffer) {
    
        console->buffer_size = (size_t) framebuffer.pitch * framebuffer.height;
        
        if (!(console->buffer = kmalloc (console->buffer_size))) {
            return 1;
        }
    
    }
    
    framebuffer_clear (console);
    framebuffer_refresh (console);
    
    console->erase_line = framebuffer_erase_line;
    console->cell_width = FONT_WIDTH;
    console->cell_height = FONT_HEIGHT;
    
    console->move_cursor = framebuffer_move_cursor;
    console->cursor = framebuffer_cursor;
    console->exchange_pixel = framebuffer_exchange_pixel;
    
    console->clear = framebuffer_clear;
    console->putchar = framebuffer_putchar;
    console->putpixel = framebuffer_putpixel;
    
    console->get_width = framebuffer_get_width;
    console->get_height = framebuffer_get_height;
    
    console->make_colour = framebuffer_colour;
    console->refresh = framebuffer_refresh;
    
    return 0;

}

static uint8_t *framebuffer_resize_buffer (const uint8_t *source, uint32_t background, uint32_t width, uint32_t height, uint32_t pitch, size_t size) {

    uint8_t *buffer;
    
    uint32_t x, y, copy_width, copy_height;
    uint32_t *pixel;
    
    if (!(buffer = kmalloc (size))) {
        return 0;
    }
    
    copy_width = width < framebuffer.width ? width : framebuffer.width;
    copy_height = height < framebuffer.height ? height : framebuffer.height;
    
    for (y = 0; y < height; y++) {
    
        pixel = (uint32_t *) (buffer + (size_t) y * pitch);
        
        for (x = 0; x < width; x++) {
            pixel[x] = background;
        }
        
        if (y < copy_height) {
            memcpy (pixel, source + (size_t) y * framebuffer.pitch, copy_width * 4);
        }
    
    }
    
    return buffer;

}

int framebuffer_set_resolution (console_t *console, framebuffer_info_t *info, uint32_t width, uint32_t height) {

    uint8_t *buffer, *screen_buffer = 0;
    uint32_t pitch, memory;
    
    uint16_t enable, max_width, max_height, max_bpp;
    size_t size;
    
    if (!console->active || !console->buffer || (console->alternate_screen && !console->screen_buffer)) {
        return -EBUSY;
    }
    
    if (width < FONT_WIDTH * 4 || height < FONT_HEIGHT || width > 0xFFFFU || height > 0xFFFFU) {
        return -EINVAL;
    }
    
    if (width == framebuffer.width && height == framebuffer.height) {
        return 0;
    }
    
    if (framebuffer.red_mask != 0x00FF0000 || framebuffer.green_mask != 0x0000FF00 || framebuffer.blue_mask != 0x000000FF || !framebuffer_bga_detect ()) {
        return -ENODEV;
    }
    
    enable = bga_read (BGA_ENABLE);
    
    if ((enable & (BGA_ENABLED | BGA_LFB_ENABLED)) != (BGA_ENABLED | BGA_LFB_ENABLED) || (enable & BGA_GETCAPS) ||
        bga_read (BGA_XRES) != framebuffer.width || bga_read (BGA_YRES) != framebuffer.height || bga_read (BGA_BPP) != 32 ||
        (uint32_t) bga_read (BGA_VIRT_WIDTH) * 4 != framebuffer.pitch || bga_read (BGA_X_OFFSET) || bga_read (BGA_Y_OFFSET)) {
        return -ENODEV;
    }
    
    bga_write (BGA_ENABLE, enable | BGA_GETCAPS | BGA_NOCLEARMEM);
    
    max_width = bga_read (BGA_XRES);
    max_height = bga_read (BGA_YRES);
    max_bpp = bga_read (BGA_BPP);
    
    bga_write (BGA_ENABLE, enable | BGA_NOCLEARMEM);
    
    if (width > max_width || height > max_height || max_bpp < 32) {
        return -EINVAL;
    }
    
    memory = bga_read (BGA_VIDEO_MEMORY);
    
    if (memory == 0xFFFFU) {
        return -ENODEV;
    }
    
    if (memory > 1) {
        memory *= 65536U;
    } else {
        memory = inl (BGA_DATA);
        
        if (memory & 0xFFFFU) {
            return -ENODEV;
        }
    
    }
    
    pitch = width * 4;
    
    if (!memory || memory < console->buffer_size || height > memory / pitch) {
        return -EINVAL;
    }
    
    size = (size_t) pitch * height;
    
    if (size - 1 > 0xFFFFFFFFU - (uint32_t) framebuffer.address || size > SIZE_MAX - (PAGE_SIZE - 1)) {
        return -EINVAL;
    }
    
    if (!(buffer = framebuffer_resize_buffer (console->buffer, console->background, width, height, pitch, size))) {
        return -ENOMEM;
    }
    
    if (console->alternate_screen && !(screen_buffer = framebuffer_resize_buffer (console->screen_buffer, console->saved_background, width, height, pitch, size))) {
    
        kfree (buffer);
        return -ENOMEM;
    
    }
    
    if (!framebuffer_bga_mode ((uint16_t) width, (uint16_t) height, (uint16_t) width, BGA_ENABLED | BGA_LFB_ENABLED)) {
    
        framebuffer_bga_mode ((uint16_t) framebuffer.width, (uint16_t) framebuffer.height, (uint16_t) (framebuffer.pitch / 4), enable);
        framebuffer_refresh (console);
        
        kfree (buffer);
        
        if (screen_buffer) {
            kfree (screen_buffer);
        }
        
        return -EIO;
    
    }
    
    kfree (console->buffer);
    
    console->buffer = buffer;
    console->buffer_size = size;
    
    if (console->screen_buffer) {
    
        kfree (console->screen_buffer);
        console->screen_buffer = screen_buffer;
    
    }
    
    framebuffer.width = width;
    framebuffer.height = height;
    framebuffer.pitch = pitch;
    framebuffer.size = size;
    
    info->width = width;
    info->height = height;
    info->pitch = pitch;
    info->size = size;
    
    console->usable_height = height - height % FONT_HEIGHT;
    
    if (console->cursor_x > width - FONT_WIDTH) {
        console->cursor_x = (width / FONT_WIDTH - 1) * FONT_WIDTH;
    }
    
    if (console->cursor_y >= console->usable_height) {
        console->cursor_y = console->usable_height - FONT_HEIGHT;
    }
    
    if (console->alternate_screen) {
    
        if (console->saved_cursor_x > width - FONT_WIDTH) {
            console->saved_cursor_x = (width / FONT_WIDTH - 1) * FONT_WIDTH;
        }
        
        if (console->saved_cursor_y >= console->usable_height) {
            console->saved_cursor_y = console->usable_height - FONT_HEIGHT;
        }
    
    }
    
    framebuffer_refresh (console);
    return 0;

}
