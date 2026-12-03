/******************************************************************************
 * @file            main.c
 *****************************************************************************/
#include    <stdio.h>
#include    <string.h>
#include    <unistd.h>

/******************************************************************************
 * @function        main
 *****************************************************************************/
int main (int argc, char **argv) {

    char **env = __environ;
    int len, i;
    
    if (argc == 1) {
    
        while (*env) {
            printf ("%s\n", *env++);
        }
        
        return 0;
    
    }
    
    for (i = 1; i < argc; i++) {
    
        env = __environ;
        
        while (*env) {
        
            len = strlen (argv[i]);
            
            if (strlen (*env) > len && env[0][len] == '=' && memcmp (argv[i], *env, len) == 0) {
            
                printf ("%s\n", *env + len + 1);
                break;
            
            }
            
            env++;
        
        }
    
    }
    
    return 0;

}
