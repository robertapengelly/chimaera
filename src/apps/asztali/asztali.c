/******************************************************************************
 * @file            asztali.c
 *****************************************************************************/
#include    <sys/select.h>
#include    <sys/stat.h>
#include    <sys/wait.h>

#include    <ctype.h>
#include    <dirent.h>
#include    <errno.h>
#include    <signal.h>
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

static uint32_t find_process (const char *module) {

    struct dirent *de;
    DIR *dir;
    
    char path[64], name[256], *end;
    FILE *fp;
    
    pid_t pid, self = getpid ();
    size_t length, module_length;
    
    if (!(dir = opendir ("/proc"))) {
        return 0;
    }
    
    module_length = strlen (module);
    
    while ((de = readdir (dir))) {
    
        pid = strtoul (de->d_name, &end, 10);
        
        if (*end || !pid || pid == self) {
            continue;
        }
        
        sprintf (path, "/proc/%lu/status", pid);
        
        if (!(fp = fopen (path, "r"))) {
            continue;
        }
        
        length = fread (name, 1, sizeof (name) - 1, fp);
        name[length] = '\0';
        
        if (length > module_length + 6 && strncmp (name, "Name:\t", 6) == 0 &&
            strncmp (name + 6, module, module_length) == 0 && name[6 + module_length] == '\n') {
        
            fclose (fp);
            
            closedir (dir);
            return (uint32_t) pid;
        
        }
        
        fclose (fp);
    
    }
    
    closedir (dir);
    return 0;

}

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

struct child_process {

    const char *name;
    pid_t pid;

};

static struct vector running_children = { 0 };
static int keyboard_fd = -1;

static int close_child (void) {

    struct child_process *child;
    pid_t pid;
    
    if (running_children.length) {
    
        child = (struct child_process *) running_children.data[running_children.length - 1];
        pid = child->pid;
        
        if (kill (pid, SIGTERM) < 0 && errno != ESRCH) {
            return 1;
        }
    
    }
    
    return 0;

}

static int draw_menus (struct menu_entry *menu, size_t count, int index);

static int read_key (void) {

    unsigned char ch;
    int ret, status;
    
    pid_t pid;
    size_t i;
    
    struct timeval timeout;
    fd_set readfds;
    
    struct child_process *child;
    
    struct menu_entry *menu = 0;
    size_t menu_size = 0;
    
    for (;;) {
    
        while (running_children.length) {
        
            pid = waitpid (-1, &status, WNOHANG);
            
            if (pid < 0 && errno == EINTR) {
                continue;
            }
            
            if (pid < 0) {
            
                if (errno != ECHILD) {
                    return EOF;
                }
                
                running_children.length = 0;
                break;
            
            }
            
            if (!pid) {
                break;
            }
            
            for (i = 0; i < running_children.length; i++) {
            
                child = (struct child_process *) running_children.data[i];
                
                if (child->pid == pid) {
                
                    free (child->name);
                    free (child);
                    
                    running_children.length--;
                    
                    memmove (running_children.data + i, running_children.data + i + 1, (running_children.length - i) * sizeof (void *));
                    break;
                
                }
            
            }
            
            if (running_children.length > 0) {
            
                child = (struct child_process *) running_children.data[running_children.length - 1];
                
                if (zaslon_get_app_menu (child->pid, &menu, &menu_size)) {
                    return EOF;
                }
            
            }
            
            ret = zaslon_child_exited ((uint32_t) pid) || draw_menus (menu, menu_size, -1) || zaslon_show_windows ();
            free (menu);
            
            menu = 0;
            menu_size = 0;
            
            if (ret) {
                return EOF;
            }
        
        }
        
        FD_ZERO (&readfds);
        FD_SET (keyboard_fd, &readfds);
        
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        
        ret = select (keyboard_fd + 1, &readfds, 0, 0, running_children.length ? &timeout : 0);
        
        if (ret < 0 && errno == EINTR) {
            continue;
        }
        
        if (ret < 0) {
            return EOF;
        }
        
        if (!ret) {
            continue;
        }
        
        ret = read (keyboard_fd, &ch, 1);
        
        if (ret < 0 && (errno == EAGAIN || errno == EINTR)) {
            continue;
        }
        
        if (ret != 1) {
            return EOF;
        }
        
        return ch;
    
    }

}

static int draw_menu_label (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t background, uint32_t foreground, const char *text) {
    return zaslon_create_window (x, y, width, height, background, foreground, "") || zaslon_create_window (x + 1, y + 1, width - 2, height - 2, ZASLON_TRANSPARENT, foreground, text ? text : "");
}

static const char *menu_titles[] = {

    "Applications"

};

static int draw_menus (struct menu_entry *menu, size_t count, int index) {

    struct child_process *child;
    
    size_t i;
    int active;
    
    if (running_children.length == 0) {
    
        size_t count = sizeof (menu_titles) / sizeof (menu_titles[0]);
        
        for (i = 0; i < count; i++) {
        
            active = index >= 0 && (size_t) index == i;
            
            if (zaslon_clear_region (i * 22, 0, 22, 5) || zaslon_create_window_aligned (i * 22, 0, 22, 5, active ? 0xFFFBFE : ZASLON_TRANSPARENT, active ? 0x1C1B1F : 0xDEDEDE, menu_titles[i], ZASLON_ALIGN_CENTER)) {
                return 1;
            }
        
        }
        
        if (index == 0) {
        
            struct desktop_entry *de;
            
            char *child_argv[4] = { 0 };
            int pid, ch;
            
            int previous = -1, selected = vec_entries.length ? 0 : -1;
            
            for (i = 0; i < vec_entries.length; i++) {
            
                de = (struct desktop_entry *) vec_entries.data[i];
                
                if (zaslon_clear_region (0, (i * 7) + 5, 22, 7) || draw_menu_label (0, (i * 7) + 5, 22, 7, 0x1C1B1F, 0xDEDEDE, de->name)) {
                    return 1;
                }
            
            }
            
            for (;;) {
            
                if (previous >= 0) {
                
                    de = (struct desktop_entry *) vec_entries.data[previous];
                    
                    if (zaslon_clear_region (0, (previous * 7) + 5, 22, 7) || draw_menu_label (0, (previous * 7) + 5, 22, 7, 0x1C1B1F, 0xDEDEDE, de->name)) {
                        return 1;
                    }
                
                }
                
                if (selected >= 0) {
                
                    de = (struct desktop_entry *) vec_entries.data[selected];
                    
                    if (zaslon_clear_region (0, (selected * 7) + 5, 22, 7) || draw_menu_label (0, (selected * 7) + 5, 22, 7, 0x36343B, 0xE6E1E5, de->name)) {
                        return 1;
                    }
                
                }
                
                if (zaslon_show_windows ()) {
                    return 1;
                }
                
                while ((ch = read_key ()) != EOF) {
                
                    if (ch == '\n' || ch == '\r') {
                    
                        count = vec_entries.length;
                        
                        if ((count && zaslon_clear_region (0, 5, 22, count * 7)) || draw_menus (0, 0, -1) || zaslon_show_windows ()) {
                            return 1;
                        }
                        
                        if (selected >= 0 && (de = (struct desktop_entry *) vec_entries.data[selected])) {
                        
                            memset (child_argv, 0, sizeof (char *) * 4);
                            
                            if (!(pid = fork ())) {
                            
                                close (keyboard_fd);
                                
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
                                return 1;
                            }
                            
                            if (!(child = malloc (sizeof (*child)))) {
                                return 1;
                            }
                            
                            child->name = strdup (de->name);
                            child->pid = pid;
                            
                            if (vec_push (&running_children, child)) {
                            
                                free (child->name);
                                free (child);
                                
                                return 1;
                            
                            }
                            
                            return draw_menus (0, 0, -1) || zaslon_show_windows ();
                        
                        }
                        
                        return 0;
                    
                    }
                    
                    if (ch == '\x1b') {
                    
                        char sequence[3];
                        size_t length = 0;
                        
                        struct timeval timeout;
                        fd_set readfds;
                        
                        int ready;
                        
                        FD_ZERO (&readfds);
                        FD_SET (keyboard_fd, &readfds);
                        
                        timeout.tv_sec = 0;
                        timeout.tv_usec = 100000;
                        
                        ready = select (keyboard_fd + 1, &readfds, 0, 0, &timeout);
                        
                        if (ready < 0) {
                            return 1;
                        }
                        
                        if (!ready) {
                            return (vec_entries.length && zaslon_clear_region (0, 5, 22, vec_entries.length * 7)) || draw_menus (0, 0, -1) || zaslon_show_windows ();
                        }
                        
                        if ((ch = read_key ()) == EOF) {
                            break;
                        }
                        
                        if (ch != '[') {
                            continue;
                        }
                        
                        if ((ch = read_key ()) == EOF) {
                            break;
                        }
                        
                        while (ch >= 0x20 && ch <= 0x3F) {
                        
                            if (length < sizeof (sequence)) {
                                sequence[length++] = ch;
                            } else {
                                length = sizeof (sequence) + 1;
                            }
                            
                            ch = read_key ();
                        
                        }
                        
                        if (ch == EOF) {
                            break;
                        }
                        
                        previous = selected;
                        
                        if (ch == 'A' && selected > 0) {
                        
                            selected--;
                            break;
                        
                        }
                        
                        if (ch == 'B' && selected >= 0 && (size_t) selected + 1 < vec_entries.length) {
                        
                            selected++;
                            break;
                        
                        }
                    
                    }
                
                }
                
                if (ch == EOF) {
                    return 1;
                }
            
            }
        
        }
        
        return 0;
    
    }
    
    child = running_children.data[running_children.length - 1];
    active = index >= 0 && (size_t) index == 0 && menu && count > 0;
    
    if (zaslon_clear_region (0, 0, 22, 5) || zaslon_create_window_aligned (0, 0, 22, 5, active ? 0xFFFBFE : ZASLON_TRANSPARENT, active ? 0x1C1B1F : 0xDEDEDE, child->name, ZASLON_ALIGN_CENTER)) {
        return 1;
    }
    
    if (menu && count > 0) {
    
        int previous = -1, selected = (menu && count > 0) ? 0 : -1, ch, ret, result;
        pid_t pid = child->pid;
        
        for (i = 0; i < count; i++) {
        
            if (zaslon_clear_region (0, (i * 7) + 5, 22, 7) || draw_menu_label (0, (i * 7) + 5, 22, 7, 0x1C1B1F, 0xDEDEDE, menu[i].name)) {
                return 1;
            }
        
        }
        
        for (;;) {
        
            if (previous >= 0) {
            
                if (zaslon_clear_region (0, (previous * 7) + 5, 22, 7) || draw_menu_label (0, (previous * 7) + 5, 22, 7, 0x1C1B1F, 0xDEDEDE, menu[previous].name)) {
                    return 1;
                }
            
            }
            
            if (selected >= 0) {
            
                if (zaslon_clear_region (0, (selected * 7) + 5, 22, 7) || draw_menu_label (0, (selected * 7) + 5, 22, 7, 0x36343B, 0xE6E1E5, menu[selected].name)) {
                    return 1;
                }
            
            }
            
            if (zaslon_show_windows ()) {
                return 1;
            }
            
            while ((ch = read_key ()) != EOF) {
            
                if (ch == '\n' || ch == '\r') {
                
                    if (zaslon_clear_region (0, 5, 22, count * 7) || draw_menus (0, 0, -1) || zaslon_show_windows ()) {
                        return 1;
                    }
                    
                    if (!running_children.length || ((struct child_process *) running_children.data[running_children.length - 1])->pid != pid) {
                        return 0;
                    }
                    
                    ret = zaslon_call_app_menu ((uint32_t) pid, (size_t) selected, &result);
                    
                    if (ret == ZASLON_MENU_NO_RESULT) {
                        return 0;
                    }
                    
                    return ret ? 1 : result;
                
                }
                
                if (ch == '\x1b') {
                
                    char sequence[3];
                    size_t length = 0;
                    
                    struct timeval timeout;
                    fd_set readfds;
                    
                    int ready;
                    
                    FD_ZERO (&readfds);
                    FD_SET (keyboard_fd, &readfds);
                    
                    timeout.tv_sec = 0;
                    timeout.tv_usec = 100000;
                    
                    ready = select (keyboard_fd + 1, &readfds, 0, 0, &timeout);
                    
                    if (ready < 0) {
                        return 1;
                    }
                    
                    if (!ready) {
                        return (count > 0 && zaslon_clear_region (0, 5, 22, count * 7)) || draw_menus (0, 0, -1) || zaslon_show_windows ();
                    }
                    
                    if ((ch = read_key ()) == EOF) {
                        break;
                    }
                    
                    if (ch != '[') {
                        continue;
                    }
                    
                    if ((ch = read_key ()) == EOF) {
                        break;
                    }
                    
                    while (ch >= 0x20 && ch <= 0x3F) {
                    
                        if (length < sizeof (sequence)) {
                            sequence[length++] = ch;
                        } else {
                            length = sizeof (sequence) + 1;
                        }
                        
                        ch = read_key ();
                    
                    }
                    
                    if (ch == EOF) {
                        break;
                    }
                    
                    previous = selected;
                    
                    if (ch == 'A' && selected > 0) {
                    
                        selected--;
                        break;
                    
                    }
                    
                    if (ch == 'B' && selected >= 0 && (size_t) selected + 1 < count) {
                    
                        selected++;
                        break;
                    
                    }
                
                }
            
            }
            
            if (ch == EOF) {
                return 1;
            }
        
        }
    
    }
    
    return 0;

}

int main (int argc, char **argv) {

    struct menu_entry *menu;
    size_t count;
    
    struct child_process *child;
    int ret = 0, ch;
    
    if (find_process ("asztali")) {
        return 0;
    }
    
    (void) argc;
    (void) argv;
    
    if (zaslon_initialize ()) {
        return 1;
    }
    
    install_keyword_table ();
    
    if (zaslon_create_window (0, 0, 100, 5, 0x1C1B1F, 0x000000, "")) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (draw_menus (0, 0, -1)) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (zaslon_show_windows ()) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (zaslon_set_child_bounds (0, 5, 100, 95)) {
    
        ret = 1;
        goto finish;
    
    }
    
    if ((keyboard_fd = zaslon_open_input ()) < 0 || zaslon_register_shortcut (keyboard_fd, ZASLON_KEY_F1, ZASLON_MOD_ALT, "\x1b[1;3P") ||
        zaslon_register_shortcut (keyboard_fd, ZASLON_KEY_F4, ZASLON_MOD_ALT, "\x1b[1;3S")) {
    
        ret = 1;
        goto finish;
    
    }
    
    for (;;) {
        
        refresh_list ();
        
        while ((ch = read_key ()) != EOF) {
        
            if (ch == '\x1b') {
            
                char sequence[3];
                size_t length = 0;
                
                if ((ch = read_key ()) == EOF) {
                    break;
                }
                
                if (ch != '[') {
                    continue;
                }
                
                if ((ch = read_key ()) == EOF) {
                    break;
                }
                
                while (ch >= 0x20 && ch <= 0x3F) {
                
                    if (length < sizeof (sequence)) {
                        sequence[length++] = ch;
                    } else {
                        length = sizeof (sequence) + 1;
                    }
                    
                    ch = read_key ();
                
                }
                
                if (ch == EOF) {
                    break;
                }
                
                if (ch == 'S' && length == sizeof (sequence) && sequence[0] == '1' && sequence[1] == ';' && sequence[2] == '3') {
                
                    if (close_child ()) {
                    
                        ret = 1;
                        goto finish;
                    
                    }
                    
                    continue;
                
                }
                
                if (ch == 'P' && length == sizeof (sequence) && sequence[0] == '1' && sequence[1] == ';' && sequence[2] == '3') {
                
                    if (zaslon_grab_input (1)) {
                    
                        ret = 1;
                        goto finish;
                    
                    }
                    
                    if (running_children.length > 0) {
                    
                        child = (struct child_process *) running_children.data[running_children.length - 1];
                        
                        if (zaslon_get_app_menu (child->pid, &menu, &count)) {
                        
                            ret = 1;
                            goto finish;
                        
                        }
                        
                        ret = draw_menus (menu, count, 0);
                        free (menu);
                    
                    } else {
                        ret = draw_menus (0, 0, 0);
                    }
                    
                    if (zaslon_grab_input (0) || ret) {
                    
                        ret = 1;
                        goto finish;
                    
                    }
                    
                    break;
                
                }
            
            }
        
        }
        
        if (ch == EOF) {
        
            ret = 1;
            break;
        
        }
    
    }
    
finish:
    
    if (zaslon_shutdown ()) {
        ret = 1;
    }
    
    if (keyboard_fd >= 0) {
        close (keyboard_fd);
    }
    
    return ret;

}
