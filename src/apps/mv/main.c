/******************************************************************************
 * @file            main.c
 *****************************************************************************/
#include    <sys/stat.h>

#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

/******************************************************************************
 * @function        buildname
 *****************************************************************************/
char *buildname (const char *dirname, const char *name) {

    char *path;
    size_t len = 0;
    
    if (dirname) {
    
        len = strlen (dirname);
        
        if (dirname[len - 1] == '/' || dirname[len - 1] == '\\') {
        
            if (!(path = malloc (len + strlen (name) + 1))) {
                return 0;
            }
            
            sprintf (path, "%s%s", dirname, name);
        
        } else {
        
            if (!(path = malloc (len + 1 + strlen (name) + 1))) {
                return 0;
            }
            
            sprintf (path, "%s/%s", dirname, name);
        
        }
        
        return path;
    
    }
    
    return strdup (name);

}

/******************************************************************************
 * @function        main
 *****************************************************************************/
int main (int argc, char **argv) {

    struct stat stbuf;
    
    const char *last, *name;
    char *path;
    
    if (argc < 3) {
    
        fprintf (stderr, "usage: mv source dest\n");
        fprintf (stderr, "or: mv source... directory\n");
        
        return 1;
    
    }
    
    if (argc == 3) {
    
        if (strcmp (argv[1], argv[2]) == 0) {
        
            fprintf (stderr, "mv: cannot move '%s' onto itself\n", argv[1]);
            return 1;
        
        }
        
        if (stat (argv[1], &stbuf)) {
        
            fprintf (stderr, "mv: cannot stat '%s'\n", argv[1]);
            return 1;
        
        }
        
        if ((stbuf.st_mode & S_IFMT) == S_IFDIR) {
        
            if (!stat (argv[2], &stbuf) && (stbuf.st_mode & S_IFMT) == S_IFDIR) {
            
                fprintf (stderr, "mv: '%s' already exists\n", argv[2]);
                return 1;
            
            }
        
        }
        
        if (rename (argv[1], argv[2])) {
        
            fprintf (stderr, "mv: cannot move '%s' to '%s'\n", argv[1], argv[2]);
            return 1;
        
        }
        
        return 0;
    
    }
    
    last = argv[--argc];
    
    if (stat (last, &stbuf)) {
    
        fprintf (stderr, "mv: cannot stat '%s'\n", last);
        return 1;
    
    }
    
    if ((stbuf.st_mode & S_IFMT) != S_IFDIR) {
    
        fprintf (stderr, "mv: '%s' is not a directory\n", last);
        return 1;
    
    }
    
    while (--argc) {
    
        name = *(++argv);
        
        if (stat (name, &stbuf)) {
        
            fprintf (stderr, "mv: cannot stat '%s'\n", name);
            return 1;
        
        }
        
        if (!(path = buildname (last, name))) {
        
            fprintf (stderr, "mv: memory full\n");
            return 1;
        
        }
        
        if ((stbuf.st_mode & S_IFMT) == S_IFDIR) {
        
            if (!stat (path, &stbuf) && (stbuf.st_mode & S_IFMT) == S_IFDIR) {
            
                fprintf (stderr, "mv: '%s' already exists\n", path);
                
                free (path);
                return 1;
            
            }
        
        }
        
        if (rename (name, path)) {
        
            fprintf (stderr, "mv: cannot move '%s' to '%s'\n", name, path);
            
            free (path);
            return 1;
        
        }
        
        free (path);
    
    }
    
    return 0;

}
