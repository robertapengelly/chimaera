/******************************************************************************
 * @file            mount.h
 *****************************************************************************/
#ifndef     _SYS_MOUNT_H
#define     _SYS_MOUNT_H

#define     MS_RDONLY                   1

int mount (const char *source, const char *target, const char *filesystemtype, unsigned long mountflags, const void *data);
int umount (const char *target);
int umount2 (const char *target, int flags);

#endif      /* _SYS_MOUNT_H */
