/******************************************************************************
 * @file            lib.h
 *****************************************************************************/
#ifndef     _LIB_H
#define     _LIB_H

void parse_args (int argc, char **argv, int optind);

char *xstrdup (const char *__p);
char *xstrndup (const char *__s, unsigned long __len);

void *xmalloc (unsigned long __size);
void *xrealloc (void *__ptr, unsigned long __size);

#endif      /* _LIB_H */
