/******************************************************************************
 * @file            mouse.h
 *****************************************************************************/
#ifndef     _MOUSE_H
#define     _MOUSE_H

typedef enum {

    BUTTON_LEFT     = (1U << 0),
    BUTTON_MIDDLE   = (1U << 1),
    BUTTON_RIGHT    = (1U << 2),
    
    BUTTON_4        = (1U << 3),
    BUTTON_5        = (1U << 4)

} mouse_button_t;

#endif      /* _MOUSE_H */
