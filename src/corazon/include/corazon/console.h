/******************************************************************************
 * @file            console.h
 *****************************************************************************/
#ifndef     _CONSOLE_H
#define     _CONSOLE_H

#include    <corazon/video/cga.h>
#include    <corazon/video/disp.h>
#include    <corazon/video/ega.h>
#include    <corazon/video/fb.h>
#include    <corazon/video/textmode.h>

#include    <stddef.h>
#include    <stdint.h>
#include    <termios.h>

#define     CONSOLE_CURSOR_HEIGHT       2

__attribute__ ((packed)) typedef struct console {

    int active;
    
    uint32_t cursor_x;
    uint32_t cursor_y;
    
    uint32_t default_foreground;
    uint32_t default_background;
    
    uint32_t foreground;
    uint32_t background;
    
    uint8_t *screen_buffer;
    uint8_t *buffer;
    
    size_t buffer_size;
    
    int alternate_screen;
    uint32_t usable_height;
    
    uint32_t saved_cursor_x;
    uint32_t saved_cursor_y;
    uint32_t saved_foreground;
    uint32_t saved_background;
    
    uint8_t saved_ansi_foreground;
    
    int saved_ansi_bold;
    int saved_reverse_video;
    int saved_cursor_enabled;
    
    void (*fill_rect) (console_t *console, uint32_t x, uint32_t y, uint32_t rect_width, uint32_t rect_height, uint32_t colour);
    void (*move_cursor) (struct console *console, uint32_t x, uint32_t y);
    
    void (*clear) (struct console *console);
    void (*putchar) (struct console *console, char ch);
    
    uint32_t (*get_width) (void);
    uint32_t (*get_height) (void);
    
    uint32_t (*make_colour) (uint8_t r, uint8_t g, uint8_t b);
    void (*refresh) (console_t *console);
    
    size_t input_capacity;
    char *input;
    
    uint32_t input_head;
    uint32_t input_count;
    uint32_t input_ready;
    
    uint32_t input_uncommitted;
    uint32_t input_echoed;
    
    struct termios termios;
    struct thread *input_reader;
    
    uintptr_t input_address;
    size_t input_length;
    
    uint32_t cursor_saved[CONSOLE_CURSOR_HEIGHT * 8];
    
    int cursor_visible;
    int cursor_enabled;
    int reverse_video;
    
    uint8_t ansi_foreground;
    int ansi_bold;
    
    uint32_t cell_width;
    uint32_t cell_height;
    
    uint32_t escape_parameters[16];
    
    uint8_t escape_state;
    uint8_t escape_private;
    uint8_t escape_count;
    
    void (*erase_line) (struct console *console, uint32_t row, uint32_t first, uint32_t last);
    void (*putpixel) (struct console *console, uint32_t x, uint32_t y, uint32_t colour);
    
    struct fs_node *display_owner;
    uint32_t keyboard_focus;
    
    struct display_cursor_state *display_cursor;
    uint32_t (*exchange_pixel) (uint32_t x, uint32_t y, uint32_t colour);
    
    display_click_region_t *click_regions;
    size_t click_region_count;
    
    void (*cursor) (console_t *console, int show);

} console_t;

__attribute__ ((packed)) typedef struct console_info {

    uint32_t type;
    
    union {

        textmode_info_t textmode;
        
        cga_info_t cga;
        ega_info_t ega;
        
        framebuffer_info_t framebuffer;
    
    };

} console_info_t;

struct process;

int console_input_shortcut (uint32_t key, uint32_t modifiers);
void console_release_keyboard (struct process *process);

void console_initialize (const console_info_t *info);
void console_move_cursor (uint32_t x, uint32_t y);

void console_mouse_move (int32_t x, int32_t y);
void console_mouse_click (uint32_t buttons);

void console_input_char (char ch);
void console_put_char (char ch);
void console_clear (void);
void console_puts (const char *str);

uint32_t console_get_width (void);
uint32_t console_get_height (void);

int console_set_resolution (uint32_t width, uint32_t height);

uint32_t console_get_pixel_height (void);
uint32_t console_get_pixel_width (void);

uint32_t console_get_type (void);
void console_font_activate (void);

void console_setbackgound (uint8_t r, uint8_t g, uint8_t b);
void console_setforegound (uint8_t r, uint8_t g, uint8_t b);

void console_switch (console_t *console);

console_t *console_get_current (void);
console_t *console_create (void);

#endif      /* _CONSOLE_H */
