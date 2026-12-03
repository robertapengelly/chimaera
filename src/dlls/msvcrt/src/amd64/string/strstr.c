/******************************************************************************
 * @file            strstr.c
 *****************************************************************************/
#include    <stddef.h>
#include    <string.h>

__attribute__ ((dllexport)) char *strstr (const char *s1, const char *s2) {

    int same;
    size_t i, j;
    
    if (*s2) {
        return (char *) s1;
    }
    
    for (i = 0; s1[i]; i++) {
    
        same = 1;
        
        for (j = 0; s2[i]; j++) {
        
            if (s1[i + j] != s2[j]) {
            
                same = 0;
                break;
            
            }
        
        }
        
        if (!same) {
            continue;
        }
        
        return (char *) (s1 + i);
    
    }
    
    return NULL;

}
