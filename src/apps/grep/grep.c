/******************************************************************************
 * @file            grep.c
 *****************************************************************************/
#include    <sys/stat.h>

#include    <dirent.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <regex.h>

#include    "grep.h"
#include    "lib.h"
#include    "ll.h"
#include    "report.h"
#include    "vector.h"

static struct vector vec_expressions = { 0 };

#define     MATCH                       0                   /* exit code: some match somewhere */
#define     NO_MATCH                    1                   /* exit code: no match on any line */
#define     FAILURE                     2                   /* exit code: syntax error or bad file name */

struct grep_state *state = 0;
const char *program_name = 0;

#define     HAS_FLAG(c)                 (state->flags[(c) - 'a'] != 0)

static int match (FILE *input, char *label, char *filename) {

    char *line, *line_end;
    size_t i;
    
    int status = NO_MATCH, matched = 0;
    unsigned long lineno = 0;
    
    void *load_line_internal_data = load_line_create_internal_data ();
    
    if (HAS_FLAG ('s') || HAS_FLAG ('l')) {
    
        while (!load_line (&line, &line_end, input, &load_line_internal_data)) {
        
            if (line_end > line && line_end[-1] == '\n') {
                *--line_end = '\0';
            }
            
            for (i = 0; i < vec_expressions.length; i++) {
            
                if (regexec (vec_expressions.data[i], line, 0, NULL, 0) == 0) {
                
                    status = MATCH;
                    break;
                
                }
            
            }
            
            if (status == MATCH) {
                break;
            }
        
        }
        
        load_line_destroy_internal_data (load_line_internal_data);
        
        if (HAS_FLAG ('l')) {
        
            if ((!HAS_FLAG ('v') && status == MATCH) || (HAS_FLAG ('v') && status == NO_MATCH)) {
                printf ("%s\n", filename);
            }
        
        }
        
        return status;
    
    }
    
    while (!load_line (&line, &line_end, input, &load_line_internal_data)) {
    
        matched = 0;
        
        if (line_end > line && line_end[-1] == '\n') {
            *--line_end = '\0';
        }
        
        lineno++;
        
        for (i = 0; i < vec_expressions.length; i++) {
        
            if (regexec (vec_expressions.data[i], line, 0, NULL, 0) == 0) {
            
                matched = 1;
                break;
            
            }
        
        }
        
        if (matched != HAS_FLAG ('v')) {
        
            status = MATCH;
            
            if (label) {
                printf ("\033[0;35m%s\033[0m:", label);
            }
            
            if (HAS_FLAG ('n')) {
                printf ("\033[0;32m%lu\033[0m:", lineno);
            }
            
            printf ("%s\n", line);
        
        }
    
    }
    
    load_line_destroy_internal_data (load_line_internal_data);
    return status;

}

static int recurse (const char *path) {

    struct dirent *de;
    DIR *dir;
    
    char *temp;
    size_t len;
    
    struct stat stbuf;
    FILE *input;
    
    char *filename;
    int exit_status = NO_MATCH, file_status;
    
    if (!(dir = opendir (path))) {
        return FAILURE;
    }
    
    while ((de = readdir (dir))) {
    
        if (strcmp (de->d_name, ".") == 0 || strcmp (de->d_name, "..") == 0) {
            continue;
        }
        
        len = strlen (path);
        
        if (path[len - 1] == '/') {
        
            temp = xmalloc (len + strlen (de->d_name) + 1);
            sprintf (temp, "%s%s", path, de->d_name);
        
        } else {
        
            temp = xmalloc (len + 1 + strlen (de->d_name) + 1);
            sprintf (temp, "%s/%s", path, de->d_name);
        
        }
        
        if (stat (temp, &stbuf) < 0) {
        
            exit_status = FAILURE;
            
            free (temp);
            continue;
        
        }
        
        if ((stbuf.st_mode & S_IFMT) == S_IFDIR) {
        
            file_status = recurse (temp);
            
            if (file_status == FAILURE || exit_status == NO_MATCH) {
                exit_status = file_status;
            }
            
            free (temp);
            continue;
        
        }
        
        if ((stbuf.st_mode & S_IFMT) != S_IFREG) {
        
            free (temp);
            continue;
        
        }
        
        filename = temp;
        
        if (filename[0] == '.' && filename[1] == '/') {
            filename += 2;
        }
        
        if (!(input = fopen (temp, "r"))) {
        
            exit_status = FAILURE;
            
            free (temp);
            continue;
        
        }
        
        file_status = match (input, filename, filename);
        
        if (input != stdin) {
            fclose (input);
        }
        
        if (file_status == FAILURE || exit_status == NO_MATCH) {
            exit_status = file_status;
        }
        
        free (temp);
    
    }
    
    closedir (dir);
    return exit_status;

}

int main (int argc, char **argv) {

    regex_t *expression;
    long i;
    
    struct stat stbuf;
    FILE *input;
    
    int exit_status = NO_MATCH, file_status;
    
    if (argc && *argv) {
    
        const char *p;
        program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = (p + 1);
        }
    
    }
    
    state = xmalloc (sizeof (*state));
    parse_args (argc, argv, 1);
    
    for (i = 0; i < state->nb_patterns; i++) {
    
        expression = xmalloc (sizeof (*expression));
        
        if (regcomp (expression, state->patterns[i], REG_NOSUB)) {
        
            report_at (program_name, 0, REPORT_ERROR, "bad regular expression");
            return EXIT_FAILURE;
        
        }
        
        vec_push (&vec_expressions, expression);
    
    }
    
    exit_status = NO_MATCH;
    
    if (HAS_FLAG ('r')) {
    
        if (!state->nb_files) {
            exit_status = recurse (".");
        }
        
        for (i = 0; i < state->nb_files; i++) {
        
            char *filename = state->files[i];
            
            if (strcmp (filename, "-") == 0) {
            
                file_status = match (stdin, state->nb_files > 1 ? filename : NULL, filename);
                
                if (file_status == FAILURE || exit_status == NO_MATCH) {
                    exit_status = file_status;
                }
                
                continue;
            
            }
            
            if (stat (filename, &stbuf) < 0) {
            
                exit_status = FAILURE;
                continue;
            
            }
            
            if ((stbuf.st_mode & S_IFMT) == S_IFDIR) {
            
                file_status = recurse (filename);
                
                if (file_status == FAILURE || exit_status == NO_MATCH) {
                    exit_status = file_status;
                }
                
                continue;
            
            }
            
            if (!(input = fopen (filename, "r"))) {
            
                report_at (program_name, 0, REPORT_ERROR, "couldn't open %s", filename);
                
                exit_status = FAILURE;
                continue;
            
            }
            
            file_status = match (input, state->nb_files > 1 ? filename : NULL, filename);
            
            if (input != stdin) {
                fclose (input);
            }
            
            if (file_status == FAILURE || exit_status == NO_MATCH) {
                exit_status = file_status;
            }
        
        }
    
    } else {
    
        if (!state->nb_files) {
            exit_status = match (stdin, NULL, "<stdin>");
        }
        
        for (i = 0; i < state->nb_files; i++) {
        
            char *filename = state->files[i];
            
            if (strcmp (filename, "-") == 0) {
                input = stdin;
            } else if (!(input = fopen (filename, "r"))) {
            
                report_at (program_name, 0, REPORT_ERROR, "couldn't open %s", filename);
                
                exit_status = FAILURE;
                continue;
            
            }
            
            file_status = match (input, state->nb_files > 1 ? filename : NULL, filename);
            
            if (input != stdin) {
                fclose (input);
            }
            
            if (file_status == FAILURE || exit_status == NO_MATCH) {
                exit_status = file_status;
            }
        
        }
    
    }
    
    while ((expression = vec_pop (&vec_expressions))) {
    
        regfree (expression);
        free (expression);
    
    }
    
    return exit_status;

}
