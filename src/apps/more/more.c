/******************************************************************************
 * @file            more.c
 *****************************************************************************/
#include    <sys/ioctl.h>

#include    <fcntl.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <termios.h>
#include    <unistd.h>

static int terminal_get_window_size (size_t *rows, size_t *cols) {

    struct winsize ws;

    if (ioctl (STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0 || ws.ws_row == 0) {
        return -1;
    }

    *cols = ws.ws_col;
    *rows = ws.ws_row;
    
    return 0;

}

static int more_wait (int command_fd, const char *prompt, const char *name, unsigned char *ch) {

    struct termios original, mode;
    ssize_t count;
    
    fflush (stdout);
    
    if (tcgetattr (command_fd, &original) < 0) {
        return -1;
    }
    
    mode = original;
    
    mode.c_lflag &= ~(ICANON | ECHO);
    mode.c_cc[VMIN] = 1;
    mode.c_cc[VTIME] = 0;
    
    if (tcsetattr (command_fd, TCSANOW, &mode) < 0) {
        return -1;
    }
    
    write (STDOUT_FILENO, prompt, strlen (prompt));
    
    if (name) {
        write (STDOUT_FILENO, name, strlen (name));
    }
    
    if ((count = read (command_fd, ch, 1)) == 1 && *ch == ':') {
        count = read (command_fd, ch, 1);
    }
    
    write (STDOUT_FILENO, "\r\033[2K", 5);
    
    if (tcsetattr (command_fd, TCSANOW, &original) < 0) {
        return -1;
    }
    
    return (int) count;

}

int main (int argc, char **argv) {

    int command_fd = STDIN_FILENO, fd, i;
    const char *name;
    
    size_t screen_cols = 80, screen_rows = 24;
    size_t line, col;
    
    unsigned char ch;
    ssize_t count;
    
    if (terminal_get_window_size (&screen_rows, &screen_cols) == -1) {
    
        const char *value;
        
        unsigned long parsed;
        char *end;
        
        if ((value = getenv ("COLUMNS")) && *value >= '0' && *value <= '9') {
        
            parsed = strtoul (value, &end, 10);
            
            if (!*end && parsed && parsed <= 65535) {
                screen_cols = (size_t) parsed;
            }
        
        }
        
        if ((value = getenv ("LINES")) && *value >= '0' && *value <= '9') {
        
            parsed = strtoul (value, &end, 10);
            
            if (!*end && parsed && parsed <= 65535) {
                screen_rows = (size_t) parsed;
            }
        
        }
    
    }
    
    if (!isatty (STDOUT_FILENO)) {
        command_fd = -1;
    } else if (!isatty (STDIN_FILENO)) {
    
        if ((command_fd = open ("/dev/tty", O_RDONLY)) < 0) {
            command_fd = open ("/dev/console", O_RDONLY);
        }
    
    }
    
    for (i = argc > 1 ? 1 : 0; i < argc || i == 0; i++) {
    
        if (i == 0) {
            fd = STDIN_FILENO;
        } else {
        
            name = argv[i];
            
            if ((fd = open (name, O_RDONLY)) < 0) {
            
                fprintf (stderr, "more: cannot open '%s' for reading\n", name);
                return 1;
            
            }
        
        }
        
        line = 1;
        col = 0;
        
        while (fd >= 0 && (count = read (fd, &ch, 1)) > 0) {
        
            switch (ch) {
            
                case '\r': {
                
                    col = 0;
                    break;
                
                }
                
                case '\n': {
                
                    col = 0;
                    
                    line++;
                    break;
                
                }
                
                case '\t': {
                
                    col = (col | 0x07) + 1;
                    break;
                
                }
                
                case '\b': {
                
                    if (col > 0) {
                        col--;
                    }
                    
                    break;
                
                }
                
                default:
                
                    col++;
                    break;
            
            }
            
            putchar (ch);
            
            while (col > screen_cols) {
            
                col -= screen_cols;
                line++;
            
            }
            
            if (command_fd < 0 || line < screen_rows) {
                continue;
            }
            
            if (col > 0) {
                putchar ('\n');
            }
            
            count = more_wait (command_fd, "--More--", 0, &ch);
            
            if (count <= 0) {
            
                if (fd >= 0) { close (fd); }
                return count < 0 ? 1 : 0;
            
            }
            
            switch (ch) {
            
                case 'N':   case 'n': {
                
                    close (fd);
                    
                    fd = -1;
                    break;
                
                }
                
                case 'Q':   case 'q': {
                
                    close (fd);
                    return 0;
                
                }
            
            }
            
            if (ch == '\n' || ch == '\r' || ch == 'j') {
                line = screen_rows - 1;
            } else if (ch == 'd' || ch == '\004') {
                line = screen_rows - (screen_rows > 1 ? screen_rows / 2 : 1);
            } else {
                line = 1;
            }
            
            col = 0;
        
        }
        
        fflush (stdout);
        
        if (fd >= 0) {
        
            if (fd != STDIN_FILENO) {
                close (fd);
            }
            
            if (count < 0) {
                return 1;
            }
        
        }
        
        if (command_fd >= 0 && (fd >= 0 || i + 1 >= argc)) {
        
            if (col > 0) {
                putchar ('\n');
            }
            
            if (i + 1 < argc && i > 0) {
                count = more_wait (command_fd, "--Next file: ", argv[i + 1], &ch);
            } else {
                count = more_wait (command_fd, "(END)", 0, &ch);
            }
            
            if (count <= 0 || ch == 'Q' || ch == 'q') {
                return count < 0 ? 1 : 0;
            }
        
        }
    
    }
    
    if (command_fd >= 0 && command_fd != STDIN_FILENO) {
        close (command_fd);
    }
    
    return 0;

}
