/******************************************************************************
 * @file            rm.c
 *****************************************************************************/
#include    <sys/stat.h>

#include    <dirent.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

#include    "rm.h"
#include    "lib.h"
#include    "report.h"

struct rm_state *state = 0;
const char *program_name = 0;

/******************************************************************************
 * @function        rm
 *****************************************************************************/
static int rm (const char *path) {

    char *p2 = xstrdup (path);
    
    struct stat stbuf;
    size_t len, len2;
    
    struct dirent *de;
    DIR *dir;
    
    int ret = 0;
    
    if (stat (p2, &stbuf)) {
    
        if (!state->fflag) {
        
            report_at (program_name, 0, REPORT_ERROR, "failed to stat '%s'", p2);
            
            free (p2);
            return 1;
        
        }
        
        free (p2);
        return 1;
    
    }
    
    if ((stbuf.st_mode & S_IFMT) == S_IFDIR) {
    
        char *subpath;
        
        if (!state->rflag) {
        
            if (!state->fflag) {
            
                report_at (program_name, 0, REPORT_ERROR, "cannot remove directoies without -r");
                
                free (p2);
                return 1;
            
            }
            
            free (p2);
            return 1;
        
        }
        
        len = strlen (p2);
        
        if (!(dir = opendir (path))) {
        
            if (!state->fflag) {
            
                report_at (program_name, 0, REPORT_ERROR, "failed to open directory '%s'", path);
                
                free (p2);
                return 1;
            
            }
            
            free (p2);
            return 1;
        
        }
        
        while ((de = readdir (dir))) {
        
            if (strcmp (de->d_name, ".") == 0 || strcmp (de->d_name, "..") == 0) {
                continue;
            }
            
            len2 = strlen (de->d_name);
            
            if (p2[len - 1] == '/' || p2[len - 1] == '\\') {
            
                subpath = xmalloc (len + len2 + 1);
                sprintf (subpath, "%s%s", p2, de->d_name);
            
            } else {
            
                subpath = xmalloc (len + 1 + len2 + 1);
                sprintf (subpath, "%s/%s", p2, de->d_name);
            
            }
            
            ret = rm (subpath);
            free (subpath);
            
            if (ret) {
                return ret;
            }
        
        }
        
        closedir (dir);
        rmdir (p2);
    
    } else {
    
        if (remove (p2) && !state->fflag) {
        
            report_at (program_name, 0, REPORT_ERROR, "unable to remove %s", p2);
            ret = 1;
        
        }
    
    }
    
    free (p2);
    return ret;

}

/******************************************************************************
 * @function        main
 *****************************************************************************/
int main (int argc, char **argv) {

    int ret;
    long i;
    
    if (argc && *argv) {
    
        const char *p;
        program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = (p + 1);
        }
    
    }
    
    state = xmalloc (sizeof (*state));
    parse_args (argc, argv, 1);
    
    for (i = 0; i < state->nb_files; ++i) {
    
        ret = rm (state->files[i]);
        
        if (!state->fflag && ret) {
            return ret;
        }
    
    }
    
    return (get_error_count () > 0 ? EXIT_FAILURE : EXIT_SUCCESS);

}
