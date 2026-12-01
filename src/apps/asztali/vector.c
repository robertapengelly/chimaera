/******************************************************************************
 * @file            vector.c
 *****************************************************************************/
#include    <stddef.h>
#include    <stdlib.h>

#include    "vector.h"

int vec_adjust (struct vector *vec, size_t length) {

    void *data;
    
    if (vec->capacity <= length) {
    
        if (vec->capacity == 0) {
            vec->capacity = 16;
        } else {
            vec->capacity <<= 1;
        }
        
        data = realloc (vec->data, sizeof (*(vec->data)) * vec->capacity);
        
        if (!data) {
            exit (1);
        }
        
        vec->data = data;
    
    }
    
    return 0;

}

void *vec_pop (struct vector *vec) {

    if (!vec || vec == NULL) {
        return NULL;
    }
    
    if (vec->length == 0) {
        return NULL;
    }
    
    return vec->data[--vec->length];

}

int vec_push (struct vector *vec, void *elem) {

    int ret;
    
    if ((ret = vec_adjust (vec, vec->length)) != 0) {
        return ret;
    }
    
    vec->data[vec->length++] = elem;
    return 0;

}
