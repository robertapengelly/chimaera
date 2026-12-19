/******************************************************************************
 * @file            diff.c
 *****************************************************************************/
#include    <stddef.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    "ll.h"

static const char *program_name = 0;
static size_t diffs = 0;

struct line {

    char *l_text, l_eof;
    size_t l_len;
    
    struct line *l_next;

};

struct f {

    struct line *f_bwin, *f_ewin;
    struct line *f_aside;
    
    size_t f_linecnt;
    FILE *f_fp;
    
    void *f_data;

};

#define     stepup(ll)                  (((ll) && !(ll)->l_eof) ? (ll)->l_next : (ll))
static struct line *freelist = 0;

static struct line *new_line (void) {

    struct line *l;
    
    if ((l = freelist)) {
        freelist = freelist->l_next;
    } else if (!(l = (struct line *) malloc (sizeof (*l)))) {
    
        fprintf (stderr, "%s: memory full\n", program_name);
        exit (1);
    
    }
    
    return l;

}

static void free_line (struct line *l) {

    if (l->l_text) {
        free (l->l_text);
    }
    
    l->l_next = freelist;
    freelist = l;

}

static int equal_line (struct line *l1, struct line *l2) {

    if (!l1 || !l2) {
        return 0;
    }
    
    if (l1->l_eof || l2->l_eof) {
        return l1->l_eof == l2->l_eof;
    }
    
    return (l1->l_len == l2->l_len && memcmp (l1->l_text, l2->l_text, l1->l_len) == 0);

}

static int equal_3 (struct line *l1, struct line *l2) {

    size_t i, ansr = 1;
    
    for (i = 0; i < 3; i++) {
    
        if (!equal_line (l1, l2)) {
        
            ansr = 0;
            break;
        
        }
        
        l1 = stepup (l1);
        l2 = stepup (l2);
    
    }
    
    return ansr;

}

static void init_f (struct f *f, FILE *fp) {

    f->f_bwin = f->f_ewin = f->f_aside = 0;
    f->f_linecnt = 0;
    f->f_fp = fp;
    f->f_data = load_line_create_internal_data ();

}

struct line *read_line (FILE *fp, void **data_p) {

    struct line *l = new_line ();
    
    char *line, *line_end;
    int ret;
    
    l->l_eof = 0;
    l->l_len = 0;
    
    l->l_text = 0;
    
    if ((ret = load_line (&line, &line_end, fp, data_p)) == 1) {
        l->l_eof = 1;
    } else if (ret != 0) {
    
        fprintf (stderr, "%s: failed to read line\n", program_name);
        exit (1);
    
    } else {
    
        l->l_len = line_end - line;
        
        if (!(l->l_text = malloc (l->l_len + 1))) {
        
            fprintf (stderr, "%s: memory full\n", program_name);
            exit (1);
        
        }
        
        memcpy (l->l_text, line, l->l_len + 1);
    
    }
    
    l->l_next = 0;
    return l;

}

static void advance (struct f *f) {

    struct line *l;
    
    if ((l = f->f_bwin)) {
    
        if (f->f_ewin == l) {
            f->f_bwin = f->f_ewin = 0;
        } else {
            f->f_bwin = l->l_next;
        }
        
        free_line (l);
        (f->f_linecnt)++;
    
    }

}

static void aside (struct f *f, struct line *l) {

    struct line *ll;
    
    if (!l) {
        return;
    }
    
    if ((ll = l->l_next)) {
    
        while (ll->l_next) {
            ll = ll->l_next;
        }
        
        ll->l_next = f->f_aside;
        
        f->f_aside = l->l_next;
        l->l_next = 0;
        
        f->f_ewin = l;
    
    }

}

static struct line *next (struct f *f) {

    struct line *l;
    
    if ((l = f->f_aside)) {
    
        f->f_aside = l->l_next;
        l->l_next = 0;
    
    } else {
        l = read_line (f->f_fp, &f->f_data);
    }
    
    if (l) {
    
        if (!f->f_bwin) {
            f->f_bwin = f->f_ewin = l;
        } else {
        
            if (f->f_ewin->l_eof && l->l_eof) {
            
                free_line (l);
                return f->f_ewin;
            
            }
            
            f->f_ewin->l_next = l;
            f->f_ewin = l;
        
        }
    
    }
    
    return l;

}

static void update (struct f *f, char *s) {

    while (f->f_bwin && f->f_bwin != f->f_ewin) {
    
        fputs (s, stdout);
        fwrite (f->f_bwin->l_text, 1, f->f_bwin->l_len, stdout);
        
        if (f->f_bwin->l_len && f->f_bwin->l_text[f->f_bwin->l_len - 1] != '\n') {
            printf ("\n\\ No newline at end of file\n");
        }
        
        advance (f);
    
    }

}

static void range (size_t a, size_t b) {
    printf (((a == b) ? "%zu" : "%zu,%zu"), a, b);
}

static size_t wlen (struct f *f) {

    struct line *l = f->f_bwin, *e = f->f_ewin;
    size_t cnt = 0;
    
    while (l && l != e) {
    
        cnt++;
        l = l->l_next;
    
    }
    
    return cnt;

}

static void differ (struct f *f1, struct f *f2) {

    size_t cnt1 = f1->f_linecnt, cnt2 = f2->f_linecnt, len1 = wlen (f1), len2 = wlen (f2);
    
    if (len1 || len2) {
    
        if (len1 == 0) {
        
            printf ("%zua", cnt1);
            range (cnt2 + 1, cnt2 + len2);
        
        } else if (len2 == 0) {
        
            range (cnt1 + 1, cnt1 + len1);
            printf ("d%zu", cnt2);
        
        } else {
        
            range (cnt1 + 1, cnt1 + len1);
            putchar ('c');
            range (cnt2 + 1, cnt2 + len2);
        
        }
        
        putchar ('\n');
        
        if (len1) {
            update (f1, "< ");
        }
        
        if (len1 && len2) {
            printf ("---\n");
        }
        
        if (len2) {
            update (f2, "> ");
        }
        
        diffs++;
    
    }

}

static void diff (FILE *fp1, FILE *fp2) {

    struct line *l1, *s1, *b1, *l2, *s2, *b2;
    
    struct line *ll;
    struct f f1, f2;
    
    init_f (&f1, fp1);
    init_f (&f2, fp2);
    
    l1 = next (&f1);
    l2 = next (&f2);
    
    while (!l1->l_eof || !l2->l_eof) {
    
        if (equal_line (l1, l2)) {
        equal:
        
            advance (&f1);
            advance (&f2);
            
            l1 = next (&f1);
            l2 = next (&f2);
            
            continue;
        
        }
        
        s1 = b1 = l1;
        s2 = b2 = l2;
        
        next (&f1);
        next (&f1);
        
        next (&f2);
        next (&f2);
        
    search:
        
        next (&f2);
        ll = s1;
        
        do {
        
            if (equal_3 (ll, b2)) {
            
                l1 = ll;
                l2 = b2;
                
                aside (&f1, ll);
                aside (&f2, b2);
                
                differ (&f1, &f2);
                goto equal;
            
            }
            
            if (ll->l_eof) {
                break;
            }
            
            ll = stepup (ll);
        
        } while (ll);
        
        b2 = stepup (b2);
        
        next (&f1);
        ll = s2;
        
        do {
        
            if (equal_3 (b1, ll)) {
            
                l1 = b1;
                l2 = ll;
                
                aside (&f2, ll);
                aside (&f1, b1);
                
                differ (&f1, &f2);
                goto equal;
            
            }
            
            if (ll->l_eof) {
                break;
            }
            
            ll = stepup (ll);
        
        } while (ll);
        
        b1 = stepup (b1);
        goto search;
    
    }
    
    load_line_destroy_internal_data (f1.f_data);
    load_line_destroy_internal_data (f2.f_data);

}

int main (int argc, char **argv) {

    FILE *fp1 = 0, *fp2 = 0;
    
    if (argc && *argv) {
    
        const char *p;
        program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = p + 1;
        }
    
    }
    
    if (argc != 3) {
    
        fprintf (stderr, "Usage: %s file1 file2\n", program_name);
        return 1;
    
    }
    
    if (strcmp (argv[1], "-") == 0) {
        fp1 = stdin;
    } else if (strcmp (argv[2], "-") == 0) {
        fp2 = stdin;
    }
    
    if (!fp1 && !(fp1 = fopen (argv[1], "rb"))) {
    
        fprintf (stderr, "failed to open '%s' for reading\n", argv[1]);
        return 1;
    
    }
    
    if (!fp2 && !(fp2 = fopen (argv[2], "rb"))) {
    
        fprintf (stderr, "failed to open '%s' for reading\n", argv[2]);
        return 1;
    
    }
    
    diff (fp1, fp2);
    return diffs > 0;

}
