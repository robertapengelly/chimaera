/******************************************************************************
 * @file            lib.h
 *****************************************************************************/
#ifndef     _LIB_H
#define     _LIB_H

#define     PATHSEP                     ":"

struct option {

    const char *rule;
    int (*callback) (const char *);

};

char *skip_whitespace (char *p);
void dynarray_add (void *__ptab, unsigned long *__nb_ptr, void *__data);

char *xstrdup (const char *__s);
char *xstrndup (const char *__s, unsigned long __len);

int xstrcasecmp (const char *__s1, const char *__s2);
int parse_args (char **__args, int __cnt);

void *xmalloc (unsigned long __sz);
void *xrealloc (void *__ptr, unsigned long __sz);


char *get_current_directory (void);

int change_directory (const char *__path);
int directory_exists (const char *__path);

#endif      /* _LIB_H */
