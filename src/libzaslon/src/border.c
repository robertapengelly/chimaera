/******************************************************************************
 * @file            window.c
 *****************************************************************************/
#include    <stdint.h>
#include    <zaslon.h>

int zaslon_create_border (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t thickness, uint32_t colour) {

    uintptr_t data[7];
    
    data[0] = ZASLON_CREATE_BORDER;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    data[5] = thickness;
    data[6] = colour;
    
    return zaslon_request (data, 7, "");
}
