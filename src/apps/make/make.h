/******************************************************************************
 * @file            make.h
 *****************************************************************************/
#ifndef     _MAKE_H
#define     _MAKE_H

struct make_state {

    char **makefiles;
    unsigned long nb_makefiles;
    
    char **goals;
    unsigned long nb_goals;
    
    char **include_paths;
    unsigned long nb_include_paths;
    
    char **directories;
    unsigned long nb_directories;
    
    char *path;
    int quiet, no_print;
    
    int dry_run, env_override, keep_going;
    int ignore_errors;

};

extern struct make_state *state;
extern const char *program_name;

int rule_search_and_build (char *name);

#endif      /* _MAKE_H */
