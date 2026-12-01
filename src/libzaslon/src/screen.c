/******************************************************************************
 * @file            window.c
 *****************************************************************************/
#include    <stdint.h>
#include    <zaslon.h>

int zaslon_clear (void) {

    uintptr_t data = ZASLON_CLEAR;
    return zaslon_request (&data, 1, 0);

}

int zaslon_present (void) {
    return zaslon_show_windows ();
}

int zaslon_show_windows (void) {

    uintptr_t data = ZASLON_PRESENT;
    return zaslon_request (&data, 1, 0);

}
