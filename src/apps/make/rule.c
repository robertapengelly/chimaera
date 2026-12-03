/******************************************************************************
 * @file            rule.c
 *****************************************************************************/
#include    <stdlib.h>
#include    <string.h>

#include    "command.h"
#include    "dep.h"
#include    "hashtab.h"
#include    "lib.h"
#include    "rule.h"

static struct hashtab hashtab_rules = { 0 };
struct suffix_rule *suffix_rules = 0;

struct rule *rule_find (const char *name) {

    struct hashtab_name *key;
    
    char *hash_tagged_name = 0;
    char *dot = 0, *ptr = 0;
    
    if (!(key = hashtab_get_key (&hashtab_rules, name))) {
    
        hash_tagged_name = xstrdup (name);
        
        /* Find the begining of the filename. */
        if (!(ptr = strrchr (hash_tagged_name, '/'))) {
            ptr = strrchr (hash_tagged_name, '\\');
        }
        
        if (!ptr) {
            ptr = hash_tagged_name;
        } else {
            ptr++;
        }
        
        /* Replace filename by '%'. */
        if (*ptr) {
        
            dot = strrchr (ptr, '.');
            *ptr++ = '%';
            
            if (dot) {
                memmove (ptr, dot, strlen (dot) + 1);
            } else {
                *ptr = '\0';
            }
        
        }
        
        if (!(key = hashtab_get_key (&hashtab_rules, hash_tagged_name))) {
        
            free (hash_tagged_name);
            
            hash_tagged_name = xstrdup (name);
            ptr = hash_tagged_name;
            
            /* Replace filename by '%'. */
            if (*ptr) {
            
                dot = strrchr (ptr, '.');
                *ptr++ = '%';
                
                if (dot) {
                    memmove (ptr, dot, strlen (dot) + 1);
                } else {
                    *ptr = '\0';
                }
            
            }
            
            key = hashtab_get_key (&hashtab_rules, hash_tagged_name);
            free (hash_tagged_name);
            
            if (!key) {
                return 0;
            }
        
        }
    
    }
    
    return hashtab_get (&hashtab_rules, key);

}

void rule_add (const char *filename, unsigned long line_no, char *name, struct dep *deps, struct commands *cmds) {

    struct hashtab_name *key;
    struct rule *r;
    
    if (!(key = hashtab_alloc_name (xstrdup (name)))) {
        return;
    }
    
    r = xmalloc (sizeof (*r));
    
    r->name = xstrdup (name);
    r->deps = deps;
    r->cmds = cmds;
    
    r->filename = xstrdup (filename);
    r->line_no = line_no;
    
    hashtab_put (&hashtab_rules, key, r);

}

void rule_add_suffix (const char *filename, unsigned long line_no, char *name, struct commands *cmds) {

    struct suffix_rule *s = xmalloc (sizeof (*s));
    char *p;
    
    if ((p = strchr (name + 1, '.'))) {
    
        s->second = xstrdup (p);
        *p = '\0';
    
    }
    
    s->first = xstrdup (name);
    
    s->cmds = cmds;
    s->next = suffix_rules;
    
    s->filename = xstrdup (filename);
    s->line_no = line_no;
    
    suffix_rules = s;

}

void rules_init (void) {}
