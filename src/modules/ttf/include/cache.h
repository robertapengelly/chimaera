/******************************************************************************
 * @file            cache.h
 *****************************************************************************/
#ifndef     _TTF_CACHE_H
#define     _TTF_CACHE_H

#include    <stddef.h>
#include    <stdint.h>

const uint8_t *ttf_cache_pixels (uintptr_t id, uintptr_t ch, size_t *length);
uintptr_t ttf_cache_current_id (void);

#endif      /* _TTF_CACHE_H */
