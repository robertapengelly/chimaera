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

#define     DIALOG_WIDTH                                   75
#define     DIALOG_HEIGHT                                  66
#define     MOUNT_DIALOG_WIDTH                             50
#define     INSTALL_DIALOG_WIDTH                           50

#define     DESCRIPTION_Y                                  (DIALOG_Y + DIALOG_HEIGHT)
#define     DIALOG_X                                       ((100 - DIALOG_WIDTH) / 2)
#define     DIALOG_Y                                       ((100 - DIALOG_HEIGHT) / 2)

#define     PAGE_BUTTON_WIDTH                              10
#define     ROW_HEIGHT                                     6
#define     DESCRIPTION_ROW_HEIGHT                         4

#define     PACKAGE_ROWS                                   ((DIALOG_HEIGHT - 3 * ROW_HEIGHT) / ROW_HEIGHT)
#define     FOOTER_Y                                       (DIALOG_Y + DIALOG_HEIGHT - ROW_HEIGHT)

struct package_list_entry {

    char *metadata, *path;
    
    const char *name, *version, *arch, *desc;
    int checked;

};

static struct package_list_entry *packages = 0;
static size_t package_count = 0, package_capacity = 0, package_first = 0;

static const uint32_t column_widths[] = { 8, DIALOG_WIDTH - 36, 16, 12 };
static int dialog_closed = 0;

static size_t package_current = 0, package_hover = 0;
static uint32_t description_height = 0;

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

static int draw_package_header (void) {

    const char *headers[] = { "", "Name", "Version", "Arch" };
    return draw_cell (DIALOG_X, DIALOG_Y, DIALOG_WIDTH, 0x36343B, "Package Manager", ZASLON_ALIGN_CENTER) || draw_row (DIALOG_Y + ROW_HEIGHT, 0x36343B, headers) ||
           zaslon_create_border (DIALOG_X, DIALOG_Y, DIALOG_WIDTH, DIALOG_HEIGHT, 1, 0xDEDEDE);

}

static int draw_package_row (size_t i) {

    const char *values[4] = { "", "", "", "" };
    uint32_t background = i % 2 ? 0x2B292F : 0x1C1B1F;
    
    if (i < package_count - package_first) {
    
        struct package_list_entry *entry = &packages[package_first + i];
        
        values[0] = entry->checked ? "[x]" : "[ ]";
        values[1] = entry->name;
        values[2] = entry->version;
        values[3] = entry->arch;
        
        if (package_first + i == package_current) {
            background = 0x36343B;
        }
    
    }
    
    return draw_row (DIALOG_Y + (i + 2) * ROW_HEIGHT, background, values);

}

static int clear_description (void) {

    if (!description_height) {
        return 0;
    }
    
    if (zaslon_clear_region (DIALOG_X, DESCRIPTION_Y, DIALOG_WIDTH, ZASLON_PIXELS (description_height))) {
        return 1;
    }
    
    description_height = 0;
    return 0;

}

static int draw_description (void) {

    uint32_t screen_width, height, display_type;
    uint32_t width, row_height, y;
    
    const char *p, *description;
    size_t *lines, count = 0, capacity, length, j, i = package_current;
    
    char text[ZASLON_TEXT_MAX];
    int truncated, ret = 1;
    
    if (clear_description ()) {
        return 1;
    }
    
    if (package_hover && package_hover <= package_count - package_first) {
        i = package_first + package_hover - 1;
    }
    
    if (i >= package_count || i < package_first || i - package_first >= PACKAGE_ROWS || !*(description = packages[i].desc)) {
        return 0;
    }
    
    if (zaslon_get_window_size (0, 0, 100, DESCRIPTION_Y, &screen_width, &y, &display_type) ||
        zaslon_get_window_size (DIALOG_X, DESCRIPTION_Y, DIALOG_WIDTH, 100 - DESCRIPTION_Y, &width, &height, &display_type) ||
        zaslon_get_window_size (DIALOG_X, DESCRIPTION_Y, DIALOG_WIDTH, DESCRIPTION_ROW_HEIGHT, &width, &row_height, &display_type) ||
        y >= ZASLON_PIXEL_FLAG || height >= ZASLON_PIXEL_FLAG - y || width < 3 || !row_height || row_height > height) {
        return 1;
    }
    
    capacity = height / row_height;
    
    if (capacity > (size_t) -1 / sizeof (*lines) || !(lines = malloc (capacity * sizeof (*lines)))) {
        return 1;
    }
    
    p = description;
    
    while (*p == ' ') {
        p++;
    }
    
    description = p;
    
    while (*p && count < capacity) {
    
        if (zaslon_fit_text (DIALOG_X, DESCRIPTION_Y, DIALOG_WIDTH, ZASLON_PIXELS (row_height), p, ZASLON_ALIGN_LEFT, &length) || !length) {
            goto done;
        }
        
        if (length >= sizeof (text)) {
            length = sizeof (text) - 1;
        }
        
        if (p[length] && p[length] != ' ') {
        
            size_t split = length;
            
            while (split && p[split - 1] != ' ') {
                split--;
            }
            
            if (split > 1) {
                length = split - 1;
            }
        
        }
        
        lines[count++] = length;
        p += length;
        
        while (*p == ' ') {
            p++;
        }
    
    }
    
    if (!count) {
    
        ret = 0;
        goto done;
    
    }
    
    truncated = *p != '\0';
    
    description_height = count * row_height;
    p = description;
    
    for (j = 0; j < count; j++) {
    
        length = lines[j];
        
        if (truncated && j == count - 1) {
            strcpy (text, "...");
        } else {
        
            memcpy (text, p, length);
            text[length] = '\0';
        
        }
        
        if (zaslon_create_window_aligned (DIALOG_X, ZASLON_PIXELS (y + j * row_height), DIALOG_WIDTH, ZASLON_PIXELS (row_height), 0x36343B, 0xDEDEDE, text, ZASLON_ALIGN_LEFT)) {
            goto done;
        }
        
        p += length;
        
        while (*p == ' ') {
            p++;
        }
    
    }
    
    ret = zaslon_create_border (DIALOG_X, DESCRIPTION_Y, DIALOG_WIDTH, ZASLON_PIXELS (description_height), 1, 0xDEDEDE);
    
done:

    free (lines);
    return ret;

}

static int handler_package_enter (void *context) {

    size_t i = (uintptr_t) context;
    
    if (package_hover == i + 1) {
        return 0;
    }
    
    package_hover = i + 1;
    return draw_description () || zaslon_show_windows ();

}

static int handler_package_leave (void *context) {

    size_t i = (uintptr_t) context;
    
    if (package_hover != i + 1) {
        return 0;
    }
    
    package_hover = 0;
    return draw_description () || zaslon_show_windows ();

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
           draw_cell (DIALOG_X + DIALOG_WIDTH - PAGE_BUTTON_WIDTH, FOOTER_Y, PAGE_BUTTON_WIDTH, count < package_count - package_first ? 0x36343B : 0x1C1B1F, count < package_count - package_first ? "Next" : "", ZASLON_ALIGN_CENTER) ||
           draw_description () || zaslon_show_windows ();

}

static int handler_package_click (void *context) {

    struct package_list_entry *entry;
    size_t i = (uintptr_t) context, previous = package_current;
    
    if (i >= package_count - package_first || i >= PACKAGE_ROWS) {
        return 0;
    }
    
    package_current = package_first + i;
    package_hover = 0;
    
    entry = &packages[package_current];
    entry->checked = !entry->checked;
    
    if (previous != package_current && draw_package_row (previous - package_first)) {
        return 1;
    }
    
    return draw_package_row (i) || draw_description () || zaslon_show_windows ();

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
    
    package_hover = 0;
    
    if (package_current < package_first || package_current - package_first >= PACKAGE_ROWS) {
    
        package_first = package_current / PACKAGE_ROWS * PACKAGE_ROWS;
        return draw_packages ();
    
    }
    
    return draw_package_row (previous - package_first) || draw_package_row (package_current - package_first) || draw_description () || zaslon_show_windows ();

}

static int handler_previous_click (void *context) {

    (void) context;
    
    if (!package_first) {
        return 0;
    }
    
    package_first -= PACKAGE_ROWS;
    
    package_current = package_first;
    package_hover = 0;
    
    return draw_packages ();

}

static int handler_next_click (void *context) {

    (void) context;
    
    if (package_count - package_first <= PACKAGE_ROWS) {
        return 0;
    }
    
    package_first += PACKAGE_ROWS;
    
    package_current = package_first;
    package_hover = 0;
    
    return draw_packages ();

}

struct install_dialog {

    uint32_t x, y;
    uint32_t width, height;
    uint32_t row_height, screen_height;
    
    uint32_t progress_height, progress;
    int progress_failed;

};

static void draw_install_progress (uint64_t completed, uint64_t total, void *context) {

    struct install_dialog *dialog = context;
    
    uint64_t step = total / 100;
    uint32_t remainder = (uint32_t) (total - step * 100);
    uint32_t progress = dialog->progress, previous, width, y;
    
    if (dialog->progress_failed) {
        return;
    }
    
    while (progress < 100 && completed >= step * (progress + 1) + (remainder * (progress + 1) + 99) / 100) {
        progress++;
    }
    
    if (progress == dialog->progress) {
        return;
    }
    
    previous = (uint32_t) (((uint64_t) dialog->width * dialog->progress) / 100);
    width = (uint32_t) (((uint64_t) dialog->width * progress) / 100);
    
    dialog->progress = progress;
    
    if (width == previous) {
        return;
    }
    
    y = dialog->y + dialog->height - dialog->progress_height;
    
    if ((previous && zaslon_clear_region (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (y), ZASLON_PIXELS (previous), ZASLON_PIXELS (dialog->progress_height))) ||
        zaslon_create_window (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (y), ZASLON_PIXELS (width), ZASLON_PIXELS (dialog->progress_height), 0x55AA55, 0xDEDEDE, "") || zaslon_show_windows ()) {
        dialog->progress_failed = 1;
    }

}

static int draw_install_dialog (struct install_dialog *dialog, const char *name) {

    uint32_t screen_width, display_type, height;
    
    size_t *lines, capacity, count = 0, length, i;
    const char *p = name;
    
    char text[ZASLON_TEXT_MAX];
    int truncated, ret = 1;
    
    if (!dialog->width) {
    
        if (zaslon_get_window_size (0, 0, 100, 100, &screen_width, &dialog->screen_height, &display_type) ||
            zaslon_get_window_size (0, 0, INSTALL_DIALOG_WIDTH, ROW_HEIGHT, &dialog->width, &dialog->row_height, &display_type) ||
            screen_width >= ZASLON_PIXEL_FLAG || dialog->screen_height >= ZASLON_PIXEL_FLAG || dialog->width < 3 || dialog->width > screen_width ||
            !dialog->row_height || dialog->screen_height / dialog->row_height < 3) {
            return 1;
        }
        
        dialog->x = (screen_width - dialog->width) / 2;
        dialog->progress_height = (dialog->row_height + 1) / 2;
    
    }
    
    capacity = (dialog->screen_height - dialog->progress_height) / dialog->row_height - 1;
    
    if (capacity > (size_t) -1 / sizeof (*lines) || !(lines = malloc (capacity * sizeof (*lines)))) {
        return 1;
    }
    
    while (*p && count < capacity) {
    
        if (zaslon_fit_text (ZASLON_PIXELS (dialog->x), 0, ZASLON_PIXELS (dialog->width), ZASLON_PIXELS (dialog->row_height), p, ZASLON_ALIGN_CENTER, &length) || !length) {
            goto done;
        }
        
        if (length >= sizeof (text)) {
            length = sizeof (text) - 1;
        }
        
        if (p[length] && p[length] != ' ') {
        
            size_t split = length;
            
            while (split && p[split - 1] != ' ') {
                split--;
            }
            
            if (split > 1) {
                length = split - 1;
            }
        
        }
        
        lines[count++] = length;
        p += length;
        
        while (*p == ' ') {
            p++;
        }
    
    }
    
    height = ((count ? count : 1) + 1) * dialog->row_height + dialog->progress_height;
    truncated = *p != '\0';
    
    if (dialog->height && zaslon_clear_region (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (dialog->y + dialog->height - dialog->progress_height), ZASLON_PIXELS (dialog->width), ZASLON_PIXELS (dialog->progress_height))) {
        goto done;
    }
    
    dialog->progress = 0;
    dialog->progress_failed = 0;
    
    if (dialog->height < height) {
    
        dialog->height = height;
        dialog->y = (dialog->screen_height - height) / 2;
    
    }
    
    if (zaslon_create_window_aligned (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (dialog->y), ZASLON_PIXELS (dialog->width), ZASLON_PIXELS (dialog->row_height), 0x36343B, 0xDEDEDE, "Installing package", ZASLON_ALIGN_CENTER)) {
        goto done;
    }
    
    p = name;
    
    for (i = 0; i < (dialog->height - dialog->progress_height) / dialog->row_height - 1; i++) {
    
        text[0] = '\0';
        
        if (i < count) {
        
            length = lines[i];
            
            if (truncated && i == count - 1) {
                strcpy (text, "...");
            } else {
            
                memcpy (text, p, length);
                text[length] = '\0';
            
            }
            
            p += length;
            
            while (*p == ' ') {
                p++;
            }
        
        }
        
        if (zaslon_create_window_aligned (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (dialog->y + (i + 1) * dialog->row_height), ZASLON_PIXELS (dialog->width), ZASLON_PIXELS (dialog->row_height), 0x1C1B1F, 0xDEDEDE, text, ZASLON_ALIGN_CENTER)) {
            goto done;
        }
    
    }
    
    ret = zaslon_create_window (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (dialog->y + dialog->height - dialog->progress_height), ZASLON_PIXELS (dialog->width), ZASLON_PIXELS (dialog->progress_height), 0x36343B, 0xDEDEDE, "") ||
          zaslon_create_border (ZASLON_PIXELS (dialog->x), ZASLON_PIXELS (dialog->y), ZASLON_PIXELS (dialog->width), ZASLON_PIXELS (dialog->height), 1, 0xDEDEDE) || zaslon_show_windows ();
    
done:

    free (lines);
    return ret;

}

static int handler_install (void) {

    size_t i, installed = 0, failed = 0;
    
    struct install_dialog dialog = { 0 };
    char status[64];
    
    for (i = 0; i < package_count; i++) {
    
        struct package_list_entry *entry = &packages[i];
        
        if (!entry->checked) {
            continue;
        }
        
        if (draw_install_dialog (&dialog, entry->name)) {
            return 1;
        }
        
        if (!pkg_install_package_with_progress (entry->path, "/", &draw_install_progress, &dialog)) {
        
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
        
        if (zaslon_clear_region (ZASLON_PIXELS (dialog.x), ZASLON_PIXELS (dialog.y), ZASLON_PIXELS (dialog.width), ZASLON_PIXELS (dialog.height)) || draw_package_header () || draw_packages ()) {
            return 1;
        }
    
    }
    
    return draw_cell (DIALOG_X + PAGE_BUTTON_WIDTH, FOOTER_Y, DIALOG_WIDTH - 2 * PAGE_BUTTON_WIDTH, 0x1C1B1F, status, ZASLON_ALIGN_CENTER) ||
        (description_height && zaslon_create_border (DIALOG_X, DESCRIPTION_Y, DIALOG_WIDTH, ZASLON_PIXELS (description_height), 1, 0xDEDEDE)) || zaslon_show_windows ();

}

static int handler_close (void) {

    dialog_closed = 1;
    return 0;

}

static const struct menu_entry menu[] = {

    { "Install", &handler_install },
    { "Close", &handler_close }

};

static int handler_mount_ok (void *context) {

    *(int *) context = 1;
    return 0;

}

static int show_mount_dialog (void) {

    const char message[] = "Please insert extras.img into the first floppy drive to install packages.";
    const struct menu_entry mount_menu[] = { { "Close", &handler_close } };
    
    uint32_t screen_width, screen_height, display_type;
    uint32_t width, height, row_height, x, y, footer_y, button_x, button_width;
    
    const char *p = message;
    size_t lines[sizeof (message)], count = 0, length, i;
    
    char text[sizeof (message)];
    int keyboard_fd = -1, ret = 1, ready, result, acknowledged = 0;
    
    struct timeval timeout;
    fd_set readfds;
    
    unsigned char ch;
    
    if (zaslon_get_window_size (0, 0, 100, 100, &screen_width, &screen_height, &display_type) ||
        zaslon_get_window_size (0, 0, MOUNT_DIALOG_WIDTH, ROW_HEIGHT, &width, &row_height, &display_type) ||
        screen_width >= ZASLON_PIXEL_FLAG || screen_height >= ZASLON_PIXEL_FLAG || width < 3 || width > screen_width ||
        !row_height || screen_height / row_height < 3) {
        goto finish;
    }
    
    x = (screen_width - width) / 2;
    
    while (*p) {
    
        if (count >= screen_height / row_height - 2 || zaslon_fit_text (ZASLON_PIXELS (x), 0, ZASLON_PIXELS (width), ROW_HEIGHT, p, ZASLON_ALIGN_LEFT, &length) || !length) {
            goto finish;
        }
        
        if (p[length] && p[length] != ' ') {
        
            size_t split = length;
            
            while (split && p[split - 1] != ' ') {
                split--;
            }
            
            if (split > 1) {
                length = split - 1;
            }
        
        }
        
        lines[count++] = length;
        p += length;
        
        while (*p == ' ') {
            p++;
        }
    
    }
    
    height = (count + 2) * row_height;
    y = (screen_height - height) / 2;
    
    footer_y = y + height - row_height;
    button_width = width / 3;
    button_x = x + (width - button_width) / 2;
    
    if (draw_cell (ZASLON_PIXELS (x), ZASLON_PIXELS (y), ZASLON_PIXELS (width), 0x36343B, "Package Manager", ZASLON_ALIGN_CENTER)) {
        goto finish;
    }
    
    p = message;
    
    for (i = 0; i < count; i++) {
    
        length = lines[i];
        
        memcpy (text, p, length);
        text[length] = '\0';
        
        if (draw_cell (ZASLON_PIXELS (x), ZASLON_PIXELS (y + (i + 1) * row_height), ZASLON_PIXELS (width), 0x1C1B1F, text, ZASLON_ALIGN_CENTER)) {
            goto finish;
        }
        
        p += length;
        
        while (*p == ' ') {
            p++;
        }
    
    }
    
    if (draw_cell (ZASLON_PIXELS (x), ZASLON_PIXELS (footer_y), ZASLON_PIXELS (button_x - x), 0x1C1B1F, "", ZASLON_ALIGN_CENTER) ||
        draw_cell (ZASLON_PIXELS (button_x), ZASLON_PIXELS (footer_y), ZASLON_PIXELS (button_width), 0x36343B, "OK", ZASLON_ALIGN_CENTER) ||
        draw_cell (ZASLON_PIXELS (button_x + button_width), ZASLON_PIXELS (footer_y), ZASLON_PIXELS (x + width - button_x - button_width), 0x1C1B1F, "", ZASLON_ALIGN_CENTER) ||
        zaslon_create_border (ZASLON_PIXELS (x), ZASLON_PIXELS (y), ZASLON_PIXELS (width), ZASLON_PIXELS (height), 1, 0xDEDEDE) || zaslon_show_windows () ||
        zaslon_register_click_handler (ZASLON_PIXELS (button_x), ZASLON_PIXELS (footer_y), ZASLON_PIXELS (button_width), ROW_HEIGHT, ZASLON_BUTTON_LEFT, handler_mount_ok, &acknowledged) ||
        zaslon_register_app_menu (mount_menu, sizeof (mount_menu) / sizeof (*mount_menu))) {
        goto finish;
    }
    
    if ((keyboard_fd = zaslon_open_input ()) < 0 || keyboard_fd >= FD_SETSIZE) {
        goto finish;
    }
    
    while (!acknowledged && !dialog_closed) {
    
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
        
        if (ch == '\r' || ch == '\n' || ch == ' ') {
        
            acknowledged = 1;
            break;
        
        }
        
        if (ch == '\x1b' || ch == 3) {
            break;
        }
    
    }
    
    if (acknowledged) {
        ret = 0;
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

static int show_packages (void) {

    int keyboard_fd = -1, ret = 1, result, ready, escape = 0;
    
    struct timeval timeout;
    fd_set readfds;
    
    unsigned char ch;
    size_t i;
    
    if (draw_package_header () || draw_packages ()) {
        goto finish;
    }
    
    for (i = 0; i < PACKAGE_ROWS; i++) {
    
        if (zaslon_register_click_handler (DIALOG_X, DIALOG_Y + (i + 2) * ROW_HEIGHT, column_widths[0], ROW_HEIGHT, ZASLON_BUTTON_LEFT, handler_package_click, (void *) (uintptr_t) i) ||
            zaslon_register_mouse_enter_handler (DIALOG_X, DIALOG_Y + (i + 2) * ROW_HEIGHT, DIALOG_WIDTH, ROW_HEIGHT, handler_package_enter, (void *) (uintptr_t) i) ||
            zaslon_register_mouse_leave_handler (DIALOG_X, DIALOG_Y + (i + 2) * ROW_HEIGHT, DIALOG_WIDTH, ROW_HEIGHT, handler_package_leave, (void *) (uintptr_t) i)) {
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
    
    char target[sizeof ("/tmp/pkgmgr-") + 3 * sizeof (pid_t)];
    int mounted = 0, gui = -1;
    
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
    
        snprintf (target, sizeof (target), "/tmp/pkgmgr-%d", getpid ());
        
        if (mkdir (target, 0700)) {
        
            fprintf (stderr, "Failed to create '%s': %s\n", target, strerror (errno));
            return EXIT_FAILURE;
        
        }
        
        while (mount (source, target, "msdos", MS_RDONLY, 0)) {
        
            int error = errno;
            
            if (!strcmp (source, "/dev/disk01")) {
            
                if (gui < 0) {
                    gui = !zaslon_initialize ();
                }
                
                if (gui && !show_mount_dialog ()) {
                    continue;
                }
            
            }
            
            fprintf (stderr, "Failed to mount '%s': %s\n", source, strerror (error));
            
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
    
    if (gui < 0) {
        gui = !zaslon_initialize ();
    }
    
    if (!gui) {
    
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
