/******************************************************************************
 * @file            zaslon.c
 *****************************************************************************/
#include    <corazon/hid/mouse.h>
#include    <corazon/video/disp.h>

#include    <sys/ioctl.h>

#include    <fcntl.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

#include    <zaslon_geometry.h>

#define     IPC_MESSAGE_ZASLON_READY                        (1U << 6)
#define     IPC_MESSAGE_ZASLON_UNAVAILABLE                  (1U << 7)

#define     DISPLAY_ASPECT_WIDTH                            4
#define     DISPLAY_ASPECT_HEIGHT                           3

typedef struct {

    void *data;
    
    size_t size;
    uintptr_t address;

} ipc_buffer_t;

typedef struct {

    uint32_t source, type;
    
    uintptr_t *data;
    size_t data_capacity, data_count;
    
    ipc_buffer_t *buffers;
    size_t buffers_capacity, buffers_count;
    
    void *buffer;
    size_t buffer_size, size;

} ipc_message_t;

struct zaslon_batch_item {

    uint32_t data[7];
    uint32_t size;

};

struct zaslon_bitmap {

    uint32_t x, y, width, height;
    uint32_t foreground, background;
    
    uint8_t *pixels;
    
    size_t capacity;
    uint32_t format;
    
    struct zaslon_bitmap *next;

};

struct zaslon_region {

    uint32_t left, top;
    uint32_t right, bottom;

};

struct zaslon_window {

    uintptr_t data[7];
    
    struct zaslon_region dirty;
    int dirty_valid;
    
    struct zaslon_bitmap *bitmaps;
    struct zaslon_window *next;

};

struct zaslon_click {

    uintptr_t data[5];
    
    struct zaslon_region region;
    uint32_t buttons, size, event;
    
    char sequence[KEYBOARD_SEQUENCE_MAX];
    struct zaslon_click *next;

};

struct zaslon_client {

    uintptr_t bounds_data[5], child_data[5];
    uint32_t pid, parent_pid, bounds_parent_pid;
    
    struct zaslon_region bounds, child_bounds;
    uint32_t x[101], y[101];
    
    void *app_menu;
    size_t app_menu_size, app_menu_count;
    
    uint32_t menu_caller;
    size_t menu_index;
    
    int resize_events, resize_pending;
    int menu_state, menu_result;
    
    struct zaslon_window *windows;
    struct zaslon_click *clicks;
    struct zaslon_client *next;

};

#define     MENU_IDLE                                       0
#define     MENU_QUEUED                                     1
#define     MENU_RUNNING                                    2
#define     MENU_COMPLETE                                   3
#define     MENU_NO_RESULT                                  4

static struct zaslon_client *clients = 0, *input_grab = 0;
static int windows_dirty = 0;
static int click_regions_dirty = 0, click_regions_installed = 0;

static struct zaslon_region clip_region, invalid_region;
static int clip_active = 0, invalid_valid = 0;

static int ega_pixel_aspect = 0;
static uint32_t screen_x[101], screen_y[101];

static int ipc_receive_type (uint32_t type, ipc_message_t *message) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x1004), "D" (type), "S" (message) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x1004), "b" (type), "c" (message) : "memory");
#endif
    
    return ret;

}

static int ipc_send_type (const ipc_message_t *message) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x1003), "D" (message) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x1003), "b" (message) : "memory");
#endif
    
    return ret;

}

static int ipc_send (uint32_t destination, const ipc_message_t *message) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x1000), "D" (destination), "S" (message) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x1000), "b" (destination), "c" (message) : "memory");
#endif
    
    return ret;

}

static int fill_rect (int fd, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t colour) {

    display_rect_t rect;
    uint32_t right, bottom;
    
    if (!width || !height || colour == ZASLON_TRANSPARENT) {
        return 0;
    }
    
    if (clip_active) {
    
        if (width > UINT32_MAX - x || height > UINT32_MAX - y) {
            return 1;
        }
        
        right = x + width;
        bottom = y + height;
        
        if (x >= clip_region.right || y >= clip_region.bottom || right <= clip_region.left || bottom <= clip_region.top) {
            return 0;
        }
        
        if (x < clip_region.left) {
            x = clip_region.left;
        }
        
        if (y < clip_region.top) {
            y = clip_region.top;
        }
        
        if (right > clip_region.right) {
            right = clip_region.right;
        }
        
        if (bottom > clip_region.bottom) {
            bottom = clip_region.bottom;
        }
        
        width = right - x;
        height = bottom - y;
    
    }
    
    rect.colour = colour;
    
    rect.x = x;
    rect.y = y;
    
    rect.width = width;
    rect.height = height;
    
    return ioctl (fd, DISPLAY_FILL_RECT, &rect);

}

static uint32_t bitmap_colour (const struct zaslon_bitmap *bitmap, size_t index, uint32_t background) {

    const uint8_t *pixel;
    uint32_t alpha, inverse, foreground;
    
    if (bitmap->format == ZASLON_DRAW_BITMAP) {
        return (bitmap->pixels[index >> 3] & (0x80U >> (index & 7))) ? bitmap->foreground : background;
    }
    
    foreground = bitmap->foreground;
    
    if (bitmap->format == ZASLON_DRAW_IMAGE) {
    
        pixel = bitmap->pixels + index * 4;
        foreground = ((uint32_t) pixel[0] << 16) | ((uint32_t) pixel[1] << 8) | pixel[2];
        
        alpha = pixel[3];
    
    } else {
        alpha = bitmap->pixels[index];
    }
    
    if (!alpha) {
        return background;
    }
    
    if (alpha == 255) {
        return foreground;
    }
    
    inverse = 255 - alpha;
    
    return (((((foreground >> 16) & 255) * alpha + ((background >> 16) & 255) * inverse + 127) / 255) << 16) |
        (((((foreground >> 8) & 255) * alpha + ((background >> 8) & 255) * inverse + 127) / 255) << 8) |
            ((((foreground & 255) * alpha + (background & 255) * inverse + 127) / 255));

}

static uint32_t underlying_colour (const display_info_t *info, const struct zaslon_bitmap *target, uint32_t x, uint32_t y);

static uint32_t bitmap_colour_at (const display_info_t *info, const struct zaslon_bitmap *bitmap, size_t index, uint32_t x, uint32_t y) {

    uint32_t background = bitmap->background;
    uint8_t alpha;
    
    if (background == ZASLON_TRANSPARENT && bitmap->format != ZASLON_DRAW_BITMAP) {
    
        alpha = bitmap->format == ZASLON_DRAW_IMAGE ? bitmap->pixels[index * 4 + 3] : bitmap->pixels[index];
        
        if (alpha && alpha != 255) {
            background = underlying_colour (info, bitmap, x, y);
        }
    
    }
    
    return bitmap_colour (bitmap, index, background);

}

static int draw_bitmap (int fd, const display_info_t *info, uint32_t x, uint32_t y, uint32_t width, uint32_t height, const struct zaslon_bitmap *bitmap) {

    uint32_t row, column, first, colour, next_colour;
    uint32_t left, top, right, bottom;
    uint32_t first_row = 0, last_row = bitmap->height;
    uint32_t first_column = 0, last_column = bitmap->width;
    
    size_t index;
    
    if (bitmap->x >= width || bitmap->y >= height) {
        return 0;
    }
    
    if (last_column > width - bitmap->x) {
        last_column = width - bitmap->x;
    }
    
    if (last_row > height - bitmap->y) {
        last_row = height - bitmap->y;
    }
    
    if (clip_active) {
    
        left = x + bitmap->x;
        top = y + bitmap->y;
        
        right = left + last_column;
        bottom = top + last_row;
        
        if (left >= clip_region.right || top >= clip_region.bottom || right <= clip_region.left || bottom <= clip_region.top) {
            return 0;
        }
        
        if (left < clip_region.left) {
            first_column = clip_region.left - left;
        }
        
        if (top < clip_region.top) {
            first_row = clip_region.top - top;
        }
        
        if (right > clip_region.right) {
            last_column = clip_region.right - left;
        }
        
        if (bottom > clip_region.bottom) {
            last_row = clip_region.bottom - top;
        }
    
    }
    
    colour = bitmap_colour_at (info, bitmap, (size_t) first_row * bitmap->width + first_column, x + bitmap->x + first_column, y + bitmap->y + first_row);
    
    for (row = first_row; row < last_row; row++) {
    
        for (column = first_column; column < last_column; column++) {
        
            index = (size_t) row * bitmap->width + column;
            
            if (bitmap_colour_at (info, bitmap, index, x + bitmap->x + column, y + bitmap->y + row) != colour) {
                break;
            }
        
        }
        
        if (column < last_column) {
            break;
        }
    
    }
    
    if (row == last_row) {
        return fill_rect (fd, x + bitmap->x + first_column, y + bitmap->y + first_row, last_column - first_column, last_row - first_row, colour);
    }
    
    for (row = first_row; row < last_row; row++) {
    
        column = first_column;
        
        while (column < last_column) {
        
            first = column;
            
            index = (size_t) row * bitmap->width + column;
            colour = bitmap_colour_at (info, bitmap, index, x + bitmap->x + column, y + bitmap->y + row);
            
            column++;
            
            while (column < last_column) {
            
                index = (size_t) row * bitmap->width + column;
                next_colour = bitmap_colour_at (info, bitmap, index, x + bitmap->x + column, y + bitmap->y + row);
                
                if (next_colour != colour) {
                    break;
                }
                
                column++;
            
            }
            
            if (fill_rect (fd, x + bitmap->x + first, y + bitmap->y + row, column - first, 1, colour)) {
                return 1;
            }
        
        }
    
    }
    
    return 0;

}

static uint32_t desktop_colour (const display_info_t *info) {
    return info->type == CONSOLE_TYPE_CGA ? 0x00AAAA : 0x5555FF;
}

static int clear_desktop (int fd, const display_info_t *info) {
    return fill_rect (fd, 0, 0, info->width, info->height, desktop_colour (info));
}

static void initialize_cursor (int fd, const display_info_t *info) {

    static const uint32_t foreground[] = {
    
        0x001, 0x003, 0x005, 0x009, 0x011, 0x061, 0x081, 0x101,
        0x201, 0x401, 0xFE1, 0x011, 0x009, 0x005, 0x003, 0x001
    
    };
    
    static const uint32_t background[] = {
    
        0x000, 0x000, 0x002, 0x006, 0x00E, 0x01E, 0x07E, 0x0FE,
        0x1FE, 0x3FE, 0x01E, 0x00E, 0x006, 0x002, 0x000, 0x000
    
    };
    
    display_cursor_t cursor = { 0 };
    
    cursor.x = info->width / 2;
    cursor.y = info->height / 2;
    
    cursor.width = 12;
    cursor.height = sizeof (foreground) / sizeof (*foreground);
    
    cursor.foreground = 0x000000;
    cursor.background = 0xFFFFFF;
    
    memcpy (cursor.foreground_mask, foreground, sizeof (foreground));
    memcpy (cursor.background_mask, background, sizeof (background));
    
    ioctl (fd, DISPLAY_SET_CURSOR, &cursor);

}

static int initialize (int *fd, display_info_t *info) {

    uint32_t percent;
    
    if (*fd >= 0) {
        return 0;
    }
    
    if ((*fd = open ("/dev/display", O_RDWR)) < 0) {
        return 0;
    }
    
    if (ioctl (*fd, DISPLAY_GET_INFO, info) == 0 && info->width >= 32 && info->height >= 32) {
    
        for (percent = 0; percent <= 100; percent++) {
        
            screen_x[percent] = (uint32_t) ((uint64_t) info->width * percent / 100);
            screen_y[percent] = (uint32_t) ((uint64_t) info->height * percent / 100);
        
        }
        
        ega_pixel_aspect = info->type == CONSOLE_TYPE_EGA;
        
        if (ioctl (*fd, DISPLAY_BEGIN, (void *) 0) == 0) {
        
            if (info->type == CONSOLE_TYPE_CGA) {
            
                close (fd);
                return 0;
            
            }
            
            if (clear_desktop (*fd, info) == 0 && ioctl (*fd, DISPLAY_PRESENT, (void *) 0) == 0) {
            
                initialize_cursor (*fd, info);
                return 1;
            
            }
        
        }
    
    }
    
    close (*fd);
    
    *fd = -1;
    return 0;


}

static int get_pixel_aspect (uintptr_t *data) {

    uint64_t width = 1, height = 1;
    
    if (ega_pixel_aspect) {
    
        width = (uint64_t) screen_y[100] * DISPLAY_ASPECT_WIDTH;
        height = (uint64_t) screen_x[100] * DISPLAY_ASPECT_HEIGHT;
    
    }
    
    if (!width || !height || width > UINT32_MAX || height > UINT32_MAX) {
        return 1;
    }
    
    data[1] = (uint32_t) width;
    data[2] = (uint32_t) height;
    
    return 0;

}

static uint32_t border_vertical (uint32_t thickness) {

    uint64_t pixels, divisor, height;
    
    if (!ega_pixel_aspect) {
        return thickness;
    }
    
    pixels = (uint64_t) thickness * screen_y[100];
    divisor = (uint64_t) screen_x[100] * DISPLAY_ASPECT_HEIGHT;
    
    height = (pixels / divisor) * DISPLAY_ASPECT_WIDTH +
        ((pixels % divisor) * DISPLAY_ASPECT_WIDTH + divisor - 1) / divisor;
    
    return height > UINT32_MAX ? UINT32_MAX : (uint32_t) height;

}

static int window_geometry (const struct zaslon_client *client, const uintptr_t *data, uint32_t *x, uint32_t *y, uint32_t *width, uint32_t *height) {

    if (zaslon_resolve_axis (client->x, data[1], data[3], x, width) || zaslon_resolve_axis (client->y, data[2], data[4], y, height)) {
        return 1;
    }
    
    *x += client->bounds.left;
    *y += client->bounds.top;
    
    return 0;

}

static uint32_t underlying_colour (const display_info_t *info, const struct zaslon_bitmap *target, uint32_t x, uint32_t y) {

    const struct zaslon_client *client;
    const struct zaslon_window *window;
    const struct zaslon_bitmap *bitmap;
    
    uint32_t left, top, width, height, border, vertical;
    uint32_t colour = desktop_colour (info), pixel, background;
    uint32_t column, row;
    
    size_t index;
    
    for (client = clients; client; client = client->next) {
    
        for (window = client->windows; window; window = window->next) {
        
            if (window_geometry (client, window->data, &left, &top, &width, &height)) {
                continue;
            }
            
            if (window->data[0] == ZASLON_CREATE_BORDER) {
            
                border = (uint32_t) window->data[5];
                vertical = border_vertical (border);
                
                if (x >= left - border && x < left + width + border && y >= top - vertical && y < top + height + vertical &&
                    (x < left || x >= left + width || y < top || y >= top + height) && window->data[6] != ZASLON_TRANSPARENT) {
                    colour = (uint32_t) window->data[6];
                }
                
                continue;
            
            }
            
            if (x < left || x >= left + width || y < top || y >= top + height) {
                continue;
            }
            
            if (window->data[5] != ZASLON_TRANSPARENT) {
                colour = (uint32_t) window->data[5];
            }
            
            for (bitmap = window->bitmaps; bitmap; bitmap = bitmap->next) {
            
                if (bitmap == target) {
                    return colour;
                }
                
                column = x - left;
                row = y - top;
                
                if (column < bitmap->x || row < bitmap->y || column - bitmap->x >= bitmap->width || row - bitmap->y >= bitmap->height) {
                    continue;
                }
                
                index = (size_t) (row - bitmap->y) * bitmap->width + column - bitmap->x;
                background = bitmap->background == ZASLON_TRANSPARENT ? colour : bitmap->background;
                pixel = bitmap_colour (bitmap, index, background);
                
                if (pixel != ZASLON_TRANSPARENT) {
                    colour = pixel;
                }
            
            }
        
        }
    
    }
    
    return colour;

}

static int draw_window (int fd, const display_info_t *info, const struct zaslon_client *client, const uintptr_t *data, const struct zaslon_bitmap *bitmaps, int render) {

    const struct zaslon_bitmap *bitmap;
    uint32_t x, y, width, height;
    
    if (fd < 0 || window_geometry (client, data, &x, &y, &width, &height)) {
        return 1;
    }
    
    if (data[0] == ZASLON_CREATE_BORDER) {
    
        uint32_t border = (uint32_t) data[5];
        uint32_t vertical = border_vertical (border);
        
        if (!border || border > x - client->bounds.left || vertical > y - client->bounds.top ||
            border > client->bounds.right - x - width || vertical > client->bounds.bottom - y - height) {
            return 1;
        }
        
        if (!render) {
            return 0;
        }
        
        if (fill_rect (fd, x - border, y - vertical, width + border * 2, vertical, (uint32_t) data[6]) ||
            fill_rect (fd, x - border, y + height, width + border * 2, vertical, (uint32_t) data[6]) ||
            fill_rect (fd, x - border, y, border, height, (uint32_t) data[6]) ||
            fill_rect (fd, x + width, y, border, height, (uint32_t) data[6])) {
            return 1;
        }
        
        return 0;
    
    }
    
    if (!render) {
        return 0;
    }
    
    if (fill_rect (fd, x, y, width, height, (uint32_t) data[5])) {
        return 1;
    }
    
    for (bitmap = bitmaps; bitmap; bitmap = bitmap->next) {
    
        if (draw_bitmap (fd, info, x, y, width, height, bitmap)) {
            return 1;
        }
    
    }
    
    return 0;

}

static void add_region (struct zaslon_region *dirty, int *valid, const struct zaslon_region *region) {

    if (!*valid) {
    
        *dirty = *region;
        *valid = 1;
        
        return;
    
    }
    
    if (region->left < dirty->left) {
        dirty->left = region->left;
    }
    
    if (region->top < dirty->top) {
        dirty->top = region->top;
    }
    
    if (region->right > dirty->right) {
        dirty->right = region->right;
    }
    
    if (region->bottom > dirty->bottom) {
        dirty->bottom = region->bottom;
    }

}

static void window_region (const struct zaslon_client *client, const uintptr_t *data, struct zaslon_region *region) {

    uint32_t border = data[0] == ZASLON_CREATE_BORDER ? (uint32_t) data[5] : 0;
    uint32_t vertical = border_vertical (border), x, y, width, height;
    
    if (window_geometry (client, data, &x, &y, &width, &height)) {
    
        memset (region, 0, sizeof (*region));
        return;
    
    }
    
    region->left = x - border;
    region->top = y - vertical;
    region->right = x + width + border;
    region->bottom = y + height + vertical;

}

static void invalidate_window (struct zaslon_client *client, struct zaslon_window *window) {

    struct zaslon_region region;
    window_region (client, window->data, &region);
    
    add_region (&window->dirty, &window->dirty_valid, &region);
    windows_dirty = 1;

}

static void invalidate_client (struct zaslon_client *client) {

    struct zaslon_window *window;
    struct zaslon_region region;
    
    for (window = client->windows; window; window = window->next) {
    
        window_region (client, window->data, &region);
        
        add_region (&invalid_region, &invalid_valid, &region);
        windows_dirty = 1;
    
    }

}

static struct zaslon_client *find_client (uint32_t pid) {

    struct zaslon_client *client;
    
    for (client = clients; client; client = client->next) {
    
        if (client->pid == pid) {
            return client;
        }
    
    }
    
    return 0;

}

static int get_parent_pid (uint32_t pid, uint32_t *parent) {

    char path[64], status[256], *p, *end;
    FILE *fp;
    
    unsigned long value;
    size_t length;
    
    sprintf (path, "/proc/%lu/status", (unsigned long) pid);
    
    if (!(fp = fopen (path, "r"))) {
        return 1;
    }
    
    length = fread (status, 1, sizeof (status) - 1, fp);
    fclose (fp);
    
    status[length] = '\0';
    p = status;
    
    while ((p = strchr (p, '\n'))) {
    
        p++;
        
        if (!strncmp (p, "PPid:\t", sizeof ("PPid:\t") - 1)) {
            break;
        }
    
    }
    
    if (!p) {
        return 1;
    }
    
    p += sizeof ("PPid:\t") - 1;
    value = strtoul (p, &end, 10);
    
    if (p == end || *end != '\n' || value > UINT32_MAX || (uint32_t) value == pid) {
        return 1;
    }
    
    *parent = (uint32_t) value;
    return 0;

}

static int is_descendant (uint32_t pid, uint32_t parent) {

    while (pid && !get_parent_pid (pid, &pid)) {
    
        if (pid == parent) {
            return 1;
        }
    
    }
    
    return 0;

}

static struct zaslon_client *find_app_menu_client (struct zaslon_client *root) {

    struct zaslon_client *client, *target = root;
    
    for (client = root->next; client; client = client->next) {
    
        if (client->app_menu_count && is_descendant (client->pid, root->pid)) {
            target = client;
        }
    
    }
    
    return target;

}

static void update_client_geometry (struct zaslon_client *client) {

    uint32_t percent, width, height;
    
    width = client->bounds.right - client->bounds.left;
    height = client->bounds.bottom - client->bounds.top;
    
    for (percent = 0; percent <= 100; percent++) {
    
        client->x[percent] = (uint32_t) ((uint64_t) width * percent / 100);
        client->y[percent] = (uint32_t) ((uint64_t) height * percent / 100);
    
    }

}

static int initialize_client_bounds (struct zaslon_client *client, const display_info_t *info, uint32_t pid) {

    struct zaslon_client *parent;
    
    client->bounds.left = 0;
    client->bounds.top = 0;
    
    client->bounds.right = info->width;
    client->bounds.bottom = info->height;
    
    client->bounds_parent_pid = 0;
    
    memset (client->bounds_data, 0, sizeof (client->bounds_data));
    memset (client->child_data, 0, sizeof (client->child_data));
    
    client->child_data[3] = client->child_data[4] = 100;
    
    while (clients && pid) {
    
        if (get_parent_pid (pid, &pid)) {
            return 1;
        }
        
        if ((parent = find_client (pid))) {
        
            client->bounds = parent->child_bounds;
            client->bounds_parent_pid = parent->pid;
            
            memcpy (client->bounds_data, parent->child_data, sizeof (client->bounds_data));
            break;
        
        }
    
    }
    
    client->child_bounds = client->bounds;
    
    update_client_geometry (client);
    return 0;

}

static int resolve_region (const struct zaslon_client *client, const uintptr_t *data, struct zaslon_region *region) {

    uint32_t x, y, width, height;
    
    if (window_geometry (client, data, &x, &y, &width, &height)) {
        return 1;
    }
    
    region->left = x;
    region->top = y;
    
    region->right = x + width;
    region->bottom = y + height;
    
    return 0;

}

static int set_child_bounds (struct zaslon_client *client, const uintptr_t *data) {

    if (resolve_region (client, data, &client->child_bounds)) {
        return 1;
    }
    
    memcpy (client->child_data, data, sizeof (client->child_data));
    return 0;

}

static struct zaslon_client *last_client (void) {

    struct zaslon_client *client = clients;
    
    if (client) {
        while (client->next) {
            client = client->next;
        }
    }
    
    return client;

}

static int update_input_focus (int fd, struct zaslon_client *client) {

    uint32_t pid = client ? client->pid : 0;
    return ioctl (fd, DISPLAY_SET_INPUT_FOCUS, &pid);

}

static int set_input_grab (int fd, struct zaslon_client *client, int grab) {

    struct zaslon_client *target;
    
    if (input_grab && input_grab != client) {
        return 1;
    }
    
    if (!grab && !input_grab) {
        return 0;
    }
    
    target = grab ? client : last_client ();
    
    if (update_input_focus (fd, target)) {
        return 1;
    }
    
    invalidate_client (client);
    
    input_grab = grab ? client : 0;
    click_regions_dirty = 1;
    
    return 0;

}

static int initialize_client (int *fd, display_info_t *info, uint32_t pid) {

    struct zaslon_client *client, *last;
    
    if (find_client (pid)) {
        return 0;
    }
    
    if (!(client = malloc (sizeof (*client)))) {
        return 1;
    }
    
    if (*fd < 0 && !initialize (fd, info)) {
    
        free (client);
        return 1;
    
    }
    
    if (initialize_client_bounds (client, info, pid)) {
    
        free (client);
        return 1;
    
    }
    
    client->pid = pid;
    
    client->parent_pid = 0;
    get_parent_pid (pid, &client->parent_pid);
    
    if (!input_grab && update_input_focus (*fd, client)) {
    
        free (client);
        return 1;
    
    }
    
    client->app_menu = 0;
    client->app_menu_size = 0;
    client->app_menu_count = 0;
    
    client->menu_caller = 0;
    client->menu_index = 0;
    
    client->menu_state = MENU_IDLE;
    client->menu_result = 0;
    
    client->resize_events = 0;
    client->resize_pending = 0;
    
    client->windows = 0;
    client->clicks = 0;
    client->next = 0;
    
    if (!clients) {
        clients = client;
    } else {
    
        for (last = clients; last->next; last = last->next) { }
        last->next = client;
    
    }
    
    return 0;

}

static int register_app_menu (struct zaslon_client *client, const void *menu, size_t size, size_t count) {

    void *replacement = 0;
    
    if (client->menu_state == MENU_QUEUED || (!size && count) || (size && (!count || count > size / (sizeof (uint32_t) + 1)))) {
        return 1;
    }
    
    if (size) {
    
        if (!(replacement = malloc (size))) {
            return 1;
        }
        
        memcpy (replacement, menu, size);
    
    }
    
    free (client->app_menu);
    
    client->app_menu = replacement;
    client->app_menu_size = size;
    client->app_menu_count = count;
    
    return 0;

}

static int menu_process_alive (uint32_t pid) {

    char path[64], status[256], *p;
    
    FILE *fp;
    size_t length;
    
    sprintf (path, "/proc/%lu/status", (unsigned long) pid);
    
    if (!(fp = fopen (path, "r"))) {
        return 0;
    }
    
    length = fread (status, 1, sizeof (status) - 1, fp);
    fclose (fp);
    
    status[length] = '\0';
    p = status;
    
    while ((p = strchr (p, '\n'))) {
    
        p++;
        
        if (!strncmp (p, "State:\tDEAD\n", sizeof ("State:\tDEAD\n") - 1)) {
            return 0;
        }
    
    }
    
    return 1;

}

static int redraw_content (int fd, const display_info_t *info, struct zaslon_client *client) {

    struct zaslon_window *window;
    
    for (; client; client = client->next) {
    
        if (client == input_grab) {
            continue;
        }
        
        for (window = client->windows; window; window = window->next) {
        
            if (draw_window (fd, info, client, window->data, window->bitmaps, 1)) {
                return 1;
            }
        
        }
    
    }
    
    if (input_grab) {
    
        for (window = input_grab->windows; window; window = window->next) {
        
            if (draw_window (fd, info, input_grab, window->data, window->bitmaps, 1)) {
                return 1;
            }
        
        }
    
    }
    
    return 0;

}

static int redraw_region (int fd, const display_info_t *info, const struct zaslon_region *region) {

    int ret;
    
    clip_region = *region;
    clip_active = 1;
    
    ret = clear_desktop (fd, info);
    
    if (!ret) {
        ret = redraw_content (fd, info, clients);
    }
    
    clip_active = 0;
    return ret;

}

static int create_window (int fd, const display_info_t *info, struct zaslon_client *client, const uintptr_t *data) {

    struct zaslon_window *window, *previous, *last;
    
    if (draw_window (fd, info, client, data, 0, 0)) {
        return 1;
    }
    
    previous = 0;
    
    for (window = client->windows; window; window = window->next) {
    
        if (window->data[0] == data[0] && window->data[1] == data[1] && window->data[2] == data[2] && window->data[3] == data[3] && window->data[4] == data[4]) {
            break;
        }
        
        previous = window;
    
    }
    
    if (!window) {
    
        if (!(window = malloc (sizeof (*window)))) {
            return 1;
        }
        
        window->bitmaps = 0;
        window->dirty_valid = 0;
    
    } else {
    
        invalidate_window (client, window);
        
        while (window->bitmaps) {
        
            struct zaslon_bitmap *bitmap = window->bitmaps;
            window->bitmaps = bitmap->next;
            
            free (bitmap);
        
        }
        
        if (previous) {
            previous->next = window->next;
        } else {
            client->windows = window->next;
        }
    
    }
    
    memcpy (window->data, data, sizeof (window->data));
    window->next = 0;
    
    if (!client->windows) {
        client->windows = window;
    } else {
    
        for (last = client->windows; last->next; last = last->next) { }
        last->next = window;
    
    }
    
    invalidate_window (client, window);
    click_regions_dirty = 1;
    
    return 0;

}

static void discard_windows (struct zaslon_client *client) {

    struct zaslon_window *window;
    click_regions_dirty = 1;
    
    while ((window = client->windows)) {
    
        client->windows = window->next;
        
        while (window->bitmaps) {
        
            struct zaslon_bitmap *bitmap = window->bitmaps;
            window->bitmaps = bitmap->next;
            
            free (bitmap);
        
        }
        
        free (window);
    
    }

}

static int append_click_region (display_click_region_t **regions, size_t *count, size_t *capacity, const struct zaslon_region *bounds, uint32_t pid, const struct zaslon_click *click) {

    display_click_region_t *region, *replacement;
    size_t next_capacity;
    
    if (*count == *capacity) {
    
        next_capacity = *capacity ? *capacity * 2 : 8;
        
        if (next_capacity < *capacity || next_capacity > SIZE_MAX / sizeof (*region) ||
            !(replacement = realloc (*regions, next_capacity * sizeof (*region)))) {
            return 1;
        }
        
        *regions = replacement;
        *capacity = next_capacity;
    
    }
    
    region = *regions;
    region += *count;
    
    memset (region, 0, sizeof (*region));
    
    region->x = bounds->left;
    region->y = bounds->top;
    region->width = bounds->right - bounds->left;
    region->height = bounds->bottom - bounds->top;
    region->pid = pid;
    
    if (click) {
    
        region->buttons = click->buttons;
        region->size = click->size;
        region->event = click->event;
        
        memcpy (region->sequence, click->sequence, click->size);
    
    } else {
        region->buttons = BUTTON_LEFT | BUTTON_MIDDLE | BUTTON_RIGHT | DISPLAY_MOUSE_ENTER | DISPLAY_MOUSE_LEAVE;
    }
    
    (*count)++;
    return 0;

}

static int update_click_regions (int fd) {

    struct zaslon_client *client;
    struct zaslon_window *window;
    struct zaslon_click *click;
    struct zaslon_region bounds, overlap;
    
    display_click_region_t *regions = 0;
    display_click_regions_t request;
    
    size_t count = 0, capacity = 0;
    uint32_t x, y, width, height;
    int ret = 1;
    
    if (!click_regions_dirty) {
        return 0;
    }
    
    for (client = clients; client; client = client->next) {
    
        if ((!input_grab || client == input_grab) && client->clicks) {
            break;
        }
    
    }
    
    if (!client && !click_regions_installed) {
    
        click_regions_dirty = 0;
        return 0;
    
    }
    
    if (client) {
    
        for (client = clients; client; client = client->next) {
        
            if (input_grab && client != input_grab) {
                continue;
            }
            
            if (client == input_grab) {
            
                if (append_click_region (&regions, &count, &capacity, &client->bounds, client->pid, 0)) {
                    goto done;
                }
                
                for (click = client->clicks; click; click = click->next) {
                
                    if (append_click_region (&regions, &count, &capacity, &click->region, client->pid, click)) {
                        goto done;
                    }
                
                }
                
                continue;
            
            }
            
            for (window = client->windows; window; window = window->next) {
            
                if (window->data[0] == ZASLON_CREATE_BORDER || window_geometry (client, window->data, &x, &y, &width, &height)) {
                    continue;
                }
                
                bounds.left = x;
                bounds.top = y;
                
                bounds.right = x + width;
                bounds.bottom = y + height;
                
                if (append_click_region (&regions, &count, &capacity, &bounds, client->pid, 0)) {
                    goto done;
                }
                
                for (click = client->clicks; click; click = click->next) {
                
                    overlap.left = click->region.left > bounds.left ? click->region.left : bounds.left;
                    overlap.top = click->region.top > bounds.top ? click->region.top : bounds.top;
                    overlap.right = click->region.right < bounds.right ? click->region.right : bounds.right;
                    overlap.bottom = click->region.bottom < bounds.bottom ? click->region.bottom : bounds.bottom;
                    
                    if (overlap.left >= overlap.right || overlap.top >= overlap.bottom) {
                        continue;
                    }
                    
                    if (append_click_region (&regions, &count, &capacity, &overlap, client->pid, click)) {
                        goto done;
                    }
                
                }
            
            }
        
        }
    
    }
    
    request.regions = regions;
    request.count = count;
    
    if (!ioctl (fd, DISPLAY_SET_CLICK_REGIONS, &request)) {
    
        click_regions_installed = count != 0;
        click_regions_dirty = 0;
        
        ret = 0;
    
    }

done:
    
    free (regions);
    return ret;

}

static int register_click (int fd, struct zaslon_client *client, const uintptr_t *data, const void *sequence, size_t size, uint32_t event) {

    struct zaslon_click *click, *previous = 0;
    uint32_t x, y, width, height, buttons;
    
    if (!data[5] || (data[5] & ~(uintptr_t) (ZASLON_BUTTON_LEFT | ZASLON_BUTTON_MIDDLE | ZASLON_BUTTON_RIGHT | DISPLAY_MOUSE_ENTER | DISPLAY_MOUSE_LEAVE)) ||
        ((data[5] & (DISPLAY_MOUSE_ENTER | DISPLAY_MOUSE_LEAVE)) && (size || (data[5] != DISPLAY_MOUSE_ENTER && data[5] != DISPLAY_MOUSE_LEAVE))) ||
        size > KEYBOARD_SEQUENCE_MAX || (size && event) || window_geometry (client, data, &x, &y, &width, &height)) {
        return 1;
    }
    
    buttons = (uint32_t) data[5];
    
    for (click = client->clicks; click; click = click->next) {
    
        if (click->region.left == x && click->region.top == y && click->region.right == x + width &&
            click->region.bottom == y + height && click->buttons == buttons) {
            break;
        }
        
        previous = click;
    
    }
    
    if (!size && !event) {
    
        if (click) {
        
            if (previous) {
                previous->next = click->next;
            } else {
                client->clicks = click->next;
            }
            
            free (click);
        
        }
    
    } else {
    
        if (!click) {
        
            if (!(click = malloc (sizeof (*click)))) {
                return 1;
            }
            
            click->region.left = x;
            click->region.top = y;
            click->region.right = x + width;
            click->region.bottom = y + height;
            click->buttons = buttons;
            click->next = 0;
            
            if (previous) {
                previous->next = click;
            } else {
                client->clicks = click;
            }
        
        }
        
        memcpy (click->data, data, sizeof (click->data));
        
        click->size = (uint32_t) size;
        click->event = event;
        
        if (size) {
            memcpy (click->sequence, sequence, size);
        }
    
    }
    
    click_regions_dirty = 1;
    return update_click_regions (fd);

}

static int show_windows (int fd, const display_info_t *info) {

    struct zaslon_client *client;
    struct zaslon_window *window;
    
    if (!windows_dirty) {
        return update_click_regions (fd);
    }
    
    if (invalid_valid && redraw_region (fd, info, &invalid_region)) {
        return 1;
    }
    
    for (client = clients; client; client = client->next) {
    
        for (window = client->windows; window; window = window->next) {
        
            if (window->dirty_valid && redraw_region (fd, info, &window->dirty)) {
                return 1;
            }
        
        }
    
    }
    
    if (update_click_regions (fd) || ioctl (fd, DISPLAY_PRESENT, (void *) 0) != 0) {
        return 1;
    }
    
    invalid_valid = 0;
    
    for (client = clients; client; client = client->next) {
    
        for (window = client->windows; window; window = window->next) {
            window->dirty_valid = 0;
        }
    
    }
    
    windows_dirty = 0;
    return 0;

}

static int set_resolution (int fd, display_info_t *info, uint32_t width, uint32_t height) {

    struct zaslon_client *client, *layouts = 0, *layout;
    struct zaslon_window *window;
    struct zaslon_click *click;
    struct zaslon_region region;
    
    display_resolution_t resolution;
    size_t count = 0, i, j;
    
    uint32_t percent;
    int ret = 1;
    
    if (info->type != CONSOLE_TYPE_FRAMEBUFFER || width < 32 || height < 32 || width > 0xFFFFU || height > 0xFFFFU) {
        return 1;
    }
    
    if (width == info->width && height == info->height) {
        return 0;
    }
    
    if (input_grab) {
        return 1;
    }
    
    for (client = clients; client; client = client->next) {
        count++;
    }
    
    if (count > SIZE_MAX / sizeof (*layouts) || (count && !(layouts = malloc (count * sizeof (*layouts))))) {
        return 1;
    }
    
    for (client = clients, i = 0; client; client = client->next, i++) {
    
        layout = &layouts[i];
        *layout = *client;
        
        if (client->bounds_parent_pid) {
        
            for (j = 0; j < i && layouts[j].pid != client->bounds_parent_pid; j++) { }
            
            if (j == i || resolve_region (&layouts[j], client->bounds_data, &layout->bounds)) {
                goto done;
            }
        
        } else {
        
            layout->bounds.left = 0;
            layout->bounds.top = 0;
            layout->bounds.right = width;
            layout->bounds.bottom = height;
        
        }
        
        update_client_geometry (layout);
        
        if (resolve_region (layout, layout->child_data, &layout->child_bounds)) {
            goto done;
        }
        
        for (window = client->windows; window; window = window->next) {
        
            if (draw_window (fd, info, layout, window->data, 0, 0)) {
                goto done;
            }
        
        }
        
        for (click = client->clicks; click; click = click->next) {
        
            if (resolve_region (layout, click->data, &region)) {
                goto done;
            }
        
        }
    
    }
    
    resolution.width = width;
    resolution.height = height;
    
    if (ioctl (fd, DISPLAY_SET_RESOLUTION, &resolution)) {
        goto done;
    }
    
    info->width = width;
    info->height = height;
    
    for (percent = 0; percent <= 100; percent++) {
    
        screen_x[percent] = (uint32_t) ((uint64_t) width * percent / 100);
        screen_y[percent] = (uint32_t) ((uint64_t) height * percent / 100);
    
    }
    
    for (client = clients, i = 0; client; client = client->next, i++) {
    
        layout = &layouts[i];
        
        client->bounds = layout->bounds;
        client->child_bounds = layout->child_bounds;
        
        memcpy (client->x, layout->x, sizeof (client->x));
        memcpy (client->y, layout->y, sizeof (client->y));
        
        client->resize_pending = client->resize_events;
        
        for (click = client->clicks; click; click = click->next) {
            resolve_region (client, click->data, &click->region);
        }
        
        for (window = client->windows; window; window = window->next) {
            window->dirty_valid = 0;
        }
    
    }
    
    invalid_region.left = invalid_region.top = 0;
    invalid_region.right = width;
    invalid_region.bottom = height;
    
    invalid_valid = 1;
    windows_dirty = 1;
    
    click_regions_dirty = 1;
    ret = show_windows (fd, info);
    
done:
    
    free (layouts);
    return ret;

}

static int clear_client (int fd, const display_info_t *info, struct zaslon_client *client) {

    invalidate_client (client);
    
    discard_windows (client);
    return show_windows (fd, info);

}

static int shutdown_client (int *fd, const display_info_t *info, struct zaslon_client *client) {

    struct zaslon_client *previous, *target;
    struct zaslon_click *click;
    
    int ret;
    
    if (clients == client) {
        clients = client->next;
    } else {
    
        for (previous = clients; previous->next != client; previous = previous->next) { }
        previous->next = client->next;
    
    }
    
    if (input_grab == client) {
        input_grab = 0;
    }
    
    invalidate_client (client);
    discard_windows (client);
    
    for (target = clients; target; target = target->next) {
    
        if (target->menu_caller == client->pid) {
        
            target->menu_caller = 0;
            target->menu_state = MENU_IDLE;
        
        }
    
    }
    
    while ((click = client->clicks)) {
    
        client->clicks = click->next;
        free (click);
    
    }
    
    free (client->app_menu);
    free (client);
    
    if (clients) {
    
        if (update_input_focus (*fd, input_grab ? input_grab : last_client ())) {
            return 1;
        }
        
        return show_windows (*fd, info);
    
    }
    
    windows_dirty = 0;
    invalid_valid = 0;
    
    click_regions_installed = 0;
    click_regions_dirty = 0;
    
    ret = close (*fd);
    
    *fd = -1;
    return ret != 0;

}

static struct zaslon_window *find_window (struct zaslon_client *client, const uintptr_t *data) {

    struct zaslon_window *window;
    
    for (window = client->windows; window; window = window->next) {
    
        if (window->data[0] != ZASLON_CREATE_BORDER && window->data[1] == data[1] && window->data[2] == data[2] && window->data[3] == data[3] && window->data[4] == data[4]) {
            return window;
        }
    
    }
    
    return 0;

}

static int clear_window (struct zaslon_client *client, const uintptr_t *data) {

    struct zaslon_window *window;
    struct zaslon_bitmap *bitmap;
    
    if (!(window = find_window (client, data))) {
        return 1;
    }
    
    if (!window->bitmaps) {
        return 0;
    }
    
    while ((bitmap = window->bitmaps)) {
    
        window->bitmaps = bitmap->next;
        free (bitmap);
    
    }
    
    invalidate_window (client, window);
    return 0;

}

static int clear_region (struct zaslon_client *client, const uintptr_t *data) {

    struct zaslon_window *window, *next, *previous = 0;
    struct zaslon_client removed = { 0 };
    struct zaslon_region region;
    
    uint32_t window_x, window_y, window_width, window_height;
    uint32_t x, y, width, height;
    
    if (window_geometry (client, data, &x, &y, &width, &height)) {
        return 1;
    }
    
    for (window = client->windows; window; window = next) {
    
        next = window->next;
        
        if (window_geometry (client, window->data, &window_x, &window_y, &window_width, &window_height) ||
            window_x < x || window_y < y || window_x + window_width > x + width || window_y + window_height > y + height) {
        
            previous = window;
            continue;
        
        }
        
        window_region (client, window->data, &region);
        
        add_region (&invalid_region, &invalid_valid, &region);
        windows_dirty = 1;
        
        if (previous) {
            previous->next = next;
        } else {
            client->windows = next;
        }
        
        window->next = removed.windows;
        removed.windows = window;
    
    }
    
    discard_windows (&removed);
    return 0;

}

static int set_window_colours (struct zaslon_client *client, const uintptr_t *data) {

    struct zaslon_window *window;
    struct zaslon_bitmap *bitmap;
    
    uint32_t foreground, background;
    
    if (!(window = find_window (client, data))) {
        return 1;
    }
    
    background = (uint32_t) window->data[5];
    foreground = (uint32_t) window->data[6];
    
    if (background == (uint32_t) data[5] && foreground == (uint32_t) data[6]) {
        return 0;
    }
    
    for (bitmap = window->bitmaps; bitmap; bitmap = bitmap->next) {
    
        if (bitmap->foreground == foreground) {
            bitmap->foreground = (uint32_t) data[6];
        }
        
        if (bitmap->background == background) {
            bitmap->background = (uint32_t) data[5];
        }
    
    }
    
    window->data[5] = data[5];
    window->data[6] = data[6];
    
    invalidate_window (client, window);
    return 0;

}

static int get_window_size (const display_info_t *info, struct zaslon_client *client, const uintptr_t *data, uintptr_t *result) {

    uint32_t x, y, width, height;
    
    if (window_geometry (client, data, &x, &y, &width, &height)) {
        return 1;
    }
    
    result[1] = width;
    result[2] = height;
    result[3] = info->type;
    
    return 0;

}

static int draw_window_bitmap (struct zaslon_client *client, const uintptr_t *data, const uint8_t *buffer, size_t size, uint32_t format) {

    struct zaslon_bitmap *bitmap, *previous, *temp;
    struct zaslon_region region;
    struct zaslon_window *window;
    
    uint32_t x, y, width, height, bitmap_width, bitmap_height;
    uint32_t values[4];
    
    size_t bytes, capacity;
    int changed;
    
    if (!(window = find_window (client, data)) || size < sizeof (values)) {
        return 1;
    }
    
    memcpy (values, buffer, sizeof (values));
    
    bitmap_width = values[0];
    bitmap_height = values[1];
    
    if (!bitmap_width || !bitmap_height || (size_t) bitmap_width > SIZE_MAX / bitmap_height) {
        return 1;
    }
    
    capacity = (size_t) bitmap_width * bitmap_height;
    bytes = capacity;
    
    if (format == ZASLON_DRAW_BITMAP) {
        bytes = bytes / 8 + ((bytes & 7) != 0);
    } else if (format == ZASLON_DRAW_IMAGE) {
    
        if (capacity > SIZE_MAX / 4) {
            return 1;
        }
        
        capacity *= 4;
        bytes = capacity;
    
    }
    
    if (bytes != size - sizeof (values)) {
       return 1;
    }
    
    if (window_geometry (client, data, &x, &y, &width, &height)) {
        return 1;
    }
    
    if (data[5] >= width || data[6] >= height || bitmap_width > width - data[5] || bitmap_height > height - data[6]) {
        return 1;
    }
    
    previous = 0;
    
    for (bitmap = window->bitmaps; bitmap; bitmap = bitmap->next) {
    
        if (bitmap->x == data[5] && bitmap->y == data[6] && bitmap->width == bitmap_width && bitmap->height == bitmap_height) {
            break;
        }
        
        previous = bitmap;
    
    }
    
    changed = 1;
    
    if (bitmap && capacity > bitmap->capacity) {
    
        if (capacity > SIZE_MAX - sizeof (*bitmap) || !(temp = realloc (bitmap, sizeof (*bitmap) + capacity))) {
            return 1;
        }
        
        bitmap = temp;
        
        bitmap->pixels = (uint8_t *) (bitmap + 1);
        bitmap->capacity = capacity;
        
        if (previous) {
            previous->next = bitmap;
        } else {
            window->bitmaps = bitmap;
        }
    
    } else if (bitmap) {
        changed = bitmap->format != format || bitmap->foreground != values[2] || bitmap->background != values[3] || memcmp (bitmap->pixels, buffer + sizeof (values), bytes) != 0;
    }
    
    if (!bitmap) {
    
        if (capacity > SIZE_MAX - sizeof (*bitmap) || !(bitmap = malloc (sizeof (*bitmap) + capacity))) {
            return 1;
        }
        
        bitmap->pixels = (uint8_t *) (bitmap + 1);
        bitmap->capacity = capacity;
        
        bitmap->x = (uint32_t) data[5];
        bitmap->y = (uint32_t) data[6];
        
        bitmap->width = bitmap_width;
        bitmap->height = bitmap_height;
        
        bitmap->next = 0;
        
        bitmap->foreground = values[2];
        bitmap->background = values[3];
        
        if (previous) {
            previous->next = bitmap;
        } else {
            window->bitmaps = bitmap;
        }
    
    }
    
    if (!changed) {
        return 0;
    }
    
    bitmap->foreground = values[2];
    bitmap->background = values[3];
    
    bitmap->format = format;
    memcpy (bitmap->pixels, buffer + sizeof (values), bytes);
    
    if (bitmap->next) {
    
        if (previous) {
            previous->next = bitmap->next;
        } else {
            window->bitmaps = bitmap->next;
        }
        
        bitmap->next = 0;
        
        for (previous = window->bitmaps; previous->next; previous = previous->next) {}
        previous->next = bitmap;
    
    }
    
    region.left = x + bitmap->x;
    region.top = y + bitmap->y;
    
    region.right = region.left + bitmap->width;
    region.bottom = region.top + bitmap->height;
    
    add_region (&window->dirty, &window->dirty_valid, &region);
    windows_dirty = 1;
    
    return 0;

}

static int apply_batch (int fd, const display_info_t *info, struct zaslon_client *client, const uint8_t *buffer, size_t size, int present) {

    struct zaslon_batch_item item;
    
    uintptr_t data[7];
    size_t offset, i;
    
    int ret;
    
    for (offset = 0; offset < size;) {
    
        if (size - offset < sizeof (item)) {
            return 1;
        }
        
        memcpy (&item, buffer + offset, sizeof (item));
        offset += sizeof (item);
        
        if (item.size > size - offset) {
            return 1;
        }
        
        if (item.data[0] != ZASLON_CREATE_WINDOW && item.data[0] != ZASLON_CREATE_FIXED_WINDOW && item.data[0] != ZASLON_CREATE_BORDER &&
            item.data[0] != ZASLON_DRAW_BITMAP && item.data[0] != ZASLON_DRAW_COVERAGE && item.data[0] != ZASLON_DRAW_IMAGE &&
            item.data[0] != ZASLON_SET_WINDOW_COLOURS && item.data[0] != ZASLON_CLEAR_WINDOW && item.data[0] != ZASLON_CLEAR_REGION) {
            return 1;
        }
        
        if ((item.data[0] == ZASLON_CREATE_WINDOW || item.data[0] == ZASLON_CREATE_FIXED_WINDOW ||
            item.data[0] == ZASLON_CREATE_BORDER || item.data[0] == ZASLON_SET_WINDOW_COLOURS ||
            item.data[0] == ZASLON_CLEAR_WINDOW || item.data[0] == ZASLON_CLEAR_REGION) && item.size) {
            return 1;
        }
        
        offset += item.size;
    
    }
    
    if (client->resize_pending) {
        return 0;
    }
    
    for (offset = 0; offset < size;) {
    
        memcpy (&item, buffer + offset, sizeof (item));
        offset += sizeof (item);
        
        for (i = 0; i < 7; i++) {
            data[i] = item.data[i];
        }
        
        if (data[0] == ZASLON_CREATE_WINDOW || data[0] == ZASLON_CREATE_FIXED_WINDOW || data[0] == ZASLON_CREATE_BORDER) {
            ret = create_window (fd, info, client, data);
        } else if (data[0] == ZASLON_SET_WINDOW_COLOURS) {
            ret = set_window_colours (client, data);
        } else if (data[0] == ZASLON_CLEAR_WINDOW) {
            ret = clear_window (client, data);
        } else if (data[0] == ZASLON_CLEAR_REGION) {
            ret = clear_region (client, data);
        } else {
            ret = draw_window_bitmap (client, data, buffer + offset, item.size, (uint32_t) data[0]);
        }
        
        if (ret) {
            return ret;
        }
        
        offset += item.size;
    
    }
    
    return present ? show_windows (fd, info) : 0;

}

int main (int argc, char **argv) {

    ipc_message_t message;
    
    uint8_t *buffer;
    display_info_t info;
    
    int ret = 1;
    int fd = -1;
    
    (void) argc;
    (void) argv;
    
    memset (&message, 0, sizeof (message));
    
    if (!(ret = initialize (&fd, &info))) {
    
        message.type = IPC_MESSAGE_ZASLON_UNAVAILABLE;
        ipc_send (IPC_MESSAGE_ANY, &message);
        
        return 1;
    
    }
    
    if (!(buffer = malloc (ZASLON_BATCH_MAX))) {
    
        message.type = IPC_MESSAGE_ZASLON_UNAVAILABLE;
        
        ipc_send (IPC_MESSAGE_ANY, &message);
        close (fd);
        
        return 1;
    
    }
    
    message.type = IPC_MESSAGE_ZASLON_READY;
    ipc_send (IPC_MESSAGE_ANY, &message);
    
    for (;;) {
    
        struct zaslon_client *client;
        display_resolution_t resolution;
        
        uintptr_t data[7];
        size_t reply_count = 1;
        
        void *reply_buffer = 0;
        size_t reply_size = 0;
        
        memset (&message, 0, sizeof (message));
        message.type = IPC_MESSAGE_ZASLON;
        
        message.data = data;
        message.data_capacity = 7;
        
        message.buffer = buffer;
        message.buffer_size = ZASLON_BATCH_MAX;
        
        if (ipc_receive_type (IPC_MESSAGE_ZASLON, &message) != 0) {
            continue;
        }
        
        if (message.type != IPC_MESSAGE_ZASLON) {
            continue;
        }
        
        client = find_client (message.source);
        
        if (!client && message.data_count && data[0] != ZASLON_SET_RESOLUTION && !initialize_client (&fd, &info, message.source)) {
            client = find_client (message.source);
        }
        
        ret = 1;
        
        if (fd >= 0 && message.data_count == 3 && data[0] == ZASLON_SET_RESOLUTION && !message.size && data[1] <= UINT32_MAX && data[2] <= UINT32_MAX) {
            ret = set_resolution (fd, &info, (uint32_t) data[1], (uint32_t) data[2]);
        } else if (fd >= 0 && client && message.data_count == 5 && data[0] == ZASLON_POLL_RESIZE && !message.size) {
        
            if (!input_grab && !ioctl (fd, DISPLAY_GET_RESIZE_REQUEST, &resolution)) {
                set_resolution (fd, &info, resolution.width, resolution.height);
            }
            
            data[1] = client->x[100];
            data[2] = client->y[100];
            data[3] = info.type;
            data[4] = client->resize_pending;
            
            client->resize_events = 1;
            client->resize_pending = 0;
            
            ret = 0;
            reply_count = 5;
        
        } else if (fd >= 0 && client && message.data_count == 7 && (data[0] == ZASLON_CREATE_WINDOW || data[0] == ZASLON_CREATE_BORDER || data[0] == ZASLON_CREATE_FIXED_WINDOW) && message.size && message.size <= ZASLON_TEXT_MAX && !buffer[message.size - 1]) {
            ret = create_window (fd, &info, client, data);
        } else if (fd >= 0 && client && message.data_count == 7 && (data[0] == ZASLON_DRAW_BITMAP || data[0] == ZASLON_DRAW_COVERAGE || data[0] == ZASLON_DRAW_IMAGE) && message.size && message.size <= ZASLON_TEXT_MAX) {
            ret = draw_window_bitmap (client, data, buffer, message.size, (uint32_t) data[0]);
        } else if (fd >= 0 && client && message.data_count == 7 && data[0] == ZASLON_SET_WINDOW_COLOURS && !message.size) {
            ret = set_window_colours (client, data);
        } else if (fd >= 0 && client && message.data_count == 7 && data[0] == ZASLON_CLEAR_WINDOW && !message.size) {
            ret = clear_window (client, data);
        } else if (fd >= 0 && client && message.data_count == 7 && data[0] == ZASLON_CLEAR_REGION && !message.size) {
            ret = clear_region (client, data);
        } else if (fd >= 0 && client && message.data_count == 2 && data[0] == ZASLON_BATCH && data[1] <= 1 && message.size <= ZASLON_BATCH_MAX) {
            ret = apply_batch (fd, &info, client, buffer, message.size, (int) data[1]);
        } else if (fd >= 0 && client && message.data_count == 4 && data[0] == ZASLON_GET_DISPLAY_INFO) {
        
            data[1] = client->x[100];
            data[2] = client->y[100];
            
            data[3] = info.type;
            ret = 0;
            
            reply_count = 4;
        
        } else if (fd >= 0 && client && message.data_count == 5 && data[0] == ZASLON_SET_CHILD_BOUNDS && !message.size) {
            ret = set_child_bounds (client, data);
        } else if (fd >= 0 && client && message.data_count == 3 && data[0] == ZASLON_GET_PIXEL_ASPECT) {
        
            ret = get_pixel_aspect (data);
            reply_count = 3;
        
        } else if (fd >= 0 && client && message.data_count == 5 && data[0] == ZASLON_GET_WINDOW_SIZE) {
        
            ret = get_window_size (&info, client, data, data);
            reply_count = 4;
        
        } else if (fd >= 0 && client && message.data_count == 6 && data[0] == ZASLON_REGISTER_CLICK) {
            ret = register_click (fd, client, data, buffer, message.size, 0);
        } else if (fd >= 0 && client && message.data_count == 7 && data[0] == ZASLON_REGISTER_CLICK && !message.size && data[6] <= UINT32_MAX) {
            ret = register_click (fd, client, data, 0, 0, (uint32_t) data[6]);
        } else if (fd >= 0 && client && message.data_count == 2 && data[0] == ZASLON_GRAB_INPUT && data[1] <= 1 && !message.size) {
        
            ret = set_input_grab (fd, client, (int) data[1]);
            
            if (!ret) {
                ret = show_windows (fd, &info);
            }
        
        } else if (fd >= 0 && client && message.data_count == 2 && data[0] == ZASLON_CHILD_EXITED && !message.size && data[1] <= UINT32_MAX) {
        
            struct zaslon_client *child = find_client ((uint32_t) data[1]);
            
            if (!child) {
                ret = 0;
            } else if (child->parent_pid == client->pid && child != client) {
                ret = shutdown_client (&fd, &info, child);
            }
        
        } else if (fd >= 0 && client && message.data_count == 2 && data[0] == ZASLON_REGISTER_APP_MENU && message.size <= ZASLON_BATCH_MAX) {
            ret = register_app_menu (client, buffer, message.size, data[1]);
        } else if (fd >= 0 && client && message.data_count == 3 && data[0] == ZASLON_GET_APP_MENU && !message.size && data[1] && data[1] <= UINT32_MAX && data[2] <= ZASLON_BATCH_MAX) {
        
            struct zaslon_client *target = find_client ((uint32_t) data[1]);
            
            if (!data[2]) {
            
                if (target && target->parent_pid == client->pid) {
                    target = find_app_menu_client (target);
                }
                
                data[1] = target ? target->app_menu_size : 0;
                data[2] = target ? target->pid : 0;
                
                ret = 0;
                reply_count = 3;
            
            } else {
            
                data[1] = 0;
                
                if (target) {
            
                    data[1] = target->app_menu_size;
                    
                    if (data[2] >= data[1]) {
                    
                        reply_buffer = target->app_menu;
                        reply_size = target->app_menu_size;
                    
                    }
                
                }
                
                ret = 0;
                reply_count = 2;
            
            }
        
        } else if (fd >= 0 && client && message.data_count == 3 && data[0] == ZASLON_CALL_APP_MENU && !message.size && data[1] && data[1] <= UINT32_MAX) {
        
            struct zaslon_client *target = find_client ((uint32_t) data[1]);
            
            if (!target) {
                ret = 0;
            } else if (target != client && (target->parent_pid == client->pid || is_descendant (target->pid, client->pid)) && data[2] < target->app_menu_count && target->menu_state == MENU_IDLE) {
            
                target->menu_caller = client->pid;
                target->menu_index = data[2];
                target->menu_state = MENU_QUEUED;
                
                ret = 0;
            
            }
        
        } else if (fd >= 0 && client && message.data_count == 2 && data[0] == ZASLON_POLL_APP_MENU && !message.size) {
        
            data[1] = 0;
            
            if (client->menu_state == MENU_QUEUED) {
            
                data[1] = client->menu_index + 1;
                client->menu_state = MENU_RUNNING;
            
            }
            
            ret = 0;
            reply_count = 2;
        
        } else if (fd >= 0 && client && message.data_count == 3 && data[0] == ZASLON_COMPLETE_APP_MENU && !message.size && data[1] <= 1 && data[2] <= UINT32_MAX) {
        
            if (client->menu_state == MENU_RUNNING) {
            
                client->menu_result = (int32_t) data[2];
                client->menu_state = data[1] ? MENU_COMPLETE : MENU_NO_RESULT;
                
                ret = 0;
            
            }
        
        } else if (fd >= 0 && client && message.data_count == 3 && data[0] == ZASLON_GET_APP_MENU_RESULT && !message.size && data[1] && data[1] <= UINT32_MAX) {
        
            struct zaslon_client *target = find_client ((uint32_t) data[1]);
            uint32_t result;
            
            data[1] = 0;
            data[2] = 0;
            
            if (!target) {
            
                data[1] = 2;
                ret = 0;
            
            } else if (target->menu_caller == client->pid) {
            
                if (target->menu_state == MENU_COMPLETE) {
                
                    result = (uint32_t) target->menu_result;
                    
                    data[1] = 1;
                    data[2] = result;
                
                } else if (target->menu_state == MENU_NO_RESULT || !menu_process_alive (target->pid)) {
                    data[1] = 2;
                }
                
                if (data[1]) {
                
                    target->menu_caller = 0;
                    target->menu_state = MENU_IDLE;
                
                }
                
                ret = 0;
            
            }
            
            reply_count = 3;
        
        } else if (fd >= 0 && client && message.data_count == 1 && data[0] == ZASLON_PRESENT) {
            ret = show_windows (fd, &info);
        } else if (fd >= 0 && client && message.data_count == 1 && data[0] == ZASLON_CLEAR) {
            ret = clear_client (fd, &info, client);
        } else if (fd >= 0 && client && message.data_count == 1 && data[0] == ZASLON_SHUTDOWN) {
            ret = shutdown_client (&fd, &info, client);
        }
        
        message.data_count = reply_count;
        data[0] = ret;
        
        message.buffer = reply_buffer;
        message.size = reply_size;
        
        if (ipc_send_type (&message) || fd < 0) { break; }
    
    }
    
    free (buffer);
    return 0;

}
