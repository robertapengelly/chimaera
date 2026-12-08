/******************************************************************************
 * @file            sh.c
 *****************************************************************************/
#include    <sys/stat.h>
#include    <sys/wait.h>

#include    <ctype.h>
#include    <errno.h>
#include    <dirent.h>
#include    <fcntl.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <termios.h>
#include    <time.h>
#include    <unistd.h>

#include    "hashtab.h"
#include    "lib.h"
#include    "ll.h"
#include    "sh.h"
#include    "vector.h"

static struct termios terminal_original_input = { 0 };

static int terminal_input_mode_changed = 0;
static int pipeline_child = 0;

#define     CAPACITY_INCREMENT          256

static char *command = 0;
static size_t command_capacity = 0, command_index = 0;

static struct hashtab hashtab_builtins = { 0 };
static int replace_char = 0;

struct sh_state *state = 0;
const char *program_name = 0;

static char *skip_whitespace (char *p) {

    while (isspace ((int) *p)) {
        p++;
    }
    
    return p;

}

static char *shell_word_end (char *p, int redirects) {

    char quote = 0;
    
    while (*p) {
    
        if (*p == '\\' && quote != '\'' && p[1]) {
        
            p += 2;
            continue;
        
        }
        
        if (quote) {
        
            if (*p == quote) {
                quote = 0;
            }
        
        } else if (*p == '\'' || *p == '"') {
            quote = *p;
        } else if (isspace ((int) *p) || (redirects && (*p == '>' || *p == '<'))) {
            break;
        }
        
        p++;
    
    }
    
    return p;

}

static char *parse_word_flags (char **p, uint8_t *quoted) {

    char *start, *read, *write;
    char quote = 0;
    
    read = skip_whitespace (*p);
    
    if (!*read) {
    
        *p = read;
        return 0;
    
    }
    
    start = write = read;
    
    while (*read && (quote || !isspace ((int) *read))) {
    
        if (*read == '\\' && quote != '\'' && read[1]) {
        
            if (quote == '"' && read[1] != '$' && read[1] != '`' && read[1] != '"' && read[1] != '\\' && read[1] != '\n') {
            
                if (quoted) {
                    quoted[write - start] = 1;
                }
                
                *write++ = *read++;
                continue;
            
            }
            
            read++;
            
            if (*read != '\n') {
            
                if (quoted) {
                    quoted[write - start] = 1;
                }
                
                *write++ = *read;
            
            }
            
            read++;
            continue;
        
        }
        
        if (quote) {
        
            if (*read == quote) {
                quote = 0;
                read++;
                continue;
            }
        
        } else if (*read == '\'' || *read == '"') {
        
            quote = *read++;
            continue;
        
        }
        
        if (quoted) {
            quoted[write - start] = quote != 0;
        }
        
        *write++ = *read++;
    
    }
    
    *p = *read ? read + 1 : read;
    
    *write = '\0';
    return start;

}

static char *parse_word (char **p) {
    return parse_word_flags (p, 0);
}

struct shell_variable {

    char *name, *value;
    struct shell_variable *next;

};

static struct shell_variable *shell_variables = 0;

static int shell_allexport = 0, shell_noglob = 0;
static int shell_errexit = 0, shell_nounset = 0, shell_noexec = 0;
static int shell_verbose = 0, shell_xtrace = 0, shell_interactive = 0;

static int shell_status = 0;
static pid_t shell_pid;

static size_t shell_loop_depth = 0, shell_loop_count = 0;
static int shell_loop_continue = 0;

static const char *shell_zero = "";
static char **shell_parameters = 0;

static size_t shell_parameter_count = 0;

static struct shell_option {

    char option;
    
    const char *name;
    int *enabled;

} shell_options[] = {

    {   'a',        "allexport",    &shell_allexport },
    {   'e',        "errexit",      &shell_errexit   },
    {   'f',        "noglob",       &shell_noglob    },
    {   'n',        "noexec",       &shell_noexec    },
    {   'u',        "nounset",      &shell_nounset   },
    {   'v',        "verbose",      &shell_verbose   },
    {   'x',        "xtrace",       &shell_xtrace    },
    {   0,          0,              0               }

};

static int set_parameters (char *word, char *next) {

    char **parameters = 0, **temp;
    size_t count = 0, i;
    
    while (word) {
    
        if (count >= SIZE_MAX / sizeof (*parameters) || !(temp = realloc (parameters, (count + 1) * sizeof (*parameters)))) {
            goto failed;
        }
        
        parameters = temp;
        
        if (!(parameters[count] = strdup (word))) {
            goto failed;
        }
        
        count++;
        word = parse_word (&next);
    
    }
    
    for (i = 0; i < shell_parameter_count; i++) {
        free (shell_parameters[i]);
    }
    
    free (shell_parameters);
    
    shell_parameters = parameters;
    shell_parameter_count = count;
    
    return 0;

failed:

    for (i = 0; i < count; i++) {
        free (parameters[i]);
    }
    
    free (parameters);
    return 1;

}

static int valid_variable_name (const char *name) {

    if (!isalpha ((unsigned char) *name) && *name != '_') {
        return 0;
    }
    
    for (name++; *name; name++) {
    
        if (!isalnum ((unsigned char) *name) && *name != '_') {
            return 0;
        }
    
    }
    
    return 1;

}

static struct shell_variable *find_variable (const char *name) {

    struct shell_variable *entry;
    
    for (entry = shell_variables; entry; entry = entry->next) {
    
        if (!strcmp (entry->name, name)) {
            return entry;
        }
    
    }
    
    return 0;

}

static struct shell_variable *create_variable (const char *name) {

    struct shell_variable *entry;
    
    if (!(entry = malloc (sizeof (*entry)))) {
        return 0;
    }
    
    if (!(entry->name = strdup (name))) {
    
        free (entry);
        return 0;
    
    }
    
    entry->value = 0;
    entry->next = shell_variables;
    
    shell_variables = entry;
    return entry;

}

static char *get_variable (const char *name) {

    struct shell_variable *entry;
    char *value;
    
    if ((value = getenv (name))) {
        return value;
    }
    
    entry = find_variable (name);
    return entry ? entry->value : 0;

}

static int set_variable (const char *name, const char *value, int exported) {

    struct shell_variable *entry = find_variable (name);
    char *copy;
    
    if (exported || shell_allexport || getenv (name) || (entry && !entry->value)) {
    
        if (setenv (name, value, 1)) {
            return 1;
        }
        
        if (entry) {
        
            free (entry->value);
            entry->value = 0;
        
        }
        
        return 0;
    
    }
    
    if (!(copy = strdup (value))) {
        return 1;
    }
    
    if (!entry && !(entry = create_variable (name))) {
    
        free (copy);
        return 1;
    
    }
    
    free (entry->value);
    entry->value = copy;
    
    return 0;

}

static int export_name (const char *name) {

    struct shell_variable *entry;
    
    if (getenv (name)) {
        return 0;
    }
    
    if ((entry = find_variable (name))) {
        return entry->value ? set_variable (name, entry->value, 1) : 0;
    }
    
    return !create_variable (name);

}

static void print_exports (void) {

    struct shell_variable *entry;
    
    const char *p, *equal;
    size_t i;
    
    for (i = 0; __environ[i]; i++) {
    
        p = __environ[i];
        
        if (!(equal = strchr (p, '='))) {
            continue;
        }
        
        printf ("export %.*s='", (int) (equal - p), p);
        
        for (p = equal + 1; *p; p++) {
        
            if (*p == '\'') {
                printf ("'\\''");
            } else {
                putchar (*p);
            }
        
        }
        
        printf ("'\n");
    
    }
    
    for (entry = shell_variables; entry; entry = entry->next) {
    
        if (!entry->value && !getenv (entry->name)) {
            printf ("export %s\n", entry->name);
        }
    
    }

}

struct variable_display {

    const char *name, *value;
    size_t length;

};

static int print_variables (void) {

    struct shell_variable *entry;
    struct variable_display *variables, temp;
    
    const char *p, *equal;
    
    size_t count = 0, i, j, length;
    int order;
    
    for (i = 0; __environ[i]; i++) {}
    count = i;
    
    for (entry = shell_variables; entry; entry = entry->next) {
    
        if (entry->value && !getenv (entry->name)) {
            count++;
        }
    
    }
    
    if (!count) {
        return 0;
    }
    
    if (count > SIZE_MAX / sizeof (*variables) || !(variables = malloc (count * sizeof (*variables)))) {
        return 1;
    }
    
    count = 0;
    
    for (i = 0; __environ[i]; i++) {
    
        if ((equal = strchr (__environ[i], '='))) {
        
            variables[count].name = __environ[i];
            variables[count].length = equal - __environ[i];
            variables[count++].value = equal + 1;
        
        }
    
    }
    
    for (entry = shell_variables; entry; entry = entry->next) {
    
        if (entry->value && !getenv (entry->name)) {
        
            variables[count].name = entry->name;
            variables[count].length = strlen (entry->name);
            variables[count++].value = entry->value;
        
        }
    
    }
    
    for (i = 1; i < count; i++) {
    
        temp = variables[i];
        j = i;
        
        while (j > 0) {
        
            length = variables[j - 1].length < temp.length ? variables[j - 1].length : temp.length;
            order = strncmp (variables[j - 1].name, temp.name, length);
            
            if (order < 0 || (!order && variables[j - 1].length <= temp.length)) {
                break;
            }
            
            variables[j] = variables[j - 1];
            j--;
        
        }
        
        variables[j] = temp;
    
    }
    
    for (i = 0; i < count; i++) {
    
        printf ("%.*s='", (int) variables[i].length, variables[i].name);
        
        for (p = variables[i].value; *p; p++) {
        
            if (*p == '\'') {
                printf ("'\\''");
            } else {
                putchar (*p);
            }
        
        }
        
        printf ("'\n");
    
    }
    
    free (variables);
    return 0;

}

struct builtin {

    const char *name;
    int (*handler) (const char *);

};

static struct vector vec_history = { 0 };
static char prompt[5010] = { 0 };

static struct builtin *find_builtin (const char *name);
static void create_prompt (void);

static int type_command (const char *name) {

    struct stat st;
    size_t len;
    
    char *path, *end, *file;
    int found;
    
    if (find_builtin (name)) {
        
        printf ("%s is a shell builtin\n", name);
        return 0;
    
    }
    
    if (strchr (name, '/') || strchr (name, '\\')) {
        
        if (!stat (name, &st) && S_ISREG (st.st_mode)) {
            
            printf ("%s is %s\n", name, name);
            return 0;
        
        }
        
    } else if ((path = get_variable ("PATH"))) {
        
        while (*path) {
            
            end = strchr (path, ':');
            len = end ? (size_t) (end - path) : strlen (path);
            
            if (len) {
                
                if (!(file = malloc (len + strlen (name) + 2))) {
                    return 1;
                }
                
                memcpy (file, path, len);
                file[len] = '/';
                strcpy (file + len + 1, name);
                
                found = !stat (file, &st) && S_ISREG (st.st_mode);
                
                if (found) {
                    printf ("%s is %s\n", name, file);
                }
                
                free (file);
                
                if (found) {
                    return 0;
                }
            
            }
            
            if (!end) {
                break;
            }
            
            path = end + 1;
        
        }
    
    }
    
    fprintf (stderr, "%s: not found\n", name);
    return 1;

}

static int loop_control (const char *p, int continuing) {

    char *copy, *next, *word, *end;
    size_t count = 1;
    
    if (!(copy = strdup (p))) {
        return 2;
    }
    
    next = copy;
    
    if ((word = parse_word (&next))) {
        
        if (*word == '+') {
            word++;
        }
        
        count = 0;
        
        for (end = word; isdigit ((unsigned char) *end); end++) {
            
            if (count > (SIZE_MAX - (size_t) (*end - '0')) / 10) {
                break;
            }
            
            count = count * 10 + (size_t) (*end - '0');
        
        }
        
        if (!count || *end || parse_word (&next)) {
            
            fprintf (stderr, "%s: invalid count\n", continuing ? "continue" : "break");
            free (copy);
            
            if (!shell_interactive) {
                exit (2);
            }
            
            return 2;
        
        }
    
    }
    
    free (copy);
    
    shell_loop_count = count < shell_loop_depth ? count : shell_loop_depth;
    shell_loop_continue = continuing;
    
    return 0;

}

/******************************************************************************
 * @function        handler_break
 *****************************************************************************/
static int handler_break (const char *p) {
    return loop_control (p, 0);
}

/******************************************************************************
 * @function        handler_cd
 *****************************************************************************/
int handler_cd (const char *p) {

    char *copy, *next, *path;
    
    if (!(copy = strdup (p ? p : ""))) {
        return 1;
    }
    
    next = copy;
    path = parse_word (&next);
    
    if (path && parse_word (&next)) {
    
        free (copy);
        return 1;
    
    }
    
    if (!path) {
    
        if (!(path = get_variable ("HOME")) || !*path) {
        
            fprintf (stderr, "cd: HOME not set or empty\n");
            
            free (copy);
            return 1;
        
        }
    
    }
    
    if (chdir (path) < 0) {
    
        printf ("cd: %s: Not a direcory\n", path);
        
        free (copy);
        return 1;
    
    }
    
    create_prompt ();
    
    free (copy);
    return 0;

}

/******************************************************************************
 * @function        handler_continue
 *****************************************************************************/
static int handler_continue (const char *p) {
    return loop_control (p, 1);
}

/******************************************************************************
 * @function        handler_echo
 *****************************************************************************/
int handler_echo (const char *p) {

    char *copy, *next, *word;
    int first = 1;
    
    if (!(copy = strdup (p))) {
        return 1;
    }
    
    next = copy;
    
    while ((word = parse_word (&next))) {
    
        if (!first) {
            printf (" ");
        }
        
        printf ("%s", word);
        first = 0;
    
    }
    
    printf ("\n");
    
    free (copy);
    return 0;

}

/******************************************************************************
 * @function        handler_exit
 *****************************************************************************/
int handler_exit (const char *p) {

    (void) p;
    exit (0);

}

/******************************************************************************
 * @function        handler_export
 *****************************************************************************/
int handler_export (const char *p) {

    char *copy, *next, *word, *equal;
    int ret = 0, options = 1;
    
    if (!(copy = strdup (p))) {
        return 1;
    }
    
    next = copy;
    word = parse_word (&next);
    
    if (!word) {
        print_exports ();
    }
    
    while (word) {
    
        if (options && !strcmp (word, "-p")) {
        
            if (parse_word (&next)) {
            
                fprintf (stderr, "export: unexpected operand after -p\n");
                ret = 1;
            
            } else {
                print_exports ();
            }
            
            break;
        
        }
        
        if (options && !strcmp (word, "--")) {
        
            options = 0;
            
            if (!(word = parse_word (&next))) {
                print_exports ();
            }
            
            continue;
        
        }
        
        options = 0;
        
        if ((equal = strchr (word, '='))) {
            *equal++ = '\0';
        }
        
        if (!valid_variable_name (word)) {
        
            fprintf (stderr, "export: %s: invalid name\n", word);
            ret = 1;
        
        } else if (equal ? set_variable (word, equal, 1) : export_name (word)) {
        
            fprintf (stderr, "export: %s: cannot export variable\n", word);
            ret = 1;
        
        }
        
        word = parse_word (&next);
    
    }
    
    free (copy);
    return ret;

}

/******************************************************************************
 * @function        handler_pwd
 *****************************************************************************/
int handler_pwd (const char *p) {

    char path[4096];
    
    if (!getcwd (path, sizeof (path))) {
        return 1;
    }
    
    printf ("%.*s\n", (int) sizeof (path), path);
    
    (void) p;
    return 0;

}

/******************************************************************************
 * @function        handler_set
 *****************************************************************************/
int handler_set (const char *p) {

    char *copy, *next, *word, *option;
    int ret = 0, enabled;
    
    struct shell_option *entry;
    
    if (!(copy = strdup (p))) {
        return 1;
    }
    
    next = copy;
    word = parse_word (&next);
    
    if (!word) {
        ret = print_variables ();
    }
    
    while (word) {
    
        if (!strcmp (word, "--")) {
        
            word = parse_word (&next);
            ret = set_parameters (word, next);
            break;
        
        }
        
        if (!strcmp (word, "-")) {
        
            shell_verbose = shell_xtrace = 0;
            
            if ((word = parse_word (&next))) {
                ret = set_parameters (word, next);
            }
            
            break;
        
        }
        
        if ((*word != '-' && *word != '+') || !word[1]) {
        
            ret = set_parameters (word, next);
            break;
        
        }
        
        enabled = *word == '-';
        
        for (option = word + 1; *option; option++) {
        
            if (*option == 'o' && !option[1]) {
            
                word = parse_word (&next);
                
                if (!word) {
                
                    for (entry = shell_options; entry->option; entry++) {
                    
                        if (enabled) {
                            printf ("%-12s %s\n", entry->name, *entry->enabled ? "on" : "off");
                        } else {
                            printf ("set %c%c\n", *entry->enabled ? '-' : '+', entry->option);
                        }
                    
                    }
                    
                    break;
                
                }
                
                for (entry = shell_options; entry->option && strcmp (entry->name, word); entry++) {}
                
                if (!entry->option) {
                
                    fprintf (stderr, "set: unsupported option '%s'\n", word);
                    ret = 1;
                
                } else {
                    *entry->enabled = enabled;
                }
                
                break;
            
            }
            
            for (entry = shell_options; entry->option && entry->option != *option; entry++) {}
            
            if (!entry->option) {
            
                fprintf (stderr, "set: unsupported option '%c'\n", *option);
                
                ret = 1;
                break;
            
            }
            
            *entry->enabled = enabled;
        
        }
        
        if (ret) {
            break;
        }
        
        word = parse_word (&next);
    
    }
    
    free (copy);
    return ret;

}

/******************************************************************************
 * @function        handler_shift
 *****************************************************************************/
int handler_shift (const char *p) {

    char *copy, *next, *word, *end;
    size_t count = 1, i;
    
    if (!(copy = strdup (p))) {
        return 1;
    }
    
    next = copy;
    
    if ((word = parse_word (&next))) {
    
        count = 0;
        
        for (end = word; isdigit ((unsigned char) *end); end++) {
        
            if (count > (SIZE_MAX - (size_t) (*end - '0')) / 10) {
                break;
            }
            
            count = count * 10 + (size_t) (*end - '0');
        
        }
        
        if (end == word || *end || parse_word (&next)) {
        
            fprintf (stderr, "shift: invalid count\n");
            free (copy);
            
            return 1;
        
        }
    
    }
    
    free (copy);
    
    if (count > shell_parameter_count) {
    
        fprintf (stderr, "shift: count exceeds positional parameters\n");
        return 1;
    
    }
    
    if (count) {
    
        for (i = 0; i < count; i++) {
            free (shell_parameters[i]);
        }
        
        shell_parameter_count -= count;
        memmove (shell_parameters, shell_parameters + count, shell_parameter_count * sizeof (*shell_parameters));
    
    }
    
    return 0;

}

static int test_integer (const char *word, long *value) {

    char *end;
    
    errno = 0;
    *value = strtol (word, &end, 10);
    
    if (end == word || errno == ERANGE) {
        return 0;
    }
    
    return !*skip_whitespace (end);

}

static int test_unary (const char *op, const char *word) {

    struct stat st;
    
    if (!strcmp (op, "-n")) {
        return !*word;
    }
    
    if (!strcmp (op, "-z")) {
        return *word != '\0';
    }
    
    if (strcmp (op, "-d") && strcmp (op, "-e") && strcmp (op, "-f") && strcmp (op, "-s")) {
        return 2;
    }
    
    if (stat (word, &st) < 0) {
        return 1;
    }
    
    if (!strcmp (op, "-d")) {
        return !S_ISDIR (st.st_mode);
    }
    
    if (!strcmp (op, "-f")) {
        return !S_ISREG (st.st_mode);
    }
    
    if (!strcmp (op, "-s")) {
        return st.st_size <= 0;
    }
    
    return 0;

}

static int test_binary (const char *left, const char *op, const char *right) {

    long a, b;
    
    if (!strcmp (op, "=")) {
        return strcmp (left, right) != 0;
    }
    
    if (!strcmp (op, "!=")) {
        return !strcmp (left, right);
    }
    
    if (strcmp (op, "-eq") && strcmp (op, "-ne") && strcmp (op, "-lt") && strcmp (op, "-le") && strcmp (op, "-gt") && strcmp (op, "-ge")) {
        return 2;
    }
    
    if (!test_integer (left, &a) || !test_integer (right, &b)) {
        return 2;
    }
    
    if (!strcmp (op, "-eq")) {
        return a != b;
    }
    
    if (!strcmp (op, "-ne")) {
        return a == b;
    }
    
    if (!strcmp (op, "-lt")) {
        return a >= b;
    }
    
    if (!strcmp (op, "-le")) {
        return a > b;
    }
    
    if (!strcmp (op, "-gt")) {
        return a <= b;
    }
    
    return a < b;

}

static int test_expression (char **words, size_t count) {

    int ret;
    
    if (!count) {
        return 1;
    }
    
    if (count == 1) {
        return !*words[0];
    }
    
    if (count == 3) {
    
        ret = test_binary (words[0], words[1], words[2]);
        
        if (ret != 2) {
            return ret;
        }
    
    }
    
    if (!strcmp (words[0], "!")) {
    
        ret = test_expression (words + 1, count - 1);
        return ret > 1 ? ret : !ret;
    
    }
    
    if (count == 2) {
        return test_unary (words[0], words[1]);
    }
    
    if (count > 2 && !strcmp (words[0], "(") && !strcmp (words[count - 1], ")")) {
        return test_expression (words + 1, count - 2);
    }
    
    return 2;

}

static int test_command (const char *p, int bracket) {

    char *copy, *next, *word;
    char **words = 0, **temp;
    
    size_t count = 0;
    int ret = 2;
    
    if (!(copy = strdup (p))) {
        return 2;
    }
    
    next = copy;
    
    while ((word = parse_word (&next))) {
    
        if (count >= SIZE_MAX / sizeof (*words) || !(temp = realloc (words, (count + 1) * sizeof (*words)))) {
            goto done;
        }
        
        words = temp;
        words[count++] = word;
    
    }
    
    if (bracket) {
    
        if (!count || strcmp (words[count - 1], "]")) {
        
            fprintf (stderr, "[: missing ]\n");
            goto done;
        
        }
        
        count--;
    
    }
    
    ret = test_expression (words, count);
    
    if (ret == 2) {
        fprintf (stderr, "%s: invalid expression\n", bracket ? "[" : "test");
    }

done:

    free (words);
    free (copy);
    
    return ret;

}

/******************************************************************************
 * @function        handler_test
 *****************************************************************************/
static int handler_test (const char *p) {
    return test_command (p, 0);
}

/******************************************************************************
 * @function        handler_lbrack
 *****************************************************************************/
static int handler_lbrack (const char *p) {
    return test_command (p, 1);
}

/******************************************************************************
 * @function        handler_type
 *****************************************************************************/
int handler_type (const char *p) {

    char *copy, *next, *name;
    int ret = 0;
    
    if (!(copy = strdup (p))) {
        return 1;
    }
    
    next = copy;
    
    while ((name = parse_word (&next))) {
    
        if (type_command (name)) {
            ret = 1;
        }
    
    }
    
    free (copy);
    return ret;

}

/* Builtin array. */
static struct builtin builtins[] = {

    {   "[",        &handler_lbrack     },
    {   "break",    &handler_break      },
    {   "cd",       &handler_cd         },
    {   "continue", &handler_continue   },
    {   "echo",     &handler_echo       },
    {   "exit",     &handler_exit       },
    {   "export",   &handler_export     },
    {   "pwd",      &handler_pwd        },
    {   "set",      &handler_set        },
    {   "shift",    &handler_shift      },
    {   "test",     &handler_test       },
    {   "type",     &handler_type       },
    {   0,          0                   }

};

/******************************************************************************
 * @function        install_builtins
 *****************************************************************************/
static void install_builtins (void) {

    struct builtin *entry;
    struct hashtab_name *key;
    
    for (entry = builtins; entry->name; entry++) {
    
        if (hashtab_get_key (&hashtab_builtins, entry->name)) {
        
            printf ("duplicate entry '%s'", entry->name);
            continue;
        
        }
        
        if (!(key = hashtab_alloc_name (entry->name))) {
        
            printf ("failed to allocate memory for '%s'", entry->name);
            continue;
        
        }
        
        hashtab_put (&hashtab_builtins, key, entry);
    
    }

}

/******************************************************************************
 * @function        find_builtin
 *****************************************************************************/
static struct builtin *find_builtin (const char *name) {

    struct hashtab_name *key;
    struct pp_cond_pseudo_op_entry *entry;
    
    if ((key = hashtab_get_key (&hashtab_builtins, name))) {
    
        if ((entry = hashtab_get (&hashtab_builtins, key))) {
            return (struct builtin *) entry;
        }
    
    }
    
    return 0;

}

struct completion_match {

    char *name;
    uint8_t type;

};

static int completion_tab_pending = 0;

/******************************************************************************
 * @function        completion_add
 *****************************************************************************/
static int completion_add (struct completion_match **matches, size_t *count, size_t *capacity, const char *name, uint8_t type) {

    struct completion_match *temp;
    char *copy;
    
    size_t i, next_capacity;
    
    for (i = 0; i < *count; i++) {
    
        if (!strcmp ((*matches)[i].name, name)) {
            return 1;
        }
    
    }
    
    if (*count == *capacity) {
    
        next_capacity = *capacity ? *capacity * 2 : 16;
        
        if (next_capacity < *capacity || next_capacity > SIZE_MAX / sizeof (**matches) || !(temp = realloc (*matches, next_capacity * sizeof (**matches)))) {
            return 0;
        }
        
        *matches = temp;
        *capacity = next_capacity;
    
    }
    
    if (!(copy = strdup (name))) {
        return 0;
    }
    
    (*matches)[*count].name = copy;
    (*matches)[*count].type = type;
    
    (*count)++;
    return 1;

}

/******************************************************************************
 * @function        completion_directory
 *****************************************************************************/
static int completion_directory (struct completion_match **matches, size_t *count, size_t *capacity, const char *directory, const char *prefix, int directories_only) {

    struct dirent *de;
    DIR *dir;
    
    size_t length = strlen (prefix);
    int success = 1;
    
    if (!(dir = opendir (directory))) {
        return 1;
    }
    
    while ((de = readdir (dir))) {
    
        if (!length && de->d_name[0] == '.') {
            continue;
        }
        
        if (strncmp (de->d_name, prefix, length)) {
            continue;
        }
        
        if (directories_only && de->d_type != DT_DIR) {
            continue;
        }
        
        if (!completion_add (matches, count, capacity, de->d_name, de->d_type)) {
        
            success = 0;
            break;
        
        }
    
    }
    
    closedir (dir);
    return success;

}

/******************************************************************************
 * @function        complete_command
 *****************************************************************************/
static void complete_command (void) {

    struct completion_match *matches = 0, entry;
    struct builtin *builtin;
    
    char *word, *directory = 0, *prefix, *path, *end, *part;
    char *replacement = 0, *new_command;
    
    size_t start, length, count = 0, capacity = 0, i, j, common, add, old_length;
    int first_word, directories_only, success = 1;
    
    uint8_t type = DT_UNKNOWN;
    
    if (!command) {
    
        if (!(command = malloc (CAPACITY_INCREMENT))) {
            return;
        }
        
        command_capacity = CAPACITY_INCREMENT;
        memset (command, 0, command_capacity);
    
    }
    
    start = command_index;
    
    while (start > 0 && !isspace ((int) command[start - 1])) {
        start--;
    }
    
    length = command_index - start;
    first_word = 1;
    
    for (i = 0; i < start; i++) {
    
        if (!isspace ((int) command[i])) {
        
            first_word = 0;
            break;
        
        }
    
    }
    
    directories_only = 0;
    
    if (!first_word && start >= 3 && !strncmp (command, "cd", 2) && isspace ((int) command[2])) {
        directories_only = 1;
    }
    
    if (!(word = strndup (command + start, length))) {
        return;
    }
    
    prefix = strrchr (word, '/');
    
    if (prefix) {
    
        prefix++;
        
        if (!(directory = strndup (word, prefix - word))) {
            success = 0;
        } else {
            success = completion_directory (&matches, &count, &capacity, directory, prefix, directories_only);
        }
    
    } else if (!first_word) {
    
        prefix = word;
        success = completion_directory (&matches, &count, &capacity, ".", prefix, directories_only);
    
    } else {
    
        prefix = word;
        
        for (builtin = builtins; builtin->name; builtin++) {
        
            if (!strncmp (builtin->name, prefix, length) && !completion_add (&matches, &count, &capacity, builtin->name, DT_REG)) {
            
                success = 0;
                break;
            
            }
        
        }
        
        path = get_variable ("PATH");
        
        while (success && path && *path) {
        
            end = strchr (path, ':');
            
            if (!(part = strndup (path, end ? (size_t) (end - path) : strlen (path)))) {
            
                success = 0;
                break;
            
            }
            
            success = completion_directory (&matches, &count, &capacity, *part ? part : ".", prefix, 0);
            free (part);
            
            if (!end) {
                break;
            }
            
            path = end + 1;
        
        }
    
    }
    
    if (!success || !count) {
        goto done;
    }
    
    for (i = 1; i < count; i++) {
    
        entry = matches[i];
        j = i;
        
        while (j > 0 && strcmp (matches[j - 1].name, entry.name) > 0) {
        
            matches[j] = matches[j - 1];
            j--;
        
        }
        
        matches[j] = entry;
    
    }
    
    common = strlen (matches[0].name);
    
    for (i = 1; i < count; i++) {
        
        for (j = 0; j < common && matches[0].name[j] && matches[i].name[j] == matches[0].name[j]; j++) {}
        common = j;
    
    }
    
    if (common < strlen (prefix)) {
        goto done;
    }
    
    add = common - strlen (prefix);
    type = count == 1 ? matches[0].type : DT_UNKNOWN;
    
    if (count == 1) {
        add += 1;
    }
    
    if (add) {
        
        if (!(replacement = malloc (add + 1))) {
            goto done;
        }
        
        memcpy (replacement, matches[0].name + strlen (prefix), common - strlen (prefix));
        
        if (count == 1) {
            replacement[add - 1] = type == DT_DIR ? '/' : ' ';
        }
        
        replacement[add] = '\0';
        old_length = strlen (command);
        
        if (old_length + add + 1 > command_capacity) {
        
            size_t new_capacity = command_capacity;
            
            while (new_capacity < old_length + add + 1) {
                new_capacity += CAPACITY_INCREMENT;
            }
            
            if (!(new_command = realloc (command, new_capacity))) {
                goto done;
            }
            
            command = new_command;
            command_capacity = new_capacity;
        
        }
        
        memmove (command + command_index + add, command + command_index, old_length - command_index + 1);
        memcpy (command + command_index, replacement, add);
        
        command_index += add;
        printf ("\r\033[2K%s%s", prompt, command);
        
        if (old_length + add > command_index) {
            printf ("\033[%zuD", old_length + add - command_index);
        }
        
        completion_tab_pending = 0;
    
    } else if (count > 1 && completion_tab_pending) {
    
        printf ("\n");
        
        for (i = 0; i < count; i++) {
            printf ("%s%s  ", matches[i].name, matches[i].type == DT_DIR ? "/" : "");
        }
        
        printf ("\n%s%s", prompt, command);
        old_length = strlen (command);
        
        if (old_length > command_index) {
            printf ("\033[%zuD", old_length - command_index);
        }
        
        completion_tab_pending = 0;
    
    } else if (count > 1) {
        completion_tab_pending = 1;
    }

done:

    free (replacement);
    free (directory);
    free (word);
    
    for (i = 0; i < count; i++) {
        free (matches[i].name);
    }
    
    free (matches);

}

/******************************************************************************
 * @function        add_character
 *****************************************************************************/
static void add_character (int ch) {

    size_t len = 0;
    
    if (ch == 127) {
    
        if (!command || command_index == 0) {
            return;
        }
        
        len = strlen (command);
        
        if (command_index < len) {
        
            char *p = command + command_index;
            size_t pos;
            
            memmove (p - 1, p, len - command_index + 1);
            pos = len - command_index;
            
            printf ("\r\033[2K%s%s", prompt, command);
            command_index--;
            
            printf ("\033[%zuD", pos);
            return;
        
        }
        
        command[--command_index] = '\0';
        
        printf ("\b \b");
        return;
    
    }
    
    if (command) {
        len = strlen (command);
    }
    
    if ((!replace_char && len + 1 >= command_capacity) || (command_index + 1 >= command_capacity)) {
    
        command_capacity += CAPACITY_INCREMENT;
        
        if (!(command = realloc (command, command_capacity))) {
        
            printf ("not enough memory for command\n");
            exit (1);
        
        }
        
        memset (command + len, 0, command_capacity - len);
    
    }
    
    if (!replace_char && command_index < len) {
    
        char *p = command + command_index;
        size_t pos;
        
        memmove (p + 1, p, len - command_index + 1);
        *p = ch;
        
        printf ("\r\033[2K%s%s", prompt, command);
        pos = len - command_index;
        
        printf ("\033[%zuD", pos);
        command_index++;
        
        return;
    
    }
    
    command[command_index++] = ch;
    
    if (command_index > len) {
        command[command_index] = '\0';
    }
    
    printf ("%c", ch);

}

/******************************************************************************
 * @function        create_prompt
 *****************************************************************************/
static void create_prompt (void) {

    char path[4096];
    size_t index = 0;
    
    memset (prompt, 0, sizeof (prompt));
    
    if (getcwd (path, sizeof (path))) {
        index = sprintf (prompt, "\x1b[94m[%.*s]\x1b[0m", (int) sizeof (path), path);
    }
    
    sprintf (prompt + index, " $ ");

}

/******************************************************************************
 * @function        initialize_terminal_input
 *****************************************************************************/
static void initialize_terminal_input (void) {

    struct termios mode;
    
    if (!isatty (STDIN_FILENO) || tcgetattr (STDIN_FILENO, &mode) != 0) {
        return;
    }
    
    terminal_original_input = mode;
    
    mode.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    mode.c_iflag &= ~(IXON | ICRNL);
    
    mode.c_cc[VMIN] = 1;
    mode.c_cc[VTIME] = 0;
    
    if (tcsetattr (STDIN_FILENO, TCSANOW, &mode) == 0) {
        terminal_input_mode_changed = 1;
    }

}

static void terminal_set_signal_mode (int enabled) {

    struct termios mode;
    
    if (!terminal_input_mode_changed || tcgetattr (STDIN_FILENO, &mode) != 0) {
        return;
    }
    
    if (enabled) {
    
        mode = terminal_original_input;
        mode.c_lflag |= ISIG;
    
    } else {
    
        mode.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
        mode.c_iflag &= ~(IXON | ICRNL);
        
        mode.c_cc[VMIN] = 1;
        mode.c_cc[VTIME] = 0;
    
    }
    
    tcsetattr (STDIN_FILENO, TCSANOW, &mode);

}

/******************************************************************************
 * @function        restore_terminal_input
 *****************************************************************************/
static void restore_terminal_input (void) {

    if (terminal_input_mode_changed) {
        tcsetattr (STDIN_FILENO, TCSANOW, &terminal_original_input);
    }

}

/******************************************************************************
 * @function        execute
 *****************************************************************************/
static int execute (char *prog, char *args, int saved_stdout) {

    char *p_args, *temp, *word;
    
    char **argv = 0;
    size_t argc = 1;
    
    int wstatus;
    pid_t pid;
    
    size_t i = 1;
    
    for (temp = args; *temp; temp++) {
    
        if (isspace ((int) *temp)) {
            argc++;
        }
    
    }
    
    if (!(p_args = strdup (args))) {
        return 2;
    }
    
    temp = p_args;
    
    if (!(argv = malloc (sizeof (*argv) * (argc + 2)))) {
    
        free (p_args);
        return 2;
    
    }
    
    memset (argv, 0, sizeof (*argv) * (argc + 2));
    argv[0] = prog;
    
    while ((word = parse_word (&temp))) {
        argv[i++] = word;
    }
    
    if (strchr (prog, '/') || strchr (prog, '\\')) {
    
        if (pipeline_child) {
        
            if (saved_stdout >= 0) {
                close (saved_stdout);
            }
            
            execve (prog, argv, __environ);
            
            free (p_args);
            free (argv);
            
            return 127;
        
        }
        
        terminal_set_signal_mode (1);
        
        if (!(pid = fork ())) {
        
            if (saved_stdout >= 0) {
                close (saved_stdout);
            }
            
            execve (prog, argv, __environ);
            _exit (127);
        
        }
    
    } else {
    
        char *path, *file, *p;
        int ret;
        
        free (p_args);
        free (argv);
        
        if (!(path = get_variable ("PATH"))) {
            return 127;
        }
        
        for (;;) {
        
            p = path;
            
            if (!*p) {
                return 127;
            }
            
            while (*p && *p != ':') {
                p++;
            }
            
            if (p - path == 0) {
            
                path = p + 1;
                continue;
            
            }
            
            if ((temp = strndup (path, p - path))) {
            
                if (!(file = malloc (strlen (temp) + 1 + strlen (prog) + 1))) {
                
                    free (temp);
                    
                    if (*p == ':') {
                        path = p + 1;
                    } else {
                        path = p;
                    }
                    
                    continue;
                
                }
                
                sprintf (file, "%s/%s", temp, prog);
                free (temp);
                
                ret = execute (file, args, saved_stdout);
                
                if (ret != 127) {
                
                    free (file);
                    return ret;
                
                }
                
                free (file);
            
            }
            
            if (*p == ':') {
                path = p + 1;
            } else {
                path = p;
            }
        
        }  
    
    }
    
    if (pid < 0 || waitpid (pid, &wstatus, 0) < 0) {
        return 1;
    }
    
    free (p_args);
    free (argv);
    
    terminal_set_signal_mode (0);
    return (wstatus & 0x7F) ? 128 + (wstatus & 0x7F) : (wstatus >> 8) & 0xFF;

}

static int glob_bracket (const char *pattern, const uint8_t *quoted, size_t length, unsigned char ch, size_t *consumed) {

    size_t i = 1, end;
    
    int negate = 0, matched = 0;
    unsigned char first, last;
    
    if (i < length && !quoted[i] && pattern[i] == '!') {
    
        negate = 1;
        i++;
    
    }
    
    end = i;
    
    if (end < length && pattern[end] == ']') {
        end++;
    }
    
    while (end < length && (quoted[end] || pattern[end] != ']')) {
        end++;
    }
    
    if (end == length || end == i) {
        return -1;
    }
    
    *consumed = end + 1;
    
    while (i < end) {
    
        first = (unsigned char) pattern[i++];
        last = first;
        
        if (i + 1 < end && !quoted[i] && pattern[i] == '-') {
        
            last = (unsigned char) pattern[i + 1];
            i += 2;
        
        }
        
        if (ch >= first && ch <= last) {
            matched = 1;
        }
    
    }
    
    return negate ? !matched : matched;

}

static int glob_match (const char *pattern, const uint8_t *quoted, size_t length, const char *name) {

    size_t i = 0, star = SIZE_MAX, consumed;
    
    const char *retry = 0;
    int matched;
    
    while (*name) {
    
        if (i < length && !quoted[i] && pattern[i] == '*') {
        
            star = ++i;
            retry = name;
            
            continue;
        
        }
        
        if (i < length) {
        
            consumed = 1;
            matched = -1;
            
            if (!quoted[i] && pattern[i] == '[') {
                matched = glob_bracket (pattern + i, quoted + i, length - i, (unsigned char) *name, &consumed);
            }
            
            if (matched < 0) {
                matched = pattern[i] == *name || (!quoted[i] && pattern[i] == '?');
            }
            
            if (matched) {
            
                i += consumed;
                
                name++;
                continue;
            
            }
        
        }
        
        if (star == SIZE_MAX) {
            return 0;
        }
        
        i = star;
        name = ++retry;
    
    }
    
    while (i < length && !quoted[i] && pattern[i] == '*') {
        i++;
    }
    
    return i == length;

}

static int glob_path (const char *pattern, const uint8_t *quoted, struct completion_match **matches, size_t *count, size_t *capacity) {

    struct stat st;
    
    struct dirent *de;
    DIR *dir;
    
    char *directory, *path;
    uint8_t *flags;
    
    size_t i, start = 0, end, length = strlen (pattern), name_length, path_length;
    int success = 1;
    
    for (i = 0; i < length; i++) {
    
        if (pattern[i] == '/') {
            start = i + 1;
        } else if (!quoted[i] && (pattern[i] == '*' || pattern[i] == '?' || pattern[i] == '[')) {
            break;
        }
    
    }
    
    if (i == length) {
    
        if (stat (pattern, &st) < 0 || (length && pattern[length - 1] == '/' && !S_ISDIR (st.st_mode))) {
            return 1;
        }
        
        return completion_add (matches, count, capacity, pattern, DT_UNKNOWN);
    
    }
    
    for (end = i; end < length && pattern[end] != '/'; end++) {}
    
    if (!(directory = start ? strndup (pattern, start) : strdup ("."))) {
        return 0;
    }
    
    dir = opendir (directory);
    free (directory);
    
    if (!dir) {
        return errno != ENOMEM;
    }
    
    while ((de = readdir (dir))) {
    
        if ((de->d_name[0] == '.' && pattern[start] != '.') || !glob_match (pattern + start, quoted + start, end - start, de->d_name)) {
            continue;
        }
        
        name_length = strlen (de->d_name);
        
        if (name_length > SIZE_MAX - (length - (end - start)) - 1) {
        
            success = 0;
            break;
        
        }
        
        path_length = length - (end - start) + name_length;
        
        if (!(path = malloc (path_length + 1))) {
        
            success = 0;
            break;
        
        }
        
        memcpy (path, pattern, start);
        memcpy (path + start, de->d_name, name_length);
        memcpy (path + start + name_length, pattern + end, length - end + 1);
        
        if (end == length) {
            success = completion_add (matches, count, capacity, path, DT_UNKNOWN);
        } else if ((flags = malloc (path_length))) {
        
            memset (flags, 1, start + name_length);
            memcpy (flags + start + name_length, quoted + end, length - end);
            
            success = glob_path (path, flags, matches, count, capacity);
            free (flags);
        
        } else {
            success = 0;
        }
        
        free (path);
        
        if (!success) {
            break;
        }
    
    }
    
    closedir (dir);
    return success;

}

static int glob_append_word (char **command, size_t *length, size_t *capacity, const char *word) {

    const char *p;
    char *temp;
    
    size_t needed = 4, next_capacity;
    
    for (p = word; *p; p++) {
    
        if (needed > SIZE_MAX - 4) {
            return 0;
        }
        
        needed += *p == '\'' ? 4 : 1;
    
    }
    
    if (needed > SIZE_MAX - *length) {
        return 0;
    }
    
    if (*length + needed > *capacity) {
    
        next_capacity = *length + needed;
        
        if (next_capacity <= SIZE_MAX / 2) {
            next_capacity *= 2;
        }
        
        if (!(temp = realloc (*command, next_capacity))) {
            return 0;
        }
        
        *command = temp;
        *capacity = next_capacity;
    
    }
    
    temp = *command + *length;
    
    if (*length) {
        *temp++ = ' ';
    }
    
    *temp++ = '\'';
    
    for (p = word; *p; p++) {
    
        if (*p == '\'') {
        
            memcpy (temp, "'\\''", 4);
            temp += 4;
        
        } else {
            *temp++ = *p;
        }
    
    }
    
    *temp++ = '\'';
    *temp = '\0';
    
    *length = (size_t) (temp - *command);
    return 1;

}

static int parameter_append (char **buffer, size_t *length, size_t *capacity, char ch) {

    char *temp;
    size_t next_capacity;
    
    if (*length >= SIZE_MAX - 1) {
        return 0;
    }
    
    if (*length + 2 > *capacity) {
    
        next_capacity = *capacity && *capacity <= SIZE_MAX / 2 ? *capacity * 2 : *length + 2;
        
        if (!(temp = realloc (*buffer, next_capacity))) {
            return 0;
        }
        
        *buffer = temp;
        *capacity = next_capacity;
    
    }
    
    (*buffer)[(*length)++] = ch;
    (*buffer)[*length] = '\0';
    
    return 1;

}

static int assignment_word (const char *p) {

    if (!isalpha ((unsigned char) *p) && *p != '_') {
        return 0;
    }
    
    for (p++; isalnum ((unsigned char) *p) || *p == '_'; p++) {}
    return *p == '=';

}

static int parameter_append_value (char **expanded, size_t *length, size_t *capacity, const char *value, char quote, int split) {

    for (; *value; value++) {
    
        if (!quote && split && (*value == ' ' || *value == '\t' || *value == '\n')) {
        
            if (!parameter_append (expanded, length, capacity, ' ')) {
                return 0;
            }
        
        } else if (!quote && isspace ((unsigned char) *value)) {
        
            if (!parameter_append (expanded, length, capacity, '\'') ||
                !parameter_append (expanded, length, capacity, *value) ||
                !parameter_append (expanded, length, capacity, '\'')) {
                return 0;
            }
        
        } else {
        
            if ((*value == '\\' || *value == '"' || (!quote && *value == '\'')) &&
                !parameter_append (expanded, length, capacity, '\\')) {
                return 0;
            }
            
            if (!parameter_append (expanded, length, capacity, *value)) {
                return 0;
            }
        
        }
    
    }
    
    return 1;

}

static char *expand_parameters (const char *word, int split) {

    const char *p = word, *start, *end, *value, *digit, *ifs;
    
    struct shell_option *entry;
    char *name, *expanded = 0;
    
    char quote = 0, special, separator[2] = { 0 }, number[3 * sizeof (size_t) + 3];
    char options[sizeof (shell_options) / sizeof (*shell_options) + 1];
    
    size_t length = 0, capacity = 0, index, i, quote_start = 0;
    int braced, empty_at = 0, quote_content = 0, overflow;
    
    while (*p) {
    
        if (*p == '\\' && quote != '\'' && p[1]) {
        
            quote_content = 1;
            
            if (!parameter_append (&expanded, &length, &capacity, *p++)) {
                goto failed;
            }
            
            if (!quote || *p == '$' || *p == '`' || *p == '"' || *p == '\\' || *p == '\n') {
            
                if (!parameter_append (&expanded, &length, &capacity, *p++)) {
                    goto failed;
                }
                
                continue;
            
            }
        
        }
        
        if (*p == '$' && quote != '\'') {
        
            braced = p[1] == '{';
            start = p + 1 + braced;
            
            value = 0;
            special = 0;
            
            if (isalpha ((unsigned char) *start) || *start == '_') {
            
                for (end = start + 1; isalnum ((unsigned char) *end) || *end == '_'; end++) {
                }
            
            } else if (isdigit ((unsigned char) *start)) {
            
                end = start + 1;
                
                if (braced) {
                    while (isdigit ((unsigned char) *end)) { end++; }
                }
            
            } else if (*start && strchr ("@*#?-$", *start)) {
            
                special = *start;
                end = start + 1;
            
            } else if (braced) {
            
                fprintf (stderr, "bad substitution\n");
                goto failed;
            
            } else {
                goto literal;
            }
            
            if (braced && *end != '}') {
            
                fprintf (stderr, "bad substitution\n");
                goto failed;
            
            }
            
            if (special == '@' || special == '*') {
            
                if (special == '@' && quote == '"' && split && !shell_parameter_count) {
                    empty_at = 1;
                } else {
                
                    quote_content = 1;
                    ifs = get_variable ("IFS");
                    separator[0] = ifs ? *ifs : ' ';
                    
                    for (i = 0; i < shell_parameter_count; i++) {
                    
                        if (i) {
                        
                            if (special == '@' && split) {
                            
                                if ((quote && !parameter_append (&expanded, &length, &capacity, quote)) ||
                                    !parameter_append (&expanded, &length, &capacity, ' ') ||
                                    (quote && !parameter_append (&expanded, &length, &capacity, quote))) {
                                    goto failed;
                                }
                            
                            } else if (!parameter_append_value (&expanded, &length, &capacity, separator, quote, split)) {
                                goto failed;
                            }
                        
                        }
                        
                        if (!parameter_append_value (&expanded, &length, &capacity, shell_parameters[i], quote, split)) {
                            goto failed;
                        }
                    
                    }
                
                }
                
                p = end + braced;
                continue;
            
            }
            
            quote_content = 1;
            
            if (special == '#') {
            
                sprintf (number, "%zu", shell_parameter_count);
                value = number;
            
            } else if (special == '?') {
            
                sprintf (number, "%d", shell_status);
                value = number;
            
            } else if (special == '$') {
            
                sprintf (number, "%ld", (long) shell_pid);
                value = number;
            
            } else if (special == '-') {
            
                i = 0;
                
                for (entry = shell_options; entry->option; entry++) {
                
                    if (*entry->enabled) {
                        options[i++] = entry->option;
                    }
                
                }
                
                if (shell_interactive) {
                    options[i++] = 'i';
                }
                
                options[i] = '\0';
                value = options;
            
            } else if (isdigit ((unsigned char) *start)) {
            
                index = 0;
                overflow = 0;
                
                for (digit = start; digit < end; digit++) {
                
                    if (index > (SIZE_MAX - (size_t) (*digit - '0')) / 10) {
                    
                        overflow = 1;
                        break;
                    
                    }
                    
                    index = index * 10 + (size_t) (*digit - '0');
                
                }
                
                if (!overflow) {
                    value = index == 0 ? shell_zero : index <= shell_parameter_count ? shell_parameters[index - 1] : 0;
                }
            
            } else {
            
                if (!(name = strndup (start, end - start))) {
                    goto failed;
                }
                
                value = get_variable (name);
                free (name);
            
            }
            
            if (!value && shell_nounset) {
            
                fprintf (stderr, "%.*s: parameter not set\n", (int) (end - start), start);
                
                if (!shell_interactive) {
                    exit (1);
                }
                
                goto failed;
            
            }
            
            if (value && !parameter_append_value (&expanded, &length, &capacity, value, quote, split)) {
                goto failed;
            }
            
            p = end + braced;
            continue;
        
        }
        
literal:
        
        if (quote) {
        
            if (*p == quote) {
            
                quote = 0;
                
                if (empty_at && !quote_content && length == quote_start + 1) {
                
                    expanded[length = quote_start] = '\0';
                    
                    p++;
                    continue;
                
                }
            
            } else {
                quote_content = 1;
            }
        
        } else if (*p == '\'' || *p == '"') {
        
            quote_start = length;
            quote = *p;
            
            empty_at = quote_content = 0;
        
        }
        
        if (!parameter_append (&expanded, &length, &capacity, *p++)) {
            goto failed;
        }
    
    }
    
    return expanded ? expanded : strdup ("");

failed:

    free (expanded);
    return 0;

}

static char *expand_command (const char *command, int arguments_only) {

    struct completion_match *matches, entry;
    
    char *copy, *p, *end, *parameters, *next, *word, *expanded = 0;
    uint8_t *quoted;
    
    size_t i, j, count, capacity, length = 0, expanded_capacity = 0;
    int success = 1, export_command = 0;
    
    if (!(copy = strdup (command))) {
        return 0;
    }
    
    if (!strchr (copy, '*') && !strchr (copy, '?') && !strchr (copy, '[') && !strchr (copy, '$')) {
        return copy;
    }
    
    for (p = skip_whitespace (copy); success && *p; p = skip_whitespace (end)) {
    
        end = shell_word_end (p, 0);
        
        if (*end) {
            *end++ = '\0';
        }
        
        if (!(parameters = expand_parameters (p, !(export_command && assignment_word (p))))) {
        
            success = 0;
            break;
        
        }
        
        if (!(quoted = malloc (strlen (parameters) + 1))) {
        
            free (parameters);
            
            success = 0;
            break;
        
        }
        
        next = parameters;
        
        while (success && (word = parse_word_flags (&next, quoted))) {
        
            matches = 0;
            count = capacity = 0;
            
            if (!arguments_only && !length && !strcmp (word, "export")) {
                export_command = 1;
            }
            
            for (i = 0; !shell_noglob && !export_command && word[i]; i++) {
            
                if (!quoted[i] && (word[i] == '*' || word[i] == '?' || word[i] == '[')) {
                
                    success = glob_path (word, quoted, &matches, &count, &capacity);
                    break;
                
                }
            
            }
            
            for (i = 1; i < count; i++) {
            
                entry = matches[i];
                j = i;
                
                while (j > 0 && strcmp (matches[j - 1].name, entry.name) > 0) {
                
                    matches[j] = matches[j - 1];
                    j--;
                
                }
                
                matches[j] = entry;
            
            }
            
            if (success && !count) {
                success = glob_append_word (&expanded, &length, &expanded_capacity, word);
            }
            
            for (i = 0; i < count; i++) {
            
                if (success) {
                    success = glob_append_word (&expanded, &length, &expanded_capacity, matches[i].name);
                }
                
                free (matches[i].name);
            
            }
            
            free (matches);
        
        }
        
        free (quoted);
        free (parameters);
    
    }
    
    free (copy);
    
    if (!success) {
    
        free (expanded);
        return 0;
    
    }
    
    return expanded ? expanded : strdup ("");

}

/******************************************************************************
 * @function        execute_command
 *****************************************************************************/
static int execute_command (char *name, char *p, int saved_stdout) {
    
    struct builtin *builtin;
    int ret = 0;
    
    if (name) {
    
        if (shell_xtrace) {
            fprintf (stderr, "+ %s%s%s\n", name, *p ? " " : "", p);
        }
        
        if ((builtin = find_builtin (name))) {
            ret = builtin->handler (p);
        } else if ((ret = execute (name, p, saved_stdout)) == 127) {
            fprintf (stderr, "%s: command not found\n", name);
        }
    
    }
    
    return ret;

}

/******************************************************************************
 * @function        execute_command_with_environment
 *****************************************************************************/
static int execute_command_with_environment (const char *command, int saved_stdout) {

    char *start, *p, *end, *copy, *entry, *equal;
    char **saved_environ = __environ, **envp = 0;
    
    size_t assignments = 0, count, i, length, assigned = 0;
    int ret, persistent;
    
    char *expanded, *name, *args, *word;
    char **values;
    
    start = skip_whitespace ((char *) command);
    p = start;
    
    for (;;) {
    
        end = p;
        
        if (!isalpha ((int) *end) && *end != '_') {
            break;
        }
        
        for (end++; isalnum ((int) *end) || *end == '_'; end++) {}
        
        if (*end != '=') {
            break;
        }
        
        end = shell_word_end (end, 1);
        assignments++;
        
        p = skip_whitespace (end);
    
    }
    
    if (!(expanded = expand_command (p, 0))) {
    
        fprintf (stderr, "cannot expand command\n");
        return 1;
    
    }
    
    args = expanded;
    name = parse_word (&args);
    
    if (!assignments) {
    
        ret = execute_command (name, args, saved_stdout);
        free (expanded);
        
        return ret;
    
    }
    
    persistent = !name || !strcmp (name, "export") || !strcmp (name, "set");
    
    if (!(copy = strndup (start, p - start))) {
    
        free (expanded);
        return 1;
    
    }
    
    if (assignments > SIZE_MAX / sizeof (*values) || !(values = malloc (assignments * sizeof (*values)))) {
    
        free (expanded);
        free (copy);
        
        return 1;
    
    }
    
    if (!persistent) {
    
        for (count = 0; saved_environ[count]; count++) {}
        
        if (assignments >= SIZE_MAX / sizeof (*envp) - count || !(envp = malloc ((count + assignments + 1) * sizeof (*envp)))) {
        
            free (expanded);
            free (values);
            free (copy);
            
            return 1;
        
        }
        
        memcpy (envp, saved_environ, count * sizeof (*envp));
        envp[count] = 0;
    
        __environ = envp;
    
    }
    
    ret = 1;
    
    for (entry = copy; *entry; entry = skip_whitespace (end)) {
    
        end = shell_word_end (entry, 1);
        
        if (*end) {
            *end++ = '\0';
        }
        
        if (!(word = expand_parameters (entry, 0))) {
            goto done;
        }
        
        values[assigned++] = word;
        
        entry = parse_word (&word);
        equal = strchr (entry, '=');
        
        if (shell_xtrace) {
            fprintf (stderr, "+ %s\n", entry);
        }
        
        if (persistent) {
        
            *equal++ = '\0';
            
            if (set_variable (entry, equal, 0)) {
                goto done;
            }
            
            continue;
        
        }
        
        length = equal - entry;
        
        for (i = 0; i < count; i++) {
        
            if (!strncmp (envp[i], entry, length) && envp[i][length] == '=') {
                break;
            }
        
        }
        
        envp[i] = entry;
        
        if (i == count) {
        
            count++;
            envp[count] = 0;
        
        }
    
    }
    
    ret = execute_command (name, args, saved_stdout);
    
done:
    
    if (!persistent) {
        __environ = saved_environ;
    }
    
    for (i = 0; i < assigned; i++) {
        free (values[i]);
    }
    
    free (expanded);
    free (values);
    
    free (envp);
    free (copy);
    
    return ret;

}

static const char *shell_output_redirect (const char *command) {

    const char *p;
    char quote = 0;
    
    for (p = command; *p; p++) {
    
        if (*p == '\\' && quote != '\'' && p[1]) {
        
            p++;
            continue;
        
        }
        
        if (quote) {
        
            if (*p == quote) {
                quote = 0;
            }
        
        } else if (*p == '\'' || *p == '"') {
            quote = *p;
        } else if (*p == '>') {
            break;
        }
    
    }
    
    return p;

}

static int shell_redirect_valid (const char *command, int compound) {

    const char *p = shell_output_redirect (command), *path, *end;
    
    if (!*p) {
        return !compound;
    }
    
    path = skip_whitespace ((char *) (p + (p[1] == '>' ? 2 : 1)));
    end = shell_word_end ((char *) path, 1);
    
    if (end == path || *end == '<' || strchr (end, '>')) {
        return 0;
    }
    
    return !compound || !*skip_whitespace ((char *) end);

}

struct shell_node;
static int shell_execute_compound (struct shell_node *node, int tested);

/******************************************************************************
 * @function        process_redirected_command
 *****************************************************************************/
static int process_redirected_command (const char *command, struct shell_node *node, int tested) {

    const char *p = shell_output_redirect (command);
    
    char *copy, *redirect, *path, *end, *tail, *word, *expanded;
    int fd, flags, saved_stdout, ret;
    
    if (!*p) {
        return shell_noexec && !shell_interactive ? 0 : execute_command_with_environment (command, -1);
    }
    
    if (!(copy = strdup (command))) {
        return 1;
    }
    
    redirect = copy + (p - command);
    
    if (redirect[1] == '>') {
    
        flags = O_APPEND;
        path = skip_whitespace (redirect + 2);
    
    } else {
    
        flags = O_TRUNC;
        path = skip_whitespace (redirect + 1);
    
    }
    
    end = shell_word_end (path, 1);
    
    if (end == path || *end == '<' || strchr (end, '>')) {
    
        fprintf (stderr, "syntax error near '>'\n");
        free (copy);
        
        if (!shell_interactive) {
            exit (2);
        }
        
        return 2;
    
    }
    
    if (shell_noexec && !shell_interactive) {
    
        free (copy);
        return 0;
    
    }
    
    if (!(path = strndup (path, end - path))) {
    
        free (copy);
        return 1;
    
    }
    
    expanded = expand_parameters (path, 0);
    free (path);
    
    if (!expanded) {
    
        free (copy);
        return 1;
    
    }
    
    path = expanded;
    word = path;
    
    parse_word (&word);
    
    memmove (redirect, end, strlen (end) + 1);
    tail = copy + strlen (copy);
    
    while (tail > copy && isspace ((int) tail[-1])) {
        *--tail = '\0';
    }
    
    fflush (stdout);
    
    if ((saved_stdout = dup (STDOUT_FILENO)) < 0) {
    
        fprintf (stderr, "cannot save standard output\n");
        
        free (path);
        free (copy);
        
        return 1;
    
    }
    
    fd = open (path, O_WRONLY | O_CREAT | flags, 0666);
    
    if (fd < 0 || dup2 (fd, STDOUT_FILENO) < 0) {
    
        fprintf (stderr, "%s: cannot redirect output\n", path);
        
        if (fd >= 0) {
            close (fd);
        }
        
        close (saved_stdout);
        
        free (path);
        free (copy);
        
        return 1;
    
    }
    
    close (fd);
    free (path);
    
    ret = node ? shell_execute_compound (node, tested) : execute_command_with_environment (copy, saved_stdout);
    fflush (stdout);
    
    dup2 (saved_stdout, STDOUT_FILENO);
    close (saved_stdout);
    
    free (copy);
    return ret;

}

enum shell_token {

    SHELL_END, SHELL_WORD, SHELL_NEWLINE, SHELL_SEMICOLON,
    SHELL_AND, SHELL_OR, SHELL_PIPE, SHELL_INVALID,
    SHELL_IF, SHELL_THEN, SHELL_ELIF, SHELL_ELSE, SHELL_FI, SHELL_NOT,
    SHELL_FOR, SHELL_IN, SHELL_DO, SHELL_DONE,
    SHELL_WHILE, SHELL_UNTIL, SHELL_CASE, SHELL_ESAC,
    SHELL_DSEMI, SHELL_LPAREN, SHELL_RPAREN

};

enum shell_parse_result {

    SHELL_PARSE_OK, SHELL_PARSE_MORE,
    SHELL_PARSE_ERROR, SHELL_PARSE_NOMEM

};

enum shell_node_type {

    SHELL_NODE_LIST, SHELL_NODE_PIPELINE,
    SHELL_NODE_SIMPLE, SHELL_NODE_IF, SHELL_NODE_FOR,
    SHELL_NODE_WHILE, SHELL_NODE_UNTIL, SHELL_NODE_CASE,
    SHELL_NODE_CASE_CLAUSE, SHELL_NODE_CASE_PATTERN

};

struct shell_parser {

    const char *p, *start, *end;
    
    enum shell_token token;
    enum shell_parse_result result;

};

struct shell_node {

    enum shell_node_type type;
    enum shell_token op;
    
    char *text, *name, *words;
    int negate;
    
    struct shell_node *left, *right, *alternate, *next;

};

static void shell_next_token (struct shell_parser *parser) {

    const char *p = parser->p;
    char quote = 0;
    
    while (*p && *p != '\n' && isspace ((unsigned char) *p)) {
        p++;
    }
    
    if (*p == '#') {
        while (*p && *p != '\n') { p++; }
    }
    
    parser->start = p;
    
    switch (*p) {
    
        case '\0':
        
            parser->token = SHELL_END;
            break;
        
        case '\n':
        
            parser->token = SHELL_NEWLINE;
            
            p++;
            break;
        
        case ';':
        
            parser->token = p[1] == ';' ? SHELL_DSEMI : SHELL_SEMICOLON;
            
            p += p[1] == ';' ? 2 : 1;
            break;
        
        case '(':
        
            parser->token = SHELL_LPAREN;
            
            p++;
            break;
        
        case ')':
        
            parser->token = SHELL_RPAREN;
            
            p++;
            break;
        
        case '>': {
        
            parser->token = SHELL_WORD;
            
            p += p[1] == '>' ? 2 : 1;
            break;
        
        }
        
        case '&': {
        
            parser->token = p[1] == '&' ? SHELL_AND : SHELL_INVALID;
            
            p += p[1] == '&' ? 2 : 1;
            break;
        
        }
        
        case '|': {
        
            parser->token = p[1] == '|' ? SHELL_OR : SHELL_PIPE;
            
            p += p[1] == '|' ? 2 : 1;
            break;
        
        }
        
        default: {
        
            parser->token = SHELL_WORD;
            
            while (*p) {
            
                if (*p == '\\' && quote != '\'') {
                
                    if (!p[1] || (p[1] == '\n' && !p[2])) {
                    
                        parser->result = SHELL_PARSE_MORE;
                        break;
                    
                    }
                    
                    p += 2;
                    continue;
                
                }
                
                if (quote) {
                
                    if (*p == quote) {
                        quote = 0;
                    }
                
                } else if (*p == '\'' || *p == '"') {
                    quote = *p;
                } else if (isspace ((unsigned char) *p) || *p == ';' || *p == '&' || *p == '|' || *p == '>' || *p == '(' || *p == ')') {
                    break;
                }
                
                p++;
            
            }
            
            if (quote) {
                parser->result = SHELL_PARSE_MORE;
            }
            
            break;
        
        }
    
    }
    
    parser->p = parser->end = p;

}

static enum shell_token shell_keyword (struct shell_parser *parser) {

    static const struct {
    
        const char *name;
        enum shell_token token;
    
    } keywords[] = {
    
        {   "if",       SHELL_IF    },
        {   "then",     SHELL_THEN  },
        {   "elif",     SHELL_ELIF  },
        {   "else",     SHELL_ELSE  },
        {   "fi",       SHELL_FI    },
        {   "for",      SHELL_FOR   },
        {   "in",       SHELL_IN    },
        {   "do",       SHELL_DO    },
        {   "done",     SHELL_DONE  },
        {   "while",    SHELL_WHILE },
        {   "until",    SHELL_UNTIL },
        {   "case",     SHELL_CASE  },
        {   "esac",     SHELL_ESAC  },
        {   "!",        SHELL_NOT   },
        {   0,          SHELL_WORD  }
    
    };
    
    size_t i, length;
    
    if (parser->token != SHELL_WORD) {
        return parser->token;
    }
    
    length = parser->end - parser->start;
    
    for (i = 0; keywords[i].name; i++) {
    
        if (strlen (keywords[i].name) == length && !strncmp (parser->start, keywords[i].name, length)) {
            return keywords[i].token;
        }
    
    }
    
    return SHELL_WORD;

}

static void shell_parse_error (struct shell_parser *parser) {

    if (parser->result == SHELL_PARSE_OK) {
        parser->result = parser->token == SHELL_END ? SHELL_PARSE_MORE : SHELL_PARSE_ERROR;
    }

}

static void shell_skip_newlines (struct shell_parser *parser) {

    while (parser->result == SHELL_PARSE_OK && parser->token == SHELL_NEWLINE) {
        shell_next_token (parser);
    }

}

static struct shell_node *shell_new_node (struct shell_parser *parser, enum shell_node_type type) {

    struct shell_node *node;
    
    if (!(node = malloc (sizeof (*node)))) {
    
        parser->result = SHELL_PARSE_NOMEM;
        return 0;
    
    }
    
    memset (node, 0, sizeof (*node));
    node->type = type;
    
    return node;

}

static void shell_free_nodes (struct shell_node *node) {

    struct shell_node *next;
    
    while (node) {
    
        next = node->next;
        
        shell_free_nodes (node->left);
        shell_free_nodes (node->right);
        shell_free_nodes (node->alternate);
        
        free (node->words);
        free (node->name);
        
        free (node->text);
        free (node);
        
        node = next;
    
    }

}

static struct shell_node *shell_parse_list (struct shell_parser *parser, unsigned int stops);

static struct shell_node *shell_parse_if (struct shell_parser *parser) {

    struct shell_node *node, *branch;
    enum shell_token token;
    
    if (!(node = shell_new_node (parser, SHELL_NODE_IF))) {
        return 0;
    }
    
    branch = node;
    
    for (;;) {
    
        shell_next_token (parser);
        branch->left = shell_parse_list (parser, 1U << SHELL_THEN);
        
        if (parser->result != SHELL_PARSE_OK || !branch->left || shell_keyword (parser) != SHELL_THEN) {
            goto failed;
        }
        
        shell_next_token (parser);
        branch->right = shell_parse_list (parser, (1U << SHELL_ELIF) | (1U << SHELL_ELSE) | (1U << SHELL_FI));
        
        if (parser->result != SHELL_PARSE_OK || !branch->right) {
            goto failed;
        }
        
        token = shell_keyword (parser);
        
        if (token != SHELL_ELIF) {
            break;
        }
        
        if (!(branch->alternate = shell_new_node (parser, SHELL_NODE_IF))) {
            goto failed;
        }
        
        branch = branch->alternate;
    
    }
    
    if (token == SHELL_ELSE) {
    
        shell_next_token (parser);
        branch->alternate = shell_parse_list (parser, 1U << SHELL_FI);
        
        if (parser->result != SHELL_PARSE_OK || !branch->alternate) {
            goto failed;
        }
    
    }
    
    if (shell_keyword (parser) != SHELL_FI) {
        goto failed;
    }
    
    shell_next_token (parser);
    return node;

failed:

    shell_parse_error (parser);
    shell_free_nodes (node);
    
    return 0;

}

static struct shell_node *shell_parse_for (struct shell_parser *parser) {

    struct shell_node *node;
    const char *start, *end;
    
    if (!(node = shell_new_node (parser, SHELL_NODE_FOR))) {
        return 0;
    }
    
    shell_next_token (parser);
    
    if (parser->result != SHELL_PARSE_OK || parser->token != SHELL_WORD) {
        goto failed;
    }
    
    if (!(node->name = strndup (parser->start, parser->end - parser->start))) {
    
        parser->result = SHELL_PARSE_NOMEM;
        goto failed;
    
    }
    
    if (!valid_variable_name (node->name)) {
        goto failed;
    }
    
    shell_next_token (parser);
    shell_skip_newlines (parser);
    
    if (shell_keyword (parser) == SHELL_IN) {
    
        shell_next_token (parser);
        start = end = parser->start;
        
        while (parser->result == SHELL_PARSE_OK && parser->token == SHELL_WORD) {
        
            if (shell_word_end ((char *) parser->start, 1) < parser->end) {
                goto failed;
            }
            
            end = parser->end;
            shell_next_token (parser);
        
        }
        
        if (parser->result != SHELL_PARSE_OK || (parser->token != SHELL_SEMICOLON && parser->token != SHELL_NEWLINE)) {
            goto failed;
        }
        
        if (!(node->words = strndup (start, end - start))) {
        
            parser->result = SHELL_PARSE_NOMEM;
            goto failed;
        
        }
    
    }
    
    if (parser->token == SHELL_SEMICOLON) {
        shell_next_token (parser);
    }
    
    shell_skip_newlines (parser);
    
    if (parser->result != SHELL_PARSE_OK || shell_keyword (parser) != SHELL_DO) {
        goto failed;
    }
    
    shell_next_token (parser);
    node->right = shell_parse_list (parser, 1U << SHELL_DONE);
    
    if (parser->result != SHELL_PARSE_OK || !node->right || shell_keyword (parser) != SHELL_DONE) {
        goto failed;
    }
    
    shell_next_token (parser);
    return node;

failed:

    shell_parse_error (parser);
    shell_free_nodes (node);
    
    return 0;

}

static struct shell_node *shell_parse_loop (struct shell_parser *parser, enum shell_token token) {

    struct shell_node *node;
    
    if (!(node = shell_new_node (parser, token == SHELL_WHILE ? SHELL_NODE_WHILE : SHELL_NODE_UNTIL))) {
        return 0;
    }
    
    shell_next_token (parser);
    node->left = shell_parse_list (parser, 1U << SHELL_DO);
    
    if (parser->result != SHELL_PARSE_OK || !node->left || shell_keyword (parser) != SHELL_DO) {
        goto failed;
    }
    
    shell_next_token (parser);
    node->right = shell_parse_list (parser, 1U << SHELL_DONE);
    
    if (parser->result != SHELL_PARSE_OK || !node->right || shell_keyword (parser) != SHELL_DONE) {
        goto failed;
    }
    
    shell_next_token (parser);
    return node;

failed:

    shell_parse_error (parser);
    shell_free_nodes (node);
    
    return 0;

}

static struct shell_node *shell_parse_case (struct shell_parser *parser) {

    struct shell_node *node, *clause, *pattern, **tail, **patterns;
    
    if (!(node = shell_new_node (parser, SHELL_NODE_CASE))) {
        return 0;
    }
    
    shell_next_token (parser);
    
    if (parser->result != SHELL_PARSE_OK || parser->token != SHELL_WORD || shell_word_end ((char *) parser->start, 1) < parser->end) {
        goto failed;
    }
    
    if (!(node->words = strndup (parser->start, parser->end - parser->start))) {
    
        parser->result = SHELL_PARSE_NOMEM;
        goto failed;
    
    }
    
    shell_next_token (parser);
    shell_skip_newlines (parser);
    
    if (parser->result != SHELL_PARSE_OK || shell_keyword (parser) != SHELL_IN) {
        goto failed;
    }
    
    shell_next_token (parser);
    shell_skip_newlines (parser);
    
    tail = &node->left;
    
    while (parser->result == SHELL_PARSE_OK && shell_keyword (parser) != SHELL_ESAC) {
    
        if (parser->token == SHELL_LPAREN) {
            shell_next_token (parser);
        }
        
        if (!(clause = shell_new_node (parser, SHELL_NODE_CASE_CLAUSE))) {
            goto failed;
        }
        
        *tail = clause;
        tail = &clause->next;
        patterns = &clause->left;
        
        for (;;) {
        
            if (parser->result != SHELL_PARSE_OK || parser->token != SHELL_WORD || shell_word_end ((char *) parser->start, 1) < parser->end) {
                goto failed;
            }
            
            if (!(pattern = shell_new_node (parser, SHELL_NODE_CASE_PATTERN))) {
                goto failed;
            }
            
            *patterns = pattern;
            patterns = &pattern->next;
            
            if (!(pattern->words = strndup (parser->start, parser->end - parser->start))) {
            
                parser->result = SHELL_PARSE_NOMEM;
                goto failed;
            
            }
            
            shell_next_token (parser);
            
            if (parser->token != SHELL_PIPE) {
                break;
            }
            
            shell_next_token (parser);
        
        }
        
        if (parser->result != SHELL_PARSE_OK || parser->token != SHELL_RPAREN) {
            goto failed;
        }
        
        shell_next_token (parser);
        clause->right = shell_parse_list (parser, (1U << SHELL_DSEMI) | (1U << SHELL_ESAC));
        
        if (parser->result != SHELL_PARSE_OK) {
            goto failed;
        }
        
        if (shell_keyword (parser) == SHELL_ESAC) {
            break;
        }
        
        if (parser->token != SHELL_DSEMI) {
            goto failed;
        }
        
        shell_next_token (parser);
        shell_skip_newlines (parser);
    
    }
    
    if (parser->result != SHELL_PARSE_OK || shell_keyword (parser) != SHELL_ESAC) {
        goto failed;
    }
    
    shell_next_token (parser);
    return node;

failed:

    shell_parse_error (parser);
    shell_free_nodes (node);
    
    return 0;

}

static int shell_parse_compound_redirect (struct shell_parser *parser, struct shell_node *node) {

    const char *start, *end;
    
    if (parser->result == SHELL_PARSE_OK && parser->token == SHELL_WORD && *parser->start == '>') {
    
        start = parser->start;
        
        do {
        
            end = parser->end;
            shell_next_token (parser);
        
        } while (parser->result == SHELL_PARSE_OK && parser->token == SHELL_WORD);
        
        if (parser->result != SHELL_PARSE_OK) {
            return 0;
        }
        
        if (!(node->text = strndup (start, end - start))) {
        
            parser->result = SHELL_PARSE_NOMEM;
            return 0;
        
        }
        
        if (!shell_redirect_valid (node->text, 1)) {
        
            parser->start = start;
            parser->end = end;
            
            parser->result = SHELL_PARSE_ERROR;
            return 0;
        
        }
    
    }
    
    return parser->result == SHELL_PARSE_OK;

}

static struct shell_node *shell_parse_command (struct shell_parser *parser) {

    struct shell_node *node;
    
    const char *start, *end;
    enum shell_token token = shell_keyword (parser);
    
    if (parser->result != SHELL_PARSE_OK) {
        return 0;
    }
    
    if (token == SHELL_IF || token == SHELL_FOR || token == SHELL_WHILE || token == SHELL_UNTIL || token == SHELL_CASE) {
    
        if (token == SHELL_IF) {
            node = shell_parse_if (parser);
        } else if (token == SHELL_FOR) {
            node = shell_parse_for (parser);
        } else if (token == SHELL_CASE) {
            node = shell_parse_case (parser);
        } else {
            node = shell_parse_loop (parser, token);
        }
        
        if (node && !shell_parse_compound_redirect (parser, node)) {
        
            shell_free_nodes (node);
            return 0;
        
        }
        
        return node;
    
    }
    
    if (token != SHELL_WORD) {
    
        shell_parse_error (parser);
        return 0;
    
    }
    
    start = parser->start;
    
    do {
    
        end = parser->end;
        shell_next_token (parser);
    
    } while (parser->result == SHELL_PARSE_OK && parser->token == SHELL_WORD);
    
    if (parser->result != SHELL_PARSE_OK || !(node = shell_new_node (parser, SHELL_NODE_SIMPLE))) {
        return 0;
    }
    
    if (!(node->text = strndup (start, end - start))) {
    
        parser->result = SHELL_PARSE_NOMEM;
        shell_free_nodes (node);
        
        return 0;
    
    }
    
    if (!shell_redirect_valid (node->text, 0)) {
    
        parser->start = start;
        parser->end = end;
        
        parser->result = SHELL_PARSE_ERROR;
        shell_free_nodes (node);
        
        return 0;
    
    }
    
    return node;

}

static struct shell_node *shell_parse_pipeline (struct shell_parser *parser) {

    struct shell_node *node, **tail;
    
    if (!(node = shell_new_node (parser, SHELL_NODE_PIPELINE))) {
        return 0;
    }
    
    if (shell_keyword (parser) == SHELL_NOT) {
    
        node->negate = 1;
        shell_next_token (parser);
    
    }
    
    tail = &node->left;
    
    for (;;) {
    
        if (!(*tail = shell_parse_command (parser))) {
        
            shell_free_nodes (node);
            return 0;
        
        }
        
        tail = &(*tail)->next;
        
        if (parser->result != SHELL_PARSE_OK || parser->token != SHELL_PIPE) {
            break;
        }
        
        shell_next_token (parser);
        shell_skip_newlines (parser);
    
    }
    
    return node;

}

static struct shell_node *shell_parse_and_or (struct shell_parser *parser) {

    struct shell_node *node = 0, **tail = &node;
    enum shell_token op = SHELL_END;
    
    for (;;) {
    
        if (!(*tail = shell_parse_pipeline (parser))) {
        
            shell_free_nodes (node);
            return 0;
        
        }
        
        (*tail)->op = op;
        tail = &(*tail)->next;
        
        if (parser->result != SHELL_PARSE_OK || (parser->token != SHELL_AND && parser->token != SHELL_OR)) {
            break;
        }
        
        op = parser->token;
        
        shell_next_token (parser);
        shell_skip_newlines (parser);
    
    }
    
    return node;

}

static struct shell_node *shell_parse_list (struct shell_parser *parser, unsigned int stops) {

    struct shell_node *node = 0, **tail = &node;
    enum shell_token token;
    
    shell_skip_newlines (parser);
    
    while (parser->result == SHELL_PARSE_OK) {
    
        token = shell_keyword (parser);
        
        if (token == SHELL_END || (stops & (1U << token))) {
            break;
        }
        
        if (!(*tail = shell_new_node (parser, SHELL_NODE_LIST)) || !((*tail)->left = shell_parse_and_or (parser))) {
            break;
        }
        
        tail = &(*tail)->next;
        
        if (parser->result != SHELL_PARSE_OK || parser->token == SHELL_END) {
            break;
        }
        
        token = shell_keyword (parser);
        
        if ((token == SHELL_DSEMI || token == SHELL_ESAC) && (stops & (1U << token))) {
            break;
        }
        
        if (parser->token != SHELL_SEMICOLON && parser->token != SHELL_NEWLINE) {
        
            shell_parse_error (parser);
            break;
        
        }
        
        shell_next_token (parser);
        shell_skip_newlines (parser);
    
    }
    
    if (parser->result != SHELL_PARSE_OK) {
    
        shell_free_nodes (node);
        return 0;
    
    }
    
    return node;

}

static int shell_execute_list (struct shell_node *node, int tested);

static int shell_execute_node (struct shell_node *node, int tested) {

    if (node->type == SHELL_NODE_SIMPLE) {
        return process_redirected_command (node->text, 0, tested);
    }
    
    if (node->text) {
        return process_redirected_command (node->text, node, tested);
    }
    
    return shell_execute_compound (node, tested);

}

static int shell_execute_if (struct shell_node *node, int tested) {

    int ret;
    
    while (node && node->type == SHELL_NODE_IF) {
    
        ret = shell_execute_list (node->left, 1);
        
        if (shell_loop_count) {
            return ret;
        }
        
        if (!ret) {
            return shell_execute_list (node->right, tested);
        }
        
        node = node->alternate;
    
    }
    
    return node ? shell_execute_list (node, tested) : 0;

}

static int shell_loop_transfer (void) {

    if (!shell_loop_count) {
        return 0;
    }
    
    shell_loop_count--;
    return shell_loop_count != 0 || !shell_loop_continue;

}

static int shell_execute_for (struct shell_node *node, int tested) {

    char *expanded, *next, *word;
    int ret = 0;
    
    if (!(expanded = expand_command (node->words ? node->words : "\"$@\"", 1))) {
    
        fprintf (stderr, "cannot expand command\n");
        return 1;
    
    }
    
    next = expanded;
    shell_loop_depth++;
    
    while ((word = parse_word (&next))) {
    
        if (set_variable (node->name, word, 0)) {
        
            ret = 1;
            break;
        
        }
        
        ret = shell_execute_list (node->right, tested);
        
        if (shell_loop_transfer ()) {
            break;
        }
    
    }
    
    shell_loop_depth--;
    free (expanded);
    
    return ret;

}

static int shell_execute_loop (struct shell_node *node, int tested) {

    int ret = 0, condition;
    shell_loop_depth++;
    
    while (!shell_noexec || shell_interactive) {
    
        condition = shell_execute_list (node->left, 1);
        
        if (shell_loop_count) {
        
            if (shell_loop_transfer ()) {
                break;
            }
            
            continue;
        
        }
        
        if (node->type == SHELL_NODE_WHILE ? condition != 0 : condition == 0) {
            break;
        }
        
        ret = shell_execute_list (node->right, tested);
        
        if (shell_loop_transfer ()) {
            break;
        }
    
    }
    
    shell_loop_depth--;
    return ret;

}

static int shell_execute_case (struct shell_node *node, int tested) {

    struct shell_node *clause, *pattern;
    char *word, *expanded, *next, *value;
    
    uint8_t *quoted;
    int ret = 0, matched;
    
    if (!(word = expand_parameters (node->words, 0))) {
        return 1;
    }
    
    next = word;
    value = parse_word (&next);
    
    if (!value) {
        value = word;
        *value = '\0';
    }
    
    for (clause = node->left; clause; clause = clause->next) {
    
        for (pattern = clause->left; pattern; pattern = pattern->next) {
        
            if (!(expanded = expand_parameters (pattern->words, 0))) {
            
                ret = 1;
                goto done;
            
            }
            
            if (!(quoted = malloc (strlen (expanded) + 1))) {
            
                free (expanded);
                
                ret = 1;
                goto done;
            
            }
            
            next = expanded;
            
            if (!parse_word_flags (&next, quoted)) {
                *expanded = '\0';
            }
            
            matched = glob_match (expanded, quoted, strlen (expanded), value);
            
            free (quoted);
            free (expanded);
            
            if (matched) {
            
                ret = shell_execute_list (clause->right, tested);
                goto done;
            
            }
        
        }
    
    }

done:

    free (word);
    return ret;

}

static int shell_execute_compound (struct shell_node *node, int tested) {

    if (node->type == SHELL_NODE_FOR) {
        return shell_execute_for (node, tested);
    }
    
    if (node->type == SHELL_NODE_WHILE || node->type == SHELL_NODE_UNTIL) {
        return shell_execute_loop (node, tested);
    }
    
    if (node->type == SHELL_NODE_CASE) {
        return shell_execute_case (node, tested);
    }
    
    return shell_execute_if (node, tested);

}

/******************************************************************************
 * @function        process_pipeline
 *****************************************************************************/
static int process_pipeline (struct shell_node *node, int tested) {

    struct shell_node *entry;
    size_t count = 0, launched = 0, i;
    
    int fds[2], input = -1, ret = 0, wstatus;
    pid_t *pids, pid;
    
    if (!node->next) {
        return shell_execute_node (node, tested);
    }
    
    for (entry = node; entry; entry = entry->next) {
        count++;
    }
    
    if (count > SIZE_MAX / sizeof (*pids)) {
        return 1;
    }
    
    if (!(pids = malloc (count * sizeof (*pids)))) {
        return 1;
    }
    
    fflush (stdout);
    fflush (stderr);
    
    terminal_set_signal_mode (1);
    
    for (entry = node; entry; entry = entry->next) {
    
        if (launched + 1 < count && pipe (fds) < 0) {
        
            fprintf (stderr, "cannot create pipe\n");
            ret = 1;
            
            break;
        
        }
        
        pid = fork ();
        
        if (!pid) {
        
            pipeline_child = entry->type == SHELL_NODE_SIMPLE;
            terminal_input_mode_changed = 0;
            
            if (launched + 1 < count) {
                close (fds[0]);
            }
            
            if (input >= 0 && input != STDIN_FILENO) {
            
                if (dup2 (input, STDIN_FILENO) < 0) {
                    _exit (1);
                }
                
                close (input);
            
            }
            
            if (launched + 1 < count && fds[1] != STDOUT_FILENO) {
            
                if (dup2 (fds[1], STDOUT_FILENO) < 0) {
                    _exit (1);
                }
                
                close (fds[1]);
            
            }
            
            ret = shell_execute_node (entry, tested || entry->next != 0);
            
            fflush (stdout);
            fflush (stderr);
            
            _exit (ret);
        
        }
        
        if (input >= 0) {
        
            close (input);
            input = -1;
        
        }
        
        if (launched + 1 < count) {
        
            close (fds[1]);
            input = fds[0];
        
        }
        
        if (pid < 0) {
        
            fprintf (stderr, "cannot fork\n");
            ret = 1;
            
            break;
        
        }
        
        pids[launched++] = pid;
    
    }
    
    if (input >= 0) {
        close (input);
    }
    
    for (i = 0; i < launched; i++) {
    
        do {
            pid = waitpid (pids[i], &wstatus, 0);
        } while (pid < 0 && errno == EINTR);
        
        if (pid < 0) {
            ret = 1;
        } else if (i + 1 == count) {
            ret = (wstatus & 0x7F) ? 128 + (wstatus & 0x7F) : (wstatus >> 8) & 0xFF;
        }
    
    }
    
    terminal_set_signal_mode (0);
    
    free (pids);
    return ret;

}

static int shell_execute_list (struct shell_node *node, int tested) {

    struct shell_node *entry;
    int ret = 0, ignore_failure;
    
    for (; node; node = node->next) {
    
        for (entry = node->left; entry; entry = entry->next) {
        
            if ((entry->op == SHELL_AND && ret) || (entry->op == SHELL_OR && !ret)) {
                continue;
            }
            
            if (shell_noexec && !shell_interactive) {
                return 0;
            }
            
            ignore_failure = tested || entry->next != 0 || entry->negate;
            ret = process_pipeline (entry->left, ignore_failure);
            
            if (shell_loop_count) {
                
                shell_status = ret;
                return ret;
            
            }
            
            if (entry->negate) {
                ret = !ret;
            }
            
            shell_status = ret;
            
            if (shell_errexit && ret && !ignore_failure && (entry->left->next || entry->left->type == SHELL_NODE_SIMPLE)) {
                exit (ret);
            }
        
        }
    
    }
    
    return ret;

}

static char *shell_input = 0;
static size_t shell_input_length = 0, shell_input_capacity = 0;

static void shell_reset_input (void) {

    free (shell_input);
    shell_input = 0;
    
    shell_input_length = shell_input_capacity = 0;

}

static void shell_input_error (int status, const char *message) {

    fprintf (stderr, "%s\n", message);
    
    shell_reset_input ();
    shell_status = status;
    
    if (!shell_interactive) {
        exit (status);
    }

}

/******************************************************************************
 * @function        process_command
 *****************************************************************************/
static int process_command (const char *command) {

    struct shell_parser parser;
    struct shell_node *node;
    
    const char *p;
    
    if (!command) {
    
        if (shell_input_length) {
            shell_input_error (2, "syntax error: unexpected end of input");
        }
        
        return 0;
    
    }
    
    if (shell_verbose) {
        fprintf (stderr, "%s\n", command);
    }
    
    for (p = command; *p; p++) {
    
        if (!parameter_append (&shell_input, &shell_input_length, &shell_input_capacity, *p)) {
            goto failed;
        }
    
    }
    
    if ((p == command || p[-1] != '\n') && !parameter_append (&shell_input, &shell_input_length, &shell_input_capacity, '\n')) {
        goto failed;
    }
    
    memset (&parser, 0, sizeof (parser));
    parser.p = shell_input;
    
    shell_next_token (&parser);
    node = shell_parse_list (&parser, 0);
    
    if (parser.result == SHELL_PARSE_MORE) {
    
        shell_free_nodes (node);
        return 1;
    
    }
    
    if (parser.result != SHELL_PARSE_OK) {
    
        shell_free_nodes (node);
        
        if (parser.result == SHELL_PARSE_NOMEM) {
            goto failed;
        }
        
        fprintf (stderr, "syntax error near '%.*s'\n", (int) (parser.end - parser.start), parser.start);
        
        shell_reset_input ();
        shell_status = 2;
        
        if (!shell_interactive) {
            exit (2);
        }
        
        return 0;
    
    }
    
    shell_reset_input ();
    
    if (node) {
    
        shell_status = shell_execute_list (node, 0);
        shell_free_nodes (node);
    
    }
    
    return 0;

failed:

    shell_input_error (1, "not enough memory for command");
    return 0;

}

/******************************************************************************
 * @function        main
 *****************************************************************************/
int main (int argc, char **argv) {

    char *temp;
    
    int history_index, ch, i, continuation = 0;
    shell_pid = getpid ();
    
    install_builtins ();
    
    atexit (restore_terminal_input);
    initialize_terminal_input ();
    
    if (argc && *argv) {
    
        const char *p;
        shell_zero = program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = (p + 1);
        }
    
    }
    
    state = xmalloc (sizeof (*state));
    parse_args (argc, argv, 1);
    
    shell_interactive = !state->nb_args && !state->nb_files && isatty (STDIN_FILENO);
    
    if (state->nb_args > 0) {
    
        size_t count = state->nb_args > 1 ? (size_t) (state->nb_args - 2) : 0;
        
        if (state->nb_args > 1) {
            shell_zero = state->args[1];
        }
        
        if (count) {
        
            if (count > SIZE_MAX / sizeof (*shell_parameters) || !(shell_parameters = malloc (count * sizeof (*shell_parameters)))) {
                return 1;
            }
        
            while (shell_parameter_count < count) {
            
                if (!(shell_parameters[shell_parameter_count] = strdup (state->args[shell_parameter_count + 2]))) {
                
                    set_parameters (0, 0);
                    return 1;
                
                }
                
                shell_parameter_count++;
            
            }
        
        }
        
        process_command (state->args[0]);
        process_command (0);
        
        return shell_status;
    
    }
    
    if (state->nb_files > 0) {
    
        FILE *fp;
        
        char *line, *line_end, *real_line;
        unsigned long real_line_len;
        
        unsigned long new_line_number = 1;
        unsigned long newlines;
        
        void *load_line_internal_data = NULL;
        size_t count = (size_t) (state->nb_files - 1);
        
        shell_zero = state->files[0];
        
        if (count) {
        
            if (count > SIZE_MAX / sizeof (*shell_parameters) || !(shell_parameters = malloc (count * sizeof (*shell_parameters)))) {
                return 1;
            }
            
            for (i = 1; i < state->nb_files; i++) {
            
                if (!(shell_parameters[shell_parameter_count] = strdup (state->files[i]))) {
                
                    set_parameters (0, 0);
                    return 1;
                
                }
                
                shell_parameter_count++;
            
            }
        
        }
        
        if (!(fp = fopen (shell_zero, "r"))) {
            return 1;
        }
        
        load_line_internal_data = load_line_create_internal_data (&new_line_number);
        
        while (!load_line (&line, &line_end, &real_line, &real_line_len, &newlines, fp, &load_line_internal_data)) {
        
            line = skip_whitespace (line);
            
            if (*line == '\n' || *line == '\0') {
                continue;
            }
            
            *line_end = '\0';
            process_command (line);
        
        }
        
        load_line_destroy_internal_data (load_line_internal_data);
        fclose (fp);
        
        process_command (0);
        return shell_status;
    
    }
    
    create_prompt ();
    
    for (;;) {
    
        int escape_state = 0, escape_parameter = 0;
        
        if (command) {
            memset (command, 0, command_capacity);
        }
        
        completion_tab_pending = 0;
        command_index = 0;
        
        history_index = vec_history.length;
        
        if (shell_input_length) {
        
            const char *ps2 = get_variable ("PS2");
            sprintf (prompt, "%.*s", (int) (sizeof (prompt) - 1), ps2 ? ps2 : "> ");
        
        } else if (continuation) {
            create_prompt ();
        }
        
        continuation = shell_input_length != 0;
        printf ("%s", prompt);
        
        while ((ch = getchar ()) != EOF) {
        
            if (ch < 0x20 || ch == 127) {
                escape_state = 0;
            }
            
            if (ch == '\t') {
            
                complete_command ();
                continue;
            
            } else {
                completion_tab_pending = 0;
            }
            
            if (ch == '\n' || ch == '\r') {
            
                printf ("\n");
                break;
            
            }
            
            if (ch == '\x01') {
            
                if (command && command_index > 0) {
                
                    printf ("\033[%zuD", command_index);
                    command_index = 0;
                
                }
                
                continue;
            
            }
            
            if (ch == '\x03') {
            
                if (command) { memset (command, 0, command_capacity); }
                shell_reset_input ();
                
                printf ("^C\n");
                shell_status = 130;
                
                break;
            
            }
            
            if (ch == '\x05') {
            
                if (command) {
                
                    command_index = strlen (command);
                    printf ("\r%s%s", prompt, command);
                
                }
                
                continue;
            
            }
            
            if (ch == '\x0B') {
            
                if (command) {
                
                    size_t len = strlen (command);
                    
                    if (command_index < len) {
                    
                        command[command_index] = '\0';
                        printf ("\033[0K");
                    
                    }
                
                }
                
                continue;
            
            }
            
            if (ch == '\x15') {
            
                if (command && command_index > 0) {
                
                    size_t len = strlen (command);
                    
                    memmove (command, command + command_index, len - command_index + 1);
                    printf ("\r\033[2K%s%s", prompt, command);
                    
                    len -= command_index;
                    
                    if (len > 0) {
                        printf ("\033[%zuD", len);
                    }
                    
                    command_index = 0;
                
                }
                
                continue;
            
            }
            
            if (ch == '\x17') {
            
                if (command && command_index > 0) {
                
                    char *p = command + command_index - 1;
                    size_t len = strlen (command);
                    
                    while (p > command && *p == ' ') {
                        p--;
                    }
                    
                    while (p > command && *p != ' ') {
                        p--;
                    }
                    
                    if (*p == ' ') {
                        p++;
                    }
                    
                    memmove (p, command + command_index, len - command_index + 1);
                    printf ("\r\033[2K%s%s", prompt, command);
                    
                    len -= command_index;
                    
                    if (len > 0) {
                        printf ("\033[%zuD", len);
                    }
                    
                    command_index = p - command;
                
                }
                
                continue;
            
            }
            
            if (ch == '\x1B') {
            
                escape_state = 1;
                escape_parameter = 0;
                
                continue;
            
            }
            
            if (escape_state == 1) {
            
                escape_state = 0;
                
                if (ch == '[') {
                
                    escape_state = 2;
                    continue;
                
                }
            
            }
            
            if (escape_state == 2) {
            
                if (ch >= 0x20 && ch <= 0x3F) {
                
                    if (!escape_parameter && (ch == '2' || ch == '3')) {
                        escape_parameter = ch;
                    } else {
                        escape_parameter = -1;
                    }
                    
                    continue;
                
                }
                
                escape_state = 0;
                
                if (ch == '~') {
                
                    if (escape_parameter != '2' && escape_parameter != '3') {
                        continue;
                    }
                    
                    ch = escape_parameter;
                
                } else if (escape_parameter) {
                    continue;
                }
                
                switch (ch) {
                
                    case '2': {
                    
                        if (!command) {
                            break;
                        }
                        
                        replace_char = !replace_char;
                        break;
                    
                    }
                    
                    case '3': {
                    
                        size_t len;
                        
                        if (!command) {
                            break;
                        }
                        
                        len = strlen (command);
                        
                        if (command_index >= len) {
                            break;
                        }
                        
                        memmove (command + command_index, command + command_index + 1, len - command_index);
                        printf ("\r\033[2K%s%s", prompt, command);
                        
                        len -= command_index;
                        
                        if (len > 1) {
                            printf ("\033[%zuD", len - 1);
                        }
                        
                        break;
                    
                    }
                    
                    case 'A': {
                    
                        if (history_index == 0) {
                            break;
                        }
                        
                        memset (command, 0, command_capacity);
                        
                        temp = vec_history.data[--history_index];
                        printf ("\r\033[2K%s", prompt);
                        
                        command_index = 0;
                        
                        while (*temp) {
                        
                            add_character (*temp);
                            temp++;
                        
                        }
                        
                        break;
                    
                    }
                    
                    case 'B': {
                    
                        if (history_index < vec_history.length) {
                        
                            memset (command, 0, command_capacity);
                            
                            printf ("\r\033[2K%s", prompt);
                            command_index = 0;
                            
                            if (++history_index == vec_history.length) {
                                break;
                            }
                            
                            temp = vec_history.data[history_index];
                            while (*temp) { add_character (*temp); temp++; }
                        
                        }
                        
                        break;
                    
                    }
                    
                    case 'C': {
                    
                        if (command && command_index < strlen (command)) {
                        
                            printf ("\033[1C");
                            command_index++;
                        
                        }
                        
                        break;
                    
                    }
                    
                    case 'D': {
                    
                        if (command_index > 0) {
                        
                            printf ("\033[1D");
                            command_index--;
                        
                        }
                        
                        break;
                    
                    }
                    
                    case 'F': {
                    
                        if (command) {
                        
                            command_index = strlen (command);
                            printf ("\r%s%s", prompt, command);
                        
                        }
                        
                        break;
                    
                    }
                    
                    case 'H': {
                    
                        if (command && command_index > 0) {
                        
                            printf ("\033[%zuD", command_index);
                            command_index = 0;
                        
                        }
                        
                        break;
                    
                    }
                
                }
                
                continue;
            
            }
            
            if (ch >= 1 && ch <= 26 && ch != 127 && ch != '\t') {
            
                add_character ('^');
                add_character ('@' + ch);
                
                continue;
            
            }
            
            add_character (ch);
        
        }
        
        if (!command || !*command) {
        
            if (ch == EOF) {
                break;
            }
            
            if (shell_input_length) {
                process_command ("");
            }
            
            continue;
        
        }
        
        if (vec_history.length > 0) {
        
            temp = vec_history.data[vec_history.length - 1];
            
            if (strcmp (temp, command)) {
                vec_push (&vec_history, strdup (command));
            }
        
        } else {
            vec_push (&vec_history, strdup (command));
        }
        
        process_command (command);
        
        if (ch == EOF) {
            break;
        }
    
    }
    
    process_command (0);
    return shell_status;

}
