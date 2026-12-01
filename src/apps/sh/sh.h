/******************************************************************************
 * @file            sh.h
 *****************************************************************************/
#ifndef     _SH_H
#define     _SH_H

struct sh_state {

    const char **files;
    long nb_files;
    
    const char **args;
    long nb_args;

};

extern struct sh_state *state;
extern const char *program_name;

#endif      /* _SH_H */
