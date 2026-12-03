/******************************************************************************
 * @file            variable.c
 *****************************************************************************/
#include    <ctype.h>
#include    <stdlib.h>
#include    <string.h>

#include    <stdio.h>

#include    "cstr.h"
#include    "hashtab.h"
#include    "lib.h"
#include    "make.h"
#include    "read.h"
#include    "report.h"
#include    "variable.h"

struct linebuf {

    char *start;
    unsigned long size;
    
    FILE *f;

};

struct builtin_function {

    const char *name;
    char *(*func) (const char *filename, unsigned long line_no, char *input);

};

static char *func_eval (const char *filename, unsigned long line_no, char *input) {

    read_memory_makefile (filename, line_no, input);
    return 0;

}

static char *func_dir (const char *filename, unsigned long line_no, char *input) {

    char *p;
    
    (void) filename;
    (void) line_no;
    
    if ((p = strrchr (input, '/')) || (p = strrchr (input, '\\'))) {
        return xstrndup (input, (p + 1) - input);
    }
    
    return xstrdup ("./");

}

static char *func_error (const char *filename, unsigned long line_no, char *input) {

    fprintf (stderr, "%s: %s:%lu: *** %s. Stop.\n", program_name, filename, line_no, input);
    exit (EXIT_FAILURE);
    
    return 0;       /* Needed by wcl */

}

static char *func_filter_out (const char *filename, unsigned long line_no, char *input) {

    char *filter, *goals;
    char *goal, *p;
    
    CString str;
    cstr_new (&str);
    
    (void) filename;
    (void) line_no;
    
    filter = xstrdup (input);
    
    if (!(goals = strstr (filter, ",")) || !goals[0]) {
        return 0;
    }
    
    *goals++ = 0;
    
    filter = skip_whitespace (filter);
    goals = skip_whitespace (goals);
    
    for (;;) {
    
        if ((p = strchr (goals, ' '))) {
        
            goal = xstrndup (goals, p - goals);
            
            if (!strstr (filter, goal)) {
                cstr_cat (&str, goal, strlen (goal));
            }
            
            free (goal);
            goals = skip_whitespace (p);
        
        } else {
        
            goal = xstrdup (goals);
            
            if (!strstr (filter, goal)) {
                cstr_cat (&str, goal, strlen (goal));
            }
            
            free (goal);
            break;
        
        }
    
    }
    
    cstr_ccat (&str, '\0');
    return xstrdup (str.data);

}

static char *func_lastword (const char *filename, unsigned long line_no, char *input) {

    char *temp = xstrdup (input);
    char *p;
    
    (void) filename;
    (void) line_no;
    
    if ((p = strrchr (temp, ' '))) {
        return p + 1;
    }
    
    return temp;

}

static char *func_subst (const char *filename, unsigned long line_no, char *input) {

    char *src, *dst, *new_body, *old_body, *p;
    unsigned long size, pos, l, dst_len, src_len;
    
    (void) filename;
    (void) line_no;
    
    src = skip_whitespace (input);
    
    if (!(dst = strstr (src, ",")) || !dst[0]) {
        return 0;
    }
    
    *dst++ = 0;
    
    if (!(old_body = strstr (dst, ",")) || !old_body[0]) {
        return 0;
    }
    
    *old_body++ = 0;
    
    if (!*src) {
        return xstrdup ("");
    }
    
    size = 16 + strlen (old_body);
    new_body = xmalloc (size);
    
    dst_len = strlen (dst);
    src_len = strlen (src);
    
    pos = 0;
    
    while (*old_body) {
    
        if ((p = strstr (old_body, src))) {
        
            l = p - old_body;
            
            if (l + dst_len + 1 >= size - pos) {
            
                size += l + dst_len + 1 + strlen (old_body);
                new_body = xrealloc (new_body, size);
            
            }
            
            memcpy (new_body + pos, old_body, l);
            pos += l;
            
            memcpy (new_body + pos, dst, dst_len + 1);
            pos += dst_len;
            
            old_body = p + src_len;
        
        } else {
        
            if (strlen (old_body) >= size - pos) {
            
                size += strlen (old_body) + size - pos + 1;
                new_body = xrealloc (new_body, size);
            
            }
            
            memcpy (new_body + pos, old_body, strlen (old_body) + 1);
            break;
        
        }
    
    }
    
    return new_body;

}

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

static char *func_shell (const char *filename, unsigned long line_no, char *input) {

    int pipefd[2], pid, status;
    char *p, ch;
    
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
                    
                        if (prog) { free (prog); }
                        prog = xstrdup (getenv ("SHELL"));
                        
                        internal = 1;
                        break;
                    
                    }
                
                }
            
            }
            
            if (internal) {
            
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
        
        fprintf (stderr, "%s: %s:%lu: %s: %s\n", program_name, filename, line_no, prog, strerror (errno));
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
    
    if (status) {
    
        char *p = (lbuf.start = skip_whitespace (lbuf.start));
        if (*p != '\0') { fprintf (stderr, "%s\n", p); }
        
        exit (EXIT_FAILURE);
    
    }
    
    p = lbuf.start;
    
    while ((ch = *p)) {
    
        if (ch == '\n' || ch == '\r') {
            *p = ' ';
        }
        
        p++;
    
    }
    
    if (isspace ((int) *(p - 1))) {
        *(p - 1) = '\0';
    }
    
    return lbuf.start;

}

static struct builtin_function builtin_functions[] ={

    {   "error",        &func_error         },
    {   "filter-out",   &func_filter_out    },
    {   "lastword",     &func_lastword      },
    
    {   "dir",          &func_dir           },
    {   "eval",         &func_eval          },
    {   "shell",        &func_shell         },
    {   "subst",        &func_subst         },
    
    {   0,              0                   }

};

static struct hashtab hashtab_builtin = { 0 };
static struct hashtab hashtab_vars = { 0 };

static struct builtin_function *find_builtin_function (const char *name) {

    struct hashtab_name *key;
    
    if ((key = hashtab_get_key (&hashtab_builtin, name))) {
        return hashtab_get (&hashtab_builtin, key);
    }
    
    return 0;

}

static char *variable_suffix_replace (char *body, const char *from_s, const char *to_s) {

    char *new_body = xstrdup (body);
    char *p;
    
    while ((p = strstr (new_body, from_s))) {
    
        if (strlen (from_s) == strlen (to_s)) {
            memcpy (p, to_s, strlen (to_s));
        } else if (strlen (from_s) > strlen (to_s)) {
        
            size_t rem = strlen (from_s) - strlen (to_s);
            memcpy (p, to_s, strlen (to_s));
            
            while (rem--) {
                p[strlen (to_s) + rem] = ' ';
            }
        
        } else {
        
            size_t rem = strlen (to_s) - strlen (from_s);
            
            new_body = xrealloc (new_body, strlen (new_body) + rem + 1);
            memmove (p + rem, p, strlen (p) + 1);
            memcpy (p, to_s, strlen (to_s));
        
        }
    
    }
    
    return new_body;

}

struct variable *variable_add (char *name, char *value, enum variable_origin origin) {

    struct hashtab_name *key;
    struct variable *var;
    
    if (!(key = hashtab_alloc_name (name))) {
    
        report_at (program_name, 0, REPORT_ERROR, "failed to allocate memory for name '%s'", name);
        exit (EXIT_FAILURE);
    
    }
    
    var = xmalloc (sizeof (*var));
    var->flavor = VAR_FLAVOR_RECURSIVELY_EXPANDED;
    var->name = name;
    var->origin = origin;
    var->value = value;
    
    if (hashtab_put (&hashtab_vars, key, var)) {
    
        report_at (program_name, 0, REPORT_FATAL_ERROR, "failed to insert variable '%s' into hashtab", var->name);
        exit (EXIT_FAILURE);
    
    }
    
    return var;

}

struct variable *variable_change (char *name, char *value, enum variable_origin origin) {

    struct variable *var;
    
    if (!(var = variable_find (name))) {
        return variable_add (xstrdup (name), value, origin);
    }
    
    switch (origin) {
    
        case VAR_ORIGIN_AUTOMATIC:
        case VAR_ORIGIN_COMMAND_LINE:
        
            break;
        
        case VAR_ORIGIN_FILE:
        
            if (var->origin == VAR_ORIGIN_FILE) {
                break;
            }
            
            free (value);
            return 0;
    
    }
    
    free (var->value);
    
    var->value = value;
    var->origin = origin;
    
    return var;

}

struct variable *variable_find (char *name) {

    struct hashtab_name *key;
    
    if (!(key = hashtab_get_key (&hashtab_vars, name))) {
        return 0;
    }
    
    return hashtab_get (&hashtab_vars, key);

}

char *variable_expand_line (const char *filename, unsigned long line_no, char *line) {

    size_t pos = 0;
    
    while (line[pos]) {
    
        if (line[pos] == '$' || (line[pos] == '%' && variable_find ("%"))) {
        
            char *new, *replacement = "";
            char *p_after_variable;
            
            struct variable *var = 0;
            char *alloc_replacement = 0;
            
            struct builtin_function *func;
            char saved_ch;
            
            if (line[pos] == '%') {
            
                var = variable_find ("%");
                p_after_variable = line + pos + 1;
            
            } else if (line[pos + 1] == '$') {
            
                p_after_variable = line + pos + 2;
                pos += 1;
            
            } else if (line[pos + 1] == '(' || line[pos + 1] == '{') {
            
                char *body = line + pos + 2;
                char *q = body, *content;
                
                int paren_inbalance = 1;
                char opening_paren = line[pos + 1];
                
                while (paren_inbalance) {
                
                    if (*q == opening_paren) {
                        paren_inbalance++;
                    } else if (*q == ')' && opening_paren == '(') {
                        paren_inbalance--;
                    } else if (*q == '}' && opening_paren == '{') {
                        paren_inbalance--;
                    } else if (*q == '\0') {
                    
                        fprintf (stderr, "%s: *** unterminated variable reference. Stop.\n", program_name);
                        exit (EXIT_FAILURE);
                    
                    }
                    
                    q++;
                
                }
                
                q--;
                
                p_after_variable = q + 1;
                content = variable_expand_line (filename, line_no, xstrndup (body, q - body));
                
                for (q = content; *q && !isspace ((int) *q);) {
                    q++;
                }
                
                saved_ch = *q;
                *q = '\0';
                
                func = find_builtin_function (content);
                *q = saved_ch;
                
                if (func) {
                
                    for (; isspace ((int) *q);) {
                        q++;
                    }
                    
                    /*if ((alloc_replacement = func->func (filename, line_no, q))) {
                    
                        new = xmalloc (pos + strlen (alloc_replacement) + 1);
                        
                        memcpy (new, line, pos);
                        memcpy (new + pos, alloc_replacement, strlen (alloc_replacement));
                        
                        free (alloc_replacement);
                        return new;
                    
                    }*/
                    
                    alloc_replacement = func->func (filename, line_no, q);
                
                } else if ((q = strchr (content, '='))) {
                
                    char *colon = strchr (content, ':');
                    
                    if (colon && colon != content && colon < q) {
                    
                        char *from, *to, *p;
                        *colon = '\0';
                        
                        var = variable_find (content);
                        
                        for (from = colon + 1; isspace ((int) *from); from++) {
                            ;
                        }
                        
                        for (p = q; p != from && isspace ((int) p[-1]); p--) {
                            ;
                        }
                        
                        *p = '\0';
                        
                        for (to = q + 1; isspace ((int) *to); to++) {
                            ;
                        }
                        
                        for (p = to + strlen (to); p != to && isspace ((int) p[-1]); p--) {
                            ;
                        }
                        
                        *p = '\0';
                        
                        if (*from && var) {
                            alloc_replacement = variable_suffix_replace (var->value, from, to);
                        }
                    
                    }
                
                } else {
                
                    if (state->env_override || strcmp (content, "PATH") == 0 || strcmp (content, "MAKEFLAGS") == 0) {
                    
                        if ((alloc_replacement = getenv (content))) {
                        
                            alloc_replacement = xstrdup (alloc_replacement);
                            goto got_value;
                        
                        }
                    
                    }
                    
                    var = variable_find (content);
                
                }
                
            got_value:
                
                free (content);
            
            } else if (line[pos + 1]) {
            
                char name[2] = { 0, 0 };
                
                p_after_variable = line + pos + 2;
                name[0] = line[pos + 1];
                
                var = variable_find (name);
            
            } else {
                p_after_variable = line + pos + 1;
            }
            
            if (var) {
                replacement = var->value;
            }
            
            if (alloc_replacement) {
                replacement = alloc_replacement;
            }
            
            new = xmalloc (pos + strlen (replacement) + strlen (p_after_variable) + 1);
            
            memcpy (new, line, pos);
            memcpy (new + pos, replacement, strlen (replacement));
            memcpy (new + pos + strlen (replacement), p_after_variable, strlen (p_after_variable) + 1);
            
            free (line);
            line = new;
            
            if (!alloc_replacement && var && var->flavor == VAR_FLAVOR_SIMPLY_EXPANDED) {
                pos += strlen (replacement);
            }
            
            if (alloc_replacement) {
                free (alloc_replacement);
            }
            
            continue;
            
        
        }
        
        pos++;
    
    }
    
    return line;

}

void parse_var_line (const char *filename, unsigned long line_no, char *line, enum variable_origin origin) {

    enum {
    
        VAR_ASSIGN,
        VAR_CONDITIONAL_ASSIGN,
        VAR_APPEND,
        VAR_SHELL
    
    } opt = VAR_ASSIGN;
    
    enum variable_flavor flavor = VAR_FLAVOR_RECURSIVELY_EXPANDED;
    struct variable *var;
    
    char *var_name, *new_value;
    char *equals_sign, *p;
    
    if (!(equals_sign = strchr (line, '='))) {
    
        fprintf (stderr, "+++ invalid variable definition!\n");
        return;
    
    }
    
    p = equals_sign;
    
    switch (p - line) {
    
        default:
        
            if (p[-1] == ':' && p[-2] == ':' && p[-3] == ':') {
            
                flavor = VAR_FLAVOR_IMMEDIATELY_EXPANDED;
                
                p -= 3;
                break;
            
            }
            
            /* fall through */
        
        case 2:
        
            if (p[-1] == ':' && p[-2] == ':') {
            
                flavor = VAR_FLAVOR_SIMPLY_EXPANDED;
                
                p -= 2;
                break;
            
            }
            
            /* fall through */
        
        case 1:
        
            if (p[-1] == ':') {
            
                flavor = VAR_FLAVOR_SIMPLY_EXPANDED;
                
                p--;
                break;
            
            }
            
            if (p[-1] == '?') {
            
                opt = VAR_CONDITIONAL_ASSIGN;
                
                p--;
                break;
            
            }
            
            if (p[-1] == '+') {
            
                opt = VAR_APPEND;
                
                p--;
                break;
            
            }
            
            if (p[-1] == '!') {
            
                opt = VAR_SHELL;
                
                p--;
                break;
            
            }
            
            break;
        
        case 0:
        
            break;
    
    }
    
    for (; p > line && isspace ((int) p[-1]); p--) {
        ;
    }
    
    var_name = variable_expand_line (filename, line_no, xstrndup (line, p - line));
    
    if (*var_name == '\0') {
    
        fprintf (stderr, "%s: *** empty variable name. Stop.\n", program_name);
        exit (EXIT_FAILURE);
    
    }
    
    var = variable_find (var_name);
    
    if (opt == VAR_CONDITIONAL_ASSIGN && var) {
    
        free (var_name);
        return;
    
    }
    
    for (p = equals_sign; isspace ((int) p[1]); p++) {
        ;
    }
    
    new_value = xstrdup (p + 1);
    
    if (opt == VAR_ASSIGN || opt == VAR_CONDITIONAL_ASSIGN) {
    
        switch (flavor) {
        
            case VAR_FLAVOR_RECURSIVELY_EXPANDED:
            
                break;
            
            case VAR_FLAVOR_SIMPLY_EXPANDED:
            
                new_value = variable_expand_line (filename, line_no, new_value);
                break;
            
            case VAR_FLAVOR_IMMEDIATELY_EXPANDED: {
            
                size_t dollar_count;
                char *temp, *p2;
                
                new_value = variable_expand_line (filename, line_no, new_value);
                
                for (dollar_count = 0, p = new_value; *p; p++) {
                
                    if (*p == '$') {
                        dollar_count++;
                    }
                
                }
                
                temp = xmalloc (strlen (new_value) + 1 + dollar_count);
                
                for (p = new_value, p2 = temp; *p; p++, p2++) {
                
                    *p2 = *p;
                    
                    if (*p == '$') {
                    
                        p2[1] = '$';
                        p2++;
                    
                    }
                    
                    *p2 = '\0';
                    
                    free (new_value);
                    new_value = temp;
                
                }
                
                break;
            
            }
        
        }
    
    } else if (opt == VAR_APPEND) {
    
        struct variable *var;
        
        if ((var = variable_find (var_name))) {
        
            char *temp = xstrdup (new_value);
            free (new_value);
            
            new_value = xmalloc (strlen (var->value) + 1 + strlen (temp) + 1);
            sprintf (new_value, "%s %s", var->value, temp);
            
            free (temp);
        
        }
    
    } else if (opt == VAR_SHELL) {
    
        char *temp = xstrdup (new_value);
        free (new_value);
        
        new_value = variable_expand_line (filename, line_no, func_shell (filename, line_no, temp));
        free (temp);
    
    }
    
    if (strcmp (var_name, "PATH") == 0) {
        setenv ("PATH", new_value, 1);
    } else if (strcmp (var_name, "MAKEFLAGS") == 0) {
        setenv ("MAKEFLAGS", new_value, 1);
    }
    
    if ((var = variable_change (var_name, new_value, origin))) {
        var->flavor = flavor;
    }
    
    free (var_name);

}

void variables_init (void) {

    struct builtin_function *builtin;
    struct hashtab_name *key;
    
    for (builtin = builtin_functions; builtin->name; builtin++) {
    
        if (!(key = hashtab_alloc_name (builtin->name))) {
            continue;
        }
        
        hashtab_put (&hashtab_builtin, key, builtin);
    
    }

}
