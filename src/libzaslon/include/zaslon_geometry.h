/******************************************************************************
 * @file            zaslon_geometry.h
 *****************************************************************************/
#ifndef     _ZASLON_GEOMETRY_H
#define     _ZASLON_GEOMETRY_H

#include    <zaslon.h>

static int zaslon_resolve_axis (const uint32_t *screen, uintptr_t position, uintptr_t length, uint32_t *start, uint32_t *size) {

    uint32_t offset, extent;
    
    if (position > UINT32_MAX || length > UINT32_MAX) {
        return 1;
    }
    
    if (position & ZASLON_PIXEL_FLAG) {
        offset = (uint32_t) (position & ~ZASLON_PIXEL_FLAG);
    } else {
    
        if (position >= 100) {
            return 1;
        }
        
        offset = screen[position];
    
    }
    
    if (length & ZASLON_PIXEL_FLAG) {
        extent = (uint32_t) (length & ~ZASLON_PIXEL_FLAG);
    } else {
    
        if (length > 100) {
            return 1;
        }
        
        if (position & ZASLON_PIXEL_FLAG) {
            extent = screen[length];
        } else {
        
            if (length > 100 - position) {
                return 1;
            }
            
            extent = screen[position + length] - offset;
        
        }
    
    }
    
    if (offset >= screen[100] || !extent || extent > screen[100] - offset) {
        return 1;
    }
    
    *start = offset;
    *size = extent;
    
    return 0;

}

#endif      /* _ZASLON_GEOMETRY_H */
