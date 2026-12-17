/******************************************************************************
 * @file            main.c
 *****************************************************************************/
#include    <sys/wait.h>

#include    <errno.h>
#include    <fcntl.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <time.h>
#include    <unistd.h>

#define     STARTX_MIN_ITERATIONS       5000000ULL
#define     STARTX_MIN_MEMORY_KB        (31UL * 1024UL)

#define     BENCHMARK_TARGET_NS         100000000ULL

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
        return 0;
    }
    
    if (total < STARTX_MIN_MEMORY_KB) {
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

int main (int argc, char **argv) {

    int pid, wstatus;
    
    (void) argc;
    (void) argv;
    
    for (;;) {
    
        if (check_total_memory () && check_cpu_performance ()) {
        
            if (!(pid = fork ())) {
            
                char *argv[2] = { "/usr/bin/startx", NULL };
                
                setenv ("HOME", "/", 0);
                setenv ("PATH", "/bin:/sbin:/usr/bin", 0);
                setenv ("SHELL", "/bin/sh", 0);
                setenv ("USER", "root", 0);
                
                execve (argv[0], argv, __environ);
                
                printf ("failed to start %s\n", argv[0]);
                exit (1);
            
            }
            
            if (pid < 0 || waitpid (pid, &wstatus, 0) < 0) {
                return 1;
            }
        
        }
        
        if (!(pid = fork ())) {
        
            char *argv[2] = { "/bin/sh", NULL };
            
            setenv ("HOME", "/", 0);
            setenv ("PATH", "/bin:/sbin:/usr/bin", 0);
            setenv ("SHELL", "/bin/sh", 0);
            setenv ("USER", "root", 0);
            
            execve (argv[0], argv, __environ);
            
            printf ("failed to start %s\n", argv[0]);
            exit (1);
        
        }
        
        if (pid < 0 || waitpid (pid, &wstatus, 0) < 0) {
            return 1;
        }
    
    }

}
