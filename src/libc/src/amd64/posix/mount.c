/******************************************************************************
 * @file            mount.c
 *****************************************************************************/
#include    <sys/mount.h>

#include    <errno.h>
#include    <stdint.h>

int mount (const char *source, const char *target, const char *filesystemtype, unsigned long mountflags, const void *data) {

    int ret;
    uintptr_t flags = (uintptr_t) mountflags;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("mov r10, %5\n\tmov r8, %6\n\tsyscall" : "=a" (ret) : "a" (0xA5), "D" (source), "S" (target), "d" (filesystemtype), "m" (flags), "m" (data) : "r8", "r10", "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x15), "b" (source), "c" (target), "d" (filesystemtype), "S" (flags), "D" (data) : "memory");
#endif
    
    if (ret < 0) {
    
        errno = -ret;
        return -1;
    
    }
    
    return ret;

}

int umount2 (const char *target, int flags) {

    int ret;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("syscall" : "=a" (ret) : "a" (0xA6), "D" (target), "S" (flags) : "rcx", "r11", "memory");
#else
    __asm__ __volatile__ ("int 0x80" : "=a" (ret) : "a" (0x34), "b" (target), "c" (flags) : "memory");
#endif
    
    if (ret < 0) {
    
        errno = -ret;
        return -1;
    
    }
    
    return ret;

}

int umount (const char *target) {
    return umount2 (target, 0);
}
