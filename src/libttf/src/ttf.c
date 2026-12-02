/******************************************************************************
 * @file            ttf.c
 *****************************************************************************/
#include    <dirent.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    <ttf.h>

#define     IPC_MESSAGE_ANY                                 (1U << 0)
#define     IPC_MESSAGE_TTF                                 (1U << 8)
#define     IPC_MESSAGE_TTF_READY                           (1U << 9)
#define     IPC_MESSAGE_TTF_UNAVAILABLE                     (1U << 10)

#define     TTF_IPC_OPEN                                    1
#define     TTF_IPC_LOAD                                    2
#define     TTF_IPC_READ                                    3

#define     TTF_IPC_PATH_MAX                                4096

typedef struct {

    uint8_t glyphs[128];
    uint32_t advances[128];

} ttf_ipc_metrics_t;

size_t ttf_font_width = 0;
size_t ttf_font_height = 0;
size_t ttf_font_pitch = 0;

uint8_t ttf_font_glyphs[128] = { 0 };
uint32_t ttf_font_advances[128] = { 0 };

int ttf_font_loaded = 0;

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

struct ttf_font {

    char *path;
    int monospaced;
    
    struct ttf_font *next;

};

typedef struct ttf_cache {

    ttf_font_t *face;
    
    size_t width, height, raster_width;
    uint8_t *bitmap;
    
    size_t count;
    uint8_t slots[128];
    
    uintptr_t id;
    
    uint8_t glyphs[128];
    uint32_t advances[128];
    
    struct ttf_cache *next;

} ttf_cache_t;

static uint32_t ttf_pid = 0;

static ttf_cache_t *ttf_cache = 0, *ttf_cache_current = 0;
static ttf_font_t *ttf_fonts = 0;

static uint32_t find_ttf (void) {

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
        
        fclose (fp);
        name[length] = '\0';
        
        if (strncmp (name, "Name:\tttf.mod\n", sizeof ("Name:\tttf.mod\n") - 1) == 0) {
        
            closedir (dir);
            return (uint32_t) pid;
        
        }
    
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

static int ttf_request (uintptr_t *data, size_t count, void *buffer, size_t capacity, size_t size, size_t result_count, size_t result_size) {

    ipc_message_t message = { 0 };
    
    if (!ttf_pid && !(ttf_pid = find_ttf ())) {
        return 1;
    }
    
    message.type = IPC_MESSAGE_TTF;
    message.data = data;
    message.data_capacity = 5;
    message.data_count = count;
    message.buffer = buffer;
    message.buffer_size = capacity;
    message.size = size;
    
    if (ipc_sendrec_type (&message)) {
    
        ttf_pid = 0;
        return 1;
    
    }
    
    return message.type != IPC_MESSAGE_TTF || message.data_count != result_count || data[0] != 0 || message.size != result_size;

}

static int ttf_request_path (uintptr_t *data, size_t count, const char *path, ttf_ipc_metrics_t *metrics, size_t result_count) {

    size_t path_length, capacity;
    uint8_t *buffer;
    int ret;
    
    path_length = strlen (path) + 1;
    
    if (path_length > TTF_IPC_PATH_MAX) {
        return 1;
    }
    
    capacity = path_length;
    
    if (metrics && capacity < sizeof (*metrics)) {
        capacity = sizeof (*metrics);
    }
    
    if (!(buffer = malloc (capacity))) {
        return 1;
    }
    
    memcpy (buffer, path, path_length);
    ret = ttf_request (data, count, buffer, capacity, path_length, result_count, metrics ? sizeof (*metrics) : 0);
    
    if (!ret && metrics) {
        memcpy (metrics, buffer, sizeof (*metrics));
    }
    
    free (buffer);
    return ret;

}

static void ttf_activate (ttf_cache_t *cache) {

    ttf_cache_current = cache;
    ttf_font_width = cache->raster_width;
    ttf_font_height = cache->height;
    ttf_font_pitch = cache->raster_width;
    
    memcpy (ttf_font_glyphs, cache->glyphs, sizeof (ttf_font_glyphs));
    memcpy (ttf_font_advances, cache->advances, sizeof (ttf_font_advances));
    
    ttf_font_loaded = 1;

}

ttf_font_t *ttf_font_get (const char *path) {

    ttf_font_t *face;
    
    uintptr_t data[5];
    size_t length;
    
    if (!path) {
        return 0;
    }
    
    for (face = ttf_fonts; face; face = face->next) {
    
        if (strcmp (face->path, path) == 0) {
            return face;
        }
    
    }
    
    data[0] = TTF_IPC_OPEN;
    
    if (ttf_request_path (data, 1, path, 0, 2)) {
        return 0;
    }
    
    if (!(face = malloc (sizeof (*face)))) {
        return 0;
    }
    
    length = strlen (path) + 1;
    
    if (!(face->path = malloc (length))) {
    
        free (face);
        return 0;
    
    }
    
    memcpy (face->path, path, length);
    
    face->monospaced = data[1] != 0;
    face->next = ttf_fonts;
    
    ttf_fonts = face;
    return face;

}

int ttf_font_load (ttf_font_t *face, size_t width, size_t height) {

    uintptr_t data[5];
    
    ttf_ipc_metrics_t metrics;
    ttf_cache_t *cache;
    
    if (!face || !width || width > 64 || height < 8 || height > 64) {
        return 1;
    }
    
    for (cache = ttf_cache; cache; cache = cache->next) {
    
        if (cache->face == face && cache->width == width && cache->height == height) {
        
            ttf_activate (cache);
            return 0;
        
        }
    
    }
    
    data[0] = TTF_IPC_LOAD;
    data[1] = width;
    data[2] = height;
    
    if (ttf_request_path (data, 3, face->path, &metrics, 5)) {
        return 1;
    }
    
    if (!data[1] || !data[2] || data[3] != height || data[4] != data[2] || data[2] > SIZE_MAX / height) {
        return 1;
    }
    
    if (!(cache = malloc (sizeof (*cache)))) {
        return 1;
    }
    
    cache->bitmap = 0;
    cache->count = 0;
    
    memset (cache->slots, 0, sizeof (cache->slots));
    
    cache->id = data[1];
    cache->face = face;
    cache->width = width;
    cache->height = height;
    cache->raster_width = (size_t) data[2];
    
    memcpy (cache->glyphs, metrics.glyphs, sizeof (cache->glyphs));
    memcpy (cache->advances, metrics.advances, sizeof (cache->advances));
    
    cache->next = ttf_cache;
    
    ttf_cache = cache;
    ttf_activate (cache);
    
    return 0;

}

const uint8_t *ttf_font_get_glyph (uintptr_t ch) {

    ttf_cache_t *cache = ttf_cache_current;
    uintptr_t data[5];
    
    uint8_t *bitmap;
    size_t bytes;
    
    if (!ttf_font_loaded || !cache || ch < 32 || ch >= 127 || !cache->glyphs[ch]) {
        return 0;
    }
    
    bytes = cache->raster_width * cache->height;
    
    if (!cache->slots[ch]) {
    
        if (cache->count >= SIZE_MAX / bytes || !(bitmap = malloc ((cache->count + 1) * bytes))) {
            return 0;
        }
        
        if (cache->count) {
            memcpy (bitmap, cache->bitmap, cache->count * bytes);
        }
        
        data[0] = TTF_IPC_READ;
        data[1] = cache->id;
        data[2] = ch;
        
        if (ttf_request (data, 3, bitmap + cache->count * bytes, bytes, 0, 1, bytes)) {
        
            free (bitmap);
            return 0;
        
        }
        
        free (cache->bitmap);
        cache->bitmap = bitmap;
        
        cache->slots[ch] = (uint8_t) ++cache->count;
    
    }
    
    return cache->bitmap + (size_t) (cache->slots[ch] - 1) * bytes;

}

void ttf_font_close (ttf_font_t *face) {

    ttf_cache_t *cache, *previous_cache;
    ttf_font_t *previous;
    
    if (!face) {
        return;
    }
    
    if (ttf_fonts == face) {
        ttf_fonts = face->next;
    } else {
    
        for (previous = ttf_fonts; previous && previous->next != face; previous = previous->next) {}
        
        if (previous) {
            previous->next = face->next;
        } else {
            return;
        }
    
    }
    
    previous_cache = 0;
    cache = ttf_cache;
    
    while (cache) {
    
        ttf_cache_t *next = cache->next;
        
        if (cache->face == face) {
        
            if (ttf_cache_current == cache) {
            
                ttf_cache_current = 0;
                ttf_font_loaded = 0;
            
            }
            
            if (previous_cache) {
                previous_cache->next = next;
            } else {
                ttf_cache = next;
            }
            
            free (cache->bitmap);
            free (cache);
        
        } else {
            previous_cache = cache;
        }
    
        cache = next;
    
    }
    
    free (face->path);
    free (face);

}

int ttf_font_is_monospaced (const ttf_font_t *face) {
    return face && face->monospaced;
}
