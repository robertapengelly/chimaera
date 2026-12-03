/******************************************************************************
 * @file            cat.c
 *****************************************************************************/
#include    <fcntl.h>
#include    <stdio.h>
#include    <unistd.h>

/******************************************************************************
 * @function        main
 *****************************************************************************/
int main (int argc, char **argv) {

    char buf[256];
    
    int status = 0, fd, i;
    ssize_t count, written, offset;
    
    if (argc < 2) {
    
        while ((count = read (STDIN_FILENO, buf, sizeof (buf))) > 0) {
        
            offset = 0;
            
            while (offset < count) {
            
                written = write (STDOUT_FILENO, buf + offset, count - offset);
                
                if (written <= 0) {
                
                    fprintf (stderr, "cat: failed to write to standard output\n");
                    return 1;
                
                }
                
                offset += written;
            
            }
        
        }
        
        if (count < 0) {
        
            fprintf (stderr, "cat: failed to read standard input\n");
            return 1;
        
        }
        
        return 0;
    
    }
    
    for (i = 1; i < argc; i++) {
    
        if ((fd = open (argv[i], O_RDONLY)) < 0) {
        
            fprintf (stderr, "cat: failed to open '%s' for reading\n", argv[i]);
            
            status = 1;
            continue;
        
        }
        
        while ((count = read (fd, buf, sizeof (buf))) > 0) {
        
            offset = 0;
            
            while (offset < count) {
            
                written = write (STDOUT_FILENO, buf + offset, count - offset);
                
                if (written <= 0) {
                
                    fprintf (stderr, "cat: failed to write to standard output\n");
                    
                    close (fd);
                    return 1;
                
                }
                
                offset += written;
            
            }
        
        }
        
        close (fd);
        
        if (count < 0) {
        
            fprintf (stderr, "cat: failed to read '%s'\n", argv[i]);
            status = 1;
        
        }
    
    }
    
    return status;

}
