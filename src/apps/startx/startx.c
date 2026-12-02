/******************************************************************************
 * @file            unzip.c
 *****************************************************************************/
#include    <sys/wait.h>

#include    <dirent.h>
#include    <errno.h>
#include    <signal.h>
#include    <stddef.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <time.h>
#include    <unistd.h>

#define     STARTX_MIN_ITERATIONS       5000000ULL
#define     STARTX_MIN_MEMORY_KB        (31UL * 1024UL)

#define     BENCHMARK_TARGET_NS         100000000ULL

typedef struct {

    void *data;
    
    size_t size;
    uintptr_t address;

} ipc_buffer_t;

typedef struct {

    uint32_t source, type;
    
    uintptr_t *data;
    size_t data_capacity, data_count;
    
    ipc_buffer_t *buffers;
    size_t buffers_capacity, buffers_count;
    
    void *buffer;
    size_t buffer_size, size;

} ipc_message_t;

#define     IPC_MESSAGE_ANY                                 (1U << 0)
#define     IPC_MESSAGE_ZASLON_READY                        (1U << 6)
#define     IPC_MESSAGE_ZASLON_UNAVAILABLE                  (1U << 7)

#define     IPC_MESSAGE_TTF_READY                           (1U << 9)
#define     IPC_MESSAGE_TTF_UNAVAILABLE                     (1U << 10)

static int check_total_memory (void) {

    char buffer[64], *end;
    unsigned long total;
    
    FILE *fp;
    
    if (!(fp = fopen ("/proc/meminfo", "r"))) {
    
        fprintf (stderr, "startx: Cannot determine total memory\n");
        return 0;
    
    }
    
    if (!fgets (buffer, sizeof (buffer), fp) || strncmp (buffer, "MemTotal: ", 10) != 0) {
    
        fclose (fp);
        
        fprintf (stderr, "startx: Cannot determine total memory\n");
        return 0;
    
    }
    
    fclose (fp);
    
    errno = 0;
    total = strtoul (buffer + 10, &end, 10);
    
    if (buffer[10] < '0' || buffer[10] > '9' || errno == ERANGE || strcmp (end, " KB\n") != 0) {
    
        fprintf (stderr, "startx: Cannot determine total memory\n");
        return 0;
    
    }
    
    if (total < STARTX_MIN_MEMORY_KB) {
    
        fprintf (stderr, "startx: Insufficient total memory (%lu kB)\n", total);
        return 0;
    
    }
    
    return 1;

}

static int check_cpu_performance (void) {

    struct timespec start, end;
    volatile uint32_t value = 1;
    
    uint64_t beginning, elapsed, iterations = 0, score;
    uint32_t batch = 1024, i;
    
    if (clock_gettime (CLOCK_MONOTONIC, &start)) {
    
        fprintf (stderr, "startx: Cannot measure CPU performance\n");
        return 0;
    
    }
    
    beginning = (uint64_t) start.tv_sec * 1000000000ULL + (uint64_t) start.tv_nsec;
    
    for (;;) {
    
        for (i = 0; i < batch; i++) {
            value = (value << 7) ^ (value >> 3) ^ i;
        }
        
        iterations += batch;
        
        if (clock_gettime (CLOCK_MONOTONIC, &end)) {
        
            fprintf (stderr, "startx: Cannot measure CPU performance\n");
            return 0;
        
        }
        
        elapsed = (uint64_t) end.tv_sec * 1000000000ULL + (uint64_t) end.tv_nsec - beginning;
        
        if (elapsed >= BENCHMARK_TARGET_NS) {
            break;
        }
        
        if (batch <= UINT32_MAX / 2) {
            batch *= 2;
        }
    
    }
    
    score = iterations * 1000000000ULL / elapsed;
    
    if (score < STARTX_MIN_ITERATIONS) {
        return 0;
    }
    
    return 1;

}

static uint32_t find_process (const char *module) {

    struct dirent *de;
    DIR *dir;
    
    char path[64], name[256], *end;
    FILE *fp;
    
    unsigned long pid;
    size_t length, module_length;
    
    if (!(dir = opendir ("/proc"))) {
        return 0;
    }
    
    module_length = strlen (module);
    
    while ((de = readdir (dir))) {
    
        pid = strtoul (de->d_name, &end, 10);
        
        if (*end || !pid || pid == IPC_MESSAGE_ANY || pid > UINT32_MAX) {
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

static int ipc_send (uint32_t destination, const ipc_message_t *message) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x1000), "D" (destination), "S" (message) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x1000), "b" (destination), "c" (message) : "memory");
#endif
    
    return ret;

}

static int ipc_receive (uint32_t source, ipc_message_t *message) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x1001), "D" (source), "S" (message) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x1001), "b" (source), "c" (message) : "memory");
#endif
    
    return ret;

}

int main (int argc, char **argv) {

    ipc_message_t message = { 0 };
    
    char *child_argv[2] = { 0 };
    int wstatus;
    
    pid_t ttf_pid = -1, zaslon_pid = -1;
    
    (void) argc;
    (void) argv;
    
    if (!check_total_memory () || !check_cpu_performance ()) {
        return 1;
    }
    
    if (!find_process ("ttf.mod")) {
    
        if (!(ttf_pid = fork ())) {
        
            child_argv[0] = "/modules/ttf.mod";
            execve (child_argv[0], child_argv, __environ);
            
            message.type = IPC_MESSAGE_TTF_UNAVAILABLE;
            ipc_send (IPC_MESSAGE_ANY, &message);
            
            _exit (127);
        
        }
        
        if (ttf_pid < 0) {
            return 1;
        }
        
        for (;;) {
        
            memset (&message, 0, sizeof (message));
            message.type = IPC_MESSAGE_TTF_READY | IPC_MESSAGE_TTF_UNAVAILABLE;
            
            if (ipc_receive (IPC_MESSAGE_ANY, &message)) {
                continue;
            }
            
            if (message.source != (uint32_t) ttf_pid) {
                continue;
            }
            
            if (message.type == IPC_MESSAGE_TTF_UNAVAILABLE || message.type == IPC_MESSAGE_TTF_READY) {
                break;
            }
        
        }
    
    }
    
    if (find_process ("zaslon.mod")) {
        return 0;
    }
    
    if (!(zaslon_pid = fork ())) {
    
        child_argv[0] = "/modules/zaslon.mod";
        execve (child_argv[0], child_argv, __environ);
        
        _exit (127);
    
    }
    
    if (zaslon_pid < 0) {
        return 1;
    }
    
    for (;;) {
    
        memset (&message, 0, sizeof (message));
        message.type = IPC_MESSAGE_ZASLON_READY | IPC_MESSAGE_ZASLON_UNAVAILABLE;
        
        if (ipc_receive (IPC_MESSAGE_ANY, &message) != 0) {
            continue;
        }
        
        if (message.type == IPC_MESSAGE_ZASLON_UNAVAILABLE) {
            return 1;
        }
        
        if (message.type != IPC_MESSAGE_ZASLON_READY) {
            continue;
        }
        
        break;
    
    }
    
    if (!(zaslon_pid = fork ())) {
    
        child_argv[0] = "/usr/bin/asztali",
        execve (child_argv[0], child_argv, __environ);
        
        _exit (127);
    
    }
    
    if (zaslon_pid < 0 || waitpid (zaslon_pid, &wstatus, 0) < 0) {
        return 1;
    }
    
    if (ttf_pid >= 0) { kill (ttf_pid, SIGTERM); }
    return wstatus != 0;

}
