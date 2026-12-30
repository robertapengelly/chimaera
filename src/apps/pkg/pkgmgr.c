/******************************************************************************
 * @file            pkgmgr.c
 *****************************************************************************/
#include    <sys/mount.h>
#include    <sys/select.h>
#include    <sys/stat.h>

#include    <ctype.h>
#include    <dirent.h>
#include    <errno.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>
#include    <zaslon.h>

#include    "pkg.h"

#define     DIALOG_WIDTH                                   90
#define     DIALOG_HEIGHT                                  66

#define     DIALOG_X                                       ((100 - DIALOG_WIDTH) / 2)
#define     DIALOG_Y                                       ((100 - DIALOG_HEIGHT) / 2)

#define     PAGE_BUTTON_WIDTH                              12
#define     ROW_HEIGHT                                     6

#define     PACKAGE_ROWS                                   ((DIALOG_HEIGHT - 3 * ROW_HEIGHT) / ROW_HEIGHT)
#define     FOOTER_Y                                       (DIALOG_Y + DIALOG_HEIGHT - ROW_HEIGHT)

struct package_list_entry {

    char *metadata, *path;
    
    const char *name, *version, *arch, *desc;
    int checked;

};

extern int pkg_install_package (const char *package, const char *directory);

static struct package_list_entry *packages = 0;
static size_t package_count = 0, package_capacity = 0, package_first = 0;

static const uint32_t column_widths[] = { 8, 24, 16, 12, DIALOG_WIDTH - 60 };
static int dialog_closed = 0;

static size_t package_current = 0;
const char *program_name = 0;

static int draw_cell (uint32_t x, uint32_t y, uint32_t width, uint32_t background, const char *value, uint32_t alignment) {

    char text[ZASLON_TEXT_MAX];
    size_t length = strlen (value);
    
    if (length >= sizeof (text)) {
        length = sizeof (text) - 1;
    }
    
    memcpy (text, value, length);
    text[length] = '\0';
    
    return zaslon_create_window_aligned (x, y, width, ROW_HEIGHT, background, 0xDEDEDE, text, alignment);

}

static int draw_row (uint32_t y, uint32_t background, const char **values) {

    uint32_t x = DIALOG_X;
    size_t i;
    
    for (i = 0; i < sizeof (column_widths) / sizeof (*column_widths); i++) {
    
        if (draw_cell (x, y, column_widths[i], background, values[i], i ? ZASLON_ALIGN_LEFT : ZASLON_ALIGN_CENTER)) {
            return 1;
        }
        
        x += column_widths[i];
    
    }
    
    return 0;

}

static int draw_package_row (size_t i) {

    const char *values[5] = { "", "", "", "", "" };
    uint32_t background = i % 2 ? 0x2B292F : 0x1C1B1F;
    
    if (i < package_count - package_first) {
    
        struct package_list_entry *entry = &packages[package_first + i];
        
        values[0] = entry->checked ? "[x]" : "[ ]";
        values[1] = entry->name;
        values[2] = entry->version;
        values[3] = entry->arch;
        values[4] = entry->desc;
        
        if (package_first + i == package_current) {
            background = 0x36343B;
        }
    
    }
    
    return draw_row (DIALOG_Y + (i + 2) * ROW_HEIGHT, background, values);

}

static int draw_packages (void) {

    size_t i, count = package_count - package_first;
    char status[64];
    
    if (count > PACKAGE_ROWS) {
        count = PACKAGE_ROWS;
    }
    
    for (i = 0; i < PACKAGE_ROWS; i++) {
    
        if (draw_package_row (i)) {
            return 1;
        }
    
    }
    
    if (count) {
        snprintf (status, sizeof (status), "%lu-%lu of %lu", (unsigned long) package_first + 1, (unsigned long) (package_first + count), (unsigned long) package_count);
    } else {
        strcpy (status, "No packages found");
    }
    
    return draw_cell (DIALOG_X, FOOTER_Y, PAGE_BUTTON_WIDTH, package_first ? 0x36343B : 0x1C1B1F, package_first ? "Prev" : "", ZASLON_ALIGN_CENTER) ||
           draw_cell (DIALOG_X + PAGE_BUTTON_WIDTH, FOOTER_Y, DIALOG_WIDTH - 2 * PAGE_BUTTON_WIDTH, 0x1C1B1F, status, ZASLON_ALIGN_CENTER) ||
           draw_cell (DIALOG_X + DIALOG_WIDTH - PAGE_BUTTON_WIDTH, FOOTER_Y, PAGE_BUTTON_WIDTH, count < package_count - package_first ? 0x36343B : 0x1C1B1F, count < package_count - package_first ? "Next" : "", ZASLON_ALIGN_CENTER) || zaslon_show_windows ();

}

static int handler_package_click (void *context) {

    struct package_list_entry *entry;
    size_t i = (uintptr_t) context, previous = package_current;
    
    if (i >= package_count - package_first || i >= PACKAGE_ROWS) {
        return 0;
    }
    
    package_current = package_first + i;
    
    entry = &packages[package_current];
    entry->checked = !entry->checked;
    
    if (previous != package_current && draw_package_row (previous - package_first)) {
        return 1;
    }
    
    return draw_package_row (i) || zaslon_show_windows ();

}

static int move_package (int direction) {

    size_t previous = package_current;
    
    if (!package_count) {
        return 0;
    }
    
    if (direction < 0) {
    
        if (!package_current) {
            return 0;
        }
        
        package_current--;
    
    } else {
    
        if (package_current == package_count - 1) {
            return 0;
        }
        
        package_current++;
    
    }
    
    if (package_current < package_first || package_current - package_first >= PACKAGE_ROWS) {
    
        package_first = package_current / PACKAGE_ROWS * PACKAGE_ROWS;
        return draw_packages ();
    
    }
    
    return draw_package_row (previous - package_first) || draw_package_row (package_current - package_first) || zaslon_show_windows ();

}

static int handler_previous_click (void *context) {

    (void) context;
    
    if (!package_first) {
        return 0;
    }
    
    package_first -= PACKAGE_ROWS;
    package_current = package_first;
    
    return draw_packages ();

}

static int handler_next_click (void *context) {

    (void) context;
    
    if (package_count - package_first <= PACKAGE_ROWS) {
        return 0;
    }
    
    package_first += PACKAGE_ROWS;
    return draw_packages ();

}

static int handler_install (void) {

    size_t i, installed = 0, failed = 0;
    char status[64];
    
    for (i = 0; i < package_count; i++) {
    
        struct package_list_entry *entry = &packages[i];
        
        if (!entry->checked) {
            continue;
        }
        
        if (!pkg_install_package (entry->path, "/")) {
        
            entry->checked = 0;
            installed++;
        
        } else {
            failed++;
        }
    
    }
    
    if (!installed && !failed) {
        strcpy (status, "No packages selected");
    } else {
    
        snprintf (status, sizeof (status), "Installed: %lu, failed: %lu", (unsigned long) installed, (unsigned long) failed);
        
        if (draw_packages ()) {
            return 1;
        }
    
    }
    
    return draw_cell (DIALOG_X + PAGE_BUTTON_WIDTH, FOOTER_Y, DIALOG_WIDTH - 2 * PAGE_BUTTON_WIDTH, 0x1C1B1F, status, ZASLON_ALIGN_CENTER) || zaslon_show_windows ();

}

static int handler_close (void) {

    dialog_closed = 1;
    return 0;

}

static const struct menu_entry menu[] = {

    { "Install", &handler_install },
    { "Close", &handler_close }

};

static int show_packages (void) {

    const char *headers[] = { "", "Name", "Version", "Arch", "Description" };
    int keyboard_fd = -1, ret = 1, result, ready, escape = 0;
    
    struct timeval timeout;
    fd_set readfds;
    
    unsigned char ch;
    size_t i;
    
    if (draw_cell (DIALOG_X, DIALOG_Y, DIALOG_WIDTH, 0x36343B, "Package Manager", ZASLON_ALIGN_CENTER) || draw_row (DIALOG_Y + ROW_HEIGHT, 0x36343B, headers) ||
        zaslon_create_border (DIALOG_X, DIALOG_Y, DIALOG_WIDTH, DIALOG_HEIGHT, 1, 0xDEDEDE) || draw_packages ()) {
        goto finish;
    }
    
    for (i = 0; i < PACKAGE_ROWS; i++) {
    
        if (zaslon_register_click_handler (DIALOG_X, DIALOG_Y + (i + 2) * ROW_HEIGHT, column_widths[0], ROW_HEIGHT, ZASLON_BUTTON_LEFT, handler_package_click, (void *) (uintptr_t) i)) {
            goto finish;
        }
    
    }
    
    if (zaslon_register_click_handler (DIALOG_X, FOOTER_Y, PAGE_BUTTON_WIDTH, ROW_HEIGHT, ZASLON_BUTTON_LEFT, handler_previous_click, 0) ||
        zaslon_register_click_handler (DIALOG_X + DIALOG_WIDTH - PAGE_BUTTON_WIDTH, FOOTER_Y, PAGE_BUTTON_WIDTH, ROW_HEIGHT, ZASLON_BUTTON_LEFT, handler_next_click, 0) ||
        zaslon_register_app_menu (menu, sizeof (menu) / sizeof (*menu))) {
        goto finish;
    }
    
    if ((keyboard_fd = zaslon_open_input ()) < 0 || keyboard_fd >= FD_SETSIZE) {
        goto finish;
    }
    
    while (!dialog_closed) {
    
        if (zaslon_dispatch_app_menu ()) {
            goto finish;
        }
        
        if (dialog_closed) {
            break;
        }
        
        FD_ZERO (&readfds);
        FD_SET (keyboard_fd, &readfds);
        
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        
        ready = select (keyboard_fd + 1, &readfds, 0, 0, &timeout);
        
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        
        if (ready < 0) {
            goto finish;
        }
        
        if (!ready) {
        
            escape = 0;
            continue;
        
        }
        
        ready = zaslon_dispatch_click (keyboard_fd, &result);
        
        if (ready < 0 || (ready > 0 && result)) {
            goto finish;
        }
        
        if (ready > 0) {
            continue;
        }
        
        ready = read (keyboard_fd, &ch, 1);
        
        if (ready < 0 && (errno == EAGAIN || errno == EINTR)) {
            continue;
        }
        
        if (ready != 1) {
            goto finish;
        }
        
        if (ch == '\x1b') {
        
            escape = 1;
            continue;
        
        }
        
        if (escape == 1) {
        
            escape = ch == '[' ? 2 : 0;
            continue;
        
        }
        
        if (escape == 2) {
        
            if (ch >= '@' && ch <= '~') {
            
                escape = 0;
                
                if (ch == 'A' && move_package (-1)) {
                    goto finish;
                }
                
                if (ch == 'B' && move_package (1)) {
                    goto finish;
                }
            
            }
            
            continue;
        
        }
        
        if (ch == ' ' && package_count && handler_package_click ((void *) (uintptr_t) (package_current - package_first))) {
            goto finish;
        }
        
        if (ch == 'q' || ch == 'Q' || ch == 3) {
            break;
        }
    
    }
    
    ret = 0;
    
finish:
    
    if (zaslon_shutdown ()) {
        ret = 1;
    }
    
    if (keyboard_fd >= 0) {
        close (keyboard_fd);
    }
    
    return ret;

}

static int package_name (const char *name) {

    size_t length = strlen (name);
    
    if (length < 4) {
        return 0;
    }
    
    name += length - 4;
    return name[0] == '.' && tolower ((unsigned char) name[1]) == 'p' && tolower ((unsigned char) name[2]) == 'k' && tolower ((unsigned char) name[3]) == 'g';

}

static int list_package (char *path, uint64_t file_size) {

    struct package_list_entry *entry;
    
    struct pkg_header h;
    struct pkg_reader r;
    
    char *metadata = 0, *p, *line, *value;
    const char *name = 0, *version = 0, *arch = 0, *desc = 0;
    
    uint64_t size;
    FILE *fp;
    
    int ret = -1;
    
    if (!(fp = fopen (path, "rb"))) {
        return -1;
    }
    
    if (pkg_read_header (fp, &h) || !h.metadata_size || h.metadata_size >= (size_t) -1 || h.file_table_size > UINT64_MAX - h.metadata_size) {
        goto done;
    }
    
    if (file_size < 64 || h.control_size > file_size - 64 || h.payload_size != file_size - 64 - h.control_size) {
        goto done;
    }
    
    size = h.metadata_size + h.file_table_size;
    
    if ((h.control_compression == PKG_COMPRESS_NONE && h.control_size != size) || (h.control_compression == PKG_COMPRESS_CHC && size / 85 > h.control_size)) {
        goto done;
    }
    
    if (!(metadata = malloc ((size_t) h.metadata_size + 1))) {
        goto done;
    }
    
    pkg_reader_initialize (&r, fp, h.control_compression, h.control_size, size);
    
    if (pkg_reader_read (&r, (unsigned char *) metadata, (size_t) h.metadata_size) || memchr (metadata, '\0', (size_t) h.metadata_size)) {
        goto done;
    }
    
    metadata[h.metadata_size] = '\0';
    p = metadata;
    
    while (*p) {
    
        if (!(line = strchr (p, '\n'))) {
            goto done;
        }
        
        *line = '\0';
        
        if (!(value = strchr (p, '='))) {
            goto done;
        }
        
        *value++ = '\0';
        
        if (!strcmp (p, "name")) {
        
            if (name) { goto done; }
            name = value;
        
        } else if (!strcmp (p, "version")) {
        
            if (version) { goto done; }
            version = value;
        
        } else if (!strcmp (p, "arch")) {
        
            if (arch) { goto done; }
            arch = value;
        
        } else if (!strcmp (p, "description")) {
        
            if (desc) { goto done; }
            desc = value;
        
        }
        
        for (; *value; value++) {
        
            if ((unsigned char) *value < ' ' || *value == 0x7f) {
                goto done;
            }
        
        }
        
        p = line + 1;
    
    }
    
    if (!name || !*name || !version || !*version || !arch || !*arch) {
        goto done;
    }
    
    if (package_count == package_capacity) {
    
        size_t capacity = package_capacity ? package_capacity * 2 : 8;
        
        if (capacity < package_capacity || capacity > (size_t) -1 / sizeof (*entry) || !(entry = realloc (packages, capacity * sizeof (*entry)))) {
            goto done;
        }
        
        packages = entry;
        package_capacity = capacity;
    
    }
    
    entry = &packages[package_count];
    package_count++;
    
    entry->metadata = metadata;
    entry->path = path;
    entry->name = name;
    entry->version = version;
    entry->arch = arch;
    entry->desc = desc ? desc : "";
    entry->checked = 0;
    
    metadata = 0;
    ret = 0;

done:

    free (metadata);
    fclose (fp);
    
    return ret;

}

int main (int argc, char **argv) {

    const char *source = argc > 1 ? argv[1] : "/dev/disk01", *directory = source;
    size_t prefix = strlen (directory), length, i;
    
    struct stat st;
    int ret = EXIT_SUCCESS;
    
    struct dirent *entry;
    DIR *dir;
    
    char target[sizeof ("/pkgmgr-") + 3 * sizeof (pid_t)];
    int mounted = 0;
    
    char *path;
    
    if (argc && *argv) {
    
        const char *p;
        program_name = *argv;
        
        if ((p = strrchr (program_name, '/')) || (p = strrchr (program_name, '\\'))) {
            program_name = (p + 1);
        }
    
    }
    
    if (argc > 2 || !prefix) {
    
        fprintf (stderr, "Usage: %s [directory|device]\n", argv[0]);
        return EXIT_FAILURE;
    
    }
    
    if (stat (source, &st)) {
    
        fprintf (stderr, "Failed to stat '%s'\n", source);
        return EXIT_FAILURE;
    
    }
    
    if (S_ISBLK (st.st_mode)) {
    
        snprintf (target, sizeof (target), "/pkgmgr-%d", getpid ());
        
        if (mkdir (target, 0700)) {
        
            fprintf (stderr, "Failed to create '%s': %s\n", target, strerror (errno));
            return EXIT_FAILURE;
        
        }
        
        if (mount (source, target, "msdos", MS_RDONLY, 0)) {
        
            fprintf (stderr, "Failed to mount '%s': %s\n", source, strerror (errno));
            
            if (rmdir (target)) {
                fprintf (stderr, "Failed to remove '%s': %s\n", target, strerror (errno));
            }
            
            return EXIT_FAILURE;
        
        }
        
        mounted = 1;
        
        directory = target;
        prefix = strlen (directory);
    
    }
    
    if (!(dir = opendir (directory))) {
    
        fprintf (stderr, "Failed to open '%s'\n", directory);
        
        ret = EXIT_FAILURE;
        goto done;
    
    }
    
    for (;;) {
    
        errno = 0;
        
        if (!(entry = readdir (dir))) {
        
            if (errno) {
            
                fprintf (stderr, "Failed to read '%s'\n", directory);
                ret = EXIT_FAILURE;
            
            }
            
            break;
        
        }
        
        if (!package_name (entry->d_name)) {
            continue;
        }
        
        length = strlen (entry->d_name);
        
        if (prefix > (size_t) -1 - length - 2 || !(path = malloc (prefix + length + 2))) {
        
            fprintf (stderr, "memory full\n");
            
            ret = EXIT_FAILURE;
            break;
        
        }
        
        strcpy (path, directory);
        
        if (path[prefix - 1] != '/') {
            strcat (path, "/");
        }
        
        strcat (path, entry->d_name);
        
        if (stat (path, &st)) {
        
            fprintf (stderr, "Failed to stat '%s'\n", path);
            ret = EXIT_FAILURE;
        
        } else if (S_ISREG (st.st_mode)) {
        
            if (st.st_size < 0 || list_package (path, (uint64_t) st.st_size)) {
            
                fprintf (stderr, "Failed to read package '%s'\n", path);
                ret = EXIT_FAILURE;
            
            } else {
                path = 0;
            }
        
        }
        
        free (path);
    
    }
    
    if (closedir (dir)) {
    
        fprintf (stderr, "Failed to close '%s'\n", directory);
        ret = EXIT_FAILURE;
    
    }
    
    if (zaslon_initialize ()) {
    
        printf ("Packages on %s:\n\n", source);
        
        for (i = 0; i < package_count; i++) {
        
            struct package_list_entry *entry = &packages[i];
            printf ("%s  %s  %s  %s\n", entry->name, entry->version, entry->arch, entry->desc);
        
        }
        
        if (!package_count && ret == EXIT_SUCCESS) {
            printf ("No packages found.\n");
        }
    
    } else if (show_packages ()) {
        ret = EXIT_FAILURE;
    }
    
done:
    
    for (i = 0; i < package_count; i++) {
    
        free (packages[i].metadata);
        free (packages[i].path);
    
    }
    
    free (packages);
    
    if (mounted) {
    
        if (umount (target)) {
        
            fprintf (stderr, "Failed to unmount '%s': %s\n", target, strerror (errno));
            ret = EXIT_FAILURE;
        
        } else if (rmdir (target)) {
        
            fprintf (stderr, "Failed to remove '%s': %s\n", target, strerror (errno));
            ret = EXIT_FAILURE;
        
        }
    
    }
    
    return ret;

}
