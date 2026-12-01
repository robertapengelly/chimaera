/******************************************************************************
 * @file            image.h
 *****************************************************************************/
#ifndef     _IMAGE_H
#define     _IMAGE_H

#include    <stddef.h>
#include    <stdint.h>

uint8_t *image_load_png (const char *path, uint32_t *width, uint32_t *height);
uint8_t *image_scale (const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t crop_x, uint32_t crop_y, uint32_t crop_width, uint32_t crop_height, uint32_t target_height, uint32_t *target_width);

uint8_t *image_scale_aspect (const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t crop_x, uint32_t crop_y, uint32_t crop_width, uint32_t crop_height, uint32_t target_height, uint32_t pixel_width, uint32_t pixel_height, uint32_t *target_width);
int image_get_visible_bounds (const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t *crop_x, uint32_t *crop_y, uint32_t *crop_width, uint32_t *crop_height);

#endif      /* _IMAGE_H */
