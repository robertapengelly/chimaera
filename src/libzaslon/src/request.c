/******************************************************************************
 * @file            request.c
 *****************************************************************************/
#include    <sys/select.h>

#include    <dirent.h>
#include    <errno.h>
#include    <stddef.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    <zaslon_geometry.h>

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

static uint32_t zaslon_display_x[101], zaslon_display_y[101];
static uint32_t zaslon_display_type = 0;

static size_t zaslon_pending_size = 0, zaslon_pending_capacity = 0;

static uint8_t *zaslon_pending = 0;
static uint32_t zaslon_pid = 0;

static struct menu_entry *zaslon_app_menu = 0;
static size_t zaslon_app_menu_count = 0;

static uint32_t find_zaslon (void) {

    struct dirent *de;
    DIR *dir;
    
    FILE *fp;
    size_t length;
    
    char path[64], name[256], *end;
    unsigned long pid;
    
    if (!(dir = opendir ("/proc"))) {
        return 0;
    }
    
    while ((de = readdir (dir))) {
    
        pid = strtoul (de->d_name, &end, 10);
        
        if (*end || !pid || pid == IPC_MESSAGE_ANY || pid > UINT32_MAX) {
            continue;
        }
        
        sprintf (path, "/proc/%lu/status", pid);
        
        if (!(fp = fopen (path, "r"))) {
            continue;
        }
        
        length = fread (name, 1, sizeof (name) - 1, fp);
        name[length] = '\0';
        
        if (strncmp (name, "Name:\tzaslon.mod\n", sizeof ("Name:\tzaslon.mod\n") - 1) == 0) {
        
            fclose (fp);
            
            closedir (dir);
            return (uint32_t) pid;
        
        }
        
        fclose (fp);
    
    }
    
    closedir (dir);
    return 0;

}

static int ipc_sendrec_type (ipc_message_t *message) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x1005), "D" (message) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x1005), "b" (message) : "memory");
#endif
    
    return ret;

}

static int zaslon_send_request (uintptr_t *data, size_t count, const void *buffer, size_t size, size_t reply_count) {

    ipc_message_t message = { 0 };
    int ret;
    
    message.type = IPC_MESSAGE_ZASLON;
    message.data = data;
    
    message.data_capacity = count;
    message.data_count = count;
    
    message.buffer = (void *) buffer;
    message.buffer_size = size;
    message.size = size;
    
    if (!zaslon_pid && !(zaslon_pid = find_zaslon ())) {
        return -1;
    }
    
    if ((ret = ipc_sendrec_type (&message))) {
    
        zaslon_display_x[100] = 0;
        zaslon_pid = 0;
        
        return ret;
    
    }
    
    if (message.data_count == 1 && data[0]) {
        return (int) data[0];
    }
    
    return message.data_count == reply_count ? (int) data[0] : -1;

}

int zaslon_register_app_menu (const struct menu_entry *menu, size_t count) {

    uintptr_t data[2] = { ZASLON_REGISTER_APP_MENU, count };
    struct menu_entry *entries = 0;
    
    uint8_t *buffer, *p;
    uint32_t length;
    
    size_t size = 0, i, name_length;
    int ret;
    
    if (!count) {
    
        if ((ret = zaslon_send_request (data, 2, 0, 0, 1))) {
            return ret;
        }
        
        free (zaslon_app_menu);
        
        zaslon_app_menu = 0;
        zaslon_app_menu_count = 0;
        
        return 0;
    
    }
    
    if (!menu || count > ZASLON_BATCH_MAX / (sizeof (length) + 1)) {
        return -1;
    }
    
    for (i = 0; i < count; i++) {
    
        if (!menu[i].name || ZASLON_BATCH_MAX - size <= sizeof (length)) {
            return -1;
        }
        
        name_length = strlen (menu[i].name);
        
        if (name_length >= ZASLON_BATCH_MAX - size - sizeof (length)) {
            return -1;
        }
        
        size += sizeof (length) + name_length + 1;
    
    }
    
    if (!(buffer = malloc (size))) {
        return -1;
    }
    
    if (!(entries = malloc (count * sizeof (*entries)))) {
    
        free (buffer);
        return -1;
    
    }
    
    memcpy (entries, menu, count * sizeof (*entries));
    p = buffer;
    
    for (i = 0; i < count; i++) {
    
        length = (uint32_t) (strlen (menu[i].name) + 1);
        
        memcpy (p, &length, sizeof (length));
        memcpy (p + sizeof (length), menu[i].name, length);
        
        p += sizeof (length) + length;
    
    }
    
    ret = zaslon_send_request (data, 2, buffer, size, 1);
    free (buffer);
    
    if (ret) {
    
        free (entries);
        return ret;
    
    }
    
    free (zaslon_app_menu);
    
    zaslon_app_menu = entries;
    zaslon_app_menu_count = count;
    
    return 0;

}

int zaslon_get_app_menu (uint32_t pid, struct menu_entry **menu, size_t *count) {

    struct menu_entry *entries;
    ipc_message_t message = { 0 };
    
    uintptr_t data[3] = { ZASLON_GET_APP_MENU, pid, ZASLON_BATCH_MAX };
    uint8_t *buffer, *p;
    
    char *name;
    
    uint32_t length;
    size_t remaining, names_size = 0, entries_count = 0, i;
    
    int ret;
    
    if (!menu || !count) {
        return -1;
    }
    
    *menu = 0;
    *count = 0;
    
    if (!pid || (!zaslon_pid && !(zaslon_pid = find_zaslon ()))) {
        return -1;
    }
    
    if (!(buffer = malloc (ZASLON_BATCH_MAX))) {
        return -1;
    }
    
    message.type = IPC_MESSAGE_ZASLON;
    message.data = data;
    
    message.data_capacity = 3;
    message.data_count = 3;
    
    message.buffer = buffer;
    message.buffer_size = ZASLON_BATCH_MAX;
    
    if ((ret = ipc_sendrec_type (&message))) {
    
        zaslon_display_x[100] = 0;
        zaslon_pid = 0;
        
        free (buffer);
        return ret;
    
    }
    
    if (message.data_count == 1 && data[0]) {
    
        free (buffer);
        return (int) data[0];
    
    }
    
    if (message.data_count != 2 || data[0] || data[1] > ZASLON_BATCH_MAX || message.size != data[1]) {
    
        free (buffer);
        return -1;
    
    }
    
    if (!message.size) {
    
        free (buffer);
        return 0;
    
    }
    
    p = buffer;
    remaining = message.size;
    
    while (remaining) {
    
        if (remaining < sizeof (length)) {
        
            free (buffer);
            return -1;
        
        }
        
        memcpy (&length, p, sizeof (length));
        
        p += sizeof (length);
        remaining -= sizeof (length);
        
        if (!length || length > remaining || p[length - 1]) {
        
            free (buffer);
            return -1;
        
        }
        
        names_size += length;
        entries_count++;
        
        p += length;
        remaining -= length;
    
    }
    
    if (!(entries = malloc (entries_count * sizeof (*entries) + names_size))) {
    
        free (buffer);
        return -1;
    
    }
    
    name = (char *) (entries + entries_count);
    p = buffer;
    
    for (i = 0; i < entries_count; i++) {
    
        memcpy (&length, p, sizeof (length));
        p += sizeof (length);
        
        entries[i].name = name;
        entries[i].handler = 0;
        
        memcpy (name, p, length);
        
        name += length;
        p += length;
    
    }
    
    free (buffer);
    
    *menu = entries;
    *count = entries_count;
    
    return 0;

}

int zaslon_call_app_menu (uint32_t pid, size_t index, int *result) {

    uintptr_t data[3] = { ZASLON_CALL_APP_MENU, pid, index };
    
    struct timeval timeout;
    int ret;
    
    if (!pid || index > UINT32_MAX) {
        return -1;
    }
    
    if ((ret = zaslon_send_request (data, 3, 0, 0, 1))) {
        return ret < 0 ? ret : -1;
    }
    
    for (;;) {
    
        data[0] = ZASLON_GET_APP_MENU_RESULT;
        data[1] = pid;
        data[2] = 0;
        
        if ((ret = zaslon_send_request (data, 3, 0, 0, 3))) {
            return ret < 0 ? ret : -1;
        }
        
        if (data[1] == 1) {
        
            if (result) {
                *result = (int32_t) data[2];
            }
            
            return 0;
        
        }
        
        if (data[1] == 2) {
            return ZASLON_MENU_NO_RESULT;
        }
        
        if (data[1]) {
            return -1;
        }
        
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        
        if (select (0, 0, 0, 0, &timeout) < 0 && errno != EINTR) {
            return -1;
        }
    
    }

}

int zaslon_dispatch_app_menu (void) {

    uintptr_t data[3] = { ZASLON_POLL_APP_MENU, 0, 0 };
    
    int (*handler) (void);
    size_t index;
    
    uint32_t result;
    int ret;
    
    if (!zaslon_app_menu_count) {
        return 0;
    }
    
    if ((ret = zaslon_send_request (data, 2, 0, 0, 2))) {
        return ret;
    }
    
    if (!data[1]) {
        return 0;
    }
    
    index = data[1] - 1;
    
    if (index >= zaslon_app_menu_count) {
        return -1;
    }
    
    handler = zaslon_app_menu[index].handler;
    ret = handler ? handler () : 0;
    result = (uint32_t) ret;
    
    data[0] = ZASLON_COMPLETE_APP_MENU;
    data[1] = handler != 0;
    data[2] = result;
    
    return zaslon_send_request (data, 3, 0, 0, 1);

}

static int zaslon_queue_request (const uintptr_t *data, const void *buffer, size_t size) {

    struct zaslon_batch_item item;
    
    uint8_t *replacement;
    size_t total, capacity, i;
    
    if (size > UINT32_MAX || size > ZASLON_BATCH_MAX - sizeof (item) || zaslon_pending_size > SIZE_MAX - sizeof (item) - size) {
        return -1;
    }
    
    for (i = 0; i < 7; i++) {
    
        if (data[i] > UINT32_MAX) {
            return -1;
        }
        
        item.data[i] = (uint32_t) data[i];
    
    }
    
    item.size = (uint32_t) size;
    total = zaslon_pending_size + sizeof (item) + size;
    
    if (total > zaslon_pending_capacity) {
    
        capacity = zaslon_pending_capacity ? zaslon_pending_capacity : sizeof (item) + size;
        
        while (capacity < total) {
        
            if (capacity > SIZE_MAX / 2) {
            
                capacity = total;
                break;
            
            }
            
            capacity *= 2;
        
        }
        
        if (!(replacement = realloc (zaslon_pending, capacity))) {
            return -1;
        }
        
        zaslon_pending = replacement;
        zaslon_pending_capacity = capacity;
    
    }
    
    memcpy (zaslon_pending + zaslon_pending_size, &item, sizeof (item));
    
    if (size) {
        memcpy (zaslon_pending + zaslon_pending_size + sizeof (item), buffer, size);
    }
    
    zaslon_pending_size = total;
    return 0;

}

static int zaslon_window_pending (const uintptr_t *data) {

    struct zaslon_batch_item item;
    size_t offset;
    
    for (offset = 0; offset < zaslon_pending_size;) {
    
        memcpy (&item, zaslon_pending + offset, sizeof (item));
        offset += sizeof (item) + item.size;
        
        if (item.data[0] != ZASLON_CREATE_BORDER && (item.data[0] == ZASLON_CREATE_WINDOW || item.data[0] == ZASLON_CREATE_FIXED_WINDOW) &&
            item.data[1] == data[1] && item.data[2] == data[2] && item.data[3] == data[3] && item.data[4] == data[4]) {
            return 1;
        }
    
    }
    
    return 0;

}

static int zaslon_flush_requests (void) {

    struct zaslon_batch_item item;
    
    uintptr_t data[2];
    size_t used, length, offset = 0;
    
    int ret;
    
    while (offset < zaslon_pending_size) {
    
        used = 0;
        
        while (used < zaslon_pending_size - offset) {
        
            if (zaslon_pending_size - offset - used < sizeof (item)) {
                return -1;
            }
            
            memcpy (&item, zaslon_pending + offset + used, sizeof (item));
            length = sizeof (item) + item.size;
            
            if (length > zaslon_pending_size - offset - used || length > ZASLON_BATCH_MAX) {
                return -1;
            }
            
            if (length > ZASLON_BATCH_MAX - used) {
                break;
            }
            
            used += length;
        
        }
        
        data[0] = ZASLON_BATCH;
        data[1] = offset + used == zaslon_pending_size;
        
        if ((ret = zaslon_send_request (data, 2, zaslon_pending + offset, used, 1))) {
        
            if (offset) {
            
                zaslon_pending_size -= offset;
                memmove (zaslon_pending, zaslon_pending + offset, zaslon_pending_size);
            
            }
            
            return ret;
        
        }
        
        offset += used;
    
    }
    
    zaslon_pending_size = 0;
    return 0;

}

static int zaslon_update_display_info (const uintptr_t *info) {

    uint32_t percent;
    
    if (!info[1] || !info[2] || info[1] > UINT32_MAX || info[2] > UINT32_MAX) {
        return -1;
    }
    
    if (zaslon_display_x[100] == info[1] && zaslon_display_y[100] == info[2] && zaslon_display_type == info[3]) {
        return 0;
    }
    
    for (percent = 0; percent <= 100; percent++) {
    
        zaslon_display_x[percent] = (uint32_t) ((uint64_t) info[1] * percent / 100);
        zaslon_display_y[percent] = (uint32_t) ((uint64_t) info[2] * percent / 100);
    
    }
    
    zaslon_display_type = (uint32_t) info[3];
    return 0;

}

int zaslon_poll_resize (void) {

    uintptr_t info[5] = { ZASLON_POLL_RESIZE, 0, 0, 0, 0 };
    
    if (zaslon_send_request (info, 5, 0, 0, 5) || zaslon_update_display_info (info)) {
        return -1;
    }
    
    if (info[4]) {
    
        zaslon_pending_size = 0;
        return 1;
    
    }
    
    return 0;

}

int zaslon_request_data (uintptr_t *data, size_t count, const void *buffer, size_t size) {

    uintptr_t info[4] = { 0 };
    
    uint32_t x, y, width, height;
    int ret;
    
    if (!data || !count || size > ZASLON_TEXT_MAX || (size && !buffer)) {
        return -1;
    }
    
    if (count == 7 && (data[0] == ZASLON_CREATE_WINDOW || data[0] == ZASLON_CREATE_FIXED_WINDOW || data[0] == ZASLON_CREATE_BORDER ||
        data[0] == ZASLON_DRAW_BITMAP || data[0] == ZASLON_DRAW_COVERAGE || data[0] == ZASLON_DRAW_IMAGE ||
        data[0] == ZASLON_SET_WINDOW_COLOURS || data[0] == ZASLON_CLEAR_WINDOW || data[0] == ZASLON_CLEAR_REGION)) {
    
        if (data[0] == ZASLON_CREATE_WINDOW || data[0] == ZASLON_CREATE_FIXED_WINDOW || data[0] == ZASLON_CREATE_BORDER) {
            size = 0;
        }
        
        if (!zaslon_pid && !(zaslon_pid = find_zaslon ())) {
            return -1;
        }
        
        return zaslon_queue_request (data, buffer, size);
    
    }
    
    if ((count == 6 || count == 7) && data[0] == ZASLON_REGISTER_CLICK && zaslon_pending_size) {
    
        if ((ret = zaslon_flush_requests ())) {
            return ret;
        }
    
    }
    
    if (count == 3 && data[0] == ZASLON_GET_APP_MENU && !data[2] && !size) {
        return zaslon_send_request (data, count, buffer, size, 3);
    }
    
    if (count == 3 && data[0] == ZASLON_GET_PIXEL_ASPECT) {
        return zaslon_send_request (data, count, buffer, size, 3);
    }
    
    if (count == 5 && data[0] == ZASLON_GET_WINDOW_SIZE) {
    
        if (!zaslon_window_pending (data)) {
            return zaslon_send_request (data, count, buffer, size, 4);
        }
    
        if (!zaslon_display_x[100]) {
        
            info[0] = ZASLON_GET_DISPLAY_INFO;
            
            if ((ret = zaslon_send_request (info, 4, 0, 0, 4))) {
                return ret;
            }
            
            if (zaslon_update_display_info (info)) {
                return -1;
            }
        
        }
        
        if (zaslon_resolve_axis (zaslon_display_x, data[1], data[3], &x, &width) ||
            zaslon_resolve_axis (zaslon_display_y, data[2], data[4], &y, &height)) {
            return -1;
        }
        
        data[1] = width;
        data[2] = height;
        
        data[3] = zaslon_display_type;
        return 0;
    
    }
    
    if (count == 1 && data[0] == ZASLON_PRESENT) {
    
        if (zaslon_pending_size) {
            return zaslon_flush_requests ();
        }
        
        return zaslon_send_request (data, count, buffer, size, 1);
    
    }
    
    if (count == 1 && (data[0] == ZASLON_CLEAR || data[0] == ZASLON_SHUTDOWN)) {
    
        zaslon_pending_size = 0;
        
        if (data[0] == ZASLON_SHUTDOWN) {
        
            free (zaslon_pending);
            
            zaslon_pending = 0;
            zaslon_pending_capacity = 0;
            
            free (zaslon_app_menu);
            
            zaslon_app_menu = 0;
            zaslon_app_menu_count = 0;
            
            zaslon_display_x[100] = 0;
        
        }
    
    }
    
    return zaslon_send_request (data, count, buffer, size, 1);

}

int zaslon_get_pixel_aspect (uint32_t *width, uint32_t *height) {

    uintptr_t data[3] = { ZASLON_GET_PIXEL_ASPECT, 0, 0 };
    int ret;
    
    if (!width || !height) {
        return -1;
    }
    
    if ((ret = zaslon_request_data (data, 3, 0, 0))) {
        return ret;
    }
    
    if (!data[1] || !data[2] || (uint64_t) data[1] > UINT32_MAX || (uint64_t) data[2] > UINT32_MAX) {
        return -1;
    }
    
    *width = (uint32_t) data[1];
    *height = (uint32_t) data[2];
    
    return 0;

}

int zaslon_request (uintptr_t *data, size_t count, const char *text) {
    return zaslon_request_data (data, count, text, text ? strlen (text) + 1 : 0);
}
