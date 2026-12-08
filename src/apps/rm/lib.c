/******************************************************************************
 * @file            lib.c
 *****************************************************************************/
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    "rm.h"
#include    "lib.h"
#include    "report.h"

static void print_usage (void) {

    if (program_name) {
        fprintf (stderr, "Usage: %s [options] file...\n\n", program_name);
    }

}

static void dynarray_add (void *ptab, long *nb_ptr, void *data) {

    long nb, nb_alloc;
    void **pp;
    
    nb = *nb_ptr;
    pp = *(void ***) ptab;
    
    if ((nb & (nb - 1)) == 0) {
    
        if (!nb) {
            nb_alloc = 1;
        } else {
            nb_alloc = nb * 2;
        }
        
        pp = xrealloc (pp, nb_alloc * sizeof (void *));
        *(void ***) ptab = pp;
    
    }
    
    pp[nb++] = data;
    *nb_ptr = nb;

}

char *xstrdup (const char *__p) {

    char *p = xmalloc (strlen (__p) + 1);
    
    strcpy (p, __p);
    return p;

}

char *xstrndup (const char *__s, unsigned long __len) {

    char *p = xmalloc (__len + 1);
    
    memcpy (p, __s, __len);
    return p;

}

void parse_args (int argc, char **argv, int optind) {

    const char *r;
    
    if (argc <= optind) {
    
        print_usage ();
        exit (EXIT_SUCCESS);
    
    }
    
    r = argv[optind];
    
check_options:
    
    if (*r == '-') {
    
        optind++;
        r++;
        
        while (*r != '\0') {
        
            char ch = *r++;
            
            if (ch == 'f') {
            
                state->fflag++;
                continue;
            
            }
            
            if (ch == 'i') {
            
                state->iflag++;
                continue;
            
            }
            
            if (ch == 'r') {
            
                state->rflag++;
                continue;
            
            }
            
            report_at (program_name, 0, REPORT_ERROR, "invalid option -- '%c'", ch);
            
            print_usage ();
            exit (EXIT_FAILURE);
        
        }
    
    }
    
    if ((r = argv[optind])) {
    
        if (*r == '-') {
        
            optind++;
            goto check_options;
        
        }
    
    }
    
    if (optind >= argc) {
    
        print_usage ();
        exit (EXIT_FAILURE);
    
    }
    
    while (optind < argc) {
        dynarray_add (&state->files, &state->nb_files, xstrdup (argv[optind++]));
    }

}

void *xmalloc (unsigned long __size) {

    void *ptr = malloc (__size);
    
    if (!ptr && __size) {
    
        report_at (program_name, 0, REPORT_ERROR, "memory full (malloc)");
        exit (EXIT_FAILURE);
    
    }
    
    memset (ptr, 0, __size);
    return ptr;

}

void *xrealloc (void *__ptr, unsigned long __size) {

    void *ptr = realloc (__ptr, __size);
    
    if (!ptr && __size) {
    
        report_at (program_name, 0, REPORT_ERROR, "memory full (realloc)");
        exit (EXIT_FAILURE);
    
    }
    
    return ptr;

}
