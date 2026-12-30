/******************************************************************************
 * @file            vector.h
 *****************************************************************************/
#ifndef     _VECTOR_H
#define     _VECTOR_H

#include    <stddef.h>

struct vector {

    void **data;
    size_t capacity, length;

};

int vec_adjust (struct vector *vec, size_t length);
int vec_push (struct vector *vec, void *elem);

void *vec_pop (struct vector *vec);

#endif      /* _VECTOR_H */
