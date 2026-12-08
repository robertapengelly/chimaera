/******************************************************************************
 * @file            make.c
 *****************************************************************************/
#include    <ctype.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    "cstr.h"
#include    "lib.h"
#include    "make.h"
#include    "read.h"
#include    "rule.h"
#include    "variable.h"

struct variable *default_goal_var = 0;

struct make_state *state = 0;
const char *program_name = 0;

const char *os_name = "Chimaers OS";

struct linebuf {

    char *start;
    unsigned long size;
    
    FILE *f;

};

static int doing_inference_rule_commands = 0;

#include    <sys/wait.h>
#include    <errno.h>
#include    <unistd.h>

static char *internal_commands[] = {

    "if",
    "for",
    "done",
    "fi",
    "do",
    "while",
    "continue",
    "find"

};

static int pipe_command (const char *filename, unsigned long line_no, char *input, int is_ignoring_errors, const char *name) {

    int pipefd[2], pid, status;
    
    struct linebuf lbuf;
    FILE *cmd_output;
    
    if (pipe (pipefd) < 0) {
    
        perror ("pipe");
        exit (EXIT_FAILURE);
    
    }
    
    if ((pid = fork ()) < 0) {
    
        perror ("fork");
        exit (EXIT_FAILURE);
    
    }
    
    input = skip_whitespace (input);
    
    if (pid == 0) {
    
        unsigned long len;
        char *temp;
        
        char **argv;
        int argc = 1;
        
        char *prog = input, *space = 0, *ptr, *p;
        int offset = 0, internal = 0, quote, i;
        
        if ((space = strchr (prog, ' '))) {
        
            ptr = space + 1;
            
            for (i = 0; ptr[i]; i++) {
            
                if (isspace ((int) ptr[i])) {
                    argc++;
                }
            
            }
            
            prog = xstrndup (prog, space - prog);
            
            if (!(p = strchr (prog, '/'))) {
            
                unsigned long count = sizeof (internal_commands) / sizeof (internal_commands[0]) - 1;
                unsigned long i;
                
                for (i = 0; i < count; i++) {
                
                    if (xstrcasecmp (prog, internal_commands[i]) == 0) {
                    
                        internal = 1;
                        break;
                    
                    }
                
                }
            
            }
            
            if (internal || strchr (input, '>')) {
            
                if (prog) { free (prog); }
                
                prog = xstrdup (getenv ("SHELL"));
                argv = xmalloc (sizeof (*argv) * 4);
                
                argv[1] = "-c";
                argv[2] = input;
                
                argc = 3;
            
            } else {
            
                argv = xmalloc (sizeof (*argv) * (argc + 2));
                
                for (i = 0; ; i++) {
                
                    if (!isspace ((int) ptr[i])) {
                        break;
                    }
                
                }
                
                argv[1] = ptr + i;
                
                argc = 1;
                quote = 0;
                
                while (ptr[i]) {
                
                    ptr[i - offset] = ptr[i];
                    
                    if (quote) {
                    
                        if (ptr[i] == '\\' && (ptr[i + 1] == quote || ptr[i + 1] == '\\')) {
                        
                            offset++;
                            i++;
                            
                            ptr[i - offset] = ptr[i];
                        
                        } else if (ptr[i] == quote) {
                        
                            len = strlen (ptr + i + 1);
                            temp = xstrdup (ptr + i + 1);
                            
                            memmove (ptr + i, temp, len);
                            *(ptr + i + len) = '\0';
                            
                            quote = 0;
                            i--;
                        
                        }
                        
                        i++;
                    
                    } else if (ptr[i] == '\'' || ptr[i] == '"') {
                    
                        quote = ptr[i];
                        
                        len = strlen (ptr + i + 1);
                        temp = xstrdup (ptr + i + 1);
                        
                        memmove (ptr + i, temp, len);
                        *(ptr + i + len) = '\0';
                    
                    } else if (isspace ((int) ptr[i])) {
                    
                        ptr[i - offset] = '\0';
                        argc++;
                        
                        for (i = i + 1; ; i++) {
                        
                            if (!isspace ((int) ptr[i])) {
                                break;
                            }
                        
                        }
                        
                        argv[argc] = ptr + i - offset;
                    
                    } else {
                        i++;
                    }
                
                }
                
                if (argv[argc] != ptr + i - offset) {
                
                    ptr[i - offset] = '\0';
                    argc++;
                
                }
            
            }
        
        } else {
            argv = xmalloc (sizeof (*argv) * (argc + 2));
        }
            
        argv[0] = prog;
        argv[argc] = 0;
        
        if (strcmp (prog, "ls") == 0 && argc == 1) {
        
            argv = xrealloc (argv, sizeof (*argv) * 3);
            argc = 2;
            
            argv[1] = "-C";
            argv[2] = 0;
        
        }
        
        dup2 (pipefd[1], STDOUT_FILENO);
        
        close (pipefd[0]);
        close (pipefd[1]);
        
        execvp (prog, argv);
        free (argv);
        
        printf ("%s: %s: %s\n", program_name, prog, strerror (errno));
        exit (EXIT_FAILURE);
    
    }
    
    close (pipefd[1]);
    
    if (!(cmd_output = fdopen (pipefd[0], "r"))) {
    
        perror ("fdopen");
        exit (EXIT_FAILURE);
    
    }
    
    lbuf.start = xmalloc (lbuf.size = 256);
    
    {
    
        char *end = lbuf.start + lbuf.size;
        char *p = lbuf.start;
        
        while (fgets (p, end - p, cmd_output)) {
        
            size_t offset;
            p += strlen (p);
            
            offset = p - lbuf.start;
            
            if (end - p >= 80) {
                continue;
            }
            
            lbuf.size *= 2;
            lbuf.start = xrealloc (lbuf.start, lbuf.size);
            
            p = lbuf.start + offset;
            end = lbuf.start + lbuf.size;
        
        }
    
    }
    
    if (waitpid (pid, &status, 0) == -1) {
    
        perror ("waitpid");
        exit (EXIT_FAILURE);
    
    }
    
    /*{
    
        char *p = lbuf.start, ch;
        
        while ((ch = *p)) {
        
            if (ch == '"') {
            
                memmove (p, p + 1, strlen (p + 1));
                *(p + strlen (p) - 1) = '\0';
                
                continue;
            
            }
            
            if (ch == '\n' || ch == '\r') {
                *p = ' ';
            }
            
            p++;
        
        }
        
        if (isspace ((int) *(p - 1))) {
            *(p - 1) = '\0';
        }
    
    }*/
    
    if (status) {
    
        if (!is_ignoring_errors) {
        
            fprintf (stderr, "%s%s: *** [%s:%lu: %s] Error %d\n", lbuf.start, program_name, filename, line_no, name, status);
            
            if (state->keep_going) {
                return status;
            }
            
            exit (EXIT_FAILURE);
        
        }
    
    } else {
        printf ("%s", lbuf.start);
    }
    
    return 0;

}

static int rule_run_command (const char *filename, unsigned long line_no, const char *name, char *p, char *q) {

    char *new_cmds, *s;
    int status = 0;
    
    int is_ignoring_errors = state->ignore_errors;
    int is_quiet = state->quiet;
    int should_execute = !state->dry_run;
    
    *q = '\0';
    
    new_cmds = xstrdup (p);
    *q = '\n';
    
    new_cmds = variable_expand_line (filename, line_no, new_cmds);
    s = new_cmds;
    
    while (isspace ((int) *s) || *s == '-' || *s == '@' || *s == '+') {
    
        if (*s == '@') {
            is_quiet = 1;
        }
        
        if (*s == '-') {
            is_ignoring_errors = 1;
        }
        
        if (*s == '+') {
            should_execute = 1;
        }
        
        s++;
    
    }
    
    if (!is_quiet) {
        printf ("%s\n", new_cmds);
    }
    
    if (should_execute) {
        status = pipe_command (filename, line_no, s, is_ignoring_errors, name);
    }
    
    free (new_cmds);
    return status;

}

static char *parse_command (char *text) {

    char *cwd = get_current_directory ();
    char *ret, *p;
    
    if (strncmp (text, "./", 2) && strncmp (text, "../", 3)) {
        return text;
    }
    
    while (1) {
    
        if (strncmp (text, "./", 2) && strncmp (text, "../", 3)) {
            break;
        }
        
        if (strncmp (text, "./", 2) == 0) {
            text += 2;
        } else if (strncmp (text, "../", 3) == 0) {
        
            text += 3;
            
            if ((p = strrchr (cwd, '/'))) {
                *p = '\0';
            }
        
        }
    
    }
    
    ret = xmalloc (strlen (cwd) + 1 + strlen (text) + 1);
    sprintf (ret, "%s/%s", cwd, text);
    
    return ret;

}

static int run_commands (const char *filename, unsigned long line_no, struct commands *cmds, char *name) {

    char *p = parse_command (cmds->text), *q;
    int error;
    
    while (1) {
    
        q = strchr (p, '\n');
        
        if (q != cmds->text) {
        
            while (q && q[-1] == '\\') {
                q = strchr (q + 1, '\n');
            }
        
        }
        
        if (!q) { break; };
        
        if ((error = rule_run_command (filename, line_no, name, p, q))) {
            return error;
        }
        
        p = q + 1;
    
    }
    
    return 0;

}

static int file_exists (char *name) {

    FILE *f;
    
    if (!(f = fopen (name, "r"))) {
        return 0;
    }
    
    fclose (f);
    return 1;

}

static char *find_target (char *target) {

    struct variable *vpath_var;
    char *vpath;
    
    if (file_exists (target)) {
        return target;
    }
    
    if (!(vpath_var = variable_find ("VPATH"))) {
        return 0;
    }
    
    vpath = variable_expand_line ("<command-line>", 1, xstrdup (vpath_var->value));
    
    while (vpath && *vpath) {
    
        char *vpath_part, *new_target;
        char saved_ch;
        
        while (*vpath && (isspace ((int) *vpath) || (*vpath == ';'))) {
            vpath++;
        }
        
        vpath_part = vpath;
        
        while (*vpath && !isspace ((int) *vpath) && *vpath != ';') {
            vpath++;
        }
        
        saved_ch = *vpath;
        *vpath = '\0';
        
        new_target = xmalloc (strlen (vpath_part) + 1 + strlen (target) + 1);
        strcpy (new_target, vpath_part);
        
        if (strchr (vpath_part, '\\')) {
            strcat (new_target, "\\");
        } else {
            strcat (new_target, "/");
        }
        
        strcat (new_target, target);
        *vpath = saved_ch;
        
        if (file_exists (new_target)) {
            return new_target;
        }
        
        free (new_target);
        
        if (!(vpath = strchr (vpath, ';'))) {
            break;
        }
        
        vpath++;
    
    }
    
    return 0;

}

static int rule_use (struct rule *r, char *name) {

    struct dep *dep;
    
    char *hash_name = 0, *filename = 0, *dot = 0;
    int ret;
    
    char *p, *star_name, *lesser_name;
    char *n2, *n3;
    
    CString str;
    cstr_new (&str);
    
    for (dep = r->deps; dep; dep = dep->next) {
    
        if ((p = strchr (dep->name, '%'))) {
        
            /* Replace the rule's '%' by the filename without extension. */
            n2 = xmalloc (strlen (dep->name) + strlen (name) + 1);
            strncat (n2, dep->name, p - dep->name);
            
            /*if (!(filename = strrchr (name, '/'))) {
                filename = strrchr (name, '\\');
            }
            
            if (!filename) {
                filename = name;
            } else {
                filename++;
            }*/
            
            filename = name;
            
            if ((dot = strrchr (filename, '.'))) {
                strncat (n2, filename, dot - filename);
            } else {
                strcat (n2, filename);
            }
            
            strcat (n2, p + 1);
            
            if (!(n3 = find_target (n2))) {
            
                if ((ret = rule_search_and_build (n2))) {
                
                    free (n2);
                    return ret;
                
                }
                
                cstr_cat (&str, n2, strlen (n2));
                free (n2);
            
            } else {
            
                free (n2);
                
                if ((ret = rule_search_and_build (n3))) {
                
                    free (n3);
                    return ret;
                
                }
                
                cstr_cat (&str, n3, strlen (n3));
                free (n3);
            
            }
            
            if (ret) { return ret; }
        
        } else {
        
            if (!(n3 = find_target (dep->name))) {
            
                if ((ret = rule_search_and_build (dep->name))) {
                    return ret;
                }
                
                cstr_cat (&str, dep->name, strlen (dep->name));
            
            } else {
            
                if ((ret = rule_search_and_build (n3))) {
                
                    free (n3);
                    return ret;
                
                }
                
                cstr_cat (&str, n3, strlen (n3));
            
            }
        
        }
        
        if (dep->next) {
            cstr_ccat (&str, ' ');
        }
    
    }
    
    cstr_ccat (&str, '\0');
    
    if (!r->cmds) {
    
        cstr_free (&str);
        return 0;
    
    }
    
    doing_inference_rule_commands = 0;
    
    if (r->deps) {
    
        dep = r->deps;
        
        if ((p = strchr (dep->name, '%'))) {
        
            /* Replace the rule's '%' by the filename without extension. */
            n2 = xmalloc (strlen (dep->name) + strlen (name) + 1);
            strncat (n2, dep->name, p - dep->name);
            
            /*if (!(filename = strrchr (name, '/'))) {
                filename = strrchr (name, '\\');
            }
            
            if (!filename) {
                filename = name;
            } else {
                filename++;
            }*/
            
            filename = name;
            
            if ((dot = strrchr (filename, '.'))) {
                strncat (n2, filename, dot - filename);
            } else {
                strcat (n2, filename);
            }
            
            strcat (n2, p + 1);
            
            if (!(lesser_name = find_target (n2))) {
                lesser_name = n2;
            } else {
                free (n2);
            }
        
        } else {
        
            if (!(lesser_name = find_target (dep->name))) {
                lesser_name = xstrdup (dep->name);
            }
        
        }
    
    } else {
        lesser_name = xstrdup ("");
    }
    
    star_name = xstrdup (name);
    
    if ((p = strrchr (star_name, '.'))) {
        *p = '\0';
    }
    
    if (!(filename = strrchr (name, '/'))) {
        filename = strrchr (name, '\\');
    }
    
    if (!filename) {
        filename = name;
    } else {
        filename++;
    }
    
    hash_name = xstrdup (filename);
    
    if ((dot = strrchr (hash_name, '.'))) {
        *dot = '\0';
    }
    
    variable_change ("@", xstrdup (name), VAR_ORIGIN_AUTOMATIC);
    variable_change ("<", lesser_name, VAR_ORIGIN_AUTOMATIC);
    variable_change ("%", hash_name, VAR_ORIGIN_AUTOMATIC);
    variable_change ("*", star_name, VAR_ORIGIN_AUTOMATIC);
    variable_change ("^", xstrdup (str.data), VAR_ORIGIN_AUTOMATIC);
    
    return run_commands (r->filename, r->line_no, r->cmds, name);

}

static int suffix_rule_use (struct suffix_rule *s, char *name) {

    char *lesser_name, *star_name;
    char *p;
    
    if (!s->cmds) { return 0; }
    doing_inference_rule_commands = 1;
    
    lesser_name = xmalloc (strlen (name) + strlen (s->first) + 1);
    memcpy (lesser_name, name, strlen (name) + 1);
    
    if ((p = strrchr (lesser_name, '.'))) {
        *p = '\0';
    }
    
    strcat (lesser_name, s->first);
    star_name = xstrdup (name);
    
    if ((p = strrchr (star_name, '.'))) {
        *p = '\0';
    }
    
    variable_change ("<", lesser_name, VAR_ORIGIN_AUTOMATIC);
    variable_change ("*", star_name, VAR_ORIGIN_AUTOMATIC);
    
    return run_commands (s->filename, s->line_no, s->cmds, name);

}

static int single_suffix_rule_use (struct suffix_rule *s, char *name) {

    char *lesser_name, *star_name;
    
    if (!s->cmds) { return 0; }
    doing_inference_rule_commands = 1;
    
    lesser_name = xmalloc (strlen (name) + strlen (s->first) + 1);
    strcpy (lesser_name, name);
    strcat (lesser_name, s->first);
    
    star_name = xstrdup (name);
    
    variable_change ("<", lesser_name, VAR_ORIGIN_AUTOMATIC);
    variable_change ("*", star_name, VAR_ORIGIN_AUTOMATIC);
    
    return run_commands (s->filename, s->line_no, s->cmds, name);

}

int rule_search_and_build (char *name) {

    struct rule *r;
    struct suffix_rule *s;
    
    char *suffix;
    char *new_name;
    
    if ((r = rule_find (name))) {
        return rule_use (r, name);
    }
    
    if ((suffix = strrchr (name, '.'))) {
    
        char *duplicate_name = xstrdup (name);
        variable_change ("@", xstrdup (duplicate_name), VAR_ORIGIN_AUTOMATIC);
        
        for (s = suffix_rules; s; s = s->next) {
        
            if (s->second && strcmp (suffix, s->second) == 0) {
            
                char *prereq_name, *p;
                char *new_name;
                
                prereq_name = xmalloc (strlen (duplicate_name) + strlen (s->first) + 1);
                sprintf (prereq_name, "%s", duplicate_name);
                
                if ((p = strrchr (prereq_name, '.'))) {
                    *p = '\0';
                }
                
                strcat (prereq_name, s->first);
                
                if (!(new_name = find_target (prereq_name))) {
                
                    free (prereq_name);
                    continue;
                
                }
                
                if (prereq_name == new_name) {
                
                    free (prereq_name);
                    break;
                
                }
                
                free (prereq_name);
                
                if (strlen (s->first) < strlen (s->second)) {
                    new_name = xrealloc (new_name, strlen (new_name) + strlen (s->second) - strlen (s->first) + 1);
                }
                
                if ((p = strrchr (new_name, '.'))) {
                    *p = '\0';
                }
                
                strcat (new_name, s->second);
                
                free (duplicate_name);
                duplicate_name = new_name;
                
                break;
            
            }
        
        }
        
        if (s) {
        
            int ret = suffix_rule_use (s, duplicate_name);
            
            free (duplicate_name);
            return ret;
        
        }
        
        free (duplicate_name);
    
    } else {
    
        variable_change ("@", xstrdup (name), VAR_ORIGIN_AUTOMATIC);
        
        for (s = suffix_rules; s; s = s->next) {
        
            if (!s->second) {
            
                char *prereq_name, *p;
                char *new_name;
                
                prereq_name = xmalloc (strlen (name) + strlen (s->first) + 1);
                strcpy (prereq_name, name);
                strcat (prereq_name, s->first);
                
                if (!(new_name = find_target (prereq_name))) {
                
                    free (prereq_name);
                    continue;
                
                }
                
                if (prereq_name != new_name) {
                    free (prereq_name);
                }
                
                p = new_name + strlen (new_name) - strlen (s->first);
                *p = '\0';
                
                single_suffix_rule_use (s, new_name);
                free (new_name);
                
                return 0;
            
            }
        
        }
    
    }
    
    new_name = find_target (name);
    
    if (new_name != name) {
        free (new_name);
    }
    
    if (!new_name) {
    
        fprintf (stderr, "%s: *** No rule to make target '%s'. Stop.\n", program_name, name);
        return 1;
    
    }
    
    return 0;

}

int main (int argc, char **argv) {

    char *cwd = 0, *makeflags;
    int ret;
    
    struct variable *makecmdgoals;
    unsigned long i;
    
    if (argc && *argv) {
    
        const char *p;
        program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = (p + 1);
        }
    
    }
    
    variables_init ();
    rules_init ();
    
    default_goal_var = variable_add (xstrdup (".DEFAULT_GOAL"), xstrdup (""), VAR_ORIGIN_FILE);
    variable_add (xstrdup ("OS"), xstrdup (os_name), VAR_ORIGIN_FILE);
    
    state = xmalloc (sizeof (*state));
    parse_args (argv, argc);
    
    if ((makeflags = getenv ("MAKEFLAGS"))) {
    
        char *ptr = xstrdup (makeflags), *temp;
        int offset = 0, quote, i;
        
        char **argv;
        int argc = 1;
        
        unsigned long len;
        
        for (i = 0; ptr[i]; i++) {
        
            if (isspace ((int) ptr[i])) {
                argc++;
            }
        
        }
        
        argv = xmalloc (sizeof (*argv) * (argc + 2));
        
        for (i = 0; ; i++) {
        
            if (!isspace ((int) ptr[i])) {
                break;
            }
        
        }
        
        argv[1] = ptr + i;
        
        argc = 1;
        quote = 0;
        
        while (ptr[i]) {
        
            ptr[i - offset] = ptr[i];
            
            if (quote) {
            
                if (ptr[i] == '\\' && (ptr[i + 1] == quote || ptr[i + 1] == '\\')) {
                
                    offset++;
                    i++;
                    
                    ptr[i - offset] = ptr[i];
                
                } else if (ptr[i] == quote) {
                
                    len = strlen (ptr + i + 1);
                    temp = xstrdup (ptr + i + 1);
                    
                    memmove (ptr + i, temp, len);
                    *(ptr + i + len) = '\0';
                    
                    quote = 0;
                    i--;
                
                }
                
                i++;
            
            } else if (ptr[i] == '\'' || ptr[i] == '"') {
            
                quote = ptr[i];
                
                len = strlen (ptr + i + 1);
                temp = xstrdup (ptr + i + 1);
                
                memmove (ptr + i, temp, len);
                *(ptr + i + len) = '\0';
            
            } else if (isspace ((int) ptr[i])) {
            
                ptr[i - offset] = '\0';
                argc++;
                
                for (i = i + 1; ; i++) {
                
                    if (!isspace ((int) ptr[i])) {
                        break;
                    }
                
                }
                
                argv[argc] = ptr + i - offset;
            
            } else {
                i++;
            }
        
        }
        
        if (argv[argc] != ptr + i - offset) {
        
            ptr[i - offset] = '\0';
            argc++;
        
        }
        
        argv[argc] = 0;
        parse_args (argv, argc);
        
        free (argv);
    
    }
    
    variable_add (xstrdup ("MAKE"), xstrdup (argv[0]), VAR_ORIGIN_FILE);
    
    if (state->nb_goals) {
    
        CString str;
        cstr_new (&str);

        for (i = 0; i < state->nb_goals; i++) {

            cstr_cat (&str, state->goals[i], strlen (state->goals[i]));
            
            if (i < state->nb_goals - 1) {
                cstr_ccat (&str, ' ');
            }

        }

        cstr_ccat (&str, '\0');
        variable_add (xstrdup ("MAKECMDGOALS"), xstrdup (str.data), VAR_ORIGIN_FILE);
    
    }
    
    variable_add (xstrdup ("SHELL"), xstrdup ("/bin/sh"), VAR_ORIGIN_FILE);
    
    if (state->nb_directories > 0) {
    
        char *arg;
        unsigned long i;
        
        size_t len = 0;
        
        cwd = xstrdup (get_current_directory ());
        state->path = xmalloc (strlen (cwd) + 2);

        len = sprintf (state->path, "%s/", cwd);
        
        for (i = 0; i < state->nb_directories; i++) {
        
            arg = state->directories[i];
            
            if (arg[0] != '/') {
            
                state->path = xrealloc (state->path, len + strlen (arg) + 2);
                
                len += sprintf (state->path + len, "%s/", arg);
                state->path[len] = '\0';
            
            } else {
            
                unsigned long len = strlen (arg);
                free (state->path);
                
                state->path = xmalloc (len + 2);
                len = sprintf (state->path, "%s/", arg);
            
            }
        
        }
        
        if (!directory_exists (state->path)) {
        
            fprintf (stderr, "%s: *** '%s': No such directory. Stop.\n", program_name, state->path);
            return EXIT_FAILURE;
        
        }
        
        if (!state->no_print) {
            fprintf (stderr, "%s: Entering directory '%s'\n", program_name, state->path);
        }
        
        if (!change_directory (state->path)) {
        
            fprintf (stderr, "%s: *** Failed to enter '%s'. Stop.\n", program_name, state->path);
            return EXIT_FAILURE;
        
        }
    
    }
    
    {
    
        char *path, *cwd = get_current_directory ();
        
        path = xmalloc (strlen ("CURDIR") + 4 + strlen (cwd) + 1);
        sprintf (path, "CURDIR ?= %s", cwd);
        
        parse_var_line ("<command-line>", 1, path, VAR_ORIGIN_FILE);
        free (path);
        
        path = xmalloc (strlen (".CURDIR") + 4 + strlen (cwd) + 1);
        sprintf (path, ".CURDIR ?= %s", cwd);
        
        parse_var_line ("<command-line>", 1, path, VAR_ORIGIN_FILE);
        free (path);
        
        /*variable_add (xstrdup ("CURDIR"), xstrdup (get_current_directory ()), VAR_ORIGIN_FILE);*/
    
    }
    
    if (state->nb_makefiles > 0) {
    
        char *path;
        unsigned long i;
        
        for (i = 0; i < state->nb_makefiles; i++) {
        
            path = state->makefiles[i];
            
            if ((ret = read_makefile (path))) {
            
                fprintf (stderr, "%s: *** Failed to read '%s'. Stop.\n", program_name, path);
                goto out;
            
            }
        
        }
    
    }
    
    if ((makecmdgoals = variable_find ("MAKECMDGOALS"))) {
    
        char *value = makecmdgoals->value, *goal, *p;
        
        while (*value) {
        
            if ((p = strchr (value, ' '))) {
                goal = xstrndup (value, p - value);
            } else {
                goal = xstrdup (value);
            }
            
            value = skip_whitespace (value + strlen (goal));
            
            ret = rule_search_and_build (goal);
            free (goal);
            
            if (ret && !state->keep_going) {
                goto out;
            }
        
        }
    
    } else {
    
        if (default_goal_var->value[0] == '\0') {
        
            fprintf (stderr, "%s: *** No targets. Stop.\n", program_name);
            
            ret = EXIT_FAILURE;
            goto out;
        
        }
        
        if ((ret = rule_search_and_build (default_goal_var->value))) {
        
            if (!state->keep_going) {
                goto out;
            }
        
        }
    
    }
    
    ret = EXIT_SUCCESS;
    
out:
    
    if (state->nb_directories > 0 && !state->no_print) {
    
        fprintf (stderr, "%s: Leaving directory '%s'\n", program_name, state->path);
        if (cwd) { change_directory (cwd); }
    
    }
    
    return ret;

}
