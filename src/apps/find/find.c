/******************************************************************************
 * @file            find.c
 *****************************************************************************/
#include    <sys/stat.h>
#include    <sys/types.h>
#include    <sys/wait.h>

#include    <dirent.h>
#include    <fcntl.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <time.h>
#include    <unistd.h>

#define     PLEN                        256                 /* maximum path length; overflows are not detected */
#define     DIRSIZ                      16                  /* size of a directory entry */

#define     MAXARG                      256                 /* maximum length for an argv */
#define     NPATHS                      256                 /* maximum number of paths in path-list */

#define     SECS_PER_DAY                (24L * 60L * 60L)
#define     BSIZE                       1024                /* bytes per block */

#define     SHELL                       "/bin/sh"

struct exec {

    int e_cnt;
    char *e_vec[MAXARG];

};

#define     OP_NAME                     1
#define     OP_PERM                     2
#define     OP_TYPE                     3
#define     OP_LINKS                    4
#define     OP_USER                     5
#define     OP_GROUP                    6
#define     OP_SIZE                     7
#define     OP_INUM                     8
#define     OP_ATIME                    9
#define     OP_MTIME                    10
#define     OP_EXEC                     11
#define     OP_OK                       12
#define     OP_PRINT                    13
#define     OP_NEWER                    14
#define     OP_AND                      15
#define     OP_OR                       16
#define     OP_XDEV                     17
#define     OP_MINDEPTH                 18
#define     OP_MAXDEPTH                 19

struct oper {

    char *op_str;
    int op_val;

} ops[] = {

    {   "name",     OP_NAME     },
    {   "perm",     OP_PERM     },
    {   "type",     OP_TYPE     },
    {   "links",    OP_LINKS    },
    {   "user",     OP_USER     },
    {   "group",    OP_GROUP    },
    {   "size",     OP_SIZE     },
    {   "inum",     OP_INUM     },
    {   "atime",    OP_ATIME    },
    {   "mtime",    OP_MTIME    },
    {   "exec",     OP_EXEC     },
    {   "ok",       OP_OK       },
    {   "print",    OP_PRINT    },
    {   "newer",    OP_NEWER    },
    {   "a",        OP_AND      },
    {   "o",        OP_OR       },
    {   "xdev",     OP_XDEV     },
    {   "mindepth", OP_MINDEPTH },
    {   "maxdepth", OP_MAXDEPTH },
    {   0,          0           }

};

#define     NONE                        0
#define     EOI                         -1

#define     LPAR                        20
#define     RPAR                        21
#define     NOT                         22

struct node {

    int n_type;
    
    union {
    
        char *n_str;
        
        struct {
        
            long n_val;
            int n_sign;
        
        } n_int;
        
        struct exec *n_exec;
        
        struct {
        
            struct node *n_left;
            struct node *n_right;
        
        } n_opnd;
    
    } n_info;

};

static const char *prog = 0;
static char **ipp, *epath = 0;

static int xdev_flag = 0, tty = 0;
static time_t current_time;

static int implicit_print = 1;
static uint64_t devnr = 0;

static size_t min_depth = 0, max_depth = SIZE_MAX;

static void nonfatal (char *s1, char *s2) {
    printf ("%s: %s%s\n", prog, s1, s2);
}

static void fatal (char *s1, char *s2) {

    nonfatal (s1, s2);
    exit (1);

}

static void *xmalloc (size_t size) {

    void *ptr;
    
    if (!(ptr = malloc (size)) && size) {
        fatal ("out of memory", "");
    }
    
    return ptr;

}

static struct node *newnode (int t) {

    struct node *n = xmalloc (sizeof (*n));
    n->n_type = t;
    
    return n;

}

static void number (char *s, int base, long *pl, int *ps) {

    int up = '0' + base - 1;
    long val;
    
    *ps = ((*s == '-' || *s == '+') ? ((*s++ == '-') ? -1 : 1) : 0);
    
    while (*s >= '0' && *s <= up) {
        val = val * base + *s++ - '0';
    }
    
    if (*s) {
        fatal ("syntax error: illegal numeric value", "");
    }
    
    *pl = val;

}

static char *getpath (void) {

    char **e = __environ;
    
    if (epath) {
        return epath;
    }
    
    while (*e) {
    
        if (strncmp (e, "PATH=", 5) == 0) {
            return (epath = *e + 5);
        }
        
        e++;
    
    }
    
    fatal ("can't get PATH from environment", "");

}

static char *find_bin (char *s) {

    char buf[PLEN], *tmp;
    char *f, *l;
    
    if (*s == '/') {
        return access (s, 1) == 0 ? s : 0;
    }
    
    l = f = getpath ();
    
    for (;;) {
    
        if (*l == ':' || *l == 0) {
        
            if (l == f) {
            
                if (access (s, 1) == 0) {
                
                    tmp = xmalloc (strlen (s) + 1);
                    strcpy (tmp, s);
                    
                    return tmp;
                
                }
                
                f++;
            
            } else {
            
                char *p = buf, *q = s;
                
                while (f != l) {
                    *p++ = *f++;
                }
                
                f++;
                *p++ = '/';
                
                while (*p++ = *q++) {
                }
                
                if (access (buf, 1) == 0) {
                
                    tmp = xmalloc (strlen (buf) + 1);
                    strcpy (tmp, buf);
                    
                    return tmp;
                
                }
            
            }
            
            if (*l == 0) {
                break;
            }
        
        }
        
        l++;
    
    }
    
    return 0;

}

static int lex (const char *p) {

    const char *s = p;
    
    if (!s) {
        return EOI;
    }
    
    if (*s == '-') {
    
        struct oper *op;
        s++;
        
        for (op = ops; op->op_str; op++) {
        
            if (strcmp (s, op->op_str) == 0) {
                return op->op_val;
            }
        
        }
        
        fprintf (stderr, "unknown predicate '%s'\n", p);
        exit (1);
    
    }
    
    if (s[1] == 0) {
    
        switch (*s) {
        
            case '(':
            
                return LPAR;
            
            case ')':
            
                return RPAR;
            
            case '!':
            
                return NOT;
        
        }
    
    }
    
    return NONE;

}

static void checkarg (char *arg) {

    if (arg == 0) {
        fatal ("syntax error, argument expected", "");
    }

}

static size_t depth_number (char *s) {

    size_t depth = 0;
    checkarg (s);
    
    if (!*s) {
        fatal ("syntax error: illegal depth", "");
    }
    
    for (; *s; s++) {
    
        if (*s < '0' || *s > '9' || depth > (SIZE_MAX - (size_t) (*s - '0')) / 10) {
            fatal ("syntax error: illegal depth", "");
        }
        
        depth = depth * 10 + (size_t) (*s - '0');
    
    }
    
    return depth;

}

static struct node *simple (int t) {

    struct node *p = newnode (t);
    
    struct exec *e;
    struct stat est;
    
    long l;
    
    switch (t) {
    
        case OP_TYPE:
        
            checkarg (*++ipp);
            
            switch (**ipp) {
            
                case 'b':
                
                    p->n_info.n_int.n_val = S_IFBLK;
                    break;
                
                case 'c':
                
                    p->n_info.n_int.n_val = S_IFCHR;
                    break;
                
                case 'd':
                
                    p->n_info.n_int.n_val = S_IFDIR;
                    break;
                
                case 'f':
                
                    p->n_info.n_int.n_val = S_IFREG;
                    break;
                
                default:
                
                    fatal ("-type needs b, c, d or f", "");
                    break;
            
            }
            
            break;
        
        case OP_LINKS:      case OP_USER:
        case OP_GROUP:      case OP_SIZE:
        case OP_INUM:       case OP_PERM:
        
            checkarg (*++ipp);
            
            number (*ipp, (t == OP_PERM) ? 8 : 10, &(p->n_info.n_int.n_val), &(p->n_info.n_int.n_sign));
            break;
        
        case OP_ATIME:      case OP_MTIME:
        
            checkarg (*++ipp);
            number (*ipp, 10, &l, &(p->n_info.n_int.n_sign));
            
            p->n_info.n_int.n_val = current_time - l * SECS_PER_DAY;
            p->n_info.n_int.n_sign *= -1;
            
            break;
        
        case OP_EXEC:       case OP_OK:
        
            implicit_print = 0;
            checkarg (*++ipp);
            
            e = xmalloc (sizeof (*e));
            
            e->e_cnt = 2;
            e->e_vec[0] = SHELL;
            
            p->n_info.n_exec = e;
            
            while (*ipp) {
            
                if (**ipp == ';' && (*ipp)[1] == '\0') {
                
                    e->e_vec[e->e_cnt] = 0;
                    break;
                
                }
                
                e->e_vec[e->e_cnt++] = (**ipp == '{' && (*ipp)[1] == '}' && (*ipp)[2] == '\0') ? (char *) (-1) : *ipp;
                ipp++;
            
            }
            
            if (*ipp == 0) {
                fatal ("-exec/-ok: ; missing", "");
            }
            
            if ((e->e_vec[1] = find_bin (e->e_vec[2])) == 0) {
                fatal ("can't find program ", e->e_vec[2]);
            }
            
            if (t == OP_OK) {
            
                if ((tty = open ("/dev/tty", O_RDWR)) < 0) {
                    fatal ("can't open /dev/tty", "");
                }
            
            }
            
            break;
        
        case OP_NEWER:
        
            checkarg (*++ipp);
            
            if (stat (*ipp, &est) < 0) {
                fatal ("-newer: can't get status of ", *ipp);
            }
            
            p->n_info.n_int.n_val = est.st_mtime;
            break;
        
        case OP_NAME:
        
            checkarg (*++ipp);
            
            p->n_info.n_str = *ipp;
            break;
        
        case OP_XDEV:
        
            xdev_flag = 1;
            break;
        
        case OP_MINDEPTH:
        
            min_depth = depth_number (*++ipp);
            break;
        
        case OP_MAXDEPTH:
        
            max_depth = depth_number (*++ipp);
            break;
        
        case OP_PRINT:
        
            implicit_print = 0;
            break;
        
        default:
        
            fatal ("syntax error, operator expected", "");
            break;
    
    }
    
    return p;

}

static struct node *expr (int t);

static struct node *secondary (int t) {

    struct node *n, *p;
    
    if (t == LPAR) {
    
        n = expr (lex (*++ipp));
        
        if (lex (*++ipp) != RPAR) {
            fatal ("syntax error, ) expected", "");
        }
        
        return n;
    
    }
    
    if (t == NOT) {
    
        n = secondary (lex (*++ipp));
        
        p = newnode (NOT);
        p->n_info.n_opnd.n_left = n;
        
        return p;
    
    }
    
    return simple (t);

}

static struct node *primary (int t) {

    struct node *nd, *p, *nd2;
    nd = secondary (t);
    
    if ((t = lex (*++ipp)) != OP_AND) {
    
        ipp--;
        
        if (t == EOI || t == RPAR || t == OP_OR) {
            return nd;
        }
    
    }
    
    nd2 = primary (lex (*++ipp));
    p = newnode (OP_AND);
    
    p->n_info.n_opnd.n_left = nd;
    p->n_info.n_opnd.n_right = nd2;
    
    return p;

}

static struct node *expr (int t) {

    struct node *nd, *p, *nd2;
    nd = primary (t);
    
    if ((t = lex (*++ipp)) == OP_OR) {
    
        nd2 = expr (lex (*++ipp));
        p = newnode (OP_OR);
        
        p->n_info.n_opnd.n_left = nd;
        p->n_info.n_opnd.n_right = nd2;
        
        return p;
    
    }
    
    ipp--;
    return nd;

}

static int ichk (long val, struct node *n) {

    switch (n->n_info.n_int.n_sign) {
    
        case 0:
        
            return val = n->n_info.n_int.n_val;
        
        case 1:
        
            return val > n->n_info.n_int.n_val;
        
        case -1:
        
            return val < n->n_info.n_int.n_val;
    
    }
    
    fatal ("internal: bad n_sign", "");

}

static int smatch (char *s, char *t) {

    int n;
    
    if (*t == '\0') {
        return *s == '\0';
    }
    
    if (*t == '*') {
    
        ++t;
        
        do {
        
            if (smatch (s, t)) {
                return 1;
            }
        
        } while (*s++ != '\0');
    
    }
    
    if (*s == '\0') {
        return 0;
    }
    
    if (*t == '\\') {
        return (*s == *++t) ? smatch (++s, ++t) : 0;
    }
    
    if (*t == '?') {
        return smatch (++s, ++t);
    }
    
    if (*t == '[') {
    
        while (*++t != ']') {
        
            if (*t == '\\') {
                ++t;
            }
            
            if (*(t + 1) != '-') {
            
                if (*t == *s) {
                
                    while (*++t != ']') {
                    
                        if (*t == '\\') {
                            ++t;
                        }
                        
                        return smatch (++s, ++t);
                    
                    }
                
                } else {
                    continue;
                }
            
            }
            
            if (*(t + 2) == ']') {
                return (*s == *t || *s == '-');
            }
            
            n = (*(t + 2) == '\\') ? 3 : 2;
            
            if (*s == *t && *s <= *(t + n)) {
            
                while (*++t != ']') {
                
                    if (*t == '\\') {
                        ++t;
                    }
                
                }
                
                return smatch (++s, ++t);
            
            }
            
            t += n;
        
        }
        
        return 0;
    
    }
    
    return (*s == *t) ? smatch (++s, ++t) : 0;

}

static int execute (int op, struct exec *e, char *path) {

    char **p, **q, *argv[MAXARG];
    int pid, s;
    
    for (p = e->e_vec, q = argv; *p; ) {
    
        if ((*q++ = *p++) == (char *) -1) {
            q[-1] = path;
        }
    
    }
    
    *q = '\0';
    
    if (op == OP_OK) {
    
        char answer[10];
        
        for (p = &argv[2]; *p; p++) {
        
            write (tty, *p, strlen (*p));
            write (tty, " ", 1);
        
        }
        
        write (tty, "? ", 2);
        
        if (read (tty, answer, 10) < 2 || *answer != 'y') {
            return 0;
        }
    
    }
    
    if ((pid = fork ()) < 0) {
        fatal ("can't fork", "");
    }
    
    if (pid == 0) {
    
        int i = 3;
        
        while (close (i++) == 0) {
        }
        
        execve (argv[1], &argv[2], __environ);
        execve (argv[1], &argv[1], __environ);
        
        fatal ("exec failure: ", argv[1]);                  /* none of them! */
        exit (127);
    
    }
    
    return wait (&s) == pid && s == 0;

}

static int check (const char *path, struct stat *stbuf, struct node *n, const char *last) {

    switch (n->n_type) {
    
        case OP_AND:
        
            return check (path, stbuf, n->n_info.n_opnd.n_left, last) && check (path, stbuf, n->n_info.n_opnd.n_right, last);
        
        case OP_OR:
        
            return check (path, stbuf, n->n_info.n_opnd.n_left, last) || check (path, stbuf, n->n_info.n_opnd.n_right, last);
        
        case NOT:
        
            return !check (path, stbuf, n->n_info.n_opnd.n_left, last);
        
        case OP_NAME:
        
            return smatch (last, n->n_info.n_str);
        
        case OP_PERM:
        
            if (n->n_info.n_int.n_sign < 0) {
                return stbuf->st_mode == (mode_t) n->n_info.n_int.n_val;
            }
            
            return (stbuf->st_mode & 0777) == (mode_t) n->n_info.n_int.n_val;
        
        case OP_NEWER:
        
            return stbuf->st_mtime > (int64_t) n->n_info.n_int.n_val;
        
        case OP_TYPE:
        
            return (stbuf->st_mode & S_IFMT) == (mode_t) n->n_info.n_int.n_val;
        
        case OP_LINKS:
        
            return ichk ((long) stbuf->st_nlink, n);
        
        case OP_USER:
        
            return stbuf->st_uid == (uint32_t) n->n_info.n_int.n_val;
        
        case OP_GROUP:
        
            return stbuf->st_gid == (uint32_t) n->n_info.n_int.n_val;
        
        case OP_SIZE:
        
            return ichk ((stbuf->st_size == 0) ? 0L : ((stbuf->st_size - 1) / BSIZE + 1), n);
        
        case OP_INUM:
        
            return ichk ((long) stbuf->st_ino, n);
        
        case OP_ATIME:
        
            return ichk (stbuf->st_atime, n);
        
        case OP_MTIME:
        
            return ichk (stbuf->st_mtime, n);
        
        case OP_EXEC:   case OP_OK:
        
            return execute (n->n_type, n->n_info.n_exec, path);
        
        case OP_PRINT:
        
            printf ("%s\n", path);
            return 1;
        
        case OP_XDEV:   case OP_MINDEPTH:   case OP_MAXDEPTH:
        
            return 1;
    
    }
    
    fatal ("ILLEGAL NODE", "");

}

static void find (const char *path, struct node *pred, const char *last, size_t depth) {

    char spath[PLEN] = { 0 };
    
    struct stat stbuf;
    char *send = spath;
    
    struct dirent *de;
    DIR *dir;
    
    if (path[1] == '\0' && *path == '/') {
    
        *send++ = '/';
        *send = '\0';
    
    } else {
    
        while (*send++ = *path++) {
        }
    
    }
    
    if (stat (spath, &stbuf) < 0) {
        nonfatal ("can't get status of ", spath);
    } else {
    
        switch (xdev_flag) {
        
            case 0:
            
                break;
            
            case 1:
            
                if (stbuf.st_dev != devnr) {
                    return;
                }
                
                break;
            
            case 2:
            
                xdev_flag = 1;
                
                devnr = stbuf.st_dev;
                break;
        
        }
    
    }
    
    if (depth >= min_depth) {
        check (spath, &stbuf, pred, last);
    }
    
    if (depth < max_depth && (stbuf.st_mode & S_IFMT) == S_IFDIR) {
    
        if (!(dir = opendir (spath))) {
        
            nonfatal ("can't read directory ", spath);
            return;
        
        }
        
        send[-1] = '/';
        
        while ((de = readdir (dir))) {
        
            if (strcmp (de->d_name, ".") == 0 || strcmp (de->d_name, "..") == 0) {
                continue;
            }
            
            strcpy (send, de->d_name);
            find (spath, pred, de->d_name, depth + 1);
        
        }
        
        closedir (dir);
    
    }

}

int main (int argc, char **argv) {

    char *path_list[NPATHS] = { 0 };
    
    struct node *pred;
    int path_cnt = 0, i;
    
    if (argc && *argv) {
    
        const char *p;
        prog = *argv++;
        
        if ((p = strrchr (prog, '/')) || (p = strrchr (prog, '\\'))) {
            prog = p + 1;
        }
    
    }
    
    while (--argc > 0 && lex (*argv) == NONE) {
        path_list[path_cnt++] = *argv++;
    }
    
    if (path_cnt == 0) {
        fatal ("Usage: path-list predicate-list", "");
    }
    
    ipp = argv;
    time (&current_time);
    
    if (argc == 0) {
        pred = newnode (OP_PRINT);
    } else {
    
        pred = expr (lex (*ipp));
        
        if (lex (*++ipp) != EOI) {
            fatal ("syntax error: garbage at end of predicate", "");
        }
        
        if (implicit_print) {
        
            struct node *p = newnode (OP_AND);
            
            p->n_info.n_opnd.n_left = pred;
            p->n_info.n_opnd.n_right = newnode (OP_PRINT);
            
            pred = p;
        
        }
    
    }
    
    for (i = 0; i < path_cnt; i++) {
    
        if (xdev_flag) {
            xdev_flag = 2;
        }
        
        find (path_list[i], pred, "", 0);
    
    }
    
    return 0;

}
