/******************************************************************************
 * @file            explorer.c
 *****************************************************************************/
#include    <sys/stat.h>
#include    <sys/wait.h>

#include    <ctype.h>
#include    <dirent.h>
#include    <stddef.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

#include    <image.h>
#include    <zaslon.h>

#include    "hashtab.h"
#include    "ll.h"
#include    "vector.h"

static char *serach_paths[] = {

    "/usr/share/applications",
    0

};

struct desktop_entry {

    char *name;
    char *exec;
    
    int terminal;

};

static char *skip_whitespace (char *p) {

    while (isspace ((int) *p)) {
        p++;
    }
    
    return p;

}

struct desktop_entry *entry = 0;

static void handler_destop_entry (const char *p) {

    if ((entry = malloc (sizeof (*entry)))) {
        memset (entry, 0, sizeof (*entry));
    }
    
    (void) p;

}

static void handler_exec (const char *p) {

    const char *q;
    
    if (!entry) {
        return;
    }
    
    p = skip_whitespace (p);
    
    if (*p == '=') {
    
        p = skip_whitespace (p + 1);
        
        if (*p == '\n' || *p == '\0') {
            return;
        }
        
        if (entry->exec) {
            free (entry->exec);
        }
        
        q = p;
        
        while (*q != '\n' && *q != '\0') {
            q++;
        }
        
        entry->exec = strndup (p, q - p);
    
    }

}

static void handler_name (const char *p) {

    const char *q;
    
    if (!entry) {
        return;
    }
    
    p = skip_whitespace (p);
    
    if (*p == '=') {
    
        p = skip_whitespace (p + 1);
        
        if (*p == '\n' || *p == '\0') {
            return;
        }
        
        if (entry->name) {
            free (entry->name);
        }
        
        q = p;
        
        while (*q != '\n' && *q != '\0') {
            q++;
        }
        
        entry->name = strndup (p, q - p);
    
    }

}

static void handler_terminal (const char *p) {

    if (!entry) {
        return;
    }
    
    p = skip_whitespace (p);
    
    if (*p == '=') {
    
        p = skip_whitespace (p + 1);
        
        if (*p == '\n' || *p == '\0') {
            return;
        }
        
        if (strncmp (p, "true", 4) == 0) {
            entry->terminal = 1;
        } else if (strncmp (p, "false", 5) == 0) {
            entry->terminal = 0;
        }
    
    }

}

static void handler_type (const char *p) {
    (void) p;
}

struct keyword_entry {

    const char *name;
    void (*handler) (const char *p);

};

static struct hashtab hashtab_keywords = { 0 };
static struct vector vec_entries = { 0 };

static struct keyword_entry keyword_table[] = {

    {   "[Desktop Entry]",  &handler_destop_entry   },
    
    {   "Exec",             &handler_exec           },
    {   "Name",             &handler_name           },
    {   "Terminal",         &handler_terminal       },
    {   "Type",             &handler_type           },
    
    {   0,                  0                       }

};

static void install_keyword_table (void) {

    struct keyword_entry *entry;
    struct hashtab_name *key;
    
    for (entry = &keyword_table; entry->name; entry++) {
    
        if (hashtab_get_key (&hashtab_keywords, entry->name)) {
            continue;
        }
        
        if (!(key = hashtab_alloc_name (entry->name))) {
            continue;
        }
        
        hashtab_put (&hashtab_keywords, key, entry);
    
    }

}

static struct keyword_entry *find_keyword (char *name) {

    struct hashtab_name *key;
    struct keyword_entry *entry;
    
    if ((key = hashtab_get_key (&hashtab_keywords, name))) {
    
        if ((entry = hashtab_get (&hashtab_keywords, key))) {
            return entry;
        }
    
    }
    
    return 0;

}

static void create_entry (const char *path) {

    FILE *fp;
    
    char *line, *line_end, *real_line, *temp, *q;
    unsigned long real_line_len;
    
    unsigned long new_line_number = 1;
    unsigned long newlines;
    
    struct keyword_entry *ke;
    void *load_line_internal_data = NULL;
    
    if (!(fp = fopen (path, "r"))) {
        return;
    }
    
    load_line_internal_data = load_line_create_internal_data (&new_line_number);
    
    while (!load_line (&line, &line_end, &real_line, &real_line_len, &newlines, fp, &load_line_internal_data)) {
    
        line = skip_whitespace (line);
        
        if (*line == '\n' || *line == '\0') {
            continue;
        }
        
        q = line;
        
        if (*q == '[') {
        
            while (*q >= 0x20 && *q <= 0x7f) {
            
                if (*q == ']') {
                
                    q++;
                    break;
                
                }
                
                q++;
            
            }
        
        } else {
        
            while (*q > 0x20 && *q < 0x7f) {
            
                if (*q == '=') {
                    break;
                }
                
                q++;
            
            }
        
        }
        
        if (!(temp = strndup (line, q - line))) {
            continue;
        }
        
        line = skip_whitespace (q);
        
        if ((ke = find_keyword (temp))) {
            ke->handler (line);
        }
        
        free (temp);
    
    }
    
    load_line_destroy_internal_data (load_line_internal_data);
    fclose (fp);
    
    if (!entry) {
        return;
    }
    
    if (entry->name && entry->exec) {
    
        vec_push (&vec_entries, entry);
        return;
    
    }
    
    if (entry->exec) {
        free (entry->exec);
    }
    
    if (entry->name) {
        free (entry->name);
    }
    
    free (entry);

}

static void refresh_list (void) {

    struct dirent *de;
    DIR *dir;
    
    struct desktop_entry *ent;
    char **path, *temp, *name;
    
    struct stat st;
    size_t len, i, j;
    
    while ((ent = vec_pop (&vec_entries))) {
    
        if (ent->exec) {
            free (ent->exec);
        }
        
        if (ent->name) {
            free (ent->name);
        }
        
        free (ent);
    
    }
    
    for (path = serach_paths; *path; path++) { 
    
        if ((dir = opendir (*path))) {
        
            while ((de = readdir (dir))) {
            
                temp = malloc (strlen (*path) + 1 + strlen (de->d_name) + 1);
                sprintf (temp, "%s/%s", *path, de->d_name);
                
                if (stat (temp, &st) < 0) {
                
                    free (temp);
                    continue;
                
                }
                
                if ((st.st_mode & S_IFMT) == S_IFDIR) {
                
                    free (temp);
                    continue;
                
                }
                
                len = strlen (temp);
                
                if (strlen (de->d_name) < 9 || strcmp (temp + (len - 8), ".desktop")) {
                
                    free (temp);
                    continue;
                
                }
                
                create_entry (temp);
                free (temp);
            
            }
            
            closedir (dir);
            
            for (i = 1; i < vec_entries.length; i++) {
            
                ent = vec_entries.data[i];
                
                name = ent->name;
                j = i;
                
                while (j && strcmp (((struct desktop_entry *) vec_entries.data[j - 1])->name, name) > 0) {
                
                    vec_entries.data[j] = vec_entries.data[j - 1];
                    j--;
                
                }
                
                vec_entries.data[j] = ent;
            
            }
        
        }
    
    }

}

#define     MIN(a,b)                    ((a) < (b) ? (a) : (b))

#define     LIST_ROWS                   (MIN ((size_t) 8, vec_entries.length))
#define     LIST_TOP                    (((size_t) 100 - LIST_ROWS * 6) / 2)

static int draw_label (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text) {
    return zaslon_create_window (x, y, width, height, background, foreground, text ? text : "");
}

static int draw_item (size_t row, size_t first, size_t selected) {

    size_t index = first + row, active = index < vec_entries.length && index == selected;
    return draw_label (20, LIST_TOP + row * 6, 60, 6, active ? 0x000000 : 0xFFFFFF, active ? 0xFFFFFF : 0x000000, index < vec_entries.length ? ((struct desktop_entry *) vec_entries.data[index])->name : "");

}

static int update_item (size_t row, size_t first, size_t selected) {

    size_t index = first + row, active = index < vec_entries.length && index == selected;
    return zaslon_set_window_colours (20, LIST_TOP + row * 6, 60, 6, active ? 0x000000 : 0xFFFFFF, active ? 0xFFFFFF : 0x000000);
    
}

static int draw_list (size_t first, size_t selected) {

    size_t i;
    
    for (i = 0; i < LIST_ROWS; i++) {
    
        if (draw_item (i, first, selected)) {
            return 1;
        }
    
    }
    
    return 0;

}

static int draw_start_button (void) {

    uint8_t *image, *scaled;
    
    uint32_t crop_x = 0, crop_y = 0, crop_width, crop_height;
    uint32_t aspect_width, aspect_height;
    uint32_t width, height, scaled_width;
    uint32_t pixels_wide, pixels_high, display_type;
    
    int ret;
    
    if (zaslon_create_window (1, 92, 8, 8, ZASLON_TRANSPARENT, 0x000000, "") || zaslon_get_window_size (1, 92, 8, 8, &pixels_wide, &pixels_high, &display_type) ||
        zaslon_get_pixel_aspect (&aspect_width, &aspect_height)) {
        return 1;
    }
    
    if (!(image = image_load_png ("/usr/share/icons/start.png", &width, &height))) {
        return 1;
    }
    
    if (height % 3) {
    
        free (image);
        return 1;
    
    }
    
    crop_width = width;
    crop_height = height / 3;
    
    if (image_get_visible_bounds (image, width, height, &crop_x, &crop_y, &crop_width, &crop_height)) {
    
        free (image);
        return 1;
    
    }
    
    scaled = image_scale_aspect (image, width, height, crop_x, crop_y, crop_width, crop_height, pixels_high, aspect_width, aspect_height, &scaled_width);
    free (image);
    
    if (!scaled) {
        return 1;
    }
    
    ret = zaslon_clear_region (1, 92, 8, 8) || zaslon_create_window (1, 92, ZASLON_PIXELS (scaled_width), 8, ZASLON_TRANSPARENT, 0x000000, "") ||
        zaslon_draw_image (1, 92, ZASLON_PIXELS (scaled_width), 8, 0, 0, scaled_width, pixels_high, ZASLON_TRANSPARENT, scaled, (size_t) scaled_width * 4);
    
    free (scaled);
    return ret;

}

int main (int argc, char **argv) {

    size_t selected = 0, previous, first = 0;
    
    char *child_argv[4] = { 0 };
    int ret = 0, wstatus, ch;
    
    struct desktop_entry *de;
    pid_t pid;
    
    (void) argc;
    (void) argv;
    
    if (zaslon_initialize ()) {
        return 1;
    }
    
    install_keyword_table ();
    
    if (zaslon_create_window (0, 94, 100, 6, 0x333333, 0x000000, "")) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (draw_start_button ()) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (draw_label (0, 0, 100, 6, 0xAAAAAA, 0x000000, "  Welcome to Chimaera OS")) {
    
        ret = 1;
        goto finish;
    
    }
    
    for (;;) {
        
        refresh_list ();
        
        if (zaslon_create_border (20, LIST_TOP, 60, LIST_ROWS * 6, 8, 0xAA0000) || draw_list (first, selected) || zaslon_show_windows ()) {
        
            ret = 1;
            goto finish;
        
        }
        
        while ((ch = getchar ()) != EOF && ch != 'q') {
        
            if (ch == '\n' || ch == '\r') {
            
                if ((de = (struct desktop_entry *) vec_entries.data[selected])) {
                
                    memset (child_argv, 0, sizeof (char *) * 4);
                    
                    if (!(pid = fork ())) {
                    
                        if (de->terminal) {
                        
                            child_argv[0] = "/usr/bin/terminal";
                            child_argv[1] = "-c";
                            child_argv[2] = de->exec;
                            
                            execve (child_argv[0], child_argv, __environ);
                        
                        } else {
                        
                            child_argv[0] = de->exec;
                            execve (child_argv[0], child_argv, __environ);
                        
                        }
                        
                        _exit (127);
                    
                    }
                    
                    if (pid < 0) {
                        continue;
                    }
                    
                    waitpid (pid, &wstatus, 0);
                
                }
                
                zaslon_clear_region (20, LIST_TOP, 60, LIST_ROWS * 6);
                
                first = 0;
                selected = 0;
                
                break;
            
            }
            
            if (ch == '\x1b') {
            
                if ((ch = getchar ()) == EOF) {
                    break;
                }
                
                if (ch != '[') {
                    continue;
                }
                
                if ((ch = getchar ()) == EOF) {
                    break;
                }
                
                while (ch >= 0x20 && ch <= 0x3F) {
                    ch = getchar ();
                }
                
                if (ch == EOF) {
                    break;
                }
                
                previous = selected;
                
                if (ch == 'A' && selected) {
                    selected--;
                } else if (ch == 'B' && selected + 1 < vec_entries.length) {
                    selected++;
                }
                
                if (selected < first || selected - first >= LIST_ROWS) {
                
                    first = selected < first ? selected : selected - LIST_ROWS + 1;
                    
                    if (draw_list (first, selected)) {
                    
                        ret = 1;
                        break;
                    
                    }
                
                } else if (previous != selected && (update_item (previous - first, first, selected) || update_item (selected - first, first, selected))) {
                
                    ret = 1;
                    break;
                
                }
                
                if (previous != selected && zaslon_show_windows ()) {
                
                    ret = 1;
                    break;
                
                }
            
            }
        
        }
        
        if (ch == 'q') {
            break;
        }
    
    }
    
finish:
    
    if (zaslon_shutdown ()) {
        ret = 1;
    }
    
    return ret;

}
