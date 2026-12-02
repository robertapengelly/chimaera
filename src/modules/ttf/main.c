/******************************************************************************
 * @file            main.c
 *****************************************************************************/
#include    <corazon/video/disp.h>
#include    <sys/ioctl.h>

#include    <dirent.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

#include    <cache.h>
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

int main (int argc, char **argv) {

    ipc_message_t message;
    
    ttf_font_t *face;
    ttf_ipc_metrics_t metrics;
    
    const uint8_t *pixels;
    uintptr_t data[5];
    
    size_t length;
    int ret;
    
    char path[TTF_IPC_PATH_MAX];
    memset (path, 0, sizeof (path));
    
    /*snprintf (path, sizeof (path), "/usr/share/fonts/truetype");
    
    if ((dir = opendir (path))) {
    
        struct dirent *de;
        DIR *dir;
        
        char *temp;
        
        while ((de = readdir (dir))) {
        
            if (!(temp = malloc (strlen (path) + 1 + strlen (de->d_name) + 1))) {
                break;
            }
            
            sprintf (temp, "%s/%s", path, de->d_name);
            
            ttf_font_get (temp);
            free (temp);
        
        }
        
        closedir (dir);
    
    }*/
    
    (void) argc;
    (void) argv;
    
    memset (&message, 0, sizeof (message));
    
    message.type = IPC_MESSAGE_TTF_READY;
    ipc_send (IPC_MESSAGE_ANY, &message);
    
    for (;;) {
    
        memset (&message, 0, sizeof (message));
        
        message.type = IPC_MESSAGE_TTF;
        message.data = data;
        message.data_capacity = 5;
        message.buffer = path;
        message.buffer_size = sizeof (path);
        
        if (ipc_receive_type (IPC_MESSAGE_TTF, &message)) {
            continue;
        }
        
        if (message.type != IPC_MESSAGE_TTF) {
            continue;
        }
        
        ret = 1;
        
        length = 0;
        pixels = 0;
        
        if ((message.data_count == 1 && data[0] == TTF_IPC_OPEN) || (message.data_count == 3 && data[0] == TTF_IPC_LOAD)) {
        
            if (message.size && message.size <= sizeof (path) && path[message.size - 1] == 0 &&
                strlen ((char *) path) + 1 == message.size && (face = ttf_font_get ((const char *) path))) {
            
                if (data[0] == TTF_IPC_OPEN) {
                
                    data[1] = ttf_font_is_monospaced (face);
                    
                    message.buffer = 0;
                    message.size = 0;
                    
                    length = 2;
                    ret = 0;
                
                } else if (!ttf_font_load (face, data[1], data[2])) {
                
                    data[1] = ttf_cache_current_id ();
                    data[2] = ttf_font_width;
                    data[3] = ttf_font_height;
                    data[4] = ttf_font_pitch;
                    
                    if (data[1]) {
                    
                        memcpy (metrics.glyphs, ttf_font_glyphs, sizeof (metrics.glyphs));
                        memcpy (metrics.advances, ttf_font_advances, sizeof (metrics.advances));
                        
                        message.buffer = &metrics;
                        message.size = sizeof (metrics);
                        
                        length = 5;
                        ret = 0;
                    
                    }
                
                }
            
            }
        
        } else if (message.data_count == 3 && data[0] == TTF_IPC_READ && !message.size) {
        
            pixels = ttf_cache_pixels (data[1], data[2], &length);
            
            if (pixels) {
            
                message.buffer = (void *) pixels;
                message.size = length;
                
                length = 1;
                ret = 0;
            
            }
        
        }
        
        if (ret) {
        
            length = 1;
            
            message.size = 0;
            message.buffer = 0;
        
        }
        
        data[0] = ret;
        
        message.data_count = length;
        ipc_send_type (&message);
    
    }

}
