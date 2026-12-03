/******************************************************************************
 * @file            strncat.c
 *****************************************************************************/
#include    <string.h>

char *strncat (char *dest, const char *src, size_t len) {

    char *p = dest + strlen (dest);
    
    while (len && *src) {
    
        *p++ = *src++;
        len--;
    
    }
    
    *p = '\0';
    return dest;

}
