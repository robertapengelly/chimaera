/******************************************************************************
 * @file            read.c
 *****************************************************************************/
#include    <ctype.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    "command.h"
#include    "dep.h"
#include    "lib.h"
#include    "make.h"
#include    "read.h"
#include    "rule.h"
#include    "variable.h"

extern struct variable *default_goal_var;

struct linebuf {

    char *start, *memory;
    unsigned long size;
    
    const char *filename;
    unsigned long line_no;
    
    FILE *f;

};

static char *memory_fgets (char *str, int num, char **source_p) {

    char *source = *source_p;
    char *p = strchr (source, '\n');
    
    if (source[0] == '\0') {
        return 0;
    }
    
    if (p && p - source < num - 1) {
    
        memcpy (str, source, p - source + 1);
        str[p - source + 1] = '\0';
        
        *source_p += p - source + 1;
        return str;
    
    }
    
    if ((int) strlen (source) > num - 1) {
    
        memcpy (str, source, num - 1);
        str[num - 1] = '\0';
        
        *source_p += num - 1;;
        return str;
    
    }
    
    strcpy (str, source);
    
    *source_p += strlen (source);
    return str;

}

static long read_line (struct linebuf *lbuf) {

    long lines_read = 0;
    
    char *end = lbuf->start + lbuf->size;
    char *p = lbuf->start;
    
    while (lbuf->f ? fgets (p, end - p, lbuf->f) : memory_fgets (p, end - p, &(lbuf->memory))) {
    
        size_t offset;
        
        p += strlen (p);
        offset = p - lbuf->start;
        
        lines_read++;
        
        if (offset >= 2 && p[-1] == '\n' && p[-2] == '\r') {
        
            p[-2] = '\n';
            p[-1] = '\0';
            
            p--;
            offset--;
        
        }
        
        if (offset >= 2) {
        
            if (p[-1] == '\n' && p[-2] != '\\') {
            
                p[-1] = '\0';
                break;
            
            }
        
        } else if (offset >= 1) {
        
            if (p[-1] == '\n') {
            
                p[-1] = '\0';
                break;
            
            }
        
        }
        
        if (end - p >= 80) {
            continue;
        }
        
        lbuf->size *= 2;
        lbuf->start = xrealloc (lbuf->start, lbuf->size);
        
        p = lbuf->start + offset;
        end = lbuf->start + lbuf->size;
    
    }
    
    return lines_read;

}

static void remove_backslash_newlines (char *line) {

    char *in = line, *out = line;
    char *p;
    
    if (!(p = strchr (in, '\n'))) {
        return;
    }
    
    do {
    
        size_t out_line_len = p - in - 1;
        
        if (out != in) {
            memmove (out, in, out_line_len);
        }
        
        out += out_line_len;
        in = p + 1;
        
        while (isspace ((int) *in)) {
            in++;
        }
        
        *(out++) = ' ';
    
    } while ((p = strchr (in, '\n')));
    
    memmove (out, in, strlen (in) + 1);

}

static void remove_comment (char *line) {

    char *p;
    
    if ((p = strchr (line, '#'))) {
        *p = '\0';
    }

}

struct if_stack {

    struct if_stack *prev;
    
    int ignoring;
    int prev_ignoring;
    int has_else;

};

static struct if_stack *cur_if_stack = 0;

static void add_if_stack (void) {

    struct if_stack *if_stack = xmalloc (sizeof (*if_stack));
    
    if (cur_if_stack) {
        if_stack->prev_ignoring = cur_if_stack->ignoring;
    }
    
    if_stack->prev = cur_if_stack;
    cur_if_stack = if_stack;

}

static int include_makefile (const char *src_filename, unsigned long line_no, const char *filename, int bsd) {

    struct if_stack *saved_if_stack = cur_if_stack;
    char *path, *new_name;
    
    unsigned long i;
    cur_if_stack = 0;
    
    if (bsd) {
    
        char ch = *filename++, *end;
        
        if (ch != '<' && ch != '"') {
        
            fprintf (stderr, "%s: %s:%lu: *** .include filename must be delimited by '\"' or '<'. Stop.\n", program_name, src_filename, line_no);
            exit (EXIT_FAILURE);
        
        }
        
        if (ch == '<') {
        
            if (!(end = strrchr (filename, '>'))) {
            
                fprintf (stderr, "%s: %s:%lu: *** unclosed .include filename. '>' expected. Stop.\n", program_name, src_filename, line_no);
                exit (EXIT_FAILURE);
            
            }
        
        } else {
        
            if (!(end = strrchr (filename, '"'))) {
            
                fprintf (stderr, "%s: %s:%lu: *** unclosed .include filename. '\"' expected. Stop.\n", program_name, src_filename, line_no);
                exit (EXIT_FAILURE);
            
            }
        
        }
        
        *end = '\0';
    
    }
    
    if (!read_makefile (filename)) {
    
        cur_if_stack = saved_if_stack;
        return 0;
    
    }
    
    for (i = 0; i < state->nb_include_paths; i++) {
    
        path = state->include_paths[i];
        
        new_name = xmalloc (strlen (path) + strlen (filename) + 1);
        sprintf (new_name, "%s%s", path, filename);
        
        if (!read_makefile (new_name)) {
        
            cur_if_stack = saved_if_stack;
            
            free (new_name);
            return 0;
        
        }
        
        free (new_name);
    
    }
    
    fprintf (stderr, "%s: %s:%lu: *** failed to include '%s'. Stop.\n", program_name, src_filename, line_no, filename);
    exit (EXIT_FAILURE);
    
    return 1;       /* Needed for wcl */

}

static int read_lbuf (struct linebuf *lbuf, int set_default) {

    struct nameseq* filenames = 0;
    int ret;
    
    char *commands, *clean = 0, *depstr = 0, *q;
    size_t clean_size = 0, commands_idx = 0, commands_sz = 256;
    
    char *colon, *semicolonp, *commentp;
    long lines_read;
    
    unsigned long line_no = 1;
    commands = xmalloc (commands_sz + 1);
    
#define     record_waiting_files()                                              \
    do {                                                                        \
        if (filenames) {                                                        \
            record_files (lbuf->filename, line_no - 1, filenames, commands,     \
                commands_idx, depstr); filenames = 0;                           \
        }                                                                       \
        commands_idx = 0;                                                       \
    } while (0)
    
    while ((lines_read = read_line (lbuf))) {
    
        char *line = lbuf->start;
        int after_else = 0;
        
        char *p, *src, *dst, *comma, *arg1 = 0, *arg2 = 0;
        char ch;
        
        line_no = lbuf->line_no;
        lbuf->line_no += lines_read;
        
        if (*line == '\0') {
            continue;
        }
        
        if (strlen (line) + 1 > clean_size) {
        
            clean_size = strlen (line) + 1;
            
            free (clean);
            clean = xmalloc (clean_size);
        
        }
        
        strcpy (clean, line);
        
        remove_backslash_newlines (clean);
        remove_comment (clean);
        
        p = skip_whitespace (clean);
        
        if (*p == '\0') {
            continue;
        }
        
        /**
         * In command lines ifeq, etc. with space/tab before them
         * should be treated as real commands, not directives.
         */
        if (filenames && p != clean) {
            goto is_command;
        }
        
        if (strncmp (p, ".else", 5) == 0 || strncmp (p, "else", 4) == 0) {
        
            if (*p == '.') {
                p = skip_whitespace (p + 5);
            } else {
                p = skip_whitespace (p + 4);
            }
            
            if (!cur_if_stack) {
                fprintf (stderr, "%s: %s:%lu: extraneous 'else'\n", program_name, lbuf->filename, line_no);
            }
            
            if (strncmp (p, "ifeq", 4) == 0 || strncmp (p, "ifneq", 5) == 0 || strncmp (p, "ifdef", 5) == 0 || strncmp (p, "ifndef", 6) == 0) {
                after_else = 1;
            } else {
            
                if (*p) {
                    fprintf (stderr, "%s: %s:%lu: extraneous text after 'else' directive\n", program_name, lbuf->filename, line_no);
                }
                
                if (cur_if_stack->has_else) {
                
                    fprintf (stderr, "%s: %s:%lu: *** only one 'else' per conditional. Stop.\n", program_name, lbuf->filename, line_no);
                    exit (EXIT_FAILURE);
                
                }
                
                cur_if_stack->ignoring = (cur_if_stack->prev_ignoring || !cur_if_stack->ignoring);
                cur_if_stack->has_else = 1;
                
                continue;
            
            }
        
        }
        
        if (strncmp (p, "ifeq", 4) == 0 || strncmp (p, "ifneq", 5) == 0) {
        
            int ifneq;
            
            if (strncmp (p, "ifeq", 4) == 0) {
            
                ifneq = 0;
                p += 4;
            
            } else {
            
                ifneq = 1;
                p += 5;
            
            }
            
            if (*p == '(' || *skip_whitespace (p) == '(') {
            
                q = skip_whitespace (skip_whitespace (p) + 1);
                
                if ((comma = strrchr (p, ','))) {
                
                    if (!isspace ((int) *p)) {
                    
                        fprintf (stderr, "%s: %s:%lu: *** missing separator (%s must be followed by whitespace). Stop.\n", program_name, lbuf->filename, line_no, ifneq ? "ifneq" : "ifeq");
                        exit (EXIT_FAILURE);
                    
                    }
                    
                    arg1 = p = q;
                    
                    if (!(q = strrchr (p, ')')) || q < comma) {
                        goto ifeq_invalid_syntax;
                    }
                    
                    *comma = '\0';
                    *q = '\0';
                    
                    for (q = comma; q > p && isspace ((int) *(q - 1));) {
                        *--q = '\0';
                    }
                    
                    for (p = comma + 1; isspace ((int) *p);) {
                        p++;
                    }
                    
                    arg2 = p;
                    
                    while (*p != '\0') {
                        p++;
                    }
                
                } else {
                
                    fprintf (stderr, "%s: %s:%lu: currently only ifeq (arg,arg) is supported\n", program_name, lbuf->filename, line_no);
                    exit (EXIT_FAILURE);
                
                }
            
            } else {
            
                if (!*skip_whitespace (p)) {
                    goto ifeq_invalid_syntax;
                }
                
                if (!isspace ((int) *p)) {
                
                    fprintf (stderr, "%s: %s:%lu: *** missing separator (%s must be followed by whitespace). Stop.\n", program_name, lbuf->filename, line_no, ifneq ? "ifneq" : "ifeq");
                    exit (EXIT_FAILURE);
                
                }
                
                p = skip_whitespace (p);
                
                if (*p == '"' || *p == '\'') {
                
                    ch = *p++;
                    arg1 = p;
                    
                    while (*p != ch) {
                    
                        if (*p == '\0') {
                            goto ifeq_invalid_syntax;
                        }
                        
                        p++;
                    
                    }
                    
                    *p = '\0';
                    p = skip_whitespace (p + 1);
                    
                    if (*p != '"' && *p != '\'') {
                        goto ifeq_invalid_syntax;
                    }
                    
                    ch = *p++;
                    arg2 = p;
                    
                    while (*p != ch) {
                    
                        if (*p == '\0') {
                            goto ifeq_invalid_syntax;
                        }
                        
                        p++;
                    
                    }
                    
                    *p++ = '\0';
                
                }
            
            }
            
            p = skip_whitespace (p);
            
            if (*p || !arg1 || !arg2) {
                fprintf (stderr, "%s: %s:%lu: extraneous text after '%s' directive\n", program_name, lbuf->filename, line_no, ifneq ? "ifneq" : "ifeq");
            }
            
            p = variable_expand_line (lbuf->filename, line_no, xstrdup (arg1));
            q = variable_expand_line (lbuf->filename, line_no, xstrdup (arg2));
            
            if (after_else) {
                cur_if_stack->prev_ignoring |= !cur_if_stack->ignoring;
            } else {
                add_if_stack ();
            }
            
            if (cur_if_stack->prev_ignoring) {
                cur_if_stack->ignoring = 1;
            } else {
            
                int is_equal = (strcmp (p, q) == 0);
                cur_if_stack ->ignoring = is_equal ^ (!ifneq);
            
            }
            
            free (p);
            free (q);
            
            continue;
            
        ifeq_invalid_syntax:
            
            fprintf (stderr, "%s: %s:%lu: *** invalid syntax in conditional. Stop.", program_name, lbuf->filename, line_no);
            exit (EXIT_FAILURE);
        
        }
        
        if (strncmp (p, ".ifdef", 6) == 0 || strncmp (p, "ifdef", 5) == 0 || strncmp (p, ".ifndef", 7) == 0 || strncmp (p, "ifndef", 6) == 0) {
        
            struct variable *var;
            int ifndef;
            
            if (*p == '.') {
                p++;
            }
            
            if (strncmp (p, "ifdef", 5) == 0) {
            
                ifndef = 0;
                p += 5;
            
            } else {
            
                ifndef = 1;
                p += 6;
            
            }
            
            if (!isspace ((int) *p)) {
            
                fprintf (stderr, "%s: %s:%lu: %s must be followed by whitespace. Stop.", program_name, lbuf->filename, line_no, ifndef ? "ifndef" : "ifdef");
                exit (EXIT_FAILURE);
            
            }
            
            p = line = variable_expand_line (lbuf->filename, line_no, xstrdup (skip_whitespace (p)));
            
            for (; isspace ((int) *p);) {
                p++;
            }
            
            for (q = p + strlen (p); q > p && isspace ((int) *(q - 1));) {
                *--q = '\0';
            }
            
            var = variable_find (p);
            
            if (after_else) {
                cur_if_stack->prev_ignoring |= !cur_if_stack->ignoring;
            } else {
                add_if_stack ();
            }
            
            if (cur_if_stack->prev_ignoring) {
                cur_if_stack->ignoring = 1;
            } else {
            
                int is_defined = 0;
                
                if (var) {
                    is_defined = 1;
                }
                
                cur_if_stack->ignoring = is_defined ^ (!ifndef);
            
            }
            
            continue;
        
        }
        
        if (strncmp (p, ".endif", 6) == 0 || strncmp (p, "endif", 5) == 0) {
        
            if (*p == '.') {
                p = skip_whitespace (p + 6);
            } else {
                p = skip_whitespace (p + 5);
            }
            
            if (!cur_if_stack) {
                fprintf (stderr, "%s: %s:%lu: extraneous 'endif'\n", program_name, lbuf->filename, line_no);
            } else {
            
                struct if_stack *prev = cur_if_stack->prev;
                
                free (cur_if_stack);
                cur_if_stack = prev;
            
            }
            
            if (*p) {
                fprintf (stderr, "%s: %s:%lu: extraneous text after 'endif' directive\n", program_name, lbuf->filename, line_no);
            }
            
            continue;
        
        }
        
    is_command:
        
        if (cur_if_stack && cur_if_stack->ignoring) {
            continue;
        }
        
        line = clean;
        
        if (line[0] == ' ' || line[0] == '\t') {
        
            if (filenames) {
            
                while (line[0] == ' ' || line[0] == '\t') {
                    line++;
                }
                
                if (commands_idx + strlen (line) + 1 > commands_sz) {
                
                    commands_sz = (commands_idx + strlen (line) + 1) * 2;
                    commands = xrealloc (commands, commands_sz);
                
                }
                
                src = line;
                dst = &commands[commands_idx];
                
                for (; *src; src++, dst++) {
                
                    if (src[0] == '\n' && src[-1] == '\\' && src[1] == '\t') {
                    
                        *dst = *src;
                        
                        src++;
                        continue;
                    
                    }
                    
                    *dst = *src;
                
                }
                
                *dst = '\0';
                
                commands_idx += dst - &commands[commands_idx] + 1;
                commands[commands_idx - 1] = '\n';
                
                continue;
            
            }
        
        }
        
        if (strncmp (p, ".include", 8) == 0 || (strncmp (p, "include", 7) == 0 && (isspace ((int) p[7]) || p[7] == '\0'))) {
        
            int bsd = 0;
            
            if (*p == '.') {
            
                bsd = 1;
                p++;
            
            }
            
            p = skip_whitespace (p + 7);
            
            for (q = p + strlen (p); q > p && isspace ((int) q[-1]); q--) {
                ;
            }
            
            *q = '\0';
            p = line = variable_expand_line (lbuf->filename, line_no, xstrdup (p));
            
            while (1) {
            
                char saved_ch;
                
                for (; isspace ((int) *p); p++) {
                    ;
                }
                
                for (q = p; *q && !isspace ((int) *q); q++) {
                    ;
                }
                
                if (q == p) {
                    break;
                }
                
                saved_ch = *q;
                *q = '\0';
                
                if ((ret = include_makefile (lbuf->filename, line_no, p, bsd))) {
                    return ret;
                }
                
                *q = saved_ch;
                
                p = q;
            
            }
            
            free (line);
            continue;
        
        }
        
        if (strchr (p, '=')) {
        
            record_waiting_files ();
            
            parse_var_line (lbuf->filename, line_no, p, VAR_ORIGIN_FILE);
            continue;
        
        }
        
        if (*p == '$') {
            line = variable_expand_line (lbuf->filename, line_no, xstrdup (p));;
        }
        
        record_waiting_files ();
        
        semicolonp = strchr (line, ';');
        commentp = strchr (line, '#');
        
        if (commentp && semicolonp && (commentp < semicolonp)) {
        
            *commentp = '\0';
            semicolonp = 0;
        
        } else if (semicolonp) {
            *(semicolonp++) = '\0';
        }
        
        remove_backslash_newlines (line);
        line = variable_expand_line (lbuf->filename, line_no, xstrdup (line));
        
        if (!(colon = strchr (line, ':'))) {
        
            if (*(p = skip_whitespace (line))) {
                fprintf (stderr, "%s: %s:%lu: missing ':' in rule line!\n", program_name, lbuf->filename, line_no);
            }
            
            free (line);
            continue;
        
        }
        
        *colon = '\0';
        
        if (!*line) {
        
            /* Free the current line. */
            free (line);
            
            /* Make a fake all target. */
            line = xstrdup ("all:");
            
            /* Re-get the colon. */
            *(colon = strchr (line, ':')) = '\0';
        
        }
        
        filenames = parse_nameseq (line, sizeof (*filenames));
        depstr = xstrdup (colon + 1);
        
        free (line);
        
        if (semicolonp) {
        
            if (commands_idx + strlen (semicolonp) + 1 > commands_sz) {
            
                commands_sz = (commands_idx + strlen (semicolonp) + 1) * 2;
                commands = xrealloc (commands, commands_sz);
            
            }
            
            memcpy (&(commands[commands_idx]), semicolonp, strlen (semicolonp) + 1);
            commands_idx += strlen (semicolonp) + 1;
        
        }
        
        if (set_default && default_goal_var->value[0] == '\0') {
        
            struct nameseq *ns;
            
            for (ns = filenames; ns; ns = ns->next) {
            
                if ((ns->name[0] == '.') && strchr (ns->name, '\\') == 0 && strchr (ns->name, '/') == 0) {
                    continue;
                }
                
                free (default_goal_var->value);
                
                default_goal_var->value = xstrdup (ns->name);
                break;
            
            }
        
        }
    
    }
    
    record_waiting_files ();
    
    if (*(skip_whitespace (lbuf->start))) {
        line_no++;
    }
    
    free (clean);
    free (commands);
    
    if (cur_if_stack) {
    
        struct if_stack *prev;
        
        for (; cur_if_stack; cur_if_stack = prev) {
        
            prev = cur_if_stack->prev;
            free (cur_if_stack);
        
        }
        
        fprintf (stderr, "%s: %s:%lu: *** missing 'endif'. Stop.\n", program_name, lbuf->filename, line_no);
        exit (EXIT_FAILURE);
    
    }
    
    return 0;

}

int read_makefile (const char *filename) {

    struct linebuf lbuf;
    struct variable *makefile_list;
    
    char *new_value;
    int ret;
    
    if (strcmp (filename, "-") == 0) {
    
        filename = "<stdin>";
        lbuf.f = stdin;
    
    } else if (!(lbuf.f = fopen (filename, "r"))) {
        return 1;
    }
    
    lbuf.size = 256;
    
    lbuf.filename = filename;
    lbuf.line_no = 1;
    
    lbuf.start = xmalloc (lbuf.size);
    
    if ((makefile_list = variable_find ("MAKEFILE_LIST"))) {
    
        unsigned long old_len = strlen (makefile_list->value);
        
        new_value = xmalloc (old_len + 1 + strlen (filename) + 1);
        sprintf (new_value, "%s %s", makefile_list->value, filename);
        
        variable_change ("MAKEFILE_LIST", new_value, VAR_ORIGIN_FILE);
    
    } else {
    
        new_value = xmalloc (strlen (filename) + 1);
        sprintf (new_value, "%s", filename);
        
        variable_change ("MAKEFILE_LIST", new_value, VAR_ORIGIN_FILE);
    
    }
    
    ret = read_lbuf (&lbuf, 1);
    free (lbuf.start);
    
    if (lbuf.f != stdin) {
        fclose (lbuf.f);
    }
    
    return ret;

}

void read_memory_makefile (const char *filename, unsigned long line_no, char *memory) {

    struct if_stack *saved_if_stack;
    struct linebuf lbuf;
    
    lbuf.size = 256;
    lbuf.f = 0;
    
    lbuf.start = xmalloc (lbuf.size);
    lbuf.memory = memory;
    
    lbuf.filename = filename;
    lbuf.line_no = line_no;
    
    saved_if_stack = cur_if_stack;
    cur_if_stack = 0;
    
    read_lbuf (&lbuf, 1);
    free (lbuf.start);
    
    cur_if_stack = saved_if_stack;

}

void *parse_nameseq (char *line, size_t size) {

    struct nameseq *start = 0;
    struct nameseq **pp = &start;
    
    char *p, *temp;
    temp = xmalloc (strlen (line) + 1);
    
#define     add_nameseq(_name)                              \
    do {                                                    \
        *pp = xmalloc (size);                               \
        (*pp)->name = xstrdup (_name);                      \
        pp = &((*pp)->next);                                \
    } while (0)
    
    p = line;
    
    while (1) {
    
        char *p2;
        
        while (isspace ((int) *p)) {
            p++;
        }
        
        if (*p == '\0') {
            break;
        }
        
        p2 = p;
        
        while (*p2 && !isspace ((int) *p2)) {
            p2++;
        }
        
        memcpy (temp, p, p2 - p);
        temp[p2 - p] = '\0';
        
        add_nameseq (temp);
        p = p2;
    
    }
    
#undef      add_nameseq
    
    free (temp);
    return start;

}

void record_files (const char *filename, unsigned long line_no, struct nameseq *filenames, char *commands, size_t commands_idx, char *depstr) {

    struct commands *commands_p;
    
    struct dep *deps;
    struct nameseq *ns, *old_ns;
    
    if (commands_idx > 0) {
    
        commands_p = xmalloc (sizeof (*commands_p));
        
        commands_p->text = xstrndup (commands, commands_idx);
        commands_p->len = commands_idx;
    
    } else {
        commands_p = 0;
    }
    
    if (depstr) {
        deps = parse_nameseq (depstr, sizeof (*deps));
    } else {
        deps = 0;
    }
    
    for (ns = filenames, old_ns = 0; ns; old_ns = ns, ns = ns->next, free (old_ns->name), free (old_ns)) {
    
        if (ns->name[0] == '.' && !strchr (ns->name, '\\') && !strchr (ns->name, '/')) {
            rule_add_suffix (filename, line_no - 1, ns->name, commands_p);
        } else {
            rule_add (filename, line_no - 1, ns->name, deps, commands_p);
        }
    
    }
    
    free (depstr);

}
