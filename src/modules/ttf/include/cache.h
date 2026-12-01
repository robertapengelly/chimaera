/******************************************************************************
 * @file            cache.h
 *****************************************************************************/
#ifndef     _TTF_CACHE_H
#define     _TTF_CACHE_H

#include    <stddef.h>
#include    <stdint.h>

uintptr_t ttf_cache_current_id (void);
const uint8_t *ttf_cache_pixels (uintptr_t id, size_t *length);

#endif      /* _TTF_CACHE_H */
