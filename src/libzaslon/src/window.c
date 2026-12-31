/******************************************************************************
 * @file            window.c
 *****************************************************************************/
#include    <stdint.h>
#include    <title.h>
#include    <zaslon.h>

int zaslon_draw_text (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t foreground, uint32_t background, const char *text) {
    return zaslon_draw_text_aligned (x, y, width, height, foreground, background, text, ZASLON_ALIGN_LEFT);
}

int zaslon_draw_text_aligned (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t foreground, uint32_t background, const char *text, uint32_t alignment) {
    return zaslon_render_title (x, y, width, height, foreground, background, text, 0, 1, alignment);
}

int zaslon_fit_text (uint32_t x, uint32_t y, uint32_t width, uint32_t height, const char *text, uint32_t alignment, size_t *length) {

    if (!text || !length) {
        return -1;
    }
    
    return zaslon_render_title_internal (x, y, width, height, 0, 0, text, 0, 0, alignment, length);

}

int zaslon_create_window (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text) {
    return zaslon_create_window_aligned (x, y, width, height, background, foreground, text, ZASLON_ALIGN_LEFT);
}

int zaslon_create_window_aligned (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text, uint32_t alignment) {

    uintptr_t data[7];
    
    if (alignment != ZASLON_ALIGN_LEFT && alignment != ZASLON_ALIGN_CENTER) {
        return -1;
    }
    
    data[0] = ZASLON_CREATE_WINDOW;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    data[5] = background;
    data[6] = foreground;
    
    if (zaslon_request (data, 7, text ? text : "")) {
        return -1;
    }
    
    return zaslon_render_title (x, y, width, height, foreground, background, text, 0, 0, alignment);

}

int zaslon_set_child_bounds (uint32_t x, uint32_t y, uint32_t width, uint32_t height) {

    uintptr_t data[5];
    
    data[0] = ZASLON_SET_CHILD_BOUNDS;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    
    return zaslon_request_data (data, 5, 0, 0);

}

int zaslon_clear_region (uint32_t x, uint32_t y, uint32_t width, uint32_t height) {

    uintptr_t data[7];
    
    data[0] = ZASLON_CLEAR_REGION;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    data[5] = 0;
    data[6] = 0;
    
    return zaslon_request_data (data, 7, 0, 0);

}

int zaslon_clear_window (uint32_t x, uint32_t y, uint32_t width, uint32_t height) {

    uintptr_t data[7];
    
    data[0] = ZASLON_CLEAR_WINDOW;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    data[5] = 0;
    data[6] = 0;
    
    return zaslon_request_data (data, 7, 0, 0);

}

int zaslon_set_window_colours (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground) {

    uintptr_t data[7];
    
    data[0] = ZASLON_SET_WINDOW_COLOURS;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    data[5] = background;
    data[6] = foreground;
    
    return zaslon_request_data (data, 7, 0, 0);

}

int zaslon_create_fixed_window (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text) {
    return zaslon_create_fixed_window_aligned (x, y, width, height, background, foreground, text, ZASLON_ALIGN_LEFT);
}

int zaslon_create_fixed_window_aligned (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text, uint32_t alignment) {

    uintptr_t data[7];
    
    if (alignment != ZASLON_ALIGN_LEFT && alignment != ZASLON_ALIGN_CENTER) {
        return -1;
    }
    
    data[0] = ZASLON_CREATE_FIXED_WINDOW;
    data[1] = x;
    data[2] = y;
    data[3] = width;
    data[4] = height;
    data[5] = background;
    data[6] = foreground;
    
    if (zaslon_request (data, 7, text ? text : "")) {
        return -1;
    }
    
    return zaslon_render_title (x, y, width, height, foreground, background, text, 1, 0, alignment);

}
