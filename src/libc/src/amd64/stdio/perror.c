/******************************************************************************
 * @file            perror.c
 *****************************************************************************/
#include    <errno.h>
#include    <stdio.h>
#include    <string.h>

void perror (const char *str) {
    fprintf (stderr, "%s: %s\n", str, strerror (errno));
}
