/******************************************************************************
 * @file            buffer.c
 *****************************************************************************/
#include    <stdlib.h>
#include    <string.h>

#include    "buffer.h"

void buffer_append (append_buffer_t *ab, const char *str, size_t len) {

    char *new_buffer;
    
    if (!ab || !str) {
        return;
    }
    
    if (ab->length + len >= ab->capacity) {
    
        do {
            ab->capacity += 256;
        } while (ab->length + len >= ab->capacity);
        
        if (!(new_buffer = realloc (ab->buffer, ab->capacity))) {
            exit (1);
        }
        
        ab->buffer = new_buffer;
    
    }
    
    memcpy (ab->buffer + ab->length, str, len);
    ab->length += len;

}

void buffer_free (append_buffer_t *ab) {

    if (ab) {
    
        free (ab->buffer);
        
        ab->buffer = 0;
        ab->length = 0;
        
        ab->capacity = 0;
    
    }

}
