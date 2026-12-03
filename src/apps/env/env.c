/******************************************************************************
 * @file            env.c
 *****************************************************************************/
#include    <errno.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

/******************************************************************************
 * @function        main
 *****************************************************************************/
int main (int argc, char **argv) {

    char **env, *value, *name, *opt;
    int iflag = 0, i;
    
    char **args, *util;
    int err;
    
    for (i = 1; i < argc; i++) {
    
        opt = argv[i];
        
        if (opt[0] != '-' || opt[1] == '\0') {
            break;
        }
        
        switch (opt[1]) {
        
            case 'i': {
            
                iflag = 1;
                break;
            
            }
            
            default: {
            
                fprintf (stderr, "Usage: env [-i] [name=value] ... [utility [args ...]]\n");
                return 1;
            
            }
        
        }
    
    }
    
    if (iflag) {
        *__environ = 0;
    }
    
    for (; i < argc; i++) {
    
        name = argv[i];
        
        if ((value = strchr (name, '='))) {
        
            *value++ = '\0';
            
            if (setenv (name, value, 1)) {
            
                fprintf (stderr, "env: failed to set %s\n", name);
                return 1;
            
            }
            
            continue;
        
        }
        
        break;
    
    }
    
    if (i >= argc) {
    
        env = __environ;
        
        while (*env) {
            printf ("%s\n", *env++);
        }
        
        return 0;
    
    }
    
    util = argv[i];
    args = argv + i;
    
    execvp (util, args);
    err = errno;
    
    fprintf (stderr, "env: failed to execute '%s'\n", util);
    return err == ENOENT ? 127 : 126;

}
