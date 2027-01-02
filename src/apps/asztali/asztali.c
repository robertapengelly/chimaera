/******************************************************************************
 * @file            asztali.c
 *****************************************************************************/
#include    <sys/inotify.h>
#include    <sys/select.h>
#include    <sys/stat.h>
#include    <sys/wait.h>

#include    <ctype.h>
#include    <dirent.h>
#include    <fcntl.h>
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
    
    entry = 0;
    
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
                
                while (j && strcasecmp (((struct desktop_entry *) vec_entries.data[j - 1])->name, name) > 0) {
                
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

#define     KEY_MENU_CLOSED                 (-2)
#define     KEY_MENU_SELECTION              (-3)
#define     KEY_MENU_ACTIVATE               (-4)

static struct vector running_children = { 0 };

static size_t menu_hover_item = 0, menu_hover_count = 0;
static int menu_hover_pending = 0;

static int menu_active = -1;
static int keyboard_fd = -1;

static int applications_fd = -1;
static size_t menu_click_item = 0;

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

static void watch_applications (void) {

    char **path;
    
    if (applications_fd >= 0) {
        return;
    }
    
    if ((applications_fd = inotify_init ()) < 0) {
        return;
    }
    
    if (applications_fd < FD_SETSIZE) {
    
        for (path = serach_paths; *path; path++) {
        
            if (inotify_add_watch (applications_fd, *path, IN_ONLYDIR | IN_CREATE | IN_DELETE | IN_MODIFY | IN_ATTRIB | IN_MOVE | IN_DELETE_SELF | IN_MOVE_SELF) < 0) {
                break;
            }
        
        }
        
        if (!*path) {
            return;
        }
    
    }
    
    close (applications_fd);
    applications_fd = -1;

}

static int read_application_changes (void) {

    unsigned char buffer[4096];
    
    struct inotify_event event;
    int reset = 0;
    
    ssize_t length;
    size_t offset = 0;
    
    length = read (applications_fd, buffer, sizeof (buffer));
    
    if (length < 0 && (errno == EINTR || errno == EAGAIN)) {
        return 0;
    }
    
    if (length <= 0) {
        reset = 1;
    } else {
    
        while (offset < (size_t) length) {
        
            if ((size_t) length - offset < sizeof (event)) {
            
                reset = 1;
                break;
            
            }
            
            memcpy (&event, buffer + offset, sizeof (event));
            offset += sizeof (event);
            
            if (event.len > (size_t) length - offset) {
            
                reset = 1;
                break;
            
            }
            
            if (event.mask & (IN_IGNORED | IN_UNMOUNT | IN_DELETE_SELF | IN_MOVE_SELF | IN_Q_OVERFLOW)) {
                reset = 1;
            }
            
            offset += event.len;
        
        }
    
    }
    
    if (reset) {
    
        close (applications_fd);
        applications_fd = -1;
        
        if (length > 0) {
            watch_applications ();
        }
    
    }
    
    return 1;

}

struct menu_entry *menu = 0;
size_t count = 0;

static int draw_menus (int menu_index, size_t selected_item);

static uint32_t app_menu_root = 0, app_menu_owner = 0;
static char app_menu_name[ZASLON_TEXT_MAX];

static uint32_t app_menu_pid (const struct child_process *child) {
    return app_menu_root == (uint32_t) child->pid && app_menu_owner ? app_menu_owner : (uint32_t) child->pid;
}

static const char *app_menu_title (const struct child_process *child) {
    return app_menu_pid (child) != (uint32_t) child->pid ? app_menu_name : child->name;
}

static int read_app_menu_name (uint32_t pid, char *name, size_t size) {

    char path[64], status[ZASLON_TEXT_MAX + sizeof ("Name:\t")], *end;
    size_t length, i;
    
    struct desktop_entry *de;
    const char *exec;
    
    FILE *fp;
    
    sprintf (path, "/proc/%lu/status", (unsigned long) pid);
    
    if (!(fp = fopen (path, "r"))) {
        return 1;
    }
    
    length = fread (status, 1, sizeof (status) - 1, fp);
    fclose (fp);
    
    status[length] = '\0';
    
    if (strncmp (status, "Name:\t", sizeof ("Name:\t") - 1) || !(end = strchr (status, '\n'))) {
        return 1;
    }
    
    *end = '\0';
    exec = status + sizeof ("Name:\t") - 1;
    
    if (!*exec) {
        return 1;
    }
    
    for (i = 0; i < vec_entries.length; i++) {
    
        const char *basename;
        
        de = (struct desktop_entry *) vec_entries.data[i];
        basename = strrchr (de->exec, '/');
        basename = basename ? basename + 1 : de->exec;
        
        if (!strcmp (basename, exec)) {
        
            exec = de->name;
            break;
        
        }
    
    }
    
    snprintf (name, size, "%s", exec);
    return 0;

}

static int refresh_app_menu (void) {

    struct child_process *child;
    
    uintptr_t data[3] = { ZASLON_GET_APP_MENU, 0, 0 };
    uint32_t owner;
    
    int ret;
    
    if (!running_children.length) {
    
        app_menu_root = 0;
        app_menu_owner = 0;
        
        return 0;
    
    }
    
    child = (struct child_process *) running_children.data[running_children.length - 1];
    data[1] = (uint32_t) child->pid;
    
    if (zaslon_request_data (data, 3, 0, 0) || data[1] > ZASLON_BATCH_MAX || (uint64_t) data[2] > UINT32_MAX) {
        return 1;
    }
    
    owner = data[2] ? (uint32_t) data[2] : (uint32_t) child->pid;
    
    if (app_menu_root == (uint32_t) child->pid && app_menu_owner == owner) {
        return 0;
    }
    
    if (owner != (uint32_t) child->pid && read_app_menu_name (owner, app_menu_name, sizeof (app_menu_name))) {
        return 0;
    }
    
    app_menu_root = (uint32_t) child->pid;
    app_menu_owner = owner;
    
    ret = draw_menus (-1, 0) || zaslon_show_windows ();
    menu_active = -1;
    
    return ret;

}

static int read_key (void) {

    unsigned char ch;
    
    int active = menu_active;
    int ret, status, result, nfds;
    
    pid_t pid;
    size_t i;
    
    struct timeval timeout;
    fd_set readfds;
    
    struct child_process *child;
    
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
            
            ret = zaslon_child_exited ((uint32_t) pid) || draw_menus (-1, 0) || zaslon_show_windows ();
            menu_active = -1;
            
            if (ret) {
                return EOF;
            }
        
        }
        
        if ((ret = zaslon_poll_resize ()) < 0) {
            return EOF;
        }
        
        if (ret) {
        
            ret = draw_menus (-1, 0) || zaslon_show_windows ();
            menu_active = -1;
            
            if (ret) {
                return EOF;
            }
        
        }
        
        if (refresh_app_menu ()) {
            return EOF;
        }
        
        if (active >= 0 && menu_active != active) {
            return KEY_MENU_CLOSED;
        }
        
        if (active >= 0 && menu_click_item) {
            return KEY_MENU_ACTIVATE;
        }
        
        if (active >= 0 && menu_hover_pending) {
        
            menu_hover_pending = 0;
            return KEY_MENU_SELECTION;
        
        }
        
        FD_ZERO (&readfds);
        FD_SET (keyboard_fd, &readfds);
        
        nfds = keyboard_fd + 1;
        
        if (applications_fd >= 0) {
        
            FD_SET (applications_fd, &readfds);
            
            if (applications_fd >= nfds) {
                nfds = applications_fd + 1;
            }
        
        }
        
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        
        ret = select (nfds, &readfds, 0, 0, &timeout);
        
        if (ret < 0 && errno == EINTR) {
            continue;
        }
        
        if (ret < 0) {
            return EOF;
        }
        
        if (!ret) {
            continue;
        }
        
        if (applications_fd >= 0 && FD_ISSET (applications_fd, &readfds) && read_application_changes ()) {
        
            if (menu_active == 0 && !running_children.length) {
            
                ret = draw_menus (-1, 0) || zaslon_show_windows ();
                menu_active = -1;
                
                if (ret) {
                    return EOF;
                }
            
            }
            
            refresh_list ();
            
            if (active >= 0 && menu_active != active) {
                return KEY_MENU_CLOSED;
            }
        
        }
        
        if (!FD_ISSET (keyboard_fd, &readfds)) {
            continue;
        }
        
        ret = zaslon_dispatch_click (keyboard_fd, &result);
        
        if (ret < 0 || (ret > 0 && result)) {
            return EOF;
        }
        
        if (ret > 0) {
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

static int handler_mouse_enter (void *context) {

    if (menu_active >= 0) {
    
        menu_hover_item = (size_t) (uintptr_t) context;
        menu_hover_pending = 1;
    
    }
    
    return 0;

}

static int handler_mouse_leave (void *context) {

    (void) context;
    
    if (menu_active >= 0) {
    
        menu_hover_item = 0;
        menu_hover_pending = 1;
    
    }
    
    return 0;

}

static int handler_menu_click (void *context) {

    size_t item = (size_t) (uintptr_t) context;
    
    if (menu_active >= 0 && item && item <= menu_hover_count) {
        menu_click_item = item;
    }
    
    return 0;

}

static int handler_menu_outside_click (void *context) {

    int ret;
    
    if (menu_active < 0) {
        return 0;
    }
    
    ret = draw_menus (-1, 0) || zaslon_show_windows ();
    menu_active = -1;
    
    (void) context;
    return ret;

}

static int register_menu_outside (size_t items, int (*handler) (void *)) {

    uint32_t buttons = ZASLON_BUTTON_LEFT | ZASLON_BUTTON_MIDDLE | ZASLON_BUTTON_RIGHT;
    size_t bottom = 5 + items * 7;
    
    if (zaslon_register_click_handler (26, 0, 100 - 26, 100, buttons, handler, 0)) {
        return 1;
    }
    
    if (bottom < 100 && zaslon_register_click_handler (0, bottom, 26, 100 - bottom, buttons, handler, 0)) {
        return 1;
    }
    
    return 0;

}

static int register_menu_hover (size_t items) {

    size_t i;
    
    for (i = 0; i < items; i++) {
    
        if (zaslon_register_mouse_enter_handler (0, (i * 7) + 5, 26, 7, handler_mouse_enter, (void *) (uintptr_t) (i + 1)) ||
            zaslon_register_mouse_leave_handler (0, (i * 7) + 5, 26, 7, handler_mouse_leave, 0) ||
            zaslon_register_click_handler (0, (i * 7) + 5, 26, 7, ZASLON_BUTTON_LEFT, handler_menu_click, (void *) (uintptr_t) (i + 1))) {
            return 1;
        }
        
        menu_hover_count++;
    
    }
    
    return register_menu_outside (items, handler_menu_outside_click);

}

static int unregister_menu_hover (void) {

    size_t i;
    
    if (menu_active >= 0 && register_menu_outside (menu_hover_count, 0)) {
        return 1;
    }
    
    for (i = 0; i < menu_hover_count; i++) {
    
        if (zaslon_register_mouse_enter_handler (0, (i * 7) + 5, 26, 7, 0, 0) ||
            zaslon_register_mouse_leave_handler (0, (i * 7) + 5, 26, 7, 0, 0) ||
            zaslon_register_click_handler (0, (i * 7) + 5, 26, 7, ZASLON_BUTTON_LEFT, 0, 0)) {
            return 1;
        }
    
    }
    
    menu_hover_count = 0;
    menu_hover_item = 0;
    menu_hover_pending = 0;
    menu_click_item = 0;
    
    return 0;

}

static const char *menu_titles[] = {

    "Applications"

};

static int draw_main_menu_hover (size_t i, int hover) {

    const char *name;
    
    if (menu_active >= 0) {
        return 0;
    }
    
    if (running_children.length) {
    
        if (i != 0) {
            return 0;
        }
        
        name = app_menu_title ((struct child_process *) running_children.data[running_children.length - 1]);
    
    } else {
    
        if (i >= sizeof (menu_titles) / sizeof (menu_titles[0])) {
            return 0;
        }
        
        name = menu_titles[i];
    
    }
    
    return zaslon_clear_region (i * 26, 0, 26, 5) || zaslon_create_window_aligned (i * 26, 0, 26, 5, hover ? 0x36343B : ZASLON_TRANSPARENT, hover ? 0xE6E1E5 : 0xDEDEDE, name, ZASLON_ALIGN_CENTER) || zaslon_show_windows ();

}

static int handler_main_menu_click (void *context) {

    struct child_process *child;
    int ret;
    
    if (menu_active >= 0) {
    
        ret = draw_menus (-1, 0) || zaslon_show_windows ();
        menu_active = -1;
        
        return ret || draw_main_menu_hover ((size_t) (uintptr_t) context, 1);
    
    }
    
    if (refresh_app_menu () || zaslon_grab_input (1)) {
        return 1;
    }
    
    menu_active = (size_t) (uintptr_t) context;
    
    if (running_children.length > 0) {
    
        child = (struct child_process *) running_children.data[running_children.length - 1];
        
        if (zaslon_get_app_menu (app_menu_pid (child), &menu, &count)) {
            return 1;
        }
    
    }
    
    ret = draw_menus (0, 0) || zaslon_show_windows ();
    return zaslon_grab_input (0) || ret;

}

static int handler_main_menu_enter (void *context) {
    return draw_main_menu_hover ((size_t) (uintptr_t) context, 1);
}

static int handler_main_menu_leave (void *context) {
    return draw_main_menu_hover ((size_t) (uintptr_t) context, 0);
}

static int draw_menus (int menu_index, size_t selected_item) {

    struct child_process *child;
    
    int active, ret;
    size_t i;
    
    size_t previous_item = 0;
    
    if (menu_index == -1 && unregister_menu_hover ()) {
        return 1;
    }
    
    if (running_children.length == 0) {
    
        if (menu_index == -1 && menu) {
        
            if (count && zaslon_clear_region (0, 5, 26, count * 7)) {
                return 1;
            }
            
            free (menu);
            
            menu = 0;
            count = 0;
        
        } else if (menu_index == -1 && menu_active == 0 && vec_entries.length) {
        
            if (zaslon_clear_region (0, 5, 26, vec_entries.length * 7)) {
                return 1;
            }
        
        }
        
        count = sizeof (menu_titles) / sizeof (menu_titles[0]);
        
        for (i = 0; i < count; i++) {
        
            active = menu_index >= 0 && (size_t) menu_index == i;
            
            if (zaslon_clear_region (i * 26, 0, 26, 5) || zaslon_create_window_aligned (i * 26, 0, 26, 5, active ? 0xFFFBFE : ZASLON_TRANSPARENT, active ? 0x1C1B1F : 0xDEDEDE, menu_titles[i], ZASLON_ALIGN_CENTER)) {
                return 1;
            }
            
            if (zaslon_register_click_handler (i * 26, 0, 26, 5, ZASLON_BUTTON_LEFT, handler_main_menu_click, i)) {
                return 1;
            }
            
            if (zaslon_register_mouse_enter_handler (i * 26, 0, 26, 5, handler_main_menu_enter, (void *) (uintptr_t) i) ||
                zaslon_register_mouse_leave_handler (i * 26, 0, 26, 5, handler_main_menu_leave, (void *) (uintptr_t) i)) {
                return 1;
            }
        
        }
        
        if (menu_index == 0) {
        
            struct desktop_entry *de;
            
            char *child_argv[4] = { 0 };
            int pid, ch;
            
            if (applications_fd < 0) {
            
                watch_applications ();
                refresh_list ();
            
            }
            
            if (selected_item > vec_entries.length) {
                selected_item = vec_entries.length;
            }
            
            for (i = 0; i < vec_entries.length; i++) {
            
                de = (struct desktop_entry *) vec_entries.data[i];
                
                if (zaslon_clear_region (0, (i * 7) + 5, 26, 7) || draw_menu_label (0, (i * 7) + 5, 26, 7, 0x1C1B1F, 0xDEDEDE, de->name)) {
                    return 1;
                }
            
            }
            
            if (register_menu_hover (vec_entries.length)) {
                return 1;
            }
            
            for (;;) {
            
                if (previous_item > 0) {
                
                    de = (struct desktop_entry *) vec_entries.data[previous_item - 1];
                    
                    if (zaslon_clear_region (0, ((previous_item - 1) * 7) + 5, 26, 7) || draw_menu_label (0, ((previous_item - 1) * 7) + 5, 26, 7, 0x1C1B1F, 0xDEDEDE, de->name)) {
                        return 1;
                    }
                
                }
                
                if (selected_item > 0) {
                
                    de = (struct desktop_entry *) vec_entries.data[selected_item - 1];
                    
                    if (zaslon_clear_region (0, ((selected_item - 1) * 7) + 5, 26, 7) || draw_menu_label (0, ((selected_item - 1) * 7) + 5, 26, 7, 0x36343B, 0xE6E1E5, de->name)) {
                        return 1;
                    }
                
                }
                
                if (zaslon_show_windows ()) {
                    return 1;
                }
                
                while ((ch = read_key ()) >= 0 || ch == KEY_MENU_ACTIVATE) {
                
                    if (ch == KEY_MENU_ACTIVATE || ch == '\n' || ch == '\r') {
                    
                        if (ch == KEY_MENU_ACTIVATE) {
                        
                            selected_item = menu_click_item;
                            menu_click_item = 0;
                        
                        }
                    
                        if (selected_item == 0) {
                            continue;
                        }
                        
                        count = vec_entries.length;
                        
                        if ((count && zaslon_clear_region (0, 5, 26, count * 7)) || draw_menus (-1, 0) || zaslon_show_windows ()) {
                            return 1;
                        }
                        
                        menu_active = -1;
                        
                        if (selected_item > 0 && (de = (struct desktop_entry *) vec_entries.data[selected_item - 1])) {
                        
                            memset (child_argv, 0, sizeof (char *) * 4);
                            
                            if (!(pid = fork ())) {
                            
                                close (keyboard_fd);
                                
                                if (applications_fd >= 0) {
                                    close (applications_fd);
                                }
                                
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
                            
                            ret = draw_menus (-1, 0) || zaslon_show_windows ();
                            menu_active = -1;
                            
                            return ret;
                        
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
                        
                            int ret = draw_menus (-1, 0) || zaslon_show_windows ();
                            menu_active = -1;
                            
                            return ret;
                        
                        }
                        
                        if ((ch = read_key ()) < 0) {
                            break;
                        }
                        
                        if (ch != '[') {
                            continue;
                        }
                        
                        if ((ch = read_key ()) < 0) {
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
                        
                        if (ch < 0) {
                            break;
                        }
                        
                        previous_item = selected_item;
                        
                        if (ch == 'A') {
                        
                            if (selected_item > 0) {
                                selected_item--;
                            }
                            
                            if (selected_item == 0) {
                                selected_item = vec_entries.length;
                            }
                            
                            break;
                        
                        }
                        
                        if (ch == 'B') {
                        
                            if (selected_item >= 0 && selected_item < vec_entries.length) {
                            
                                selected_item++;
                                break;
                            
                            }
                            
                            if (vec_entries.length && selected_item == vec_entries.length) {
                                selected_item = 1;
                            }
                            
                            break;
                        
                        }
                    
                    }
                
                }
                
                if (ch == KEY_MENU_ACTIVATE) {
                    continue;
                }
                
                if (ch == KEY_MENU_SELECTION) {
                
                    previous_item = selected_item;
                    selected_item = menu_hover_item;
                    
                    continue;
                
                }
                
                if (ch < 0) {
                    return ch == EOF;
                }
            
            }
        
        }
        
        return 0;
    
    }
    
    active = menu_index >= 0 && menu && count > 0;
    
    if (menu && count > 0 && menu_index == -1) {
    
        if (zaslon_clear_region (menu_active * 26, 5, 26, count * 7)) {
            return 1;
        }
        
        free (menu);
        
        menu = 0;
        count = 0;
    
    }
    
    child = running_children.data[running_children.length - 1];
    
    if (zaslon_clear_region (0, 0, 26, 5) || zaslon_create_window_aligned (0, 0, 26, 5, active ? 0xFFFBFE : ZASLON_TRANSPARENT, active ? 0x1C1B1F : 0xDEDEDE, app_menu_title (child), ZASLON_ALIGN_CENTER)) {
        return 1;
    }
    
    if (menu && count > 0) {
    
        int ch, ret, result;
        
        uint32_t owner = app_menu_pid (child);
        pid_t pid = child->pid;
        
        for (i = 0; i < count; i++) {
        
            if (zaslon_clear_region (0, (i * 7) + 5, 26, 7) || draw_menu_label (0, (i * 7) + 5, 26, 7, 0x1C1B1F, 0xDEDEDE, menu[i].name)) {
                return 1;
            }
        
        }
        
        if (register_menu_hover (count)) {
            return 1;
        }
        
        for (;;) {
        
            if (previous_item > 0) {
            
                if (zaslon_clear_region (0, ((previous_item - 1) * 7) + 5, 26, 7) || draw_menu_label (0, ((previous_item - 1) * 7) + 5, 26, 7, 0x1C1B1F, 0xDEDEDE, menu[previous_item - 1].name)) {
                    return 1;
                }
            
            }
            
            if (selected_item > 0) {
            
                if (zaslon_clear_region (0, ((selected_item - 1) * 7) + 5, 26, 7) || draw_menu_label (0, ((selected_item - 1) * 7) + 5, 26, 7, 0x36343B, 0xE6E1E5, menu[selected_item - 1].name)) {
                    return 1;
                }
            
            }
            
            if (zaslon_show_windows ()) {
                return 1;
            }
            
            while ((ch = read_key ()) >= 0 || ch == KEY_MENU_ACTIVATE) {
            
                if (ch == KEY_MENU_ACTIVATE || ch == '\n' || ch == '\r') {
                
                    if (ch == KEY_MENU_ACTIVATE) {
                    
                        selected_item = menu_click_item;
                        menu_click_item = 0;
                    
                    }
                
                    if (selected_item == 0) {
                        continue;
                    }
                    
                    if (zaslon_clear_region (0, 5, 26, count * 7) || draw_menus (-1, 0) || zaslon_show_windows ()) {
                        return 1;
                    }
                    
                    menu_active = -1;
                    
                    if (!running_children.length || ((struct child_process *) running_children.data[running_children.length - 1])->pid != pid) {
                        return 0;
                    }
                    
                    ret = zaslon_call_app_menu (owner, selected_item - 1, &result);
                    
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
                    
                        int ret = draw_menus (-1, 0) || zaslon_show_windows ();
                        menu_active = -1;
                        
                        return ret;
                    
                    }
                    
                    if ((ch = read_key ()) < 0) {
                        break;
                    }
                    
                    if (ch != '[') {
                        continue;
                    }
                    
                    if ((ch = read_key ()) < 0) {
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
                    
                    if (ch < 0) {
                        break;
                    }
                    
                    previous_item = selected_item;
                    
                    if (ch == 'A') {
                    
                        if (selected_item > 0) {
                            selected_item--;
                        }
                        
                        if (selected_item == 0) {
                            selected_item = count;
                        }
                        
                        break;
                    
                    }
                    
                    if (ch == 'B') {
                    
                        if (selected_item >= 0 && selected_item < count) {
                        
                            selected_item++;
                            break;
                        
                        }
                        
                        if (selected_item == count) {
                            selected_item = 1;
                        }
                        
                        break;
                    
                    }
                
                }
            
            }
            
            if (ch == KEY_MENU_ACTIVATE) {
                continue;
            }
            
            if (ch == KEY_MENU_SELECTION) {
            
                previous_item = selected_item;
                selected_item = menu_hover_item;
                
                continue;
            
            }
            
            if (ch < 0) {
                return ch == EOF;
            }
        
        }
    
    }
    
    return 0;

}

int main (int argc, char **argv) {

    struct child_process *child;
    int ret = 0, ch, fd;
    
    if (find_process ("asztali")) {
        return 0;
    }
    
    (void) argc;
    (void) argv;
    
    if ((fd = open ("/dev/null", O_WRONLY)) < 0) {
        return 1;
    }
    
    if ((fd != STDOUT_FILENO && dup2 (fd, STDOUT_FILENO) < 0) || (fd != STDERR_FILENO && dup2 (fd, STDERR_FILENO) < 0)) {
    
        close (fd);
        return 1;
    
    }
    
    if (fd != STDOUT_FILENO && fd != STDERR_FILENO) {
        close (fd);
    }
    
    if (zaslon_initialize ()) {
        return 1;
    }
    
    install_keyword_table ();
    
    if (zaslon_poll_resize () < 0) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (zaslon_create_window (0, 0, 100, 5, 0x1C1B1F, 0x000000, "")) {
    
        ret = 1;
        goto finish;
    
    }
    
    if (draw_menus (-1, 0)) {
    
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
    
    watch_applications ();
    refresh_list ();
    
    for (;;) {
        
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
                
                    if (refresh_app_menu () || zaslon_grab_input (1)) {
                    
                        ret = 1;
                        goto finish;
                    
                    }
                    
                    menu_active = 0;
                    
                    if (running_children.length > 0) {
                    
                        child = (struct child_process *) running_children.data[running_children.length - 1];
                        
                        if (zaslon_get_app_menu (app_menu_pid (child), &menu, &count)) {
                        
                            ret = 1;
                            goto finish;
                        
                        }
                    
                    }
                    
                    ret = draw_menus (0, 1) || zaslon_show_windows ();
                    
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
    
    if (applications_fd >= 0) {
        close (applications_fd);
    }
    
    return ret;

}
