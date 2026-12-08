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
    
    unsigned long *new_line_number_p;

};

#define     CAPACITY_INCREMENT          256

int load_line (char **line_p, char **line_end_p, char **real_line_p, unsigned long *real_line_len_p, unsigned long *newlines_p, FILE *ifp, void **load_line_internal_data_p) {

    struct load_line_data *ll_data = *load_line_internal_data_p;
    
    unsigned long pos_in_real_line = 0, pos_in_line;
    char *temp;
    
    if (ll_data->end_of_prev_real_line) {
    
        memmove (ll_data->real_line, ll_data->real_line + ll_data->end_of_prev_real_line, ll_data->read_size - ll_data->end_of_prev_real_line);
        
        ll_data->read_size -= ll_data->end_of_prev_real_line;
        ll_data->end_of_prev_real_line = 0;
    
    }
    
    while (1) {
    
        if (pos_in_real_line >= ll_data->capacity) {
        
            if (ll_data->capacity > (unsigned long) -1 - CAPACITY_INCREMENT - 2) {
                return 4;
            }
            
            ll_data->capacity += CAPACITY_INCREMENT;
            
            if (!(temp = realloc (ll_data->real_line, ll_data->capacity + 1))) {
                return 4;
            }
            
            ll_data->real_line = temp;
            
            if (!(temp = realloc (ll_data->line, ll_data->capacity + 2))) {
                return 4;
            }
            
            ll_data->line = temp;
        
        }
        
        if (pos_in_real_line >= ll_data->read_size) {
        
            ll_data->read_size = fread (ll_data->real_line + pos_in_real_line, 1, ll_data->capacity - pos_in_real_line, ifp) + pos_in_real_line;
            
            if (ferror (ifp)) {
                return 4;
            }
            
            ll_data->real_line[ll_data->read_size] = '\0';
        
        }
        
        while (pos_in_real_line < ll_data->read_size) {
        
            if (ll_data->real_line[pos_in_real_line++] == '\n') {
                goto done;
            }
        
        }
        
        if (feof (ifp)) {
        
            if (pos_in_real_line == 0) {
                return 1;
            }
            
            break;
        
        }
    
    }
    
done:
    
    pos_in_line = pos_in_real_line;
    
    if (pos_in_line && ll_data->real_line[pos_in_line - 1] == '\n') {
    
        pos_in_line--;
        
        if (pos_in_line && ll_data->real_line[pos_in_line - 1] == '\r') {
            pos_in_line--;
        }
    
    }
    
    memcpy (ll_data->line, ll_data->real_line, pos_in_line);
    
    ll_data->line[pos_in_line] = '\n';
    ll_data->line[pos_in_line + 1] = '\0';
    
    ll_data->end_of_prev_real_line = pos_in_real_line;
    
    *line_p = ll_data->line;
    *line_end_p = ll_data->line + pos_in_line;
    
    *real_line_p = ll_data->real_line;
    *real_line_len_p = pos_in_real_line;
    
    *newlines_p = 0;
    return 0;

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

void *load_line_create_internal_data (unsigned long *new_line_number_p) {

    struct load_line_data *ll_data = malloc (sizeof (*ll_data));
    
    if (!ll_data) {
        return NULL;
    }
    
    ll_data->capacity = 0;
    ll_data->line = NULL;
    ll_data->real_line = NULL;
    
    ll_data->read_size = 0;
    ll_data->end_of_prev_real_line = 0;
    
    ll_data->new_line_number_p = new_line_number_p;
    return ll_data;

}
