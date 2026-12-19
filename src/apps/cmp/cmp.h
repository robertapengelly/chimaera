/******************************************************************************
 * @file            cmp.h
 *****************************************************************************/
#ifndef     _CMP_H
#define     _CMP_H

struct cmp_state {

    char **files;
    long nb_files;
    
    int verbose;

};

extern struct cmp_state *state;
extern const char *program_name;

#endif      /* _CMP_H */
