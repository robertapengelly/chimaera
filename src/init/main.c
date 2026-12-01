/******************************************************************************
 * @file            main.c
 *****************************************************************************/
#include    <sys/wait.h>

#include    <fcntl.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <time.h>
#include    <unistd.h>

#define     STARTX_MIN_ITERATIONS       5000000ULL
#define     BENCHMARK_TARGET_NS         100000000ULL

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
    
        if (check_cpu_performance ()) {
        
            if (!(pid = fork ())) {
            
                char *argv[2] = { "/usr/bin/startx", NULL };
                
                if (setenv ("PATH", "/bin:/sbin:/usr/bin", 0)) {
                    /* Not sure if we need error handling?? */
                }
                
                execve (argv[0], argv, __environ);
                
                /* Print a message. */
                printf ("failed to start %s\n", argv[0]);
                
                /* Exit with code 1. */
                exit (1);
            
            }
            
            if (pid < 0 || waitpid (pid, &wstatus, 0) < 0) {
                return 1;
            }
        
        }
        
        if (!(pid = fork ())) {
        
            char *argv[2] = { "/bin/sh", NULL };
            
            if (setenv ("PATH", "/bin:/sbin:/usr/bin", 0)) {
                /* Not sure if we need error handling?? */
            }
            
            execve (argv[0], argv, __environ);
            
            /* Print a message. */
            printf ("failed to start %s\n", argv[0]);
            
            /* Exit with code 1. */
            exit (1);
        
        }
        
        if (pid < 0 || waitpid (pid, &wstatus, 0) < 0) {
            return 1;
        }
    
    }

}
