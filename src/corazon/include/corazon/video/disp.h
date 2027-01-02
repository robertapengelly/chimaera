/******************************************************************************
 * @file            disp.h
 *****************************************************************************/
#ifndef     _DISPLAY_H
#define     _DISPLAY_H

#include    <corazon/hid/kbd.h>

#include    <stddef.h>
#include    <stdint.h>

#define     DISPLAY_GET_INFO            0x4400
#define     DISPLAY_BEGIN               0x4401
#define     DISPLAY_FILL_RECT           0x4402
#define     DISPLAY_PRESENT             0x4403
#define     DISPLAY_SET_INPUT_FOCUS     0x4404
#define     DISPLAY_SET_CURSOR          0x4405
#define     DISPLAY_SET_CLICK_REGIONS   0x4406
#define     DISPLAY_SET_RESOLUTION      0x4407
#define     DISPLAY_GET_RESIZE_REQUEST  0x4408

#define     DISPLAY_MOUSE_ENTER         (1U << 8)
#define     DISPLAY_MOUSE_LEAVE         (1U << 9)

#define     DISPLAY_CURSOR_MAX          32

#define     CONSOLE_TYPE_TEXTMODE       0
#define     CONSOLE_TYPE_CGA            1
#define     CONSOLE_TYPE_EGA            2
#define     CONSOLE_TYPE_FRAMEBUFFER    3

typedef struct {

    uint32_t type;
    uint32_t width;
    uint32_t height;

} display_info_t;

typedef struct {

    uint32_t width;
    uint32_t height;

} display_resolution_t;

typedef struct {

    uint32_t x, y;
    uint32_t width, height;
    uint32_t colour;

} display_rect_t;

typedef struct {

    uint32_t x, y;
    uint32_t width, height;
    uint32_t foreground, background;
    
    uint32_t foreground_mask[DISPLAY_CURSOR_MAX];
    uint32_t background_mask[DISPLAY_CURSOR_MAX];

} display_cursor_t;

typedef struct {

    uint32_t x, y, width, height;
    uint32_t pid, buttons, size, event;
    
    char sequence[KEYBOARD_SEQUENCE_MAX];

} display_click_region_t;

typedef struct {

    const display_click_region_t *regions;
    size_t count;

} display_click_regions_t;

#endif      /* _DISPLAY_H */
