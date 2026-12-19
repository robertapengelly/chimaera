/******************************************************************************
 * @file            inotify.h
 *****************************************************************************/
#ifndef     _INOTIFY_H
#define     _INOTIFY_H

#include    <corazon/tasking/process.h>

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

struct inotify_event {

    int32_t wd;
    uint32_t mask, cookie, len;

};

int kinotify_init (void);
int kinotify_add_watch (int fd, uintptr_t address, uint32_t mask);
int kinotify_rm_watch (int fd, int wd);
void kinotify_update (struct thread *thread);

int inotify_add_directory (struct fs_node *node, struct fs_node *directory, uint32_t mask);
void inotify_notify (const void *fs, uint64_t id, uint32_t mask, const char *name);
void inotify_delete (const void *fs, uint64_t parent, uint64_t id, int directory, const char *name);
void inotify_rename (const void *fs, uint64_t old_parent, const char *old_name, uint64_t new_parent, const char *new_name, uint64_t id, int directory, int replaced, uint64_t replaced_id);
void inotify_unmount (const void *fs);

#endif      /* _INOTIFY_H */
