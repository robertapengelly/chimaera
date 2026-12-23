/******************************************************************************
 * @file            ll.c
 *****************************************************************************/
#include    <stddef.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>

#include    "ll.h"

struct load_line_data {

    char *line, *real_line;
    
    unsigned long capacity, read_size;
    unsigned long end_of_prev_real_line;

};

#define     CAPACITY_INCREMENT          256

void *xmalloc (unsigned long __size);
void *xrealloc (void *__ptr, unsigned long __size);

int load_line (char **line_p, char **line_end_p, FILE *ifp, void **load_line_internal_data_p) {

    struct load_line_data *ll_data = *load_line_internal_data_p;
    unsigned long pos_in_line = 0, pos_in_real_line = 0;
    
    if (ll_data->end_of_prev_real_line) {
    
        memmove (ll_data->real_line, ll_data->real_line + ll_data->end_of_prev_real_line, ll_data->read_size - ll_data->end_of_prev_real_line);
        
        ll_data->read_size -= ll_data->end_of_prev_real_line;
        ll_data->end_of_prev_real_line = 0;
    
    }
    
    while (1) {
    
        if (pos_in_line >= ll_data->capacity || pos_in_real_line >= ll_data->capacity) {
        
            ll_data->capacity += CAPACITY_INCREMENT;
            
            ll_data->line = xrealloc (ll_data->line, ll_data->capacity + 2);
            ll_data->real_line = xrealloc (ll_data->real_line, ll_data->capacity + 1);
        
        }
        
        if (pos_in_real_line >= ll_data->read_size) {
        
            ll_data->read_size = fread (ll_data->real_line + pos_in_real_line, 1, ll_data->capacity - pos_in_real_line, ifp) + pos_in_real_line;
            
            if (ferror (ifp)) {
                return 4;
            }
            
            ll_data->real_line[ll_data->read_size] = '\0';
        
        }
        
        while (pos_in_real_line < ll_data->read_size && pos_in_line < ll_data->capacity) {
        
            ll_data->line[pos_in_line] = ll_data->real_line[pos_in_real_line++];
            
            if (ll_data->line[pos_in_line] == '\n') {
            
                ll_data->line[pos_in_line + 1] = '\0';
                ll_data->end_of_prev_real_line = pos_in_real_line;
                
                *line_p = ll_data->line;
                *line_end_p = ll_data->line + pos_in_line + 1;
                
                return 0;
            
            }
            
            pos_in_line++;
        
        }
        
        if (feof (ifp)) {
        
            if (ll_data->read_size == 0) {
                return 1;
            }
            
            ll_data->line[pos_in_line] = '\0';
            
            ll_data->end_of_prev_real_line = 0;
            ll_data->read_size = 0;
            
            *line_p = ll_data->line;
            *line_end_p = ll_data->line + pos_in_line;
            
            return 0;
        
        }
    
    }

}

void load_line_destroy_internal_data (void *load_line_internal_data) {

    struct load_line_data *ll_data;
    
    if (load_line_internal_data) {
    
        ll_data = load_line_internal_data;
        
        free (ll_data->line);
        free (ll_data->real_line);
        free (ll_data);
    
    }

}

void *load_line_create_internal_data (void) {

    struct load_line_data *ll_data = xmalloc (sizeof (*ll_data));
    
    ll_data->capacity = 0;
    ll_data->line = NULL;
    ll_data->real_line = NULL;
    
    ll_data->read_size = 0;
    ll_data->end_of_prev_real_line = 0;
    
    return ll_data;

}
