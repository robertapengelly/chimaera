/******************************************************************************
 * @file            inotify.h
 *****************************************************************************/
#ifndef     _SYS_INOTIFY_H
#define     _SYS_INOTIFY_H

#include    <stdint.h>

#define     IN_MODIFY                   0x00000002
#define     IN_ATTRIB                   0x00000004
#define     IN_MOVED_FROM               0x00000040
#define     IN_MOVED_TO                 0x00000080
#define     IN_CREATE                   0x00000100
#define     IN_DELETE                   0x00000200
#define     IN_DELETE_SELF              0x00000400
#define     IN_MOVE_SELF                0x00000800
#define     IN_UNMOUNT                  0x00002000
#define     IN_Q_OVERFLOW               0x00004000
#define     IN_IGNORED                  0x00008000
#define     IN_ONLYDIR                  0x01000000
#define     IN_MASK_CREATE              0x10000000
#define     IN_MASK_ADD                 0x20000000
#define     IN_ISDIR                    0x40000000
#define     IN_ONESHOT                  0x80000000U

#define     IN_MOVE                     (IN_MOVED_FROM | IN_MOVED_TO)

struct inotify_event {

    int32_t wd;
    
    uint32_t mask, cookie, len;
    char name[];

};

int inotify_init (void);
int inotify_add_watch (int fd, const char *path, uint32_t mask);
int inotify_rm_watch (int fd, int wd);

#endif      /* _SYS_INOTIFY_H */
