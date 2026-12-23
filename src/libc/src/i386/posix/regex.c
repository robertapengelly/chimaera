/******************************************************************************
 * @file            regex.c
 *****************************************************************************/
#include    <ctype.h>
#include    <limits.h>
#include    <regex.h>
#include    <stdlib.h>
#include    <string.h>

#define     RX_NONE                     ((size_t) -1)
#define     RX_MAX_SIZE                 (RX_NONE >> 1)
#define     RX_SET_SIZE                 ((UCHAR_MAX + 1) / CHAR_BIT)

#define     RX_EMPTY                    0
#define     RX_CHAR                     1
#define     RX_BOL                      2
#define     RX_EOL                      3
#define     RX_REF                      4
#define     RX_CONCAT                   5
#define     RX_ALT                      6
#define     RX_GROUP                    7
#define     RX_REPEAT                   8
#define     RX_SPLIT                    9
#define     RX_JUMP                     10
#define     RX_START                    11
#define     RX_END                      12
#define     RX_STAR                     13
#define     RX_LOOP                     14
#define     RX_MATCH                    15

struct regex_node {

    int type;
    
    size_t left, right;
    size_t min, max, length;
    
    unsigned char set[RX_SET_SIZE];

};

struct regex_parse_frame {

    size_t concat;
    size_t alt;
    size_t group;

};

struct regex_parser {

    const unsigned char *p;
    
    int flags, error, has_ref;
    unsigned int closed;
    
    size_t nsub;
    
    struct regex_node *nodes;
    size_t count, capacity;
    
    struct regex_parse_frame *frames;
    size_t depth, frame_capacity;

};

struct regex_instruction {

    int type;
    size_t arg, aux;
    
    unsigned char set[RX_SET_SIZE];

};

struct __regex {

    int flags, has_ref;
    
    size_t count, loops;
    struct regex_instruction *code;

};

struct regex_compile_frame {

    size_t node;
    size_t phase;
    size_t start;

};

struct regex_state {

    size_t pc;
    size_t start;

};

struct regex_branch {

    size_t pc;
    size_t pos;
    size_t undo;

};

struct regex_change {

    size_t slot;
    regoff_t value;

};

struct regex_visit {

    size_t pc;
    size_t pos;
    size_t hash;

};

struct regex_exec {

    const struct __regex *program;
    const unsigned char *string;
    
    size_t length, slots, captures;
    int flags;
    
    regoff_t *values, *best;
    
    struct regex_branch *branches;
    size_t branch_count, branch_capacity;
    
    struct regex_change *changes;
    size_t change_count, change_capacity;
    
    struct regex_visit *visits;
    size_t visit_count, visit_capacity;
    
    regoff_t *snapshots;
    size_t snapshot_capacity;
    
    size_t *table;
    size_t table_capacity;

};

static void *regex_grow (void *ptr, size_t *capacity, size_t count, size_t size) {

    size_t max = RX_MAX_SIZE / size, next;
    void *tmp;
    
    if (count <= *capacity) {
        return ptr;
    }
    
    if (count > max) {
        return NULL;
    }
    
    next = *capacity ? *capacity : 1;
    
    while (next < count) {
    
        if (next > max / 2) {
            next = max;
        } else {
            next *= 2;
        }
    
    }
    
    if (!(tmp = realloc (ptr, next * size))) {
        return NULL;
    }
    
    *capacity = next;
    return tmp;

}

static size_t regex_add (size_t a, size_t b) {

    if (a >= RX_NONE - b) {
        return RX_NONE;
    }
    
    return a + b;

}

static size_t regex_multiply (size_t a, size_t b) {

    if (b && a > (RX_NONE - 1) / b) {
        return RX_NONE;
    }
    
    return a * b;

}

static int regex_contains (const unsigned char *set, unsigned int ch) {
    return (set[ch / CHAR_BIT] & (1U << (ch % CHAR_BIT))) != 0;
}

static void regex_insert (unsigned char *set, unsigned int ch) {
    set[ch / CHAR_BIT] |= 1U << (ch % CHAR_BIT);
}

static void regex_casefold (unsigned char *set) {

    unsigned int ch;
    
    for (ch = 'A'; ch <= 'Z'; ch++) {
    
        if (regex_contains (set, ch) || regex_contains (set, ch + ('a' - 'A'))) {
        
            regex_insert (set, ch);
            regex_insert (set, ch + ('a' - 'A'));
        
        }
    
    }

}

static int regex_class (const unsigned char *name, size_t len, unsigned char *set) {

    const char *names[] = {
        "alnum", "alpha", "blank", "cntrl", "digit", "graph",
        "lower", "print", "punct", "space", "upper", "xdigit"
    };
    
    unsigned int i, ch;
    int match = 0;
    
    for (i = 0; i < sizeof (names) / sizeof (names[0]); i++) {
    
        if (strlen (names[i]) == len && !memcmp (name, names[i], len)) {
            break;
        }
    
    }
    
    if (i == sizeof (names) / sizeof (names[0])) {
        return REG_ECTYPE;
    }
    
    for (ch = 1; ch <= UCHAR_MAX; ch++) {
    
        switch (i) {
        
            case 0:
            
                match = isalnum (ch);
                break;
            
            case 1:
            
                match = isalpha (ch);
                break;
            
            case 2:
            
                match = (ch == ' ' || ch == '\t');
                break;
            
            case 3:
            
                match = (ch < 32 || ch == 127);
                break;
            
            case 4:
            
                match = isdigit (ch);
                break;
            
            case 5:
            
                match = (ch > 32 && ch < 127);
                break;
            
            case 6:
            
                match = islower (ch);
                break;
            
            case 7:
            
                match = (ch >= 32 && ch < 127);
                break;
            
            case 8:
            
                match = (ch > 32 && ch < 127 && !isalnum (ch));
                break;
            
            case 9:
            
                match = isspace (ch);
                break;
            
            case 10:
            
                match = isupper (ch);
                break;
            
            case 11:
            
                match = isxdigit (ch);
                break;
        
        }
        
        if (match) {
            regex_insert (set, ch);
        }
    
    }
    
    return 0;

}

static int regex_element (struct regex_parser *parser, unsigned char *set, int *single) {

    const unsigned char *p = parser->p, *start;
    
    unsigned char kind;
    int error;
    
    *single = -1;
    
    if (*p == '[' && (p[1] == ':' || p[1] == '.' || p[1] == '=')) {
    
        kind = p[1];
        
        start = p + 2;
        p = start;
        
        while (*p && !(*p == kind && p[1] == ']')) {
            p++;
        }
        
        if (!*p) {
            return REG_EBRACK;
        }
        
        if (kind == ':') {
        
            if ((error = regex_class (start, p - start, set))) {
                return error;
            }
        
        } else {
        
            if (p - start != 1) {
                return REG_ECOLLATE;
            }
            
            regex_insert (set, *start);
            
            if (kind == '.') {
                *single = *start;
            }
        
        }
        
        parser->p = p + 2;
    
    } else {
    
        if (!*p) {
            return REG_EBRACK;
        }
        
        *single = *p;
        
        regex_insert (set, *p);
        parser->p++;
    
    }
    
    return 0;

}

static int regex_bracket (struct regex_parser *parser, unsigned char *set) {

    unsigned char item[RX_SET_SIZE];
    unsigned char end[RX_SET_SIZE];
    
    int negate = 0, first = 1, start, last, error;
    unsigned int i, ch;
    
    parser->p++;
    
    if (*parser->p == '^') {
        negate = 1;
        parser->p++;
    }
    
    while (*parser->p && (*parser->p != ']' || first)) {
    
        memset (item, 0, sizeof (item));
        
        if ((error = regex_element (parser, item, &start))) {
            return error;
        }
        
        if (*parser->p == '-' && parser->p[1] && parser->p[1] != ']') {
        
            if (start < 0) {
                return REG_ERANGE;
            }
            
            parser->p++;
            memset (end, 0, sizeof (end));
            
            if ((error = regex_element (parser, end, &last))) {
                return error;
            }
            
            if (last < start) {
                return REG_ERANGE;
            }
            
            for (ch = start; ch <= (unsigned int) last; ch++) {
                regex_insert (set, ch);
            }
        
        } else {
        
            for (i = 0; i < sizeof (item); i++) {
                set[i] |= item[i];
            }
        
        }
        
        first = 0;
    
    }
    
    if (!*parser->p) {
        return REG_EBRACK;
    }
    
    parser->p++;
    
    if (parser->flags & REG_ICASE) {
        regex_casefold (set);
    }
    
    if (negate) {
    
        for (i = 0; i < RX_SET_SIZE; i++) {
            set[i] = ~set[i];
        }
        
        if (parser->flags & REG_NEWLINE) {
            set['\n' / CHAR_BIT] &= ~(1U << ('\n' % CHAR_BIT));
        }
    
    }
    
    return 0;

}

static size_t regex_node (struct regex_parser *parser, int type, size_t left, size_t right) {

    struct regex_node *nodes, *node;
    size_t index, length = 1;
    
    if (parser->error) {
        return RX_NONE;
    }
    
    if (type == RX_EMPTY) {
        length = 0;
    } else if (type == RX_CONCAT || type == RX_ALT) {
    
        length = regex_add (parser->nodes[left].length, parser->nodes[right].length);
        
        if (type == RX_ALT) {
            length = regex_add (length, 2);
        }
    
    } else if (type == RX_GROUP) {
        length = regex_add (parser->nodes[left].length, 2);
    }
    
    if (length == RX_NONE || !(nodes = regex_grow (parser->nodes, &parser->capacity, parser->count + 1, sizeof (*nodes)))) {
        parser->error = REG_ESPACE;
        return RX_NONE;
    }
    
    parser->nodes = nodes;
    
    index = parser->count++;
    node = &nodes[index];
    
    memset (node, 0, sizeof (*node));
    
    node->type = type;
    node->left = left;
    node->right = right;
    node->length = length;
    
    return index;

}

static int regex_push_frame (struct regex_parser *parser, size_t group) {

    struct regex_parse_frame *frames, *frame;
    
    if (!(frames = regex_grow (parser->frames, &parser->frame_capacity, parser->depth + 1, sizeof (*frames)))) {
        return REG_ESPACE;
    }
    
    parser->frames = frames;
    
    frame = &frames[parser->depth++];
    
    frame->concat = RX_NONE;
    frame->alt = RX_NONE;
    frame->group = group;
    
    return 0;

}

static size_t regex_join (struct regex_parser *parser, int type, size_t a, size_t b) {

    if (a == RX_NONE) {
        return b;
    }
    
    if (b == RX_NONE) {
        return a;
    }
    
    return regex_node (parser, type, a, b);

}

static size_t regex_finish_branch (struct regex_parser *parser, struct regex_parse_frame *frame) {

    size_t concat = frame->concat;
    
    if (concat == RX_NONE) {
        concat = regex_node (parser, RX_EMPTY, 0, 0);
    }
    
    return regex_join (parser, RX_ALT, frame->alt, concat);

}

static int regex_operator (const unsigned char *p, int extended, int ch) {

    if (extended) {
        return (int) *p == ch ? 1 : 0;
    }
    
    return (int) p[0] == '\\' && (int) p[1] == ch ? 2 : 0;

}

static int regex_quantifier (const unsigned char *p, int extended) {

    if (*p == '*' || regex_operator (p, extended, '+') || regex_operator (p, extended, '?') || regex_operator (p, extended, '{')) {
        return 1;
    }
    
    return 0;

}

static int regex_number (const unsigned char **p, size_t *number) {

    unsigned int digit;
    
    if (!isdigit (**p)) {
        return REG_BADBR;
    }
    
    *number = 0;
    
    while (isdigit (**p)) {
    
        digit = **p - '0';
        
        if (*number > (RE_DUP_MAX - digit) / 10) {
            return REG_BADBR;
        }
        
        *number = *number * 10 + digit;
        (*p)++;
    
    }
    
    return 0;

}

static size_t regex_repeat (struct regex_parser *parser, size_t atom, int extended) {

    const unsigned char *p = parser->p;
    struct regex_node *node;
    
    size_t min = 0, max = RX_NONE, length, optional, index;
    int op, error;
    
    if (!regex_quantifier (p, extended)) {
        return atom;
    }
    
    if (parser->nodes[atom].type == RX_BOL || parser->nodes[atom].type == RX_EOL) {
    
        if (!extended && *p == '*') {
            return atom;
        }
        
        parser->error = REG_BADRPT;
        return RX_NONE;
    
    }
    
    if (*p == '*') {
        p++;
    } else if ((op = regex_operator (p, extended, '+'))) {
    
        min = 1;
        p += op;
    
    } else if ((op = regex_operator (p, extended, '?'))) {
    
        max = 1;
        p += op;
    
    } else {
    
        p += regex_operator (p, extended, '{');
        
        if ((error = regex_number (&p, &min))) {
        
            parser->error = error;
            return RX_NONE;
        
        }
        
        max = min;
        
        if (*p == ',') {
        
            p++;
            max = RX_NONE;
            
            if (isdigit (*p) && (error = regex_number (&p, &max))) {
            
                parser->error = error;
                return RX_NONE;
            
            }
        
        }
        
        if (!(op = regex_operator (p, extended, '}'))) {
        
            parser->error = REG_EBRACE;
            return RX_NONE;
        
        }
        
        p += op;
        
        if (max < min) {
        
            parser->error = REG_BADBR;
            return RX_NONE;
        
        }
    
    }
    
    parser->p = p;
    
    if (regex_quantifier (p, extended)) {
    
        parser->error = REG_BADRPT;
        return RX_NONE;
    
    }
    
    length = parser->nodes[atom].length;
    
    if (!length || !max) {
        return regex_node (parser, RX_EMPTY, 0, 0);
    }
    
    index = regex_node (parser, RX_REPEAT, atom, 0);
    
    if (index == RX_NONE) {
        return RX_NONE;
    }
    
    node = &parser->nodes[index];
    
    node->min = min;
    node->max = max;
    
    optional = max == RX_NONE ? regex_add (length, 2) : regex_multiply (max - min, regex_add (length, 1));
    node->length = regex_add (regex_multiply (min, length), optional);
    
    if (node->length == RX_NONE) {
    
        parser->error = REG_ESPACE;
        return RX_NONE;
    
    }
    
    return index;

}

static size_t regex_parse (struct regex_parser *parser) {

    struct regex_parse_frame *frame;
    struct regex_node *node;
    
    size_t atom, group;
    
    int extended = (parser->flags & REG_EXTENDED) != 0;
    int op, ch, first, error;
    
    if ((parser->error = regex_push_frame (parser, 0))) {
        return RX_NONE;
    }
    
    while (*parser->p && !parser->error) {
    
        frame = &parser->frames[parser->depth - 1];
        first = frame->concat == RX_NONE;
        
        if ((op = regex_operator (parser->p, extended, '('))) {
        
            parser->p += op;
            
            if (parser->nsub == RX_NONE - 1) {
            
                parser->error = REG_ESPACE;
                break;
            
            }
            
            parser->error = regex_push_frame (parser, ++parser->nsub);
            continue;
        
        }
        
        if ((op = regex_operator (parser->p, extended, ')')) && (parser->depth > 1 || !extended)) {
        
            if (parser->depth == 1) {
            
                parser->error = REG_EPAREN;
                break;
            
            }
            
            parser->p += op;
            
            group = frame->group;
            atom = regex_finish_branch (parser, frame);
            
            parser->depth--;
            
            if (parser->error) {
                break;
            }
            
            atom = regex_node (parser, RX_GROUP, atom, group);
            
            if (atom == RX_NONE) {
                break;
            }
            
            parser->nodes[atom].max = parser->nsub;
            
            if (group <= 9) {
                parser->closed |= 1U << group;
            }
        
        } else if ((op = regex_operator (parser->p, extended, '|'))) {
        
            frame->alt = regex_finish_branch (parser, frame);
            frame->concat = RX_NONE;
            
            parser->p += op;
            continue;
        
        } else if (*parser->p == '[') {
        
            atom = regex_node (parser, RX_CHAR, 0, 0);
            
            if (atom == RX_NONE) {
                break;
            }
            
            if ((error = regex_bracket (parser, parser->nodes[atom].set))) {
            
                parser->error = error;
                break;
            
            }
        
        } else if (*parser->p == '.') {
        
            atom = regex_node (parser, RX_CHAR, 0, 0);
            parser->p++;
            
            if (atom == RX_NONE) {
                break;
            }
            
            memset (parser->nodes[atom].set, UCHAR_MAX, RX_SET_SIZE);
            
            if (parser->flags & REG_NEWLINE) {
                parser->nodes[atom].set['\n' / CHAR_BIT] &= ~(1U << ('\n' % CHAR_BIT));
            }
        
        } else if (*parser->p == '^' && (extended || first)) {
        
            atom = regex_node (parser, RX_BOL, 0, 0);
            parser->p++;
        
        } else if (*parser->p == '$' && (extended || !parser->p[1] || regex_operator (parser->p + 1, extended, ')') || regex_operator (parser->p + 1, extended, '|'))) {
        
            atom = regex_node (parser, RX_EOL, 0, 0);
            parser->p++;
        
        } else {
        
            if (regex_quantifier (parser->p, extended) && !(!extended && *parser->p == '*' && (first || parser->nodes[frame->concat].type == RX_BOL))) {
            
                parser->error = REG_BADRPT;
                break;
            
            }
            
            ch = *parser->p++;
            
            if (ch == '\\') {
            
                if (!*parser->p) {
                
                    parser->error = REG_EESCAPE;
                    break;
                
                }
                
                ch = *parser->p++;
                
                if (ch >= '1' && ch <= '9') {
                
                    group = ch - '0';
                    
                    if (!(parser->closed & (1U << group))) {
                    
                        parser->error = REG_ESUBREG;
                        break;
                    
                    }
                    
                    parser->has_ref = 1;
                    atom = regex_node (parser, RX_REF, group, 0);
                    
                    if (atom == RX_NONE) {
                        break;
                    }
                    
                    goto append;
                
                }
            
            }
            
            atom = regex_node (parser, RX_CHAR, 0, 0);
            
            if (atom == RX_NONE) {
                break;
            }
            
            node = &parser->nodes[atom];
            regex_insert (node->set, ch);
            
            if (parser->flags & REG_ICASE) {
                regex_casefold (node->set);
            }
        
        }

append:

        if (atom == RX_NONE || (atom = regex_repeat (parser, atom, extended)) == RX_NONE) {
            break;
        }
        
        frame = &parser->frames[parser->depth - 1];
        frame->concat = regex_join (parser, RX_CONCAT, frame->concat, atom);
    
    }
    
    if (parser->error) {
        return RX_NONE;
    }
    
    if (parser->depth != 1) {
    
        parser->error = REG_EPAREN;
        return RX_NONE;
    
    }
    
    return regex_finish_branch (parser, &parser->frames[0]);

}

static void regex_compile_push (struct regex_compile_frame *frames, size_t *depth, size_t node, size_t start) {

    struct regex_compile_frame *frame = &frames[(*depth)++];
    
    frame->node = node;
    frame->phase = 0;
    frame->start = start;

}

static void regex_emit (struct __regex *program, size_t *pc, int type, size_t arg, size_t aux, const unsigned char *set) {

    struct regex_instruction *ins = &program->code[(*pc)++];
    
    ins->type = type;
    ins->arg = arg;
    ins->aux = aux;
    
    if (set) {
        memmove (ins->set, set, RX_SET_SIZE);
    }

}

static int regex_compile (const struct regex_parser *parser, size_t root, struct __regex *program) {

    struct regex_compile_frame *frames, *frame;
    
    const struct regex_node *node;
    size_t depth = 0, pc = 0, loop, end, left_length;
    
    program->count = regex_add (parser->nodes[root].length, 1);
    
    if (program->count > RX_MAX_SIZE / sizeof (*program->code) || parser->count > RX_MAX_SIZE / sizeof (*frames)) {
        return REG_ESPACE;
    }
    
    if (!(program->code = malloc (program->count * sizeof (*program->code)))) {
        return REG_ESPACE;
    }
    
    if (!(frames = malloc (parser->count * sizeof (*frames)))) {
        return REG_ESPACE;
    }
    
    regex_compile_push (frames, &depth, root, pc);
    
    while (depth) {
    
        frame = &frames[depth - 1];
        node = &parser->nodes[frame->node];
        
        switch (node->type) {
        
            case RX_EMPTY:
            
                depth--;
                break;
            
            case RX_CONCAT:
            
                if (frame->phase == 0) {
                
                    frame->phase++;
                    regex_compile_push (frames, &depth, node->left, pc);
                
                } else if (frame->phase == 1) {
                
                    frame->phase++;
                    regex_compile_push (frames, &depth, node->right, pc);
                
                } else {
                    depth--;
                }
                
                break;
            
            case RX_ALT:
            
                if (frame->phase == 0) {
                
                    frame->phase++;
                    left_length = parser->nodes[node->left].length;
                    
                    regex_emit (program, &pc, RX_SPLIT, pc + left_length + 2, 0, NULL);
                    regex_compile_push (frames, &depth, node->left, pc);
                
                } else if (frame->phase == 1) {
                
                    frame->phase++;
                    
                    regex_emit (program, &pc, RX_JUMP, frame->start + node->length, 0, NULL);
                    regex_compile_push (frames, &depth, node->right, pc);
                
                } else {
                    depth--;
                }
                
                break;
            
            case RX_GROUP:
            
                if (frame->phase == 0) {
                
                    frame->phase++;
                    
                    regex_emit (program, &pc, RX_START, node->right, node->max, NULL);
                    regex_compile_push (frames, &depth, node->left, pc);
                
                } else {
                
                    regex_emit (program, &pc, RX_END, node->right, 0, NULL);
                    depth--;
                
                }
                
                break;
            
            case RX_REPEAT:
            
                end = frame->start + node->length;
                
                if (frame->phase < node->min) {
                
                    frame->phase++;
                    regex_compile_push (frames, &depth, node->left, pc);
                
                } else if (node->max == RX_NONE) {
                
                    if (frame->phase == node->min) {
                    
                        frame->phase++;
                        
                        regex_emit (program, &pc, RX_STAR, end, program->loops++, NULL);
                        regex_compile_push (frames, &depth, node->left, pc);
                    
                    } else {
                    
                        loop = end - parser->nodes[node->left].length - 2;
                        
                        regex_emit (program, &pc, RX_LOOP, loop, program->code[loop].aux, NULL);
                        depth--;
                    
                    }
                
                } else if (frame->phase < node->max) {
                
                    frame->phase++;
                    
                    regex_emit (program, &pc, RX_SPLIT, end, 0, NULL);
                    regex_compile_push (frames, &depth, node->left, pc);
                
                } else {
                    depth--;
                }
                
                break;
            
            default:
            
                regex_emit (program, &pc, node->type, node->left, 0, node->set);
                
                depth--;
                break;
        
        }
    
    }
    
    regex_emit (program, &pc, RX_MATCH, 0, 0, NULL);
    free (frames);
    
    return 0;

}

static int regex_bol (const struct regex_exec *exec, size_t pos) {

    if (!pos) {
        return !(exec->flags & REG_NOTBOL);
    }
    
    return (exec->program->flags & REG_NEWLINE) && exec->string[pos - 1] == '\n';

}

static int regex_eol (const struct regex_exec *exec, size_t pos) {

    if (pos == exec->length) {
        return !(exec->flags & REG_NOTEOL);
    }
    
    return (exec->program->flags & REG_NEWLINE) && exec->string[pos] == '\n';

}

static void regex_enqueue (size_t *stack, size_t *depth, unsigned char *seen, size_t pc) {

    if (!seen[pc]) {
    
        seen[pc] = 1;
        stack[(*depth)++] = pc;
    
    }

}

static int regex_scan (struct regex_exec *exec, int any, size_t *start, size_t *end) {

    const struct regex_instruction *code = exec->program->code, *ins;
    struct regex_state *states = NULL, *current, *next, *tmp;
    
    int result = REG_ESPACE;
    unsigned char *seen, *added;
    
    size_t count = exec->program->count;
    size_t *stack;
    size_t current_count = 0, next_count, depth, pos, i, origin, pc, bytes;
    
    bytes = regex_multiply (count, sizeof (*states) * 2 + sizeof (*stack) + 2);
    
    if (bytes > RX_MAX_SIZE || !(states = malloc (bytes))) {
        goto done;
    }
    
    current = states;
    next = states + count;
    stack = (size_t *) (next + count);
    seen = (unsigned char *) (stack + count);
    added = seen + count;
    
    *start = RX_NONE;
    *end = 0;
    
    result = REG_NOMATCH;
    
    for (pos = 0; pos <= exec->length; pos++) {
    
        memset (seen, 0, count);
        memset (added, 0, count);
        
        next_count = 0;
        depth = 0;
        
        for (i = 0; i <= current_count; i++) {
        
            if (i == current_count) {
            
                origin = pos;
                pc = 0;
            
            } else {
            
                origin = current[i].start;
                pc = current[i].pc;
            
            }
            
            if (origin > *start) {
                break;
            }
            
            regex_enqueue (stack, &depth, seen, pc);
            
            while (depth) {
            
                pc = stack[--depth];
                ins = &code[pc];
                
                switch (ins->type) {
                
                    case RX_CHAR:
                    
                        if (pos < exec->length && regex_contains (ins->set, exec->string[pos]) && !added[pc + 1]) {
                        
                            added[pc + 1] = 1;
                            
                            next[next_count].pc = pc + 1;
                            next[next_count++].start = origin;
                        
                        }
                        
                        break;
                    
                    case RX_MATCH:
                    
                        if (origin < *start || (origin == *start && pos > *end)) {
                        
                            *start = origin;
                            *end = pos;
                        
                        }
                        
                        result = 0;
                        
                        if (any) {
                            goto done;
                        }
                        
                        break;
                    
                    case RX_SPLIT:
                    case RX_STAR:
                    
                        regex_enqueue (stack, &depth, seen, ins->arg);
                        regex_enqueue (stack, &depth, seen, pc + 1);
                        break;
                    
                    case RX_JUMP:
                    case RX_LOOP:
                    
                        regex_enqueue (stack, &depth, seen, ins->arg);
                        break;
                    
                    case RX_BOL:
                    
                        if (regex_bol (exec, pos)) {
                            regex_enqueue (stack, &depth, seen, pc + 1);
                        }
                        
                        break;
                    
                    case RX_EOL:
                    
                        if (regex_eol (exec, pos)) {
                            regex_enqueue (stack, &depth, seen, pc + 1);
                        }
                        
                        break;
                    
                    default:
                    
                        regex_enqueue (stack, &depth, seen, pc + 1);
                        break;
                
                }
            
            }
        
        }
        
        if (!next_count && result == 0) {
            break;
        }
        
        tmp = current;
        current = next;
        next = tmp;
        
        current_count = next_count;
    
    }

done:

    free (states);
    return result;

}

static int regex_save (struct regex_exec *exec, size_t slot, regoff_t value) {

    struct regex_change *changes;
    
    if (exec->values[slot] == value) {
        return 1;
    }
    
    if (exec->branch_count) {
    
        if (!(changes = regex_grow (exec->changes, &exec->change_capacity, exec->change_count + 1, sizeof (*changes)))) {
            return 0;
        }
        
        exec->changes = changes;
        
        changes[exec->change_count].slot = slot;
        changes[exec->change_count++].value = exec->values[slot];
    
    }
    
    exec->values[slot] = value;
    return 1;

}

static int regex_branch (struct regex_exec *exec, size_t pc, size_t pos) {

    struct regex_branch *branches, *branch;
    
    if (!(branches = regex_grow (exec->branches, &exec->branch_capacity, exec->branch_count + 1, sizeof (*branches)))) {
        return 0;
    }
    
    exec->branches = branches;
    
    branch = &branches[exec->branch_count++];
    branch->pc = pc;
    branch->pos = pos;
    branch->undo = exec->change_count;
    
    return 1;

}

static size_t regex_hash (const struct regex_exec *exec, size_t pc, size_t pos) {

    size_t i, hash = pc;
    hash = hash * 31 + pos;
    
    for (i = 0; i < exec->slots; i++) {
        hash = hash * 31 + (size_t) exec->values[i];
    }
    
    return hash;

}

static int regex_seen (struct regex_exec *exec, size_t pc, size_t pos) {

    size_t hash = regex_hash (exec, pc, pos);
    size_t index, i, capacity, total;
    size_t *table;
    
    struct regex_visit *visits;
    regoff_t *snapshots;
    
    if (!exec->table_capacity || exec->visit_count >= exec->table_capacity / 2) {
    
        capacity = exec->table_capacity ? regex_multiply (exec->table_capacity, 2) : 2;
        
        if (capacity > RX_MAX_SIZE / sizeof (*table) || !(table = calloc (capacity, sizeof (*table)))) {
            return -1;
        }
        
        for (i = 0; i < exec->visit_count; i++) {
        
            index = exec->visits[i].hash % capacity;
            
            while (table[index]) {
            
                if (++index == capacity) {
                    index = 0;
                }
            
            }
            
            table[index] = i + 1;
        
        }
        
        free (exec->table);
        
        exec->table = table;
        exec->table_capacity = capacity;
    
    }
    
    index = hash % exec->table_capacity;
    
    while (exec->table[index]) {
    
        i = exec->table[index] - 1;
        
        if (exec->visits[i].hash == hash && exec->visits[i].pc == pc && exec->visits[i].pos == pos && !memcmp (exec->snapshots + i * exec->slots, exec->values, exec->slots * sizeof (*exec->values))) {
            return 1;
        }
        
        if (++index == exec->table_capacity) {
            index = 0;
        }
    
    }
    
    if (!(visits = regex_grow (exec->visits, &exec->visit_capacity, exec->visit_count + 1, sizeof (*visits)))) {
        return -1;
    }
    
    exec->visits = visits;
    total = regex_multiply (exec->visit_count + 1, exec->slots);
    
    if (total == RX_NONE || !(snapshots = regex_grow (exec->snapshots, &exec->snapshot_capacity, total, sizeof (*snapshots)))) {
        return -1;
    }
    
    exec->snapshots = snapshots;
    
    i = exec->visit_count++;
    
    visits[i].pc = pc;
    visits[i].pos = pos;
    visits[i].hash = hash;
    
    memmove (snapshots + i * exec->slots, exec->values, exec->slots * sizeof (*exec->values));
    
    exec->table[index] = i + 1;
    return 0;

}

static int regex_better (const struct regex_exec *exec, size_t pos, int found) {

    regoff_t current, best;
    size_t i;
    
    if (!found || (regoff_t) pos > exec->best[1]) {
        return 1;
    }
    
    if ((regoff_t) pos < exec->best[1]) {
        return 0;
    }
    
    for (i = 2; i < exec->captures; i += 2) {
    
        current = exec->values[i + 1] < 0 ? -1 : exec->values[i + 1] - exec->values[i];
        best = exec->best[i + 1] < 0 ? -1 : exec->best[i + 1] - exec->best[i];
        
        if (current != best) {
            return current > best;
        }
        
        if (current >= 0 && exec->values[i] != exec->best[i]) {
            return exec->values[i] < exec->best[i];
        }
    
    }
    
    return 0;

}

static int regex_backref (const struct regex_exec *exec, size_t group, size_t pos, size_t limit, size_t *length) {

    regoff_t start = exec->values[group * 2];
    regoff_t end = exec->values[group * 2 + 1];
    
    size_t i;
    
    if (start < 0 || end < start) {
        return 0;
    }
    
    *length = end - start;
    
    if (*length > limit - pos) {
        return 0;
    }
    
    for (i = 0; i < *length; i++) {
    
        if (exec->program->flags & REG_ICASE) {
        
            if (tolower (exec->string[start + i]) != tolower (exec->string[pos + i])) {
                return 0;
            }
        
        } else if (exec->string[start + i] != exec->string[pos + i]) {
            return 0;
        }
    
    }
    
    return 1;

}

static int regex_match (struct regex_exec *exec, size_t start, size_t limit, int exact, int any) {

    const struct regex_instruction *code = exec->program->code, *ins;
    struct regex_branch *branch;
    
    size_t pc = 0, pos = start, i, length;
    int found = 0, seen;
    
    exec->branch_count = exec->change_count = exec->visit_count = 0;
    
    if (exec->table) {
        memset (exec->table, 0, exec->table_capacity * sizeof (*exec->table));
    }
    
    for (i = 0; i < exec->slots; i++) {
        exec->values[i] = -1;
    }
    
    exec->values[0] = start;
    
    for (;;) {
    
        ins = &code[pc];
        
        switch (ins->type) {
        
            case RX_CHAR:
            
                if (pos == limit || !regex_contains (ins->set, exec->string[pos])) {
                    goto backtrack;
                }
                
                pos++;
                pc++;
                
                break;
            
            case RX_BOL:
            
                if (!regex_bol (exec, pos)) {
                    goto backtrack;
                }
                
                pc++;
                break;
            
            case RX_EOL:
            
                if (!regex_eol (exec, pos)) {
                    goto backtrack;
                }
                
                pc++;
                break;
            
            case RX_REF:
            
                if (!regex_backref (exec, ins->arg, pos, limit, &length)) {
                    goto backtrack;
                }
                
                pos += length;
                pc++;
                
                break;
            
            case RX_START:
            
                for (i = ins->arg * 2; i <= ins->aux * 2 + 1; i++) {
                
                    if (!regex_save (exec, i, -1)) {
                        return REG_ESPACE;
                    }
                
                }
                
                if (!regex_save (exec, ins->arg * 2, pos)) {
                    return REG_ESPACE;
                }
                
                pc++;
                break;
            
            case RX_END:
            
                if (!regex_save (exec, ins->arg * 2 + 1, pos)) {
                    return REG_ESPACE;
                }
                
                pc++;
                break;
            
            case RX_SPLIT:
            case RX_STAR:
            
                if ((seen = regex_seen (exec, pc, pos)) < 0) {
                    return REG_ESPACE;
                }
                
                if (seen) {
                    goto backtrack;
                }
                
                if (!regex_branch (exec, ins->arg, pos)) {
                    return REG_ESPACE;
                }
                
                if (ins->type == RX_STAR && !regex_save (exec, exec->captures + ins->aux, pos)) {
                    return REG_ESPACE;
                }
                
                pc++;
                break;
            
            case RX_JUMP:
            
                pc = ins->arg;
                break;
            
            case RX_LOOP:
            
                if (exec->values[exec->captures + ins->aux] == (regoff_t) pos) {
                    pc++;
                } else {
                    pc = ins->arg;
                }
                
                break;
            
            case RX_MATCH:
            
                if (!exact || pos == limit) {
                
                    if (any) {
                        return 0;
                    }
                    
                    if (regex_better (exec, pos, found)) {
                    
                        exec->values[1] = pos;
                        memmove (exec->best, exec->values, exec->captures * sizeof (*exec->best));
                        exec->values[1] = -1;
                        
                        found = 1;
                    
                    }
                
                }
                
                goto backtrack;
        
        }
        
        continue;

backtrack:

        if (!exec->branch_count) {
            break;
        }
        
        branch = &exec->branches[--exec->branch_count];
        
        while (exec->change_count > branch->undo) {
        
            exec->change_count--;
            exec->values[exec->changes[exec->change_count].slot] = exec->changes[exec->change_count].value;
        
        }
        
        pc = branch->pc;
        pos = branch->pos;
    
    }
    
    return found ? 0 : REG_NOMATCH;

}

void regfree (regex_t *preg) {

    if (preg->__program) {
    
        free (preg->__program->code);
        free (preg->__program);
    
    }
    
    preg->__program = NULL;
    preg->re_nsub = 0;

}

int regcomp (regex_t *preg, const char *regex, int cflags) {

    struct regex_parser parser;
    struct __regex *program;
    
    size_t root;
    int result;
    
    preg->__program = NULL;
    preg->re_nsub = 0;
    
    if (!regex || (cflags & ~(REG_EXTENDED | REG_ICASE | REG_NOSUB | REG_NEWLINE))) {
        return REG_BADPAT;
    }
    
    memset (&parser, 0, sizeof (parser));
    
    parser.p = (const unsigned char *) regex;
    parser.flags = cflags;
    
    root = regex_parse (&parser);
    result = parser.error;
    
    if (!result && root != RX_NONE) {
    
        if (!(program = calloc (1, sizeof (*program)))) {
            result = REG_ESPACE;
        } else {
        
            program->flags = cflags;
            program->has_ref = parser.has_ref;
            
            if (!(result = regex_compile (&parser, root, program))) {
            
                preg->__program = program;
                preg->re_nsub = parser.nsub;
            
            } else {
            
                free (program->code);
                free (program);
            
            }
        
        }
    
    }
    
    free (parser.frames);
    free (parser.nodes);
    
    return result;

}

int regexec (const regex_t *preg, const char *string, size_t nmatch, regmatch_t pmatch[], int eflags) {

    struct regex_exec exec;
    
    size_t start, end, i;
    int result, any, whole;
    
    if (!preg->__program || !string || (eflags & ~(REG_NOTBOL | REG_NOTEOL))) {
        return REG_BADPAT;
    }
    
    memset (&exec, 0, sizeof (exec));
    
    exec.program = preg->__program;
    exec.string = (const unsigned char *) string;
    exec.length = strlen (string);
    exec.flags = eflags;
    
    if (exec.length > RX_MAX_SIZE) {
        return REG_ESPACE;
    }
    
    any = (exec.program->flags & REG_NOSUB) || !nmatch;
    whole = !any && (nmatch == 1 || !preg->re_nsub);
    
    if (!any && !pmatch) {
        return REG_BADPAT;
    }
    
    if (!exec.program->has_ref) {
    
        result = regex_scan (&exec, any, &start, &end);
        
        if (result || any) {
            return result;
        }
        
        if (whole) {
        
            pmatch[0].rm_so = start;
            pmatch[0].rm_eo = end;
            
            for (i = 1; i < nmatch; i++) {
            
                pmatch[i].rm_so = -1;
                pmatch[i].rm_eo = -1;
            
            }
            
            return 0;
        
        }
    
    } else {
    
        start = 0;
        end = exec.length;
    
    }
    
    exec.captures = regex_multiply (regex_add (preg->re_nsub, 1), 2);
    exec.slots = regex_add (exec.captures, exec.program->loops);
    
    result = REG_ESPACE;
    
    if (exec.slots > RX_MAX_SIZE / sizeof (*exec.values) || !(exec.values = malloc (exec.slots * sizeof (*exec.values))) || !(exec.best = malloc (exec.captures * sizeof (*exec.best)))) {
        goto done;
    }
    
    do {
    
        result = regex_match (&exec, start, end, !exec.program->has_ref, any);
        
        if (result != REG_NOMATCH || !exec.program->has_ref) {
            break;
        }
    
    } while (++start <= exec.length);
    
    if (!result && !any) {
    
        for (i = 0; i < nmatch; i++) {
        
            if (i <= preg->re_nsub) {
            
                pmatch[i].rm_so = exec.best[i * 2 + 0];
                pmatch[i].rm_eo = exec.best[i * 2 + 1];
            
            } else {
            
                pmatch[i].rm_so = -1;
                pmatch[i].rm_eo = -1;
            
            }
        
        }
    
    }

done:

    free (exec.values);
    free (exec.best);
    free (exec.branches);
    free (exec.changes);
    free (exec.visits);
    free (exec.snapshots);
    free (exec.table);
    
    return result;

}

size_t regerror (int errcode, const regex_t *preg, char *errbuf, size_t errbuf_size) {

    const char *message;
    size_t length, count;
    
    (void) preg;
    
    switch (errcode) {
    
        case 0:
        
            message = "Success";
            break;
        
        case REG_NOMATCH:
        
            message = "No match";
            break;
        
        case REG_BADPAT:
        
            message = "Invalid regular expression";
            break;
        
        case REG_ECOLLATE:
        
            message = "Invalid collating element";
            break;
        
        case REG_ECTYPE:
        
            message = "Invalid character class";
            break;
        
        case REG_EESCAPE:
        
            message = "Trailing backslash";
            break;
        
        case REG_ESUBREG:
        
            message = "Invalid back reference";
            break;
        
        case REG_EBRACK:
        
            message = "Unmatched bracket";
            break;
        
        case REG_EPAREN:
        
            message = "Unmatched parenthesis";
            break;
        
        case REG_EBRACE:
        
            message = "Unmatched brace";
            break;
        
        case REG_BADBR:
        
            message = "Invalid repetition count";
            break;
        
        case REG_ERANGE:
        
            message = "Invalid character range";
            break;
        
        case REG_ESPACE:
        
            message = "Not enough memory";
            break;
        
        case REG_BADRPT:
        
            message = "Invalid repetition operator";
            break;
        
        default:
        
            message = "Unknown regular expression error";
            break;
    
    }
    
    length = strlen (message) + 1;
    
    if (errbuf_size) {
    
        count = length < errbuf_size ? length : errbuf_size;
        memmove (errbuf, message, count - 1);
        
        errbuf[count - 1] = '\0';
    
    }
    
    return length;

}
