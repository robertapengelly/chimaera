/******************************************************************************
 * @file            console.c
 *****************************************************************************/
#include    <corazon/utils/misc.h>
#include    <corazon/console.h>

#include    <stdint.h>
#include    <string.h>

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

static void console_hide_cursor (console_t *console) {

    if (console && console->cursor_visible && console->cursor) {
    
        console->cursor (console, 0);
        console->cursor_visible = 0;
    
    }

}

static void console_show_cursor (console_t *console) {

    if (console && console->active && console->cursor_enabled && !console->cursor_visible && console->cursor) {
    
        console->cursor (console, 1);
        console->cursor_visible = 1;
    
    }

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
    console_show_cursor (g_console);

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

    console_t *console = g_console;
    uintptr_t flags = console_save_interrupts ();
    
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

    console_t *console = g_console;
    
    if (!console || !console->get_width) {
        return 0;
    }
    
    return console->get_width ();

}

/******************************************************************************
 * Return the video mode height.
 *****************************************************************************/
uint32_t console_get_height (void) {

    console_t *console = g_console;
    
    if (!console || !console->get_height) {
        return 0;
    }
    
    return console->get_height ();

}

/******************************************************************************
 * Set cursor position.
 *****************************************************************************/
void console_move_cursor (uint32_t x, uint32_t y) {

    console_t *console = g_console;
    uintptr_t flags = console_save_interrupts ();
    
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
        
            if (command == 'h' || command == 'l') {
                console_alternate_screen (console, command == 'h');
            }
        
        } else if (console->escape_parameters[0] == 25) {
        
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

    console_t *console = g_console;
    uintptr_t flags = console_save_interrupts ();
    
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

    console_t *console = g_console;
    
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

    console_t *console = g_console;
    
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

void console_input_char (char ch) {

    console_t *console = g_console;
    uintptr_t flags = console_save_interrupts ();
    
    if (console && (console->input_count < console->input_capacity || console_grow_input (console))) {
    
        console->input[(console->input_head + console->input_count) % console->input_capacity] = ch;
        console->input_count++;
    
    }
    
    console_restore_interrupts (flags);

}

int console_get_char (void) {

    console_t *console = g_console;
    uintptr_t flags = console_save_interrupts ();
    
    int ch = -1;
    
    if (console && console->input_count) {
    
        ch = (unsigned char) console->input[console->input_head];
        
        console->input_head = (console->input_head + 1) % console->input_capacity;
        console->input_count--;
    
    }
    
    console_restore_interrupts (flags);
    return ch;

}
