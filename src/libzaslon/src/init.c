/******************************************************************************
 * @file            init.c
 *****************************************************************************/
#include    <dirent.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <termios.h>
#include    <unistd.h>

#include    <zaslon.h>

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

static struct termios terminal_original_input = { 0 };
static int terminal_input_mode_changed = 0;

static void initialize_terminal_input (void) {

    struct termios mode;
    
    if (!isatty (STDIN_FILENO) || tcgetattr (STDIN_FILENO, &mode) != 0) {
        return;
    }
    
    terminal_original_input = mode;
    
    mode.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    mode.c_iflag &= ~(IXON | ICRNL);
    
    mode.c_cc[VMIN] = 1;
    mode.c_cc[VTIME] = 0;
    
    if (tcsetattr (STDIN_FILENO, TCSANOW, &mode) == 0) {
        terminal_input_mode_changed = 1;
    }

}

static void restore_terminal_input (void) {

    if (terminal_input_mode_changed) {
        tcsetattr (STDIN_FILENO, TCSANOW, &terminal_original_input);
    }

}

int zaslon_initialize (void) {

    if (!find_process ("zaslon.mod")) {
        return 1;
    }
    
    initialize_terminal_input ();
    atexit (restore_terminal_input);
    
    return 0;

}

extern void zaslon_discard_click_handlers (void);

int zaslon_shutdown (void) {

    uintptr_t data = ZASLON_SHUTDOWN;
    int ret;
    
    if (!(ret = zaslon_request (&data, 1, 0))) {
        zaslon_discard_click_handlers ();
    }
    
    return ret;

}
