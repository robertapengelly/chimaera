/******************************************************************************
 * @file            getpid.c
 *****************************************************************************/
#include    <unistd.h>

pid_t getpid (void) {

    pid_t ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0x27) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x14));
#endif
    
    return ret;

}
