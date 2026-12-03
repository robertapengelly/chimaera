/******************************************************************************
 * @file            rule.h
 *****************************************************************************/
#ifndef     _RULE_H
#define     _RULE_H

#include    "command.h"
#include    "dep.h"

struct rule {

    char *name;
    
    struct dep *deps;
    struct commands *cmds;
    
    const char *filename;
    unsigned long line_no;

};

struct suffix_rule {

    char *first, *second;
    struct commands *cmds;
    
    const char *filename;
    unsigned long line_no;
    
    struct suffix_rule *next;

};

extern struct suffix_rule *suffix_rules;
struct rule *rule_find (const char *name);

void rule_add (const char *filename, unsigned long line_no, char *name, struct dep *deps, struct commands *cmds);
void rule_add_suffix (const char *filename, unsigned long line_no, char *name, struct commands *cmds);
void rules_init (void);

#endif      /* _RULE_H */
