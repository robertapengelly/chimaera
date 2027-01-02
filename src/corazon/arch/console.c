/******************************************************************************
 * @file            console.c
 *****************************************************************************/
#include    <corazon/hid/kbd.h>
#include    <corazon/hid/mouse.h>
#include    <corazon/tasking/process.h>
#include    <corazon/utils/misc.h>
#include    <corazon/video/cga.h>
#include    <corazon/video/ega.h>
#include    <corazon/video/fb.h>
#include    <corazon/console.h>

#include    <errno.h>
#include    <stdint.h>
#include    <string.h>

extern int vbox_do_modeset (uint32_t *width, uint32_t *height);

struct display_cursor_state {

    display_cursor_t shape;
    
    uint32_t foreground, background;
    uint32_t *saved;
    
    int visible;

};

static size_t framebuffer_console_count = 0;
static console_t idle_console = { 0 };

static console_t *g_console = 0;
static console_info_t console_info = { 0 };

static uintptr_t console_save_interrupts (void) {
    
    uintptr_t flags;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("pushfq");
#else
    __asm__ __volatile__ ("pushfd");
#endif
    
    __asm__ __volatile__ ("pop %0" : "=r" (flags) : : "memory");
    __asm__ __volatile__ ("cli");
    
    return flags;

}

static void console_restore_interrupts (uintptr_t flags) {
    
    __asm__ __volatile__ ("push %0" : : "r" (flags) : "memory");

#if     defined (__AMD64__)
    __asm__ __volatile__ ("popfq");
#else
    __asm__ __volatile__ ("popfd");
#endif

}

static void display_draw_cursor (console_t *console, int show) {

    struct display_cursor_state *cursor;
    
    uint32_t x, y, width, height, row, column, mask, colour;
    size_t index;
    
    if (!console || !console->active || !(cursor = console->display_cursor) || cursor->visible == show) {
        return;
    }
    
    x = cursor->shape.x;
    y = cursor->shape.y;
    
    width = console_get_pixel_width () - x;
    height = console_get_pixel_height () - y;
    
    if (width > cursor->shape.width) {
        width = cursor->shape.width;
    }
    
    if (height > cursor->shape.height) {
        height = cursor->shape.height;
    }
    
    for (row = 0; row < height; row++) {
    
        for (column = 0; column < width; column++) {
        
            mask = 1U << column;
            
            if (cursor->shape.foreground_mask[row] & mask) {
                colour = cursor->foreground;
            } else if (cursor->shape.background_mask[row] & mask) {
                colour = cursor->background;
            } else {
                continue;
            }
            
            index = (size_t) row * cursor->shape.width + column;
            
            if (show) {
                cursor->saved[index] = console->exchange_pixel (x + column, y + row, colour);
            } else {
                console->exchange_pixel (x + column, y + row, cursor->saved[index]);
            }
        
        }
    
    }
    
    cursor->visible = show;

}

static void console_hide_cursor (console_t *console) {

    display_draw_cursor (console, 0);
    
    if (console && console->cursor_visible && console->cursor) {
    
        console->cursor (console, 0);
        console->cursor_visible = 0;
    
    }
    
    display_draw_cursor (console, 1);

}

static void console_mouse_cross (console_t *console, uint32_t old_x, uint32_t old_y, uint32_t x, uint32_t y);

static void console_mouse_update (int64_t x, int64_t y, int absolute) {

    uintptr_t flags = console_save_interrupts ();
    struct display_cursor_state *cursor;
    
    int64_t next_x, next_y;
    uint32_t width, height;
    
    if (g_console && (cursor = g_console->display_cursor)) {
    
        width = console_get_pixel_width ();
        height = console_get_pixel_height ();
        
        if (width && height) {
        
            next_x = absolute ? x : (int64_t) cursor->shape.x + x;
            next_y = absolute ? y : (int64_t) cursor->shape.y + y;
            
            if (next_x < 0) {
                next_x = 0;
            } else if ((uint64_t) next_x >= width) {
                next_x = width - 1;
            }
            
            if (next_y < 0) {
                next_y = 0;
            } else if ((uint64_t) next_y >= height) {
                next_y = height - 1;
            }
            
            if ((uint32_t) next_x != cursor->shape.x || (uint32_t) next_y != cursor->shape.y) {
            
                display_draw_cursor (g_console, 0);
                console_mouse_cross (g_console, cursor->shape.x, cursor->shape.y, (uint32_t) next_x, (uint32_t) next_y);
                
                cursor->shape.x = (uint32_t) next_x;
                cursor->shape.y = (uint32_t) next_y;
                
                display_draw_cursor (g_console, 1);
            
            }
        
        }
    
    }
    
    console_restore_interrupts (flags);

}

void console_mouse_move (int32_t x, int32_t y) {
    console_mouse_update (x, y, 0);
}

void console_mouse_move_absolute (uint32_t x, uint32_t y) {
    console_mouse_update (x, y, 1);
}

static void console_show_cursor (console_t *console) {

    if (console && console->active && console->cursor_enabled && !console->cursor_visible && console->cursor) {
    
        console->cursor (console, 1);
        console->cursor_visible = 1;
    
    }

}

/******************************************************************************
 * Create a new console.
 *****************************************************************************/
struct console *console_create (void) {

    console_t *console;
    int ret = 0;
    
    if (!(console = kmalloc (sizeof (*console)))) {
        return 0;
    }
    
    memset (console, 0, sizeof (*console));
    console->termios.c_lflag = ICANON | ECHO;
    
    console->termios.c_cc[VEOF] = 4;
    console->termios.c_cc[VMIN] = 1;
    
    console->cursor_enabled = 1;
    
    switch (console_info.type) {
    
        /*
        case CONSOLE_TYPE_TEXTMODE:
        
            textmode_initialize (console, &console_info.textmode);
            break;
        */
        case CONSOLE_TYPE_CGA:
        
            ret = cga_initialize (console, 1, &console_info.cga);
            break;
        
        case CONSOLE_TYPE_EGA:
        
            ret = ega_initialize (console, 1, &console_info.ega);
            break;
        
        case CONSOLE_TYPE_FRAMEBUFFER: {
        
            uintptr_t flags = console_save_interrupts ();
            ret = framebuffer_initialize (console, 1, &console_info.framebuffer);
            
            if (!ret) {
                framebuffer_console_count++;
            }
            
            console_restore_interrupts (flags);
            break;
        
        }
        
        default:
        
            break;
    
    }
    
    if (ret) {
    
        kfree (console);
        return 0;
    
    }
    
    console->default_foreground = console->foreground;
    console->default_background = console->background;
    
    console->ansi_foreground = 255;
    return console;

}

/******************************************************************************
 * Get the current active console.
 *****************************************************************************/
struct console *console_get_current (void) {
    return g_console;
}

/******************************************************************************
 * Get the current console type.
 *****************************************************************************/
uint32_t console_get_type (void) {
    return console_info.type;
}

/******************************************************************************
 * Free memory related to a specific console.
 *****************************************************************************/
void console_destroy (console_t *console) {

    if (console) {
    
        if (console_info.type == CONSOLE_TYPE_FRAMEBUFFER && console != &idle_console) {
        
            uintptr_t flags = console_save_interrupts ();
            
            framebuffer_console_count--;
            console_restore_interrupts (flags);
        
        }
        
        if (console->buffer) {
            kfree (console->buffer);
        }
        
        if (console->screen_buffer) {
            kfree (console->screen_buffer);
        }
        
        if (console->input) {
            kfree (console->input);
        }
        
        if (console->click_regions) {
            kfree (console->click_regions);
        }
        
        kfree (console);
    
    }

}

/******************************************************************************
 * Initialize the appropriate console backend.
 *****************************************************************************/
void console_initialize (const console_info_t *info) {

    memcpy (&console_info, info, sizeof (*info));
    
    switch (console_info.type) {
    
        /*
        case CONSOLE_TYPE_TEXTMODE:
        
            textmode_initialize (console, &console_info.textmode);
            break;
        */
        case CONSOLE_TYPE_CGA:
        
            cga_initialize (&idle_console, 0, &console_info.cga);
            break;
        
        case CONSOLE_TYPE_EGA:
        
            ega_initialize (&idle_console, 0, &console_info.ega);
            break;
        
        case CONSOLE_TYPE_FRAMEBUFFER:
        
            framebuffer_initialize (&idle_console, 0, &console_info.framebuffer);
            break;
        
        default:
        
            break;
    
    }
    
    g_console = &idle_console;
    
    g_console->default_foreground = g_console->foreground;
    g_console->default_background = g_console->background;
    
    g_console->ansi_foreground = 255;
    g_console->cursor_enabled = 1;
    g_console->active = 1;
    
    g_console->termios.c_lflag = ICANON | ECHO;
    
    g_console->termios.c_cc[VEOF] = 4;
    g_console->termios.c_cc[VMIN] = 1;
    
    console_show_cursor (g_console);

}

/******************************************************************************
 * Set the active console.
 *****************************************************************************/
void console_switch (console_t *console) {

    uintptr_t flags = console_save_interrupts ();
    
    if (g_console) {
    
        console_hide_cursor (g_console);
        g_console->active = 0;
    
    }
    
    if ((g_console = console)) {
    
        g_console->active = 1;
        
        if (g_console->refresh) {
            g_console->refresh (g_console);
        }
        
        console_show_cursor (g_console);
    
    }
    
    console_restore_interrupts (flags);

}

int console_set_resolution (uint32_t width, uint32_t height) {

    uintptr_t flags = console_save_interrupts ();
    uint32_t old_width, old_height;
    
    struct display_cursor_state *cursor;
    int ret;
    
    if (console_info.type != CONSOLE_TYPE_FRAMEBUFFER) {
        ret = -ENODEV;
    } else if (!g_console || g_console == &idle_console || framebuffer_console_count != 1) {
        ret = -EBUSY;
    } else {
    
        old_width = console_info.framebuffer.width;
        old_height = console_info.framebuffer.height;
        
        console_hide_cursor (g_console);
        display_draw_cursor (g_console, 0);
        
        ret = framebuffer_set_resolution (g_console, &console_info.framebuffer, width, height);
        
        if (!ret) {
        
            idle_console.usable_height = g_console->usable_height;
            idle_console.cursor_x = 0;
            idle_console.cursor_y = 0;
            
            if ((cursor = g_console->display_cursor)) {
            
                if (cursor->shape.x >= width) {
                    cursor->shape.x = width - 1;
                }
                
                if (cursor->shape.y >= height) {
                    cursor->shape.y = height - 1;
                }
            
            }
            
            if ((width != old_width || height != old_height) && g_console->click_regions) {
            
                kfree (g_console->click_regions);
                
                g_console->click_regions = 0;
                g_console->click_region_count = 0;
            
            }
        
        }
        
        console_show_cursor (g_console);
        display_draw_cursor (g_console, 1);
    
    }
    
    console_restore_interrupts (flags);
    return ret;

}

/******************************************************************************
 * Return the full video mode height in pixels.
 *****************************************************************************/
uint32_t console_get_pixel_height (void) {

    switch (console_info.type) {
    
        case CONSOLE_TYPE_CGA:
        
            return console_info.cga.height;
        
        case CONSOLE_TYPE_EGA:
        
            return console_info.ega.height;
        
        case CONSOLE_TYPE_FRAMEBUFFER:
        
            return console_info.framebuffer.height;
        
        default:
        
            return 0;
    
        }

}

/******************************************************************************
 * Return the full video mode width in pixels.
 *****************************************************************************/
uint32_t console_get_pixel_width (void) {

    switch (console_info.type) {
    
        case CONSOLE_TYPE_CGA:
        
            return console_info.cga.width;
        
        case CONSOLE_TYPE_EGA:
        
            return console_info.ega.width;
        
        case CONSOLE_TYPE_FRAMEBUFFER:
        
            return console_info.framebuffer.width;
        
        default:
        
            return 0;
    
        }

}

/******************************************************************************
 * Activate a loaded font after hiding the old cursor.
 *****************************************************************************/
void console_font_activate (void) {

    uintptr_t flags = console_save_interrupts ();
    
    console_hide_cursor (g_console);
    
    if (g_console) {
    
        if (g_console->buffer && g_console->clear) {
            g_console->clear (g_console);
        }
        
        if (g_console->buffer && g_console->refresh) {
            g_console->refresh (g_console);
        }
    
    }
    
    console_show_cursor (g_console);
    console_restore_interrupts (flags);

}

/******************************************************************************
 * Clear the console.
 *****************************************************************************/
void console_clear (void) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    uintptr_t flags = console_save_interrupts ();
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->clear) {
    
        console_restore_interrupts (flags);
        return;
    
    }
    
    console_hide_cursor (console);
    console->clear (console);
    
    if (console->active && console->refresh) {
        console->refresh (console);
    }
    
    console_show_cursor (console);
    console_restore_interrupts (flags);

}

/******************************************************************************
 * Return the video mode width.
 *****************************************************************************/
uint32_t console_get_width (void) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->get_width) {
        return 0;
    }
    
    return console->get_width ();

}

/******************************************************************************
 * Return the video mode height.
 *****************************************************************************/
uint32_t console_get_height (void) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->get_height) {
        return 0;
    }
    
    return console->get_height ();

}

/******************************************************************************
 * Set cursor position.
 *****************************************************************************/
void console_move_cursor (uint32_t x, uint32_t y) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    uintptr_t flags = console_save_interrupts ();
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->move_cursor) {
    
        console_restore_interrupts (flags);
        return;
    
    }
    
    console_hide_cursor (console);
    console->move_cursor (console, x, y);
    
    console_show_cursor (console);
    console_restore_interrupts (flags);

}

/* Apply reverse video to subsequent characters. */
static void console_reverse_video (console_t *console, int enabled) {

    uint32_t colour;
    
    if (console->reverse_video == enabled) {
        return;
    }
    
    colour = console->foreground;
    
    console->foreground = console->background;
    console->background = colour;
    console->reverse_video = enabled;

}

/* Convert an ANSI palette index to the active console colour. */
static uint32_t console_ansi_colour (console_t *console, uint32_t index) {

    static const uint8_t palette[16][3] = {
    
        {   0,   0,   0 }, { 170,   0,   0 }, {   0, 170,   0 }, { 170,  85,   0 },
        {   0,   0, 170 }, { 170,   0, 170 }, {   0, 170, 170 }, { 170, 170, 170 },
        {  85,  85,  85 }, { 255,  85,  85 }, {  85, 255,  85 }, { 255, 255,  85 },
        {  85,  85, 255 }, { 255,  85, 255 }, {  85, 255, 255 }, { 255, 255, 255 }
    
    };
    
    static const uint8_t cube[6] = { 0, 95, 135, 175, 215, 255 };
    uint8_t r, g, b;
    
    if (index < 16) {
    
        r = palette[index][0];
        g = palette[index][1];
        b = palette[index][2];
    
    } else if (index < 232) {
    
        index -= 16;
        
        r = cube[index / 36];
        g = cube[(index / 6) % 6];
        b = cube[index % 6];
    
    } else {
        r = g = b = (uint8_t) (8 + (index - 232) * 10);
    }
    
    return console->make_colour (r, g, b);

}

/* Set a logical ANSI colour, including while reverse video is active. */
static void console_ansi_set_colour (console_t *console, int foreground, uint32_t colour) {

    if ((foreground && !console->reverse_video) || (!foreground && console->reverse_video)) {
        console->foreground = colour;
    } else {
        console->background = colour;
    }

}

/* Swap between the primary and alternate screen buffers. */
static void console_alternate_screen (console_t *console, int enable) {

    uint8_t *buffer;
    
    if (!console->buffer || !console->buffer_size || console->alternate_screen == enable) {
        return;
    }
    
    if (enable) {
    
        if (!console->screen_buffer && !(console->screen_buffer = kmalloc (console->buffer_size))) {
            return;
        }
        
        console->saved_cursor_x = console->cursor_x;
        console->saved_cursor_y = console->cursor_y;
        console->saved_foreground = console->foreground;
        console->saved_background = console->background;
        console->saved_ansi_foreground = console->ansi_foreground;
        console->saved_ansi_bold = console->ansi_bold;
        console->saved_reverse_video = console->reverse_video;
        console->saved_cursor_enabled = console->cursor_enabled;
    
    }
    
    buffer = console->buffer;
    
    console->buffer = console->screen_buffer;
    console->screen_buffer = buffer;
    console->alternate_screen = enable;
    
    if (enable) {
        console->clear (console);
    } else {
    
        console->cursor_x = console->saved_cursor_x;
        console->cursor_y = console->saved_cursor_y;
        console->foreground = console->saved_foreground;
        console->background = console->saved_background;
        console->ansi_foreground = console->saved_ansi_foreground;
        console->ansi_bold = console->saved_ansi_bold;
        console->reverse_video = console->saved_reverse_video;
        console->cursor_enabled = console->saved_cursor_enabled;
    
    }
    
    if (console->active && console->refresh) {
        console->refresh (console);
    }

}

/* Execute a completed ANSI control sequence. */
static void console_control_sequence (console_t *console, char command) {

    uint32_t x, y, columns, rows, value, mode;
    uint32_t i;
    
    if (console->escape_private) {
    
        if (console->escape_parameters[0] == 1049) {
        
            if (!console->display_owner && (command == 'h' || command == 'l')) {
                console_alternate_screen (console, command == 'h');
            }
        
        } else if (console->escape_parameters[0] == 25 && !console->display_owner) {
        
            if (command == 'h') {
                console->cursor_enabled = 1;
            } else if (command == 'l') {
                console->cursor_enabled = 0;
            }
        
        }
        
        return;
    
    }
    
    if (command == 'm') {
    
        if (!console->make_colour) {
            return;
        }
        
        for (i = 0; i <= console->escape_count; i++) {
        
            value = console->escape_parameters[i];
            
            if (value == 0) {
            
                console_reverse_video (console, 0);
                
                console->foreground = console->default_foreground;
                console->background = console->default_background;
                
                console->ansi_bold = 0;
                console->ansi_foreground = 255;
            
            } else if (value == 1 || value == 22) {
            
                console->ansi_bold = value == 1;
                
                if (console->ansi_foreground < 8) {
                    console_ansi_set_colour (console, 1, console_ansi_colour (console, console->ansi_foreground + (console->ansi_bold ? 8 : 0)));
                }
            } else if (value == 7) {
                console_reverse_video (console, 1);
            } else if (value == 27) {
                console_reverse_video (console, 0);
            } else if (value >= 30 && value <= 37) {
            
                console->ansi_foreground = (uint8_t) (value - 30);
                console_ansi_set_colour (console, 1, console_ansi_colour (console, console->ansi_foreground + (console->ansi_bold ? 8 : 0)));
            
            } else if (value >= 40 && value <= 47) {
                console_ansi_set_colour (console, 0, console_ansi_colour (console, value - 40));
            } else if (value >= 90 && value <= 97) {
            
                console->ansi_foreground = 255;
                console_ansi_set_colour (console, 1, console_ansi_colour (console, value - 90 + 8));
            
            } else if (value >= 100 && value <= 107) {
                console_ansi_set_colour (console, 0, console_ansi_colour (console, value - 100 + 8));
            } else if (value == 39) {
            
                console->ansi_foreground = 255;
                console_ansi_set_colour (console, 1, console->default_foreground);
            
            } else if (value == 49) {
                console_ansi_set_colour (console, 0, console->default_background);
            } else if (value == 38 || value == 48) {
            
                uint32_t colour;
                
                if (i + 2 <= console->escape_count && console->escape_parameters[i + 1] == 5 && console->escape_parameters[i + 2] < 256) {
                
                    colour = console_ansi_colour (console, console->escape_parameters[i + 2]);
                    i += 2;
                
                } else if (i + 4 <= console->escape_count && console->escape_parameters[i + 1] == 2 &&
                    console->escape_parameters[i + 2] < 256 && console->escape_parameters[i + 3] < 256 && console->escape_parameters[i + 4] < 256) {
                
                    colour = console->make_colour ((uint8_t) console->escape_parameters[i + 2],
                        (uint8_t) console->escape_parameters[i + 3], (uint8_t) console->escape_parameters[i + 4]);
                    i += 4;
                
                } else {
                    continue;
                }
                
                if (value == 38) {
                    console->ansi_foreground = 255;
                }
                
                console_ansi_set_colour (console, value == 38, colour);
            
            }
        
        }
        
        return;
    
    }
    
    if (!console->move_cursor || !console->get_width || !console->get_height || !console->cell_width || !console->cell_height) {
        return;
    }
    
    columns = console->get_width ();
    rows = console->get_height ();
    
    if (!columns || !rows) {
        return;
    }
    
    x = console->cursor_x / console->cell_width;
    y = console->cursor_y / console->cell_height;
    
    if (x >= columns) { x = columns - 1; }
    if (y >= rows) { y = rows - 1; }
    
    value = console->escape_parameters[0] ? console->escape_parameters[0] : 1;
    
    switch (command) {
    
        case 'A':
        
            y = value > y ? 0 : y - value;
            break;
        
        case 'B':
        
            y = value >= rows - y ? rows - 1 : y + value;
            break;
        
        case 'C':
        
            x = value >= columns - x ? columns - 1 : x + value;
            break;
        
        case 'D':
        
            x = value > x ? 0 : x - value;
            break;
        
        case 'G':
        
            x = value > columns ? columns - 1 : value - 1;
            break;
        
        case 'H':   case 'f':
        
            y = value > rows ? rows - 1 : value - 1;
            
            value = console->escape_count && console->escape_parameters[1] ? console->escape_parameters[1] : 1;
            x = value > columns ? columns - 1 : value - 1;
            
            break;
        
        case 'K':
        
            if (!console->erase_line) {
                return;
            }
            
            mode = console->escape_parameters[0];
            
            if (mode == 0) {
                console->erase_line (console, y, x, columns - 1);
            } else if (mode == 1) {
                console->erase_line (console, y, 0, x);
            } else if (mode == 2) {
                console->erase_line (console, y, 0, columns - 1);
            }
            
            return;
        
        case 'J':
        
            if (!console->erase_line) {
                return;
            }
            
            mode = console->escape_parameters[0];
            
            if (mode > 2) {
                return;
            }
            
            for (i = 0; i < rows; i++) {
            
                if (mode == 0 && i < y) { continue; }
                if (mode == 1 && i > y) { continue; }
                
                console->erase_line (console, i,
                    mode == 0 && i == y ? x : 0,
                        mode == 1 && i == y ? x : columns - 1);
            
            }
            
            return;
        
        default:
        
            return;
    
    }
    
    console->move_cursor (console, x, y);

}

/* Interpret output sequences across successive writes. */
static void console_write_character (console_t *console, char ch) {

    uint32_t *parameter;
    
    if (console->escape_state == 0) {
    
        if (ch == '\x1b') {
            console->escape_state = 1;
        } else if ((int) ch >= ' ' || ch == '\n' || ch == '\r' || ch == '\t' || ch == '\b') {
            console->putchar (console, ch);
        }
        
        return;
    
    }
    
    if (console->escape_state == 1) {
    
        console->escape_state = 0;
        
        if (ch == '[') {
        
            console->escape_state = 2;
            console->escape_private = 0;
            console->escape_count = 0;
            console->escape_parameters[0] = 0;
        
        } else if (ch == '\x1b') {
            console->escape_state = 1;
        }
        
        return;
    
    }
    
    if (ch == '?' && !console->escape_private && !console->escape_count && !console->escape_parameters[0]) {
    
        console->escape_private = 1;
        return;
    
    }
    
    if (ch >= '0' && ch <= '9') {
    
        parameter = &console->escape_parameters[console->escape_count];
        
        if (*parameter > (UINT32_MAX - (ch - '0')) / 10) {
        
            console->escape_state = 0;
            return;
        
        }
        
        *parameter = *parameter * 10 + (ch - '0');
        return;
    
    }
    
    if (ch == ';') {
    
        if (console->escape_count >= 15) {
        
            console->escape_state = 0;
            return;
        
        }
        
        console->escape_parameters[++console->escape_count] = 0;
        return;
    
    }
    
    console->escape_state = 0;
    
    if (ch >= '@' && ch <= '~') {
        console_control_sequence (console, ch);
    }

}

/******************************************************************************
 * Print one character.
 *****************************************************************************/
void console_put_char (char ch) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    uintptr_t flags = console_save_interrupts ();
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->putchar) {
    
        console_restore_interrupts (flags);
        return;
    
    }
    
    console_hide_cursor (console);
    console_write_character (console, ch);
    
    console_show_cursor (console);
    console_restore_interrupts (flags);

}

/******************************************************************************
 * Print a null-terminated string.
 *****************************************************************************/
void console_puts (const char *str) {

    /**
     * Deliberately go through console_putchar() rather than calling the
     * backend puts() function directly.
     *
     * This keeps character handling going through one common console path.
     */
    while (*str != '\0') {
    
        console_put_char (*str);
        str++;
    
    }

}

/******************************************************************************
 * Set the background colour.
 *****************************************************************************/
void console_setbackgound (uint8_t r, uint8_t g, uint8_t b) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->make_colour) {
        return;
    }
    
    console->default_background = console->make_colour (r, g, b);
    console_ansi_set_colour (console, 0, console->default_background);

}

/******************************************************************************
 * Set the foreground colour.
 *****************************************************************************/
void console_setforegound (uint8_t r, uint8_t g, uint8_t b) {

    struct thread *thread = 0;
    console_t *console = 0;
    
    if ((thread = thread_get_current ()) && thread->owner) {
        console = thread->owner->console;
    }
    
    if (!console) { console = g_console; }
    
    if (!console || !console->make_colour) {
        return;
    }
    
    console->default_foreground = console->make_colour (r, g, b);
    console->ansi_foreground = 255;
    
    console_ansi_set_colour (console, 1, console->default_foreground);

}


#define     CONSOLE_INPUT_SIZE          256

/* Grow the input buffer by CONSOLE_INPUT_SIZE while preserving queued input. */
static int console_grow_input (console_t *console) {

    char *input;
    uint32_t capacity, i;
    
    if (!CONSOLE_INPUT_SIZE || console->input_capacity > UINT32_MAX - CONSOLE_INPUT_SIZE) {
        return 0;
    }
    
    capacity = console->input_capacity + CONSOLE_INPUT_SIZE;
    
    if (!(input = kmalloc (capacity))) {
        return 0;
    }
    
    for (i = 0; i < console->input_count; i++) {
        input[i] = console->input[(console->input_head + i) % console->input_capacity];
    }
    
    if (console->input) {
        kfree (console->input);
    }
    
    console->input = input;
    console->input_head = 0;
    
    console->input_capacity = capacity;
    return 1;

}

/* Copy one completed line without consuming it on a failed user copy. */
static int console_copy_input (console_t *console, struct thread *thread, uintptr_t address, size_t count) {

    size_t i, length, first, ready, consumed;
    
    ready = console->input_ready;
    length = (console->termios.c_lflag & ICANON) ? ready : console->input_count;
    
    if (length > count) {
        length = count;
    }
    
    consumed = length;
    
    for (i = 0; i <= length && i < ready; i++) {
    
        char ch = console->input[(console->input_head + i) % console->input_capacity];
        
        if (ch == '\0') {
        
            length = i;
            consumed = i + 1;
            
            break;
        
        }
        
        if (i < length && ch == '\n' && (console->termios.c_lflag & ICANON)) {
        
            length = i + 1;
            consumed = length;
            
            break;
        
        }
    
    }
    
    first = console->input_capacity - console->input_head;
    
    if (first > length) {
        first = length;
    }
    
    if (length && thread->user_mode) {
    
        if (!mmu_copy_user (thread->owner->pd, address, console->input + console->input_head, first, 1) ||
            (length > first && !mmu_copy_user (thread->owner->pd, address + first, console->input, length - first, 1))) {
            return -EFAULT;
        }
    
    } else if (length) {
    
        memcpy ((void *) address, console->input + console->input_head, first);
        
        if (length > first) {
            memcpy ((void *) (address + first), console->input, length - first);
        }
    
    }
    
    console->input_head = (console->input_head + consumed) % console->input_capacity;
    console->input_count -= consumed;
    
    if (consumed > ready) {
    
        console->input_ready = 0;
        console->input_uncommitted -= consumed - ready;
    
    } else {
        console->input_ready -= consumed;
    }
    
    if (console->input_echoed >= consumed) {
        console->input_echoed -= consumed;
    } else {
        console->input_echoed = 0;
    }
    
    return (int) length;

}

/* Echo buffered typeahead once a console read has been requested. */
static void console_echo_input (console_t *console) {

    if (!(console->termios.c_lflag & ECHO) || !console->putchar || console->input_echoed == console->input_count) {
        return;
    }
    
    console_hide_cursor (console);
    
    while (console->input_echoed < console->input_count) {
    
        char ch = console->input[(console->input_head + console->input_echoed) % console->input_capacity];
        
        if (ch) {
            console->putchar (console, ch);
        }
        
        console->input_echoed++;
    
    }
    
    console_show_cursor (console);

}

struct keyboard_registration {

    keyboard_shortcut_t shortcut;
    struct keyboard_registration *next;

};

struct keyboard_channel {

    console_t *console;
    struct process *owner;
    
    struct keyboard_registration *shortcuts;
    struct keyboard_channel *next;
    
    char *input;
    size_t capacity, head, count;
    
    uint32_t *clicks;
    size_t click_count, click_capacity;

};

static struct keyboard_channel *keyboard_channels = 0;

static int keyboard_enqueue (struct keyboard_channel *channel, const char *input, size_t size) {

    char *buffer;
    size_t i, capacity, tail;
    
    if (!size) {
        return 1;
    }
    
    if (size > SIZE_MAX - (PAGE_SIZE - 1) - channel->count) {
        return 0;
    }
    
    if (size > channel->capacity - channel->count) {
    
        capacity = channel->count + size;
        
        if (capacity <= SIZE_MAX - (PAGE_SIZE - 1) - CONSOLE_INPUT_SIZE) {
            capacity += CONSOLE_INPUT_SIZE;
        }
        
        if (!(buffer = kmalloc (capacity))) {
            return 0;
        }
        
        for (i = 0; i < channel->count; i++) {
            buffer[i] = channel->input[i < channel->capacity - channel->head ? channel->head + i : i - (channel->capacity - channel->head)];
        }
        
        if (channel->input) {
            kfree (channel->input);
        }
        
        channel->input = buffer;
        channel->capacity = capacity;
        channel->head = 0;
    
    }
    
    tail = channel->count < channel->capacity - channel->head ? channel->head + channel->count : channel->count - (channel->capacity - channel->head);
    
    for (i = 0; i < size; i++) {
    
        channel->input[tail++] = input[i];
        
        if (tail == channel->capacity) {
            tail = 0;
        }
    
    }
    
    channel->count += size;
    return 1;

}

static struct keyboard_channel *keyboard_find_channel (console_t *console, uint32_t pid) {

    struct keyboard_channel *channel;
    
    for (channel = keyboard_channels; channel; channel = channel->next) {
    
        if (channel->console == console && channel->owner && channel->owner->pid == pid) {
            return channel;
        }
    
    }
    
    return 0;

}

static void keyboard_enqueue_click (struct keyboard_channel *channel, uint32_t event) {

    uint32_t *buffer;
    size_t capacity;
    
    if (channel->click_count == channel->click_capacity) {
    
        capacity = channel->click_capacity ? channel->click_capacity * 2 : CONSOLE_INPUT_SIZE / sizeof (*buffer);
        
        if (capacity <= channel->click_capacity || capacity > (SIZE_MAX - (PAGE_SIZE - 1)) / sizeof (*buffer) ||
            !(buffer = kmalloc (capacity * sizeof (*buffer)))) {
            return;
        }
        
        if (channel->clicks) {
        
            memcpy (buffer, channel->clicks, channel->click_count * sizeof (*buffer));
            kfree (channel->clicks);
        
        }
        
        channel->clicks = buffer;
        channel->click_capacity = capacity;
    
    }
    
    channel->clicks[channel->click_count++] = event;

}

static const display_click_region_t *mouse_region_at (console_t *console, uint32_t x, uint32_t y, uint32_t mask) {

    const display_click_region_t *region;
    size_t i;
    
    for (i = console->click_region_count; i > 0; i--) {
    
        region = &console->click_regions[i - 1];
        
        if ((region->buttons & mask) && x >= region->x && y >= region->y &&
            x - region->x < region->width && y - region->y < region->height) {
            return region;
        }
    
    }
    
    return 0;

}

static void mouse_cross_event (console_t *console, const display_click_region_t *region, const display_click_region_t *other) {

    struct keyboard_channel *channel;
    
    if (region && region->event && (!other || region->pid != other->pid || region->event != other->event) &&
        (channel = keyboard_find_channel (console, region->pid))) {
        keyboard_enqueue_click (channel, region->event);
    }

}

static void console_mouse_cross (console_t *console, uint32_t old_x, uint32_t old_y, uint32_t x, uint32_t y) {

    const display_click_region_t *old_region, *region;
    
    if (!console->display_owner || !console->click_region_count) {
        return;
    }
    
    old_region = mouse_region_at (console, old_x, old_y, DISPLAY_MOUSE_LEAVE);
    region = mouse_region_at (console, x, y, DISPLAY_MOUSE_LEAVE);
    mouse_cross_event (console, old_region, region);
    
    old_region = mouse_region_at (console, old_x, old_y, DISPLAY_MOUSE_ENTER);
    region = mouse_region_at (console, x, y, DISPLAY_MOUSE_ENTER);
    mouse_cross_event (console, region, old_region);

}

void console_mouse_click (uint32_t buttons) {

    uintptr_t flags = console_save_interrupts ();
    
    const display_click_region_t *region;
    struct keyboard_channel *channel;
    
    uint32_t x, y, button;
    size_t i;
    
    if (g_console && g_console->display_owner && g_console->display_cursor) {
    
        x = g_console->display_cursor->shape.x;
        y = g_console->display_cursor->shape.y;
        
        for (button = BUTTON_LEFT; button <= BUTTON_RIGHT; button <<= 1) {
        
            if (!(buttons & button)) {
                continue;
            }
            
            for (i = g_console->click_region_count; i > 0; i--) {
            
                region = &g_console->click_regions[i - 1];
                
                if (!(region->buttons & button) || x < region->x || y < region->y ||
                    x - region->x >= region->width || y - region->y >= region->height) {
                    continue;
                }
                
                if ((region->event || region->size) && (channel = keyboard_find_channel (g_console, region->pid))) {
                
                    if (region->event) {
                        keyboard_enqueue_click (channel, region->event);
                    } else {
                        keyboard_enqueue (channel, region->sequence, region->size);
                    }
                
                }
                
                break;
            
            }
        
        }
    
    }
    
    console_restore_interrupts (flags);

}

int console_input_shortcut (uint32_t key, uint32_t modifiers) {

    struct keyboard_channel *channel;
    struct keyboard_registration *entry;
    
    uintptr_t flags = console_save_interrupts ();
    int matched = 0;
    
    if (g_console && g_console->display_owner) {
    
        for (channel = keyboard_channels; channel && !matched; channel = channel->next) {
        
            if (channel->console != g_console || !channel->owner) {
                continue;
            }
            
            for (entry = channel->shortcuts; entry; entry = entry->next) {
            
                if (entry->shortcut.key == key && entry->shortcut.modifiers == modifiers) {
                
                    keyboard_enqueue (channel, entry->shortcut.sequence, entry->shortcut.size);
                    
                    matched = 1;
                    break;
                
                }
            
            }
        
        }
    
    }
    
    console_restore_interrupts (flags);
    return matched;

}

void console_release_keyboard (struct process *process) {

    struct keyboard_channel *channel;
    uintptr_t flags = console_save_interrupts ();
    
    for (channel = keyboard_channels; channel; channel = channel->next) {
    
        if (channel->owner == process) {
            channel->owner = 0;
        }
    
    }
    
    console_restore_interrupts (flags);

}

/* Feed the active console from the keyboard interrupt handler. */
void console_input_char (char ch) {

    struct keyboard_channel *channel;
    console_t *console;
    
    struct thread *reader;
    uintptr_t flags;
    
    int result;
    
    flags = console_save_interrupts ();
    console = g_console;
    
    if (!console) {
    
        console_restore_interrupts (flags);
        return;
    
    }
    
    if (console->display_owner && (channel = keyboard_find_channel (console, console->keyboard_focus))) {
    
        keyboard_enqueue (channel, &ch, 1);
        
        console_restore_interrupts (flags);
        return;
    
    }
    
    console_hide_cursor (console);
    
    if (ch == '\x03' && (console->termios.c_lflag & ISIG)) {
    
        console->input_head = 0;
        console->input_count = 0;
        console->input_ready = 0;
        console->input_echoed = 0;
        console->input_uncommitted = 0;
        
        if (console->putchar) {
        
            console->putchar (console, '^');
            console->putchar (console, 'C');
            console->putchar (console, '\n');
        
        }
        
        process_interrupt_console (console);
        
        console_show_cursor (console);
        console_restore_interrupts (flags);
        
        return;
    
    }
    
    if ((console->termios.c_lflag & ICANON) && console->termios.c_cc[VEOF] && (unsigned char) ch == console->termios.c_cc[VEOF]) {
    
        if (console->input_count < console->input_capacity || console_grow_input (console)) {
        
            /* NUL is reserved for queued EOF boundaries; keyboard input never supplies it. */
            console->input[(console->input_head + console->input_count) % console->input_capacity] = '\0';
            console->input_count++;
            
            console->input_ready = console->input_count;
            console->input_uncommitted = 0;
        
        }
    
    } else if ((ch == '\b' || ch == 127) && (console->termios.c_lflag & ICANON)) {
    
        if (console->input_uncommitted) {
        
            console->input_count--;
            console->input_uncommitted--;
            
            if (console->input_echoed > console->input_count) {
            
                console->input_echoed--;
                
                if ((console->termios.c_lflag & ECHO) && console->input_reader && console->putchar) {
                    console->putchar (console, '\b');
                }
            
            }
        
        }
    
    } else if (!(console->termios.c_lflag & ICANON) || ch == '\n' || ((unsigned char) ch >= ' ' && (unsigned char) ch != 0x7F) || ch == '\t') {
    
        if (console->input_count < console->input_capacity || console_grow_input (console)) {
        
            console->input[(console->input_head + console->input_count) % console->input_capacity] = ch;
            console->input_count++;
            
            if (ch == '\n') {
            
                console->input_ready = console->input_count;
                console->input_uncommitted = 0;
            
            } else {
                console->input_uncommitted++;
            }
            
            if (!(console->termios.c_lflag & ECHO)) {
                console->input_echoed = console->input_count;
            } else if (console->input_reader && console->putchar) {
            
                console->putchar (console, ch);
                console->input_echoed++;
            
            }
        
        }
    
    }
    
    console_show_cursor (console);
    reader = console->input_reader;
    
    if (reader && ((console->termios.c_lflag & ICANON) ? console->input_ready : console->input_count)) {
    
        result = console_copy_input (console, reader, console->input_address, console->input_length);
        
#if     defined (__AMD64__)
        reader->regs.rax = (uintptr_t) result;
#else
        reader->regs.eax = (uintptr_t) result;
#endif
        
        thread_set_state (reader, TS_RUN);
        reader->state_private_data = 0;
        
        console->input_reader = 0;
    
    }
    
    console_restore_interrupts (flags);

}

#include    <corazon/vfs/node.h>
#include    <corazon/vfs/tty.h>
#include    <corazon/vfs/vfs.h>

#include    <sys/ioctl.h>

static int keyboard_read (void *data, void *buf, size_t count) {

    struct keyboard_channel *channel = ((struct fs_node *) data)->data;
    struct thread *thread = thread_get_current ();
    
    uintptr_t flags;
    size_t first;
    
    int result;
    
    if (!thread || channel->owner != thread->owner) {
        return -EPERM;
    }
    
    if (!count) {
        return 0;
    }
    
    flags = console_save_interrupts ();
    
    if (!channel->count) {
    
        console_restore_interrupts (flags);
        return -EAGAIN;
    
    }
    
    if (count > channel->count) {
        count = channel->count;
    }
    
    if (count > INT32_MAX) {
        count = INT32_MAX;
    }
    
    first = channel->capacity - channel->head;
    
    if (first > count) {
        first = count;
    }
    
    if (!mmu_user_buffer_valid (thread->owner->pd, (uintptr_t) buf, count, 1) ||
        !mmu_copy_user (thread->owner->pd, (uintptr_t) buf, channel->input + channel->head, first, 1) ||
        (first < count && !mmu_copy_user (thread->owner->pd, (uintptr_t) buf + first, channel->input, count - first, 1))) {
        result = -EFAULT;
    } else {
    
        channel->head = count < channel->capacity - channel->head ? channel->head + count : count - (channel->capacity - channel->head);
        
        channel->count -= count;
        result = (int) count;
    
    }
    
    console_restore_interrupts (flags);
    return result;

}

static int keyboard_poll (void *data) {

    struct keyboard_channel *channel = ((struct fs_node *) data)->data;
    return (channel->count || channel->click_count) ? VFS_POLLIN : 0;

}

static int keyboard_ioctl (void *data, unsigned long request, void *arg) {

    struct keyboard_channel *channel = ((struct fs_node *) data)->data, *other;
    struct thread *thread = thread_get_current ();
    
    struct keyboard_registration *entry, **link;
    keyboard_shortcut_t shortcut;
    
    uintptr_t flags;
    int ret = 0;
    
    if (!thread || channel->owner != thread->owner) {
        return -EPERM;
    }
    
    if (request == KEYBOARD_GET_CLICK) {
    
        uint32_t event = 0;
        
        flags = console_save_interrupts ();
        
        if (channel->click_count) {
            event = channel->clicks[0];
        }
        
        if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &event, sizeof (event), 1)) {
            ret = -EFAULT;
        } else if (channel->click_count) {
        
            channel->click_count--;
            memmove (channel->clicks, channel->clicks + 1, channel->click_count * sizeof (event));
        
        }
        
        console_restore_interrupts (flags);
        return ret;
    
    }
    
    if (request != KEYBOARD_SHORTCUT) {
        return -ENOTTY;
    }
    
    if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &shortcut, sizeof (shortcut), 0)) {
        return -EFAULT;
    }
    
    if (!shortcut.key || shortcut.key >= (uint32_t) __KEY_LAST || shortcut.size > KEYBOARD_SEQUENCE_MAX ||
        (shortcut.modifiers & ~(KEY_MOD_SHIFT | KEY_MOD_CTRL | KEY_MOD_ALT | KEY_MOD_GUI | KEY_MOD_ALTGR))) {
        return -EINVAL;
    }
    
    flags = console_save_interrupts ();
    
    for (other = keyboard_channels; other; other = other->next) {
    
        if (other == channel || other->console != channel->console || !other->owner || !shortcut.size) {
            continue;
        }
        
        for (entry = other->shortcuts; entry; entry = entry->next) {
        
            if (entry->shortcut.key == shortcut.key && entry->shortcut.modifiers == shortcut.modifiers) {
            
                ret = -EBUSY;
                goto done;
            
            }
        
        }
    
    }
    
    for (link = &channel->shortcuts; *link; link = &(*link)->next) {
    
        if ((*link)->shortcut.key == shortcut.key && (*link)->shortcut.modifiers == shortcut.modifiers) {
            break;
        }
    
    }
    
    if (!shortcut.size) {
    
        if ((entry = *link)) {
        
            *link = entry->next;
            kfree (entry);
        
        }
    
    } else {
    
        if (!*link) {
        
            if (!(entry = kmalloc (sizeof (*entry)))) {
            
                ret = -ENOMEM;
                goto done;
            
            }
            
            entry->next = 0;
            *link = entry;
        
        }
        
        (*link)->shortcut = shortcut;
    
    }

done:
    
    console_restore_interrupts (flags);
    return ret;

}

static void keyboard_close (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct keyboard_channel *channel = node->data, **link;
    struct keyboard_registration *entry;
    
    uintptr_t flags = console_save_interrupts ();
    
    for (link = &keyboard_channels; *link && *link != channel; link = &(*link)->next) {}
    
    if (*link) {
        *link = channel->next;
    }
    
    while ((entry = channel->shortcuts)) {
    
        channel->shortcuts = entry->next;
        kfree (entry);
    
    }
    
    if (channel->input) {
        kfree (channel->input);
    }
    
    if (channel->clicks) {
        kfree (channel->clicks);
    }
    
    kfree (channel);
    kfree (node);
    
    console_restore_interrupts (flags);

}

static struct fs_node *keyboard_open (void *data, const char *path, size_t depth, int flags, int *error) {

    struct thread *thread = thread_get_current ();
    
    struct keyboard_channel *channel;
    struct fs_node *node;
    
    uintptr_t saved;
    
    (void) data;
    (void) path;
    (void) flags;
    
    if (depth || !thread || !thread->owner || !thread->owner->console) {
    
        *error = depth ? -ENOTDIR : -ENODEV;
        return 0;
    
    }
    
    saved = console_save_interrupts ();
    
    if (keyboard_find_channel (thread->owner->console, thread->owner->pid)) {
    
        *error = -EBUSY;
        
        console_restore_interrupts (saved);
        return 0;
    
    }
    
    if (!(channel = kmalloc (sizeof (*channel)))) {
    
        *error = -ENOMEM;
        
        console_restore_interrupts (saved);
        return 0;
    
    }
    
    if (!(node = kmalloc (sizeof (*node)))) {
    
        kfree (channel);
        *error = -ENOMEM;
        
        console_restore_interrupts (saved);
        return 0;
    
    }
    
    memset (channel, 0, sizeof (*channel));
    memset (node, 0, sizeof (*node));
    
    channel->owner = thread->owner;
    channel->console = thread->owner->console;
    channel->next = keyboard_channels;
    
    keyboard_channels = channel;
    
    node->data   = channel;
    node->flags  = INO_CHR;
    node->kread  = keyboard_read;
    node->kpoll  = keyboard_poll;
    node->kioctl = keyboard_ioctl;
    node->kclose = keyboard_close;
    
    console_restore_interrupts (saved);
    return node;

}

static int console_read (void *data, void *buf, size_t count) {

    struct fs_node *node;
    console_t *console;
    
    struct thread *thread;
    uintptr_t flags;
    
    int result;
    
    if (!count) {
        return 0;
    }
    
    if (!(node = (struct fs_node *) data)) {
        return -EFAULT;
    }
    
    if (!(console = (console_t *) node->data)) {
        return -EFAULT;
    }
    
    if (!(thread = thread_get_current ())) {
        return -EFAULT;
    }
    
    if (!buf) {
        return -EFAULT;
    }
    
    if (thread->user_mode && !mmu_user_buffer_valid (thread->owner->pd, (uintptr_t) buf, count, 1)) {
        return -EFAULT;
    }
    
    flags = console_save_interrupts ();
    
    if (!console->input_reader) {
        console_echo_input (console);
    }
    
    if ((console->termios.c_lflag & ICANON) ? console->input_ready : console->input_count) {
    
        result = console_copy_input (console, thread, (uintptr_t) buf, count);
        
        console_restore_interrupts (flags);
        return result;
    
    }
    
    if (!thread->user_mode) {
    
        console_restore_interrupts (flags);
        return -EAGAIN;
    
    }
    
    if (console->input_reader) {
    
        console_restore_interrupts (flags);
        return -EBUSY;
    
    }
    
    console->input_reader = thread;
    console->input_address = (uintptr_t) buf;
    console->input_length = count;
    
    thread_set_state (thread, TS_WAITIO);
    thread->state_private_data = console;
    
    console_restore_interrupts (flags);
    return -EAGAIN;

}

static int console_poll (void *data) {
    
    struct fs_node *node = (struct fs_node *) data;
    console_t *console;
    
    if (!node || !(console = (console_t *) node->data)) {
        return 0;
    }
    
    return VFS_POLLOUT | (((console->termios.c_lflag & ICANON) ? console->input_ready : console->input_count) ? VFS_POLLIN : 0);

}

static int console_ioctl (void *data, unsigned long request, void *arg) {

    struct fs_node *node = (struct fs_node *) data;
    struct thread *thread = thread_get_current ();
    
    struct termios attrs;
    
    console_t *console;
    uintptr_t flags;
    
    if (!node || !(console = (console_t *) node->data) || !thread) {
        return -EFAULT;
    }
    
    if (request == TIOCSCTTY || request == TIOCNOTTY) {
        return tty_control (node, request);
    }
    
    if (!arg) {
        return -EFAULT;
    }
    
    if (request == TIOCGWINSZ) {
    
        struct winsize size = { 0 };
        
        if (!console->get_width || !console->get_height) {
            return -ENOTTY;
        }
        
        flags = console_save_interrupts ();
        
        size.ws_col = (unsigned short) console->get_width ();
        size.ws_row = (unsigned short) console->get_height ();
        
        size.ws_xpixel = (unsigned short) (size.ws_col * console->cell_width);
        size.ws_ypixel = (unsigned short) (size.ws_row * console->cell_height);
        
        console_restore_interrupts (flags);
        
        if (thread->user_mode) {
            return mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &size, sizeof (size), 1) ? 0 : -EFAULT;
        }
        
        memcpy (arg, &size, sizeof (size));
        return 0;
    
    }
    
    if (request == TCGETS) {
    
        flags = console_save_interrupts ();
        attrs = console->termios;
        
        console_restore_interrupts (flags);
        
        if (thread->user_mode) {
            return mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &attrs, sizeof (attrs), 1) ? 0 : -EFAULT;
        }
        
        memcpy (arg, &attrs, sizeof (attrs));
        return 0;
    
    }
    
    if (request == TCSETS) {
    
        if (thread->user_mode) {
        
            if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &attrs, sizeof (attrs), 0)) {
                return -EFAULT;
            }
        
        } else {
            memcpy (&attrs, arg, sizeof (attrs));
        }
        
        if (!(attrs.c_lflag & ICANON) && (attrs.c_cc[VMIN] != 1 || attrs.c_cc[VTIME] != 0)) {
            return -EINVAL;
        }
        
        flags = console_save_interrupts ();
        
        console->termios = attrs;
        console_restore_interrupts (flags);
        
        return 0;
    
    }
    
    return -ENOTTY;

}

static int console_write (void *data, void *buf, size_t count) {

    uint8_t *tmp = (uint8_t *) buf;
    
    int written = 0;
    size_t i;
    
    for (i = 0; i < count; i++) {
    
        console_put_char (tmp[i]);
        written++;
    
    }
    
    (void) data;
    return written;

}

struct fs_node *console_open (void *data, const char *path, size_t depth) {

    struct fs_node *node = 0;
    struct thread *thread = 0;
    
    (void) data;
    (void) path;
    (void) depth;
    
    if (!(node = kmalloc (sizeof (*node)))) {
        return 0;
    }
    
    memset (node, 0, sizeof (*node));
    
    if ((thread = thread_get_current ()) && thread->owner) {
        node->data = thread->owner->console;
    }
    
    if (!node->data) {
        node->data = g_console;
    }
    
    node->flags  = INO_CHR;
    node->kioctl = console_ioctl;
    node->kpoll  = console_poll;
    node->kread  = console_read;
    node->kwrite = console_write;
    
    return node;

}

static int display_set_cursor (console_t *console, struct fs_node *node, struct thread *thread, void *arg) {

    display_cursor_t shape;
    
    struct display_cursor_state *cursor = 0, *previous;
    uintptr_t flags;
    
    if (!console->exchange_pixel) {
        return -ENODEV;
    }
    
    if (!arg) {
        return -EFAULT;
    }
    
    if (thread->user_mode) {
    
        if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &shape, sizeof (shape), 0)) {
            return -EFAULT;
        }
    
    } else {
        memcpy (&shape, arg, sizeof (shape));
    }
    
    if (shape.width || shape.height) {
    
        if (!shape.width || !shape.height || shape.width > DISPLAY_CURSOR_MAX || shape.height > DISPLAY_CURSOR_MAX ||
            shape.x >= console_get_pixel_width () || shape.y >= console_get_pixel_height ()) {
            return -EINVAL;
        }
        
        if (!(cursor = kmalloc (sizeof (*cursor) + (size_t) shape.width * shape.height * sizeof (uint32_t)))) {
            return -ENOMEM;
        }
        
        cursor->shape = shape;
        cursor->saved = (uint32_t *) (cursor + 1);
        cursor->visible = 0;
        
        cursor->foreground = console->make_colour ((uint8_t) (shape.foreground >> 16), (uint8_t) (shape.foreground >> 8), (uint8_t) shape.foreground);
        cursor->background = console->make_colour ((uint8_t) (shape.background >> 16), (uint8_t) (shape.background >> 8), (uint8_t) shape.background);
    
    }
    
    flags = console_save_interrupts ();
    
    if (console->display_owner != node) {
    
        console_restore_interrupts (flags);
        
        if (cursor) {
            kfree (cursor);
        }
        
        return -EPERM;
    
    }
    
    display_draw_cursor (console, 0);
    
    previous = console->display_cursor;
    console->display_cursor = cursor;
    
    display_draw_cursor (console, 1);
    console_restore_interrupts (flags);
    
    if (previous) {
        kfree (previous);
    }
    
    return 0;

}

static int display_set_click_regions (console_t *console, struct fs_node *node, struct thread *thread, void *arg) {

    display_click_regions_t request;
    display_click_region_t *regions = 0, *previous, *region;
    
    uintptr_t flags;
    size_t size, i;
    uint32_t width = console_get_pixel_width (), height = console_get_pixel_height ();
    
    if (!arg || !mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &request, sizeof (request), 0)) {
        return -EFAULT;
    }
    
    if (request.count > (SIZE_MAX - PAGE_SIZE) / sizeof (*regions)) {
        return -EINVAL;
    }
    
    if (request.count) {
    
        size = request.count * sizeof (*regions);
        
        if (!mmu_user_buffer_valid (thread->owner->pd, (uintptr_t) request.regions, size, 0)) {
            return -EFAULT;
        }
        
        if (!(regions = kmalloc (size))) {
            return -ENOMEM;
        }
        
        if (!mmu_copy_user (thread->owner->pd, (uintptr_t) request.regions, regions, size, 0)) {
        
            kfree (regions);
            return -EFAULT;
        
        }
        
        for (i = 0; i < request.count; i++) {
        
            region = &regions[i];
            
            if (!region->width || !region->height || region->x >= width || region->y >= height ||
                region->width > width - region->x || region->height > height - region->y ||
                !region->buttons || (region->buttons & ~(BUTTON_LEFT | BUTTON_MIDDLE | BUTTON_RIGHT | DISPLAY_MOUSE_ENTER | DISPLAY_MOUSE_LEAVE)) ||
                ((region->buttons & (DISPLAY_MOUSE_ENTER | DISPLAY_MOUSE_LEAVE)) && region->size) ||
                region->size > sizeof (region->sequence) || (region->size && region->event) || ((region->size || region->event) && !region->pid)) {
                
                kfree (regions);
                return -EINVAL;
            
            }
        
        }
    
    }
    
    flags = console_save_interrupts ();
    
    if (console->display_owner != node) {
    
        console_restore_interrupts (flags);
        
        if (regions) {
            kfree (regions);
        }
        
        return -EPERM;
    
    }
    
    previous = console->click_regions;
    
    console->click_regions = regions;
    console->click_region_count = request.count;
    
    console_restore_interrupts (flags);
    
    if (previous) {
        kfree (previous);
    }
    
    return 0;

}

static int display_ioctl (void *data, unsigned long request, void *arg) {

    struct fs_node *node = (struct fs_node *) data;
    struct thread *thread = thread_get_current ();
    
    console_t *console;
    uintptr_t flags;
    
    display_info_t info;
    display_rect_t rect;
    
    uint32_t x, y, colour, pid;
    int active, ret = 0;
    
    display_resolution_t resolution;
    
    if (!node || !(console = (console_t *) node->data) || !thread) {
        return -EFAULT;
    }
    
    if (!console->buffer || !console->putpixel || !console->make_colour || !console->refresh) {
        return -ENODEV;
    }
    
    if (request == DISPLAY_GET_RESIZE_REQUEST) {
    
        if (!arg) {
            return -EFAULT;
        }
        
        flags = console_save_interrupts ();
        
        if (console != g_console || console->display_owner != node) {
            ret = -EBUSY;
        } else if (console_info.type != CONSOLE_TYPE_FRAMEBUFFER) {
            ret = -ENODEV;
        } else if (thread->user_mode && !mmu_user_buffer_valid (thread->owner->pd, (uintptr_t) arg, sizeof (resolution), 1)) {
            ret = -EFAULT;
        } else if (!(ret = vbox_do_modeset (&resolution.width, &resolution.height))) {
        
            if (!resolution.width) {
                resolution.width = console_get_pixel_width ();
            }
            
            if (!resolution.height) {
                resolution.height = console_get_pixel_height ();
            }
            
            if (thread->user_mode) {
                ret = mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &resolution, sizeof (resolution), 1) ? 0 : -EFAULT;
            } else {
                memcpy (arg, &resolution, sizeof (resolution));
            }
        
        }
        
        console_restore_interrupts (flags);
        return ret;
    
    }
    
    if (request == DISPLAY_SET_RESOLUTION) {
    
        if (!arg) {
            return -EFAULT;
        }
        
        if (thread->user_mode) {
        
            if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &resolution, sizeof (resolution), 0)) {
                return -EFAULT;
            }
        
        } else {
            memcpy (&resolution, arg, sizeof (resolution));
        }
        
        flags = console_save_interrupts ();
        
        if (console != g_console || (console->display_owner && console->display_owner != node)) {
            ret = -EBUSY;
        } else {
            ret = console_set_resolution (resolution.width, resolution.height);
        }
        
        console_restore_interrupts (flags);
        return ret;
    
    }
    
    flags = console_save_interrupts ();
    
    info.type = console_get_type ();
    info.width = console_get_pixel_width ();
    info.height = console_get_pixel_height ();
    
    console_restore_interrupts (flags);
    
    if (request == DISPLAY_SET_CLICK_REGIONS) {
        return display_set_click_regions (console, node, thread, arg);
    }
    
    if (request == DISPLAY_SET_CURSOR) {
        return display_set_cursor (console, node, thread, arg);
    }
    
    if (request == DISPLAY_SET_INPUT_FOCUS) {
    
        if (!arg || !mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &pid, sizeof (pid), 0)) {
            return -EFAULT;
        }
        
        flags = console_save_interrupts ();
        
        if (console->display_owner != node) {
            ret = -EPERM;
        } else {
            console->keyboard_focus = pid;
        }
        
        console_restore_interrupts (flags);
        return ret;
    
    }
    
    if (request == DISPLAY_GET_INFO) {
    
        if (!arg) {
            return -EFAULT;
        }
        
        if (thread->user_mode) {
            return mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &info, sizeof (info), 1) ? 0 : -EFAULT;
        }
        
        memcpy (arg, &info, sizeof (info));
        return 0;
    
    }
    
    if (request == DISPLAY_FILL_RECT) {
    
        if (!arg) {
            return -EFAULT;
        }
        
        if (thread->user_mode) {
        
            if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, &rect, sizeof (rect), 0)) {
                return -EFAULT;
            }
        
        } else {
            memcpy (&rect, arg, sizeof (rect));
        }
        
        if (rect.x > info.width || rect.y > info.height || rect.width > info.width - rect.x || rect.height > info.height - rect.y) {
            return -EINVAL;
        }
    
    }
    
    flags = console_save_interrupts ();
    
    if (request == DISPLAY_BEGIN) {
    
        if (console->display_owner || console->alternate_screen) {
            ret = -EBUSY;
        } else {
        
            console_hide_cursor (console);
            console_alternate_screen (console, 1);
            
            if (!console->alternate_screen) {
            
                console_show_cursor (console);
                ret = -ENOMEM;
            
            } else {
            
                console->cursor_enabled = 0;
                console->display_owner = node;
            
            }
        
        }
    
    } else if (request == DISPLAY_FILL_RECT || request == DISPLAY_PRESENT) {
    
        if (console->display_owner != node) {
            ret = -EPERM;
        } else if (request == DISPLAY_FILL_RECT) {
        
            colour = console->make_colour ((uint8_t) (rect.colour >> 16), (uint8_t) (rect.colour >> 8), (uint8_t) rect.colour);
            
            active = console->active;
            console->active = 0;
            
            if (console->fill_rect) {
                console->fill_rect (console, rect.x, rect.y, rect.width, rect.height, colour);
            } else {
            
                for (y = rect.y; y < rect.y + rect.height; y++) {
                
                    for (x = rect.x; x < rect.x + rect.width; x++) {
                        console->putpixel (console, x, y, colour);
                    }
                
                }
            
            }
            
            console->active = active;
        
        } else if (console->active) {
        
            display_draw_cursor (console, 0);
            console->refresh (console);
            display_draw_cursor (console, 1);
        
        }
    
    } else {
        ret = -ENOTTY;
    }
    
    console_restore_interrupts (flags);
    return ret;

}

static void display_close (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    console_t *console = (console_t *) node->data;
    
    uintptr_t flags = console_save_interrupts ();
    
    if (console && console->display_owner == node) {
    
        display_draw_cursor (console, 0);
        
        if (console->display_cursor) {
        
            kfree (console->display_cursor);
            console->display_cursor = 0;
        
        }
        
        if (console->click_regions) {
        
            kfree (console->click_regions);
            
            console->click_regions = 0;
            console->click_region_count = 0;
        
        }
        
        console->display_owner = 0;
        console->keyboard_focus = 0;
        
        console_alternate_screen (console, 0);
        console_show_cursor (console);
    
    }
    
    console_restore_interrupts (flags);
    kfree (node);

}

static struct fs_node *display_open (void *data, const char *path, size_t depth, int flags, int *error) {

    struct thread *thread = thread_get_current ();
    struct fs_node *node;
    
    (void) data;
    (void) path;
    (void) flags;
    
    if (depth) {
    
        *error = -ENOTDIR;
        return 0;
    
    }
    
    if (!(node = kmalloc (sizeof (*node)))) {
    
        *error = -ENOMEM;
        return 0;
    
    }
    
    memset (node, 0, sizeof (*node));
    
    if (thread && thread->owner) {
        node->data = thread->owner->console;
    }
    
    if (!node->data) {
        node->data = g_console;
    }
    
    node->flags  = INO_CHR;
    node->kclose = display_close;
    node->kioctl = display_ioctl;
    
    return node;

}

void console_install (void) {

    struct fs_node *node = 0;
    
    if (node = kmalloc (sizeof (*node))) {
    
        memset (node, 0, sizeof (*node));
        
        node->kopen = console_open;
        node->flags = INO_CHR;
        
        vfs_mount ("/dev/console", node);
    
    }
    
    if (node = kmalloc (sizeof (*node))) {
    
        memset (node, 0, sizeof (*node));
        
        node->kopen_flags = display_open;
        node->flags = INO_CHR;
        
        vfs_mount ("/dev/display", node);
    
    }
    
    if (node = kmalloc (sizeof (*node))) {
    
        memset (node, 0, sizeof (*node));
        
        node->kopen_flags = keyboard_open;
        node->flags = INO_CHR;
        
        vfs_mount ("/dev/kbd", node);
    
    }

}
