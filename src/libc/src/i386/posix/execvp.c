/******************************************************************************
 * @file            execvp.c
 *****************************************************************************/
#include    <errno.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

int execvp (const char *__arg, char *__argv[]) {

    const char *path, *p;
    
    int error, denied = 0;
    size_t len, arg_len;
    
    char *file;
    
    if (!*__arg) {
    
        errno = ENOENT;
        return -1;
    
    }
    
    if (strchr (__arg, '/') || strchr (__arg, '\\')) {
        return execve (__arg, __argv, __environ);
    }
    
    if (!(path = getenv ("PATH"))) {
        path = "/bin:/usr/bin";
    }
    
    arg_len = strlen (__arg);
    
    for (;;) {
    
        p = path;
        
        while (*p && *p != ':') {
            p++;
        }
        
        len = p - path;
        
        if (len) {
        
            if (arg_len > (size_t) -1 - len - 2) {
            
                errno = ENAMETOOLONG;
                return -1;
            
            }
            
            if (!(file = malloc (len + 1 + arg_len + 1))) {
            
                errno = ENOMEM;
                return -1;
            
            }
            
            sprintf (file, "%.*s/%s", (int) len, path, __arg);
            execve (file, __argv, __environ);
            
            error = errno;
            free (file);
        
        } else {
        
            execve (__arg, __argv, __environ);
            error = errno;
        
        }
        
        if (error == EACCES) {
            denied = 1;
        } else if (error != ENOENT && error != ENOTDIR) {
        
            errno = error;
            return -1;
        
        }
        
        if (!*p) {
            break;
        }
        
        path = p + 1;
    
    }
    
    errno = denied ? EACCES : ENOENT;
    return -1;

}
