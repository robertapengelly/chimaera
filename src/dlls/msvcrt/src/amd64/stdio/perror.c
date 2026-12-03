/******************************************************************************
 * @file            perror.c
 *****************************************************************************/
#include    <errno.h>
#include    <stdio.h>
#include    <string.h>

__attribute__ ((dllexport)) void perror (const char *str) {
    fprintf (stderr, "%s: %s\n", str, strerror (errno));
}
