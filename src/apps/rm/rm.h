/******************************************************************************
 * @file            rm.h
 *****************************************************************************/
#ifndef     _RM_H
#define     _RM_H

struct rm_state {

    const char **files;
    long nb_files;
    
    int fflag;
    int iflag;
    int rflag;

};

extern struct rm_state *state;
extern const char *program_name;

#endif      /* _RM_H */
