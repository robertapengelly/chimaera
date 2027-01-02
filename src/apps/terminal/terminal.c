/******************************************************************************
 * @file            terminal.c
 *****************************************************************************/
#include    <sys/ioctl.h>
#include    <sys/select.h>
#include    <sys/wait.h>

#include    <errno.h>
#include    <fcntl.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>
#include    <zaslon.h>
#include    <zaslon_font.h>
#include    <zaslon_raster.h>

static size_t columns, rows;

struct terminal_style {

    uint32_t default_foreground, default_background;
    uint32_t foreground, background;
    
    int underline, reverse;

};

struct terminal_cell {

    uint32_t foreground, background;
    unsigned char character, underline;

};

struct terminal_grid {

    struct terminal_cell *cells, *saved_cells, *rendered_cells;
    
    uint8_t *mask;
    size_t mask_capacity;
    
    uint32_t columns, rows, x, y, saved_x, saved_y;
    uint32_t pixel_width, pixel_height, cell_width;
    uint32_t glyph_width, glyph_height;
    uint32_t cursor_x, cursor_y;
    uint32_t parameters[16], parameter_index;
    
    int escape_state, escape_private, cursor_visible;
    struct terminal_style style, saved_style;

};

static const uint32_t ansi_palette[16] = {

    0x000000, 0xAA0000, 0x00AA00, 0xAA5500,
    0x0000AA, 0xAA00AA, 0x00AAAA, 0xAAAAAA,
    0x555555, 0xFF5555, 0x55FF55, 0xFFFF55,
    0x5555FF, 0xFF55FF, 0x55FFFF, 0xFFFFFF

};

static uint32_t ansi_colour (uint32_t index) {

    static const uint8_t levels[6] = { 0, 95, 135, 175, 215, 255 };
    uint32_t value, red, green, blue;
    
    if (index < 16) {
        return ansi_palette[index];
    }
    
    if (index < 232) {
    
        value = index - 16;
        
        red = levels[value / 36];
        green = levels[value / 6 % 6];
        blue = levels[value % 6];
        
        return (red << 16) | (green << 8) | blue;
    
    }
    
    if (index < 256) {
    
        value = 8 + (index - 232) * 10;
        return (value << 16) | (value << 8) | value;
    
    }
    
    return 0;

}

static void ansi_sgr (struct terminal_style *style, const uint32_t *parameters, size_t count) {

    uint32_t code, value, red, green, blue;
    size_t i;
    
    for (i = 0; i < count; i++) {
    
        code = parameters[i];
        
        if (code == 0) {
            
            style->foreground = style->default_foreground;
            style->background = style->default_background;
            
            style->underline = 0;
            style->reverse = 0;
        
        } else if (code == 4) {
            style->underline = 1;
        } else if (code == 7) {
            style->reverse = 1;
        } else if (code == 24) {
            style->underline = 0;
        } else if (code == 27) {
            style->reverse = 0;
        } else if (code >= 30 && code <= 37) {
            style->foreground = ansi_palette[code - 30];
        } else if (code == 39) {
            style->foreground = style->default_foreground;
        } else if (code >= 40 && code <= 47) {
            style->background = ansi_palette[code - 40];
        } else if (code == 49) {
            style->background = style->default_background;
        } else if (code >= 90 && code <= 97) {
            style->foreground = ansi_palette[code - 90 + 8];
        } else if (code >= 100 && code <= 107) {
            style->background = ansi_palette[code - 100 + 8];
        } else if (code == 38 || code == 48) {
        
            if (i + 2 < count && parameters[i + 1] == 5 && parameters[i + 2] < 256) {
            
                value = ansi_colour (parameters[i + 2]);
                i += 2;
            
            } else if (i + 4 < count && parameters[i + 1] == 2 && parameters[i + 2] < 256 && parameters[i + 3] < 256 && parameters[i + 4] < 256) {
            
                red = parameters[i + 2];
                green = parameters[i + 3];
                blue = parameters[i + 4];
                
                value = (red << 16) | (green << 8) | blue;
                i += 4;
            
            } else {
                continue;
            }
            
            if (code == 38) {
                style->foreground = value;
            } else {
                style->background = value;
            }
        
        }
    
    }

}

static void grid_erase (struct terminal_grid *grid, size_t row, size_t first, size_t last) {

    struct terminal_cell *cell;
    
    uint32_t foreground, background;
    size_t column;
    
    if (row >= grid->rows || first >= grid->columns || last < first) {
        return;
    }
    
    if (last >= grid->columns) {
        last = grid->columns - 1;
    }
    
    foreground = grid->style.reverse ? grid->style.background : grid->style.foreground;
    background = grid->style.reverse ? grid->style.foreground : grid->style.background;
    
    for (column = first; column <= last; column++) {
    
        cell = &grid->cells[(size_t) row * grid->columns + column];
        
        cell->character = ' ';
        cell->underline = 0;
        
        cell->foreground = foreground;
        cell->background = background;
    
    }

}

static void grid_newline (struct terminal_grid *grid) {

    grid->x = 0;
    
    if (grid->y + 1 < grid->rows) {
        grid->y++;
    } else {
    
        size_t count = (size_t) (grid->rows - 1) * grid->columns, i;
        
        for (i = 0; i < count; i++) {
            grid->cells[i] = grid->cells[i + grid->columns];
        }
        
        grid_erase (grid, grid->rows - 1, 0, grid->columns - 1);
    
    }

}

static void grid_control (struct terminal_grid *grid, int ch) {

    struct terminal_cell *alternate;
    
    uint32_t value;
    size_t row, column, i;
    
    value = grid->parameters[0] ? grid->parameters[0] : 1;
    
    if (grid->escape_private) {
    
        if (grid->parameters[0] == 25) {
        
            if (ch == 'h') {
                grid->cursor_visible = 1;
            } else if (ch == 'l') {
                grid->cursor_visible = 0;
            }
        
        } else if (grid->parameters[0] == 1049) {
        
            if (ch == 'h' && !grid->saved_cells) {
            
                if (!(alternate = malloc ((size_t) grid->rows * grid->columns * sizeof (*alternate)))) {
                    return;
                }
                
                grid->saved_cells = grid->cells;
                
                grid->saved_x = grid->x;
                grid->saved_y = grid->y;
                
                grid->saved_style = grid->style;
                grid->cells = alternate;
                
                grid->x = grid->y = 0;
                
                for (i = 0; i < grid->rows; i++) {
                    grid_erase (grid, i, 0, grid->columns - 1);
                }
            
            } else if (ch == 'l' && grid->saved_cells) {
            
                free (grid->cells);
                
                grid->cells = grid->saved_cells;
                grid->saved_cells = 0;
                
                grid->x = grid->saved_x;
                grid->y = grid->saved_y;
                
                grid->style = grid->saved_style;
                    
            }
        
        }
        
        return;
    
    }
    
    switch (ch) {
    
        case 'A':
        
            grid->y = value > grid->y ? 0 : grid->y - value;
            break;
            
        case 'B':
        
            grid->y = value >= grid->rows - grid->y ? grid->rows - 1 : grid->y + value;
            break;
            
        case 'C':
        
            grid->x = value >= grid->columns - grid->x ? grid->columns - 1 : grid->x + value;
            break;
            
        case 'D':
        
            grid->x = value > grid->x ? 0 : grid->x - value;
            break;
            
        case 'G':
        
            grid->x = value > grid->columns ? grid->columns - 1 : value - 1;
            break;
            
        case 'H':   case 'f':
        
            row = value - 1;
            column = grid->parameters[1] ? grid->parameters[1] - 1 : 0;
            
            grid->y = row >= grid->rows ? grid->rows - 1 : row;
            grid->x = column >= grid->columns ? grid->columns - 1 : column;
            
            break;
            
        case 'K':
        
            if (grid->parameters[0] == 0) {
                grid_erase (grid, grid->y, grid->x, grid->columns - 1);
            } else if (grid->parameters[0] == 1) {
                grid_erase (grid, grid->y, 0, grid->x);
            } else if (grid->parameters[0] == 2) {
                grid_erase (grid, grid->y, 0, grid->columns - 1);
            }
            
            break;
            
        case 'J':
        
            if (grid->parameters[0] > 2) {
                break;
            }
            
            for (i = 0; i < grid->rows; i++) {
            
                if (grid->parameters[0] == 0 && i < grid->y) {
                    continue;
                }
                
                if (grid->parameters[0] == 1 && i > grid->y) {
                    continue;
                }
                
                grid_erase (grid, i, grid->parameters[0] == 0 && i == grid->y ? grid->x : 0, grid->parameters[0] == 1 && i == grid->y ? grid->x : grid->columns - 1);
            
            }
            
            break;
            
        case 'm':
        
            ansi_sgr (&grid->style, grid->parameters, grid->parameter_index + 1);
            break;
            
        case 's':
        
            grid->cursor_x = grid->x;
            grid->cursor_y = grid->y;
            break;
            
        case 'u':
        
            grid->x = grid->cursor_x;
            grid->y = grid->cursor_y;
            break;
            
        default:
        
            break;
    
    }

}

static void grid_character (struct terminal_grid *grid, unsigned char ch) {

    struct terminal_cell *cell;
    uint32_t value;
    
    if (ch == 27) {
    
        grid->escape_state = 1;
        return;
    
    }
    
    if (grid->escape_state == 1) {
    
        grid->escape_state = ch == '[' ? 2 : 0;
        memset (grid->parameters, 0, sizeof (grid->parameters));
        
        grid->parameter_index = 0;
        grid->escape_private = 0;
        
        return;
    
    }
    
    if (grid->escape_state == 2) {
    
        if (ch == '?' && !grid->parameter_index) {
            grid->escape_private = 1;
        } else if (ch >= '0' && ch <= '9') {
        
            value = grid->parameters[grid->parameter_index];
            
            if (value < 100000000) {
                grid->parameters[grid->parameter_index] = value * 10 + ch - '0';
            }
        
        } else if (ch == ';') {
        
            if (grid->parameter_index < 15) {
                grid->parameter_index++;
            } else {
                grid->escape_state = 0;
            }
        
        } else if (ch >= '@' && ch <= '~') {
        
            grid_control (grid, ch);
            grid->escape_state = 0;
        
        } else {
            grid->escape_state = 0;
        }
        
        return;
    
    }
    
    switch (ch) {
    
        case '\n':
        
            grid_newline (grid);
            break;
            
        case '\r':
        
            grid->x = 0;
            break;
            
        case '\b':
        
            if (grid->x) {
                grid->x--;
            }
            
            break;
            
        case '\t':
        
            do {
                grid_character (grid, ' ');
            } while (grid->x < grid->columns && grid->x % 4);
            
            break;
            
        default:
        
            if (ch >= ' ' && ch != 127) {
            
                if (grid->x == grid->columns) {
                    grid_newline (grid);
                }
                
                cell = &grid->cells[(size_t) grid->y * grid->columns + grid->x];
                grid->x = grid->x + 1;
                
                cell->character = ch > 126 ? '?' : ch;
                cell->underline = grid->style.underline;
                
                cell->foreground = grid->style.reverse ? grid->style.background : grid->style.foreground;
                cell->background = grid->style.reverse ? grid->style.foreground : grid->style.background;
            
            }
            
            break;
    
    }

}

static int terminal_geometry (struct terminal_grid *grid) {

    uint32_t cell_height, glyph_width, glyph_height, spacing, cell_width;
    uint32_t pixel_width, pixel_height, display_type;
    
    ttf_font_t *face;
    
    if (zaslon_get_window_size (0, 0, 100, 95, &pixel_width, &pixel_height, &display_type)) {
        return 1;
    }
    
    cell_height = (pixel_height * 5) / 100;
    
    if (!cell_height) {
        return 1;
    }
    
    grid->rows = pixel_height / cell_height;
    glyph_height = cell_height / 2;
    
    if (!glyph_height) {
        glyph_height = 1;
    }
    
    spacing = (glyph_height + 6) / 7;
    glyph_width = (uint32_t) (((uint64_t) glyph_height * 5 + 6) / 7);
    
    face = ttf_font_get ("/usr/share/fonts/truetype/CourierPrime.ttf");
    ttf_font_loaded = 0;
    
    if (face && ttf_font_is_monospaced (face) && glyph_height >= 8 && glyph_height <= 64 &&
        !ttf_font_load (face, glyph_height, glyph_height)) {
        glyph_width = (uint32_t) (((uint64_t) glyph_height * ttf_font_width + ttf_font_height - 1) / ttf_font_height);
    }
    
    cell_width = glyph_width + spacing;
    grid->columns = pixel_width / cell_width;
    
    if (!grid->columns || grid->rows > (size_t) ((unsigned short) -1) || grid->columns > (size_t) ((unsigned short) -1) ||
        pixel_width > (uint32_t) ((unsigned short) -1) || pixel_height > (uint32_t) ((unsigned short) -1)) {
        return 1;
    }
    
    grid->pixel_width = pixel_width;
    grid->pixel_height = pixel_height;
    
    grid->cell_width = cell_width;
    
    grid->glyph_width = glyph_width;
    grid->glyph_height = glyph_height;
    
    return 0;

}

static int terminal_initialize_grid (struct terminal_grid *grid) {

    size_t count, i;
    
    if (!grid->columns || !grid->rows || grid->rows > SIZE_MAX / grid->columns / sizeof (*grid->cells)) {
        return 1;
    }
    
    count = (size_t) grid->columns * grid->rows;
    
    if (!(grid->cells = malloc (count * sizeof (*grid->cells)))) {
        return 1;
    }
    
    if (!(grid->rendered_cells = malloc (count * sizeof (*grid->rendered_cells)))) {
    
        free (grid->cells);
        grid->cells = 0;
        
        return 1;
    
    }
    
    grid->cursor_visible = 1;
    
    grid->style.foreground = grid->style.default_foreground = 0xAAAAAA;
    grid->style.background = grid->style.default_background = 0x000000;
    
    for (i = 0; i < count; i++) {
    
        grid->cells[i].character = ' ';
        grid->cells[i].underline = 0;
        grid->cells[i].foreground = grid->style.foreground;
        grid->cells[i].background = grid->style.background;
        grid->rendered_cells[i] = grid->cells[i];
    
    }
    
    return 0;

}

static void terminal_free_grid (struct terminal_grid *grid) {

    free (grid->mask);
    free (grid->cells);
    free (grid->saved_cells);
    free (grid->rendered_cells);

}

static int terminal_draw_cell (struct terminal_grid *grid, uint32_t row, uint32_t column, const struct terminal_cell *cell) {

    uint32_t top, bottom, cell_height, cell_width, x, y;
    uint32_t glyph_width, glyph_height, spacing, start_y;
    uint32_t source_width, source_height, underline_row;
    
    const uint8_t *glyph;
    uint8_t *mask;
    
    int use_ttf;
    uint8_t ch;
    
    size_t stride, bytes;
    int ret;
    
    x = column * grid->cell_width;
    
    top = (uint32_t) ((uint64_t) grid->pixel_height * row / grid->rows);
    bottom = (uint32_t) ((uint64_t) grid->pixel_height * (row + 1) / grid->rows);
    
    cell_height = bottom - top;
    cell_width = grid->cell_width;
    
    if (cell_width > grid->pixel_width - x) {
        cell_width = grid->pixel_width - x;
    }
    
    if (!cell_width || !cell_height) {
        return 1;
    }
    
    spacing = grid->cell_width - grid->glyph_width;
    
    glyph_height = grid->glyph_height;
    glyph_width = grid->glyph_width;
    
    if (spacing >= cell_width) {
        glyph_width = 0;
    } else if (glyph_width > cell_width - spacing) {
        glyph_width = cell_width - spacing;
    }
    
    ch = cell->character;
    
    if (ch < 32 || ch > 126) {
        ch = '?';
    }
    
    use_ttf = ttf_font_loaded && ttf_font_glyphs[ch];
    
    start_y = (cell_height - glyph_height) / 2;
    stride = use_ttf ? cell_width : (cell_width + 7) / 8;
    
    if (cell_height > SIZE_MAX / stride) {
        return 1;
    }
    
    bytes = stride * cell_height;
    
    if (bytes > grid->mask_capacity) {
    
        if (!(mask = realloc (grid->mask, bytes))) {
            return 1;
        }
        
        grid->mask = mask;
        grid->mask_capacity = bytes;
    
    }
    
    mask = grid->mask;
    memset (mask, 0, bytes);
    
    if (use_ttf) {
    
        if (!(glyph = ttf_font_get_glyph (ch))) {
            return 1;
        }
        
        source_width = ttf_font_advances[ch];
        source_height = ttf_font_height;
    
    } else {
    
        glyph = zaslon_font[ch - 32];
        
        source_width = 5;
        source_height = 7;
    
    }
    
    for (y = 0; y < glyph_height; y++) {
    
        for (x = 0; x < glyph_width; x++) {
        
            if (use_ttf) {
                mask[(start_y + y) * stride + x + spacing] = zaslon_scaled_glyph_coverage (glyph, y, x, source_width, source_height, glyph_width, glyph_height);
            } else if (zaslon_scaled_glyph_pixel (glyph, y, x, source_width, source_height, glyph_width, glyph_height, 0)) {
                mask[(start_y + y) * stride + ((x + spacing) >> 3)] |= (uint8_t) (0x80U >> ((x + spacing) & 7));
            }
        
        }
    
    }
    
    if (cell->underline) {
    
        underline_row = start_y + glyph_height;
        
        if (underline_row >= cell_height) {
            underline_row = cell_height - 1;
        }
        
        for (x = 0; x < glyph_width; x++) {
        
            if (use_ttf) {
                mask[underline_row * stride + x + spacing] = 255;
            } else {
                mask[underline_row * stride + ((x + spacing) >> 3)] |= (uint8_t) (0x80U >> ((x + spacing) & 7));
            }
        
        }
    
    }
    
    if (use_ttf) {
        ret = zaslon_draw_coverage (0, 0, 100, 95, column * grid->cell_width, top, cell_width, cell_height, cell->foreground, cell->background, mask, stride);
    } else {
        ret = zaslon_draw_bitmap (0, 0, 100, 95, column * grid->cell_width, top, cell_width, cell_height, cell->foreground, cell->background, mask, stride);
    }
    
    return ret;

}

static int terminal_render (struct terminal_grid *grid, int present) {

    struct terminal_cell current, *rendered;
    
    uint32_t cursor;
    size_t index, row, column;
    
    int changed = 0;
    cursor = grid->x < grid->columns ? grid->x : grid->columns - 1;
    
    for (row = 0; row < grid->rows; row++) {
    
        for (column = 0; column < grid->columns; column++) {
        
            index = row * grid->columns + column;
            current = grid->cells[index];
            
            if (grid->cursor_visible && row == grid->y && column == cursor) {
                current.underline = 1;
            }
            
            rendered = &grid->rendered_cells[index];
            
            if (current.character == rendered->character && current.foreground == rendered->foreground && current.background == rendered->background && current.underline == rendered->underline) {
                continue;
            }
            
            if (terminal_draw_cell (grid, (uint32_t) row, (uint32_t) column, &current)) {
                return 1;
            }
            
            *rendered = current;
            changed = 1;
        
        }
    
    }
    
    return (changed || present) ? zaslon_show_windows () : 0;

}

static void terminal_copy_cells (const struct terminal_grid *grid, const struct terminal_grid *replacement, const struct terminal_cell *source, struct terminal_cell *destination, const struct terminal_style *style, uint32_t *x, uint32_t *y) {

    struct terminal_cell blank;
    
    uint32_t row, first, width, height;
    size_t i, count;
    
    blank.character = ' ';
    blank.underline = 0;
    
    blank.foreground = style->reverse ? style->background : style->foreground;
    blank.background = style->reverse ? style->foreground : style->background;
    
    count = (size_t) replacement->columns * replacement->rows;
    
    for (i = 0; i < count; i++) {
        destination[i] = blank;
    }
    
    first = *y >= replacement->rows ? *y - replacement->rows + 1 : 0;
    
    width = replacement->columns < grid->columns ? replacement->columns : grid->columns;
    height = grid->rows - first;
    
    if (height > replacement->rows) {
        height = replacement->rows;
    }
    
    for (row = 0; row < height; row++) {
        memcpy (destination + (size_t) row * replacement->columns, source + (size_t) (row + first) * grid->columns, (size_t) width * sizeof (*source));
    }
    
    *y -= first;
    
    if (*x > replacement->columns) {
        *x = replacement->columns - 1;
    }

}

static int terminal_resize (int master, struct terminal_grid *grid) {

    struct terminal_grid replacement = *grid;
    struct winsize ws;
    
    replacement.cells = 0;
    replacement.saved_cells = 0;
    replacement.rendered_cells = 0;
    replacement.mask = 0;
    replacement.mask_capacity = 0;
    
    if (zaslon_create_window (0, 0, 100, 95, 0x000000, 0xAAAAAA, "") ||
        zaslon_create_window (0, 95, 100, 5, 0xAAAAAA, 0x000000, "/bin/sh") ||
        terminal_geometry (&replacement) || terminal_initialize_grid (&replacement)) {
        goto failed;
    }
    
    replacement.style = grid->style;
    replacement.cursor_visible = grid->cursor_visible;
    
    terminal_copy_cells (grid, &replacement, grid->cells, replacement.cells, &grid->style, &replacement.x, &replacement.y);
    
    if (grid->saved_cells) {
    
        if (!(replacement.saved_cells = malloc ((size_t) replacement.columns * replacement.rows * sizeof (*replacement.saved_cells)))) {
            goto failed;
        }
        
        terminal_copy_cells (grid, &replacement, grid->saved_cells, replacement.saved_cells, &grid->saved_style, &replacement.saved_x, &replacement.saved_y);
    
    }
    
    ws.ws_row = (unsigned short) replacement.rows;
    ws.ws_col = (unsigned short) replacement.columns;
    ws.ws_xpixel = (unsigned short) replacement.pixel_width;
    ws.ws_ypixel = (unsigned short) replacement.pixel_height;
    
    if (ioctl (master, TIOCSWINSZ, &ws) < 0) {
        goto failed;
    }
    
    terminal_free_grid (grid);
    
    *grid = replacement;
    return terminal_render (grid, 1);
    
failed:
    
    terminal_free_grid (&replacement);
    return 1;

}

static int terminal_loop (int master, int keyboard_fd, struct terminal_grid *grid) {

    static char buffer[4096];
    
    char pending;
    ssize_t count;
    
    int nfds, ret, queued = 0;
    size_t i;
    
    struct timeval timeout;
    fd_set readfds, writefds;
    
    for (;;) {
    
        if (zaslon_dispatch_app_menu ()) {
            break;
        }
        
        if ((ret = zaslon_poll_resize ()) < 0 || (ret && terminal_resize (master, grid))) {
            break;
        }
        
        nfds = master + 1;
        
        if (keyboard_fd >= nfds) {
            nfds = keyboard_fd + 1;
        }
        
        FD_ZERO (&readfds);
        FD_ZERO (&writefds);
        
        FD_SET (master, &readfds);
        
        if (queued) {
            FD_SET (master, &writefds);
        } else {
            FD_SET (keyboard_fd, &readfds);
        }
        
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;
        
        if ((ret = select (nfds, &readfds, &writefds, 0, &timeout)) < 0) {
        
            if (errno == EINTR) { continue; }
            break;
        
        }
        
        if (!ret) {
            continue;
        }
        
        if (FD_ISSET (master, &readfds)) {
        
            if ((count = read (master, buffer, sizeof (buffer))) <= 0) {
            
                if (count < 0 && (errno == EINTR || errno == EAGAIN)) {
                    continue;
                }
                
                ret = count < 0 ? 1 : 0;
                goto finish;
            
            }
            
            for (i = 0; i < (size_t) count; i++) {
                grid_character (grid, (unsigned char) buffer[i]);
            }
            
            if (terminal_render (grid, 0)) {
                break;
            }
        
        }
        
        if (queued && FD_ISSET (master, &writefds)) {
        
            if ((count = write (master, &pending, 1)) < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue;
            }
            
            if (count != 1) {
                break;
            }
            
            queued = 0;
        
        } else if (!queued && FD_ISSET (keyboard_fd, &readfds)) {
        
            if ((count = read (keyboard_fd, &pending, 1)) < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue;
            }
            
            if (count <= 0) {
                break;
            }
            
            queued = 1;
        
        }
    
    }
    
    ret = 1;
    
finish:
    
    close (master);
    return ret;

}

static int handler_close (void) {
    exit (0);
}

static struct menu_entry app_menu[] = {

    { "Close", &handler_close }

};

int main (int argc, char **argv) {

    char line_width[16], line_height[16], **args;
    
    struct winsize ws;
    int master, slave, status, ret = 1, keyboard_fd = -1;
    
    struct terminal_grid grid = { 0 };
    pid_t pid, waited;
    
    size_t count;
    
    if (zaslon_initialize ()) {
        return 1;
    }
    
    count = sizeof (app_menu) / sizeof (app_menu[0]);
    
    if (zaslon_poll_resize () < 0 || zaslon_register_app_menu (app_menu, count) || (keyboard_fd = zaslon_open_input ()) < 0) {
        goto finish;
    }
    
    if (zaslon_create_window (0, 0, 100, 95, 0x000000, 0xAAAAAA, "") || zaslon_create_window (0, 95, 100, 5, 0xAAAAAA, 0x000000, "/bin/sh") ||
        terminal_geometry (&grid) || terminal_initialize_grid (&grid) || terminal_render (&grid, 1)) {
        goto finish;
    }
    
    if ((master = open ("/dev/ptmx", O_RDWR | O_NONBLOCK)) < 0) {
        goto finish;
    }
    
    if ((slave = ioctl (master, TIOCGPTPEER, O_RDWR)) < 0) {
    
        close (master);
        goto finish;
    
    }
    
    ws.ws_row = (unsigned short) grid.rows;
    ws.ws_col = (unsigned short) grid.columns;
    
    ws.ws_xpixel = (unsigned short) grid.pixel_width;
    ws.ws_ypixel = (unsigned short) grid.pixel_height;
    
    if (ioctl (slave, TIOCSWINSZ, &ws) < 0) {
    
        close (slave);
        close (master);
        
        goto finish;
    
    }
    
    if ((pid = fork ()) == 0) {
    
        close (master);
        
        if (ioctl (slave, TIOCSCTTY, 0) < 0 || dup2 (slave, STDIN_FILENO) < 0 || dup2 (slave, STDOUT_FILENO) < 0 || dup2 (slave, STDERR_FILENO) < 0) {
            _exit (1);
        }
        
        if (slave > STDERR_FILENO) {
            close (slave);
        }
        
        snprintf (line_width, sizeof (line_width), "%u", grid.columns);
        snprintf (line_height, sizeof (line_height), "%u", grid.rows);
        
        if (setenv ("COLUMNS", line_width, 1) || setenv ("LINES", line_height, 1)) {
            _exit (1);
        }
        
        if ((args = malloc (sizeof (char *) * (argc + 1)))) {
        
            memset (args, 0, sizeof (char *) * (argc + 1));
            
            for (int i = 1; i < argc; i++) {
                args[i] = argv[i];
            }
            
            args[0] = "/bin/sh";
            execve (args[0], args, __environ);
        
        }
        
        fprintf (stderr, "terminal: failed to execute /bin/sh\n");
        _exit (127);
    
    }
    
    close (slave);
    
    if (pid < 0) {
    
        close (master);
        goto finish;
    
    }
    
    ret = terminal_loop (master, keyboard_fd, &grid);
    
    do {
        waited = waitpid (pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    
    if (!ret) {
        ret = waited == pid && WIFEXITED (status) ? WEXITSTATUS (status) : 1;
    }
    
finish:
    
    terminal_free_grid (&grid);
    zaslon_shutdown ();
    
    if (keyboard_fd >= 0) {
        close (keyboard_fd);
    }
    
    return ret;

}
