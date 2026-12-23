/******************************************************************************
 * @file            grep.h
 *****************************************************************************/
#ifndef     _GREP_H
#define     _GREP_H

struct grep_state {

    char **files;
    long nb_files;
    
    char **patterns;
    long nb_patterns;
    
    char flags[26];

};

extern struct grep_state *state;
extern const char *program_name;

#endif      /* _GREP_H */
