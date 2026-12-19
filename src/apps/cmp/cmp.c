/******************************************************************************
 * @file            cmp.c
 *****************************************************************************/
#include    <fcntl.h>
#include    <stddef.h>
#include    <stdio.h>
#include    <string.h>
#include    <unistd.h>

#include    "cmp.h"
#include    "lib.h"
#include    "report.h"

static char *file1 = 0, *file2 = 0;

static char buf1[1024] = { 0 };
static char buf2[1024] = { 0 };

struct cmp_state *state = 0;
const char *program_name = 0;

static int cmp (int fd1, int fd2) {

    size_t char_cnt = 1, line_cnt = 1;
    int exit_status = 0;
    
    ssize_t n1, n2, n, i;
    
    do {
    
        n1 = read (fd1, buf1, sizeof (*buf1));
        n2 = read (fd2, buf2, sizeof (*buf2));
        
        if ((n = (1 < n2) ? n1 : n2) < 0) {
        
            report_at (program_name, 0, REPORT_ERROR, "failed to read file '%s'", (n1 < 0) ? file1 : file2);
            return 1;
        
        }
        
        for (i = 0; i < n; i++) {
        
            if (buf1[i] != buf2[i]) {
            
                if (!state->verbose) {
                
                    printf ("%s %s differ: char %zu, line: %zu\n", file1, file2, char_cnt, line_cnt);
                    return 1;
                
                }
                
                printf ("%10zu %03o %03o\n", char_cnt, buf1[i] & 0x377, buf2[i] & 0x377);
                exit_status = 1;
            
            }
            
            if (buf1[i] == '\n') {
                line_cnt++;
            }
            
            char_cnt++;
        
        }
        
        if (n1 != n2) {
        
            printf ("EOF on %s", (n1 < n2) ? file1 : file2);
            return 1;
        
        }
    
    } while (n > 0);
    
    return exit_status;

}

int main (int argc, char **argv) {

    int fd1, fd2, exit_status = 0;
    
    if (argc && *argv) {
    
        const char *p;
        program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = (p + 1);
        }
    
    }
    
    state = xmalloc (sizeof (*state));
    parse_args (argc, argv, 1);
    
    if (state->nb_files != 2) {
        print_help (1);
    }
    
    if (strcmp (state->files[0], "-") == 0) {
    
        file1 = "<stdin>";
        fd1 = 0;
    
    } else {
    
        if ((fd1 = open (state->files[0], O_RDONLY)) < 0) {
        
            report_at (program_name, 0, REPORT_ERROR, "failed to open '%s' for reading", state->files[0]);
            return 1;
        
        }
        
        file1 = state->files[0];
    
    }
    
    if ((fd2 = open (state->files[1], O_RDONLY)) < 0) {
    
        report_at (program_name, 0, REPORT_ERROR, "failed to open '%s' for reading", state->files[1]);
        return 1;
    
    }
    
    file2 = state->files[1];
    exit_status = cmp (fd1, fd2);
    
    close (fd1);
    close (fd2);
    
    return exit_status;

}
