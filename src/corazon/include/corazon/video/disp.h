/******************************************************************************
 * @file            disp.h
 *****************************************************************************/
#ifndef     _DISPLAY_H
#define     _DISPLAY_H

#include    <stdint.h>

#define     DISPLAY_GET_INFO            0x4400
#define     DISPLAY_BEGIN               0x4401
#define     DISPLAY_FILL_RECT           0x4402
#define     DISPLAY_PRESENT             0x4403
#define     DISPLAY_SET_INPUT_FOCUS     0x4404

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

    uint32_t x, y;
    uint32_t width, height;
    uint32_t colour;

} display_rect_t;

#endif      /* _DISPLAY_H */
