/******************************************************************************
 * @file            kill.c
 *****************************************************************************/
#include    <signal.h>
#include    <errno.h>

int kill (pid_t pid, int sig) {

    int ret;

#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x3E), "D" (pid), "S" (sig) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x25), "b" (pid), "c" (sig) : "memory");
#endif

    if (ret < 0) {
    
        errno = -ret;
        return -1;
    
    }

    return ret;

}
