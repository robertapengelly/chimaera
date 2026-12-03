/******************************************************************************
 * @file            mkstemp.c
 *****************************************************************************/
#include    <errno.h>
#include    <fcntl.h>
#include    <stdlib.h>
#include    <string.h>
#include    <time.h>
#include    <unistd.h>

int mkstemp (char *template) {

    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    static unsigned long sequence;
    
    unsigned long start, candidate, value;
    size_t len;
    
    char *p;
    int fd, i;
    
    if (!template || (len = strlen (template)) < 6 || strcmp (template + len - 6, "XXXXXX")) {
        
        errno = EINVAL;
        return -1;
    
    }
    
    p = template + len - 6;
    
    start = ((unsigned long) time (0) + (unsigned long) getpid () + sequence++) % 2176782336UL;
    candidate = start;
    
    do {
    
        value = candidate;
        
        for (i = 5; i >= 0; i--) {
        
            p[i] = digits[value % 36];
            value /= 36;
        
        }
        
        if ((fd = open (template, O_RDWR | O_CREAT | O_EXCL, (mode_t) 0600)) >= 0) {
            return fd;
        }
        
        if (errno != EEXIST) {
            break;
        }
        
        if (++candidate == 2176782336UL) {
            candidate = 0;
        }
    
    } while (candidate != start);
    
    strcpy (p, "XXXXXX");
    return -1;

}
