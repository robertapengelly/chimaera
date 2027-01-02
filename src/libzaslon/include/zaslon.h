/******************************************************************************
 * @file            zaslon.h
 *****************************************************************************/
#ifndef     _ZASLON_H
#define     _ZASLON_H

#include    <stddef.h>
#include    <stdint.h>

#define     IPC_MESSAGE_ANY                                 (1U << 0)
#define     IPC_MESSAGE_ZASLON                              (1U << 5)

#define     ZASLON_SHUTDOWN                                 0
#define     ZASLON_CLEAR                                    1
#define     ZASLON_CREATE_WINDOW                            2
#define     ZASLON_CREATE_FIXED_WINDOW                      3
#define     ZASLON_CREATE_BORDER                            4
#define     ZASLON_DRAW_BITMAP                              5
#define     ZASLON_GET_WINDOW_SIZE                          6
#define     ZASLON_PRESENT                                  7
#define     ZASLON_DRAW_COVERAGE                            9
#define     ZASLON_BATCH                                    10
#define     ZASLON_GET_DISPLAY_INFO                         11
#define     ZASLON_SET_WINDOW_COLOURS                       12
#define     ZASLON_CLEAR_WINDOW                             13
#define     ZASLON_CLEAR_REGION                             14
#define     ZASLON_DRAW_IMAGE                               15
#define     ZASLON_GET_PIXEL_ASPECT                         16
#define     ZASLON_SET_CHILD_BOUNDS                         17
#define     ZASLON_GRAB_INPUT                               18
#define     ZASLON_CHILD_EXITED                             19
#define     ZASLON_REGISTER_APP_MENU                        20
#define     ZASLON_GET_APP_MENU                             21
#define     ZASLON_CALL_APP_MENU                            22
#define     ZASLON_POLL_APP_MENU                            23
#define     ZASLON_COMPLETE_APP_MENU                        24
#define     ZASLON_GET_APP_MENU_RESULT                      25
#define     ZASLON_REGISTER_CLICK                           26
#define     ZASLON_SET_RESOLUTION                           27
#define     ZASLON_POLL_RESIZE                              28

#define     ZASLON_MENU_NO_RESULT                           1

#define     ZASLON_BATCH_MAX                                4096
#define     ZASLON_TEXT_MAX                                 256

#define     ZASLON_ALIGN_LEFT                               0
#define     ZASLON_ALIGN_CENTER                             1

#define     ZASLON_TRANSPARENT                              0xFFFFFFFFU
#define     ZASLON_PIXEL_FLAG                               0x80000000U

#define     ZASLON_PIXELS(value)                            ((value) | ZASLON_PIXEL_FLAG)

#define     ZASLON_MOD_SHIFT                                0x01U
#define     ZASLON_MOD_CTRL                                 0x02U
#define     ZASLON_MOD_ALT                                  0x04U
#define     ZASLON_MOD_GUI                                  0x08U
#define     ZASLON_MOD_ALTGR                                0x10U

#define     ZASLON_BUTTON_LEFT                              0x01U
#define     ZASLON_BUTTON_MIDDLE                            0x02U
#define     ZASLON_BUTTON_RIGHT                             0x04U

typedef enum {

    ZASLON_KEY_INVALID,
    ZASLON_KEY_A,
    ZASLON_KEY_B,
    ZASLON_KEY_C,
    ZASLON_KEY_D,
    ZASLON_KEY_E,
    ZASLON_KEY_F,
    ZASLON_KEY_G,
    ZASLON_KEY_H,
    ZASLON_KEY_I,
    ZASLON_KEY_J,
    ZASLON_KEY_K,
    ZASLON_KEY_L,
    ZASLON_KEY_M,
    ZASLON_KEY_N,
    ZASLON_KEY_O,
    ZASLON_KEY_P,
    ZASLON_KEY_Q,
    ZASLON_KEY_R,
    ZASLON_KEY_S,
    ZASLON_KEY_T,
    ZASLON_KEY_U,
    ZASLON_KEY_V,
    ZASLON_KEY_W,
    ZASLON_KEY_X,
    ZASLON_KEY_Y,
    ZASLON_KEY_Z,
    ZASLON_KEY_0,
    ZASLON_KEY_1,
    ZASLON_KEY_2,
    ZASLON_KEY_3,
    ZASLON_KEY_4,
    ZASLON_KEY_5,
    ZASLON_KEY_6,
    ZASLON_KEY_7,
    ZASLON_KEY_8,
    ZASLON_KEY_9,
    ZASLON_KEY_ACC,
    ZASLON_KEY_MINUS,
    ZASLON_KEY_EQUAL,
    ZASLON_KEY_BACKSL,
    ZASLON_KEY_BACK,
    ZASLON_KEY_SPACE,
    ZASLON_KEY_CAPS,
    ZASLON_KEY_TAB,
    ZASLON_KEY_OSQBRA,
    ZASLON_KEY_CSQBRA,
    ZASLON_KEY_LSHIFT,
    ZASLON_KEY_LCTRL,
    ZASLON_KEY_LGUI,
    ZASLON_KEY_LALT,
    ZASLON_KEY_RSHIFT,
    ZASLON_KEY_RCTRL,
    ZASLON_KEY_RGUI,
    ZASLON_KEY_ALTGR,
    ZASLON_KEY_MENU,
    ZASLON_KEY_ENTER,
    ZASLON_KEY_ESC,
    ZASLON_KEY_F1,
    ZASLON_KEY_F2,
    ZASLON_KEY_F3,
    ZASLON_KEY_F4,
    ZASLON_KEY_F5,
    ZASLON_KEY_F6,
    ZASLON_KEY_F7,
    ZASLON_KEY_F8,
    ZASLON_KEY_F9,
    ZASLON_KEY_F10,
    ZASLON_KEY_F11,
    ZASLON_KEY_F12,
    ZASLON_KEY_PRINT,
    ZASLON_KEY_SCROLL,
    ZASLON_KEY_PAUSE,
    ZASLON_KEY_NUM,
    ZASLON_KEY_INS,
    ZASLON_KEY_DEL,
    ZASLON_KEY_HOME,
    ZASLON_KEY_PGUP,
    ZASLON_KEY_END,
    ZASLON_KEY_PGDWN,
    ZASLON_KEY_ARRU,
    ZASLON_KEY_ARRL,
    ZASLON_KEY_ARRD,
    ZASLON_KEY_ARRR,
    ZASLON_KEY_KPSLASH,
    ZASLON_KEY_KPMULT,
    ZASLON_KEY_KPMIN,
    ZASLON_KEY_KPPLUS,
    ZASLON_KEY_KPEN,
    ZASLON_KEY_KPDOT,
    ZASLON_KEY_KP0,
    ZASLON_KEY_KP1,
    ZASLON_KEY_KP2,
    ZASLON_KEY_KP3,
    ZASLON_KEY_KP4,
    ZASLON_KEY_KP5,
    ZASLON_KEY_KP6,
    ZASLON_KEY_KP7,
    ZASLON_KEY_KP8,
    ZASLON_KEY_KP9,
    ZASLON_KEY_SEMI,
    ZASLON_KEY_APPOS,
    ZASLON_KEY_COMMA,
    ZASLON_KEY_DOT,
    ZASLON_KEY_SLASH,
    ZASLON_KEY_LAST

} zaslon_key_t;

struct menu_entry {

    const char *name;
    int (*handler) (void);

};

int zaslon_register_app_menu (const struct menu_entry *menu, size_t count);
int zaslon_get_app_menu (uint32_t pid, struct menu_entry **menu, size_t *count);

int zaslon_dispatch_app_menu (void);
int zaslon_call_app_menu (uint32_t pid, size_t index, int *result);

int zaslon_register_click_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t buttons, int (*handler) (void *), void *context);
int zaslon_register_click (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t buttons, const char *sequence);

int zaslon_register_mouse_enter_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, int (*handler) (void *), void *context);
int zaslon_register_mouse_leave_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, int (*handler) (void *), void *context);

int zaslon_dispatch_click (int fd, int *result);

int zaslon_register_shortcut (int fd, uint32_t key, uint32_t modifiers, const char *sequence);
int zaslon_child_exited (uint32_t pid);

int zaslon_grab_input (int grab);
int zaslon_open_input (void);

int zaslon_get_window_size (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t *pixels_wide, uint32_t *pixels_high, uint32_t *display_type);
int zaslon_create_border (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t thickness, uint32_t colour);
int zaslon_request_data (uintptr_t *data, size_t count, const void *buffer, size_t size);
int zaslon_draw_bitmap (uint32_t x, uint32_t y, size_t width, size_t height, uint32_t pixel_x, uint32_t pixel_y, uint32_t bitmap_width, uint32_t bitmap_height, uint32_t foreground, uint32_t background, const uint8_t *bitmap, size_t stride);
int zaslon_draw_text (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t foreground, uint32_t background, const char *text);

int zaslon_set_resolution (uint32_t width, uint32_t height);
int zaslon_poll_resize (void);
int zaslon_present (void);

int zaslon_create_fixed_window (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text);
int zaslon_create_window (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text);
int zaslon_initialize (void);
int zaslon_shutdown (void);
int zaslon_request (uintptr_t *data, size_t count, const char *text);
int zaslon_clear (void);

int zaslon_set_window_colours (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground);
int zaslon_draw_coverage (uint32_t x, uint32_t y, size_t width, size_t height, uint32_t pixel_x, uint32_t pixel_y, uint32_t bitmap_width, uint32_t bitmap_height, uint32_t foreground, uint32_t background, const uint8_t *coverage, size_t stride);

int zaslon_set_child_bounds (uint32_t x, uint32_t y, uint32_t width, uint32_t height);
int zaslon_show_windows (void);

int zaslon_clear_region (uint32_t x, uint32_t y, uint32_t width, uint32_t height);
int zaslon_clear_window (uint32_t x, uint32_t y, uint32_t width, uint32_t height);

int zaslon_get_pixel_aspect (uint32_t *width, uint32_t *height);
int zaslon_draw_image (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t pixel_x, uint32_t pixel_y, uint32_t image_width, uint32_t image_height, uint32_t background, const uint8_t *pixels, size_t stride);

int zaslon_create_fixed_window_aligned (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text, uint32_t alignment);
int zaslon_create_window_aligned (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text, uint32_t alignment);

int zaslon_draw_text_aligned (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t foreground, uint32_t background, const char *text, uint32_t alignment);
int zaslon_fit_text (uint32_t x, uint32_t y, uint32_t width, uint32_t height, const char *text, uint32_t alignment, size_t *length);

#endif      /* _ZASLON_H */
