/******************************************************************************
 * @file            tmpfs.c
 *****************************************************************************/
#include    <corazon/utils/misc.h>
#include    <corazon/vfs/inotify.h>
#include    <corazon/vfs/vfs.h>
#include    <corazon/mmu.h>
#include    <corazon/spin.h>

#include    <errno.h>
#include    <limits.h>
#include    <stdio.h>
#include    <string.h>

struct tmpfs_entry {

    struct tmpfs_entry *parent, *children, *next;
    
    char name[256];
    int directory, opens;
    
    ino_t ino;
    size_t length, capacity;
    
    int64_t atime, mtime, ctime;
    uint8_t *buffer;

};

struct tmpfs_file {

    struct fs_node node;
    struct tmpfs_entry *entry;
    
    size_t offset;
    int flags;

};

extern int cmos_get_unix_time (uint64_t *seconds);

static struct tmpfs_entry tmpfs_root;
static struct fs_node tmpfs_mount;

static ino_t tmpfs_next_ino = 2;
static spin_lock_t tmpfs_lock = { 0 };

static int64_t tmpfs_time (int64_t previous) {

    uint64_t seconds;
    return cmos_get_unix_time (&seconds) ? (int64_t) seconds : previous;

}

static struct tmpfs_entry *tmpfs_find (struct tmpfs_entry *parent, const char *name) {

    struct tmpfs_entry *entry;
    
    for (entry = parent->children; entry; entry = entry->next) {
    
        if (!strcmp (entry->name, name)) {
            return entry;
        }
    
    }
    
    return 0;

}

static struct tmpfs_entry *tmpfs_parent (const char **path, size_t depth, int *error) {

    struct tmpfs_entry *entry = &tmpfs_root;
    
    while (depth > 1) {
    
        if (strlen (*path) >= sizeof (entry->name)) {
        
            *error = -ENAMETOOLONG;
            return 0;
        
        }
        
        if (!(entry = tmpfs_find (entry, *path))) {
        
            *error = -ENOENT;
            return 0;
        
        }
        
        if (!entry->directory) {
        
            *error = -ENOTDIR;
            return 0;
        
        }
        
        *path += strlen (*path) + 1;
        depth--;
    
    }
    
    if (strlen (*path) >= sizeof (entry->name)) {
    
        *error = -ENAMETOOLONG;
        return 0;
    
    }
    
    return entry;

}

static struct tmpfs_entry *tmpfs_create (struct tmpfs_entry *parent, const char *name, int directory) {

    struct tmpfs_entry *entry;
    
    if (!(entry = kmalloc (sizeof (*entry)))) {
        return 0;
    }
    
    memset (entry, 0, sizeof (*entry));
    strcpy (entry->name, name);
    
    entry->ino = tmpfs_next_ino++;
    entry->directory = directory;
    entry->atime = entry->mtime = entry->ctime = tmpfs_time (parent->mtime);
    
    entry->parent = parent;
    entry->next = parent->children;
    
    parent->mtime = parent->ctime = entry->ctime;
    parent->children = entry;
    
    inotify_notify (&tmpfs_mount, (uint64_t) parent->ino, IN_CREATE | (directory ? IN_ISDIR : 0), entry->name);
    return entry;

}

static void tmpfs_release (struct tmpfs_entry *entry) {

    if (entry != &tmpfs_root && !entry->parent && !entry->opens) {
    
        kfree (entry->buffer);
        kfree (entry);
    
    }

}

static void tmpfs_detach (struct tmpfs_entry *entry) {

    struct tmpfs_entry *parent = entry->parent;
    struct tmpfs_entry **pp;
    
    for (pp = &parent->children; *pp; pp = &((*pp)->next)) {
    
        if (*pp == entry) {
        
            *pp = entry->next;
            break;
        
        }
    
    }
    
    entry->parent = 0;
    entry->next = 0;
    
    parent->mtime = parent->ctime = tmpfs_time (parent->mtime);

}

static int tmpfs_resize (struct tmpfs_entry *entry, size_t length) {

    size_t capacity;
    uint8_t *buffer;
    
    if (!length) {
    
        kfree (entry->buffer);
        
        entry->buffer = 0;
        entry->capacity = 0;
    
    } else if (length > entry->capacity) {
    
        capacity = align_up (length, (size_t) PAGE_SIZE);
        
        if (entry->capacity && entry->capacity <= (size_t) INT_MAX / 2 && capacity < entry->capacity * 2) {
            capacity = entry->capacity * 2;
        }
        
        if (!(buffer = kmalloc (capacity))) {
        
            capacity = align_up (length, (size_t) PAGE_SIZE);
            
            if (!(buffer = kmalloc (capacity))) {
                return -ENOSPC;
            }
        
        }
        
        if (entry->length) {
            memcpy (buffer, entry->buffer, entry->length);
        }
        
        kfree (entry->buffer);
        
        entry->buffer = buffer;
        entry->capacity = capacity;
    
    }
    
    if (length > entry->length) {
        memset (entry->buffer + entry->length, 0, length - entry->length);
    }
    
    entry->length = length;
    entry->mtime = entry->ctime = tmpfs_time (entry->mtime);
    
    return 0;

}

static void tmpfs_close (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    
    spin_lock (&tmpfs_lock);
    
    file->entry->opens--;
    tmpfs_release (file->entry);
    
    kfree (file);
    spin_unlock (&tmpfs_lock);

}

static int tmpfs_read (void *data, void *buf, size_t count) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    struct tmpfs_entry *entry = file->entry;
    
    if ((file->flags & VFS_O_ACCMODE) == VFS_O_WRONLY) {
        return -EBADF;
    }
    
    spin_lock (&tmpfs_lock);
    
    if (file->offset >= entry->length) {
        count = 0;
    } else if (count > entry->length - file->offset) {
        count = entry->length - file->offset;
    }
    
    if (count) {
    
        memcpy (buf, entry->buffer + file->offset, count);
        file->offset += count;
        
        entry->atime = tmpfs_time (entry->atime);
    
    }
    
    spin_unlock (&tmpfs_lock);
    return (int) count;

}

static int tmpfs_write (void *data, void *buf, size_t count) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    struct tmpfs_entry *entry = file->entry;
    
    size_t offset, end;
    int ret;
    
    if ((file->flags & VFS_O_ACCMODE) == VFS_O_RDONLY) {
        return -EBADF;
    }
    
    if (!count) {
        return 0;
    }
    
    spin_lock (&tmpfs_lock);
    offset = (file->flags & VFS_O_APPEND) ? entry->length : file->offset;
    
    if (count > (size_t) INT_MAX - offset) {
    
        ret = -EFBIG;
        goto done;
    
    }
    
    end = offset + count;
    
    if (end > entry->length && (ret = tmpfs_resize (entry, end))) {
        goto done;
    }
    
    memcpy (entry->buffer + offset, buf, count);
    file->offset = end;
    
    entry->mtime = entry->ctime = tmpfs_time (entry->mtime);
    
    if (entry->parent) {
        inotify_notify (&tmpfs_mount, (uint64_t) entry->parent->ino, IN_MODIFY, entry->name);
    }
    
    ret = (int) count;
    
done:
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

static off_t tmpfs_seek (void *data, off_t offset, int whence) {

    struct fs_node *node = (struct fs_node *) data;
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    
    int64_t next;
    off_t ret;
    
    spin_lock (&tmpfs_lock);
    
    if (whence == SEEK_SET) {
        next = offset;
    } else if (whence == SEEK_CUR) {
        next = (int64_t) file->offset + offset;
    } else if (whence == SEEK_END) {
        next = (int64_t) file->entry->length + offset;
    } else {
    
        ret = -EINVAL;
        goto done;
    
    }
    
    if (next < 0) {
        ret = -EINVAL;
    } else if (next > INT_MAX) {
        ret = -EOVERFLOW;
    } else {
    
        file->offset = (size_t) next;
        ret = (off_t) next;
    
    }
    
done:
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

static int tmpfs_truncate (void *data, off_t length) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    int ret;
    
    if (length < 0) {
        return -EINVAL;
    }
    
    if ((file->flags & VFS_O_ACCMODE) == VFS_O_RDONLY) {
        return -EBADF;
    }
    
    spin_lock (&tmpfs_lock);
    
    if (!(ret = tmpfs_resize (file->entry, (size_t) length)) && file->entry->parent) {
        inotify_notify (&tmpfs_mount, (uint64_t) file->entry->parent->ino, IN_MODIFY, file->entry->name);
    }
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

static int tmpfs_stat (void *data, struct stat *st) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    struct tmpfs_entry *entry = file->entry;
    
    spin_lock (&tmpfs_lock);
    
    st->st_ino = entry->ino;
    st->st_nlink = entry->parent || entry == &tmpfs_root ? (entry->directory ? 2 : 1) : 0;
    st->st_size = entry->length;
    st->st_blksize = PAGE_SIZE;
    st->st_blocks = entry->capacity / 512;
    
    st->st_atime = entry->atime;
    st->st_mtime = entry->mtime;
    st->st_ctime = entry->ctime;
    
    spin_unlock (&tmpfs_lock);
    return 0;

}

static int tmpfs_utime (void *data, int64_t atime, int64_t mtime) {

    struct fs_node *node = (struct fs_node *) data;
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    
    spin_lock (&tmpfs_lock);
    
    file->entry->atime = atime;
    file->entry->mtime = mtime;
    
    file->entry->ctime = tmpfs_time (file->entry->ctime);
    
    if (file->entry->parent) {
        inotify_notify (&tmpfs_mount, (uint64_t) file->entry->parent->ino, IN_ATTRIB | (file->entry->directory ? IN_ISDIR : 0), file->entry->name);
    }
    
    if (file->entry->directory) {
        inotify_notify (&tmpfs_mount, (uint64_t) file->entry->ino, IN_ATTRIB, 0);
    }
    
    spin_unlock (&tmpfs_lock);
    return 0;

}

static int tmpfs_readdir (void *data, uint32_t index, struct dirent *de) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct tmpfs_file *file = (struct tmpfs_file *) node->data;
    struct tmpfs_entry *entry = file->entry;
    
    uint32_t i;
    int ret = 1;
    
    spin_lock (&tmpfs_lock);
    
    if (index == 0) {
        strcpy (de->d_name, ".");
    } else if (index == 1) {
    
        strcpy (de->d_name, "..");
        
        if (entry->parent) {
            entry = entry->parent;
        }
    
    } else {
    
        for (entry = entry->children, i = 2; entry && i < index; entry = entry->next, i++) {
            ;
        }
        
        if (!entry) {
        
            ret = 0;
            goto done;
        
        }
        
        strcpy (de->d_name, entry->name);
    
    }
    
    de->d_ino = entry->ino;
    de->d_type = entry->directory ? DT_DIR : DT_REG;
    de->d_off = index + 1;
    
done:
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

static struct fs_node *tmpfs_open (void *data, const char *path, size_t depth, int flags, int *error) {

    struct tmpfs_entry *parent, *entry = &tmpfs_root;
    struct tmpfs_file *file = 0;
    
    int access = flags & VFS_O_ACCMODE;
    (void) data;
    
    if (access == VFS_O_ACCMODE) {
    
        *error = -EINVAL;
        return 0;
    
    }
    
    spin_lock (&tmpfs_lock);
    
    if (depth) {
    
        if (!(parent = tmpfs_parent (&path, depth, error))) {
            goto done;
        }
        
        entry = tmpfs_find (parent, path);
    
    } else {
        parent = 0;
    }
    
    if (entry) {
    
        if ((flags & (VFS_O_CREAT | VFS_O_EXCL)) == (VFS_O_CREAT | VFS_O_EXCL)) {
        
            *error = -EEXIST;
            goto done;
        
        }
        
        if (entry->directory && (access != VFS_O_RDONLY || (flags & VFS_O_TRUNC))) {
        
            *error = -EISDIR;
            goto done;
        
        }
    
    } else if (!(flags & VFS_O_CREAT)) {
    
        *error = -ENOENT;
        goto done;
    
    }
    
    if (!(file = kmalloc (sizeof (*file)))) {
    
        *error = -ENOMEM;
        goto done;
    
    }
    
    if (!entry && !(entry = tmpfs_create (parent, path, 0))) {
    
        kfree (file);
        file = 0;
        
        *error = -ENOSPC;
        goto done;
    
    }
    
    if ((flags & VFS_O_TRUNC) && access != VFS_O_RDONLY) {
    
        tmpfs_resize (entry, 0);
        
        if (entry->parent) {
            inotify_notify (&tmpfs_mount, (uint64_t) entry->parent->ino, IN_MODIFY, entry->name);
        }
    
    }
    
    memset (file, 0, sizeof (*file));
    
    file->entry = entry;
    file->flags = flags;
    
    file->node.data = file;
    file->node.flags = entry->directory ? INO_DIR : INO_REG;
    file->node.creation_time = (int) entry->ctime;
    
    file->node.kclose = tmpfs_close;
    file->node.kstat = tmpfs_stat;
    file->node.kutime = tmpfs_utime;
    
    if (entry->directory) {
    
        file->node.readdir = tmpfs_readdir;
        file->node.watch_fs = &tmpfs_mount;
        file->node.watch_id = (uint64_t) entry->ino;
    
    } else {
    
        file->node.kread = tmpfs_read;
        file->node.kwrite = tmpfs_write;
        file->node.kseek = tmpfs_seek;
        file->node.ktruncate = tmpfs_truncate;
    
    }
    
    entry->opens++;
    *error = 0;
    
done:
    
    spin_unlock (&tmpfs_lock);
    return file ? &file->node : 0;

}

static int tmpfs_mkdir (void *data, const char *path, size_t depth, mode_t mode) {

    struct tmpfs_entry *parent;
    int ret;
    
    (void) data;
    (void) mode;
    
    spin_lock (&tmpfs_lock);
    
    if ((parent = tmpfs_parent (&path, depth, &ret))) {
    
        if (tmpfs_find (parent, path)) {
            ret = -EEXIST;
        } else {
            ret = tmpfs_create (parent, path, 1) ? 0 : -ENOSPC;
        }
    
    }
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

static int tmpfs_remove (void *data, const char *path, size_t depth, int directory) {

    struct tmpfs_entry *parent, *entry;
    int ret;
    
    (void) data;
    
    spin_lock (&tmpfs_lock);
    
    if (!(parent = tmpfs_parent (&path, depth, &ret))) {
        goto done;
    }
    
    if (!(entry = tmpfs_find (parent, path))) {
        ret = -ENOENT;
    } else if (directory == 1 && !entry->directory) {
        ret = -ENOTDIR;
    } else if (directory != 1 && entry->directory) {
        ret = -EISDIR;
    } else if (directory == 2) {
        ret = -ENOTDIR;
    } else if (entry->children) {
        ret = -ENOTEMPTY;
    } else {
    
        tmpfs_detach (entry);
        
        inotify_delete (&tmpfs_mount, (uint64_t) parent->ino, (uint64_t) entry->ino, entry->directory, entry->name);
        tmpfs_release (entry);
        
        ret = 0;
    
    }
    
done:
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

static int tmpfs_rename (void *data, const char *old_path, size_t old_depth, const char *new_path, size_t new_depth, int directory) {

    struct tmpfs_entry *old_parent, *new_parent, *entry, *target, *p;
    
    char old_name[sizeof (entry->name)];
    uint64_t replaced_id = 0;
    
    int ret, replaced = 0;
    
    spin_lock (&tmpfs_lock);
    (void) data;
    
    if (!(old_parent = tmpfs_parent (&old_path, old_depth, &ret)) || !(new_parent = tmpfs_parent (&new_path, new_depth, &ret))) {
        goto done;
    }
    
    if (!(entry = tmpfs_find (old_parent, old_path))) {
    
        ret = -ENOENT;
        goto done;
    
    }
    
    if (directory && !entry->directory) {
    
        ret = -ENOTDIR;
        goto done;
    
    }
    
    for (p = new_parent; p; p = p->parent) {
    
        if (p == entry) {
        
            ret = -EINVAL;
            goto done;
        
        }
    
    }
    
    if ((target = tmpfs_find (new_parent, new_path))) {
    
        if (target == entry) {
        
            ret = 0;
            goto done;
        
        }
        
        if (target->directory != entry->directory) {
        
            ret = target->directory ? -EISDIR : -ENOTDIR;
            goto done;
        
        }
        
        if (target->children) {
        
            ret = -ENOTEMPTY;
            goto done;
        
        }
        
        replaced = 1;
        replaced_id = (uint64_t) target->ino;
        
        tmpfs_detach (target);
        tmpfs_release (target);
    
    }
    
    strcpy (old_name, entry->name);
    
    tmpfs_detach (entry);
    strcpy (entry->name, new_path);
    
    entry->parent = new_parent;
    entry->next = new_parent->children;
    
    entry->ctime = new_parent->mtime = new_parent->ctime = tmpfs_time (entry->ctime);
    new_parent->children = entry;
    
    inotify_rename (&tmpfs_mount, (uint64_t) old_parent->ino, old_name, (uint64_t) new_parent->ino, entry->name, (uint64_t) entry->ino, entry->directory, replaced, replaced_id);
    ret = 0;
    
done:
    
    spin_unlock (&tmpfs_lock);
    return ret;

}

void tmpfs_install (void) {

    tmpfs_root.ino = 1;
    tmpfs_root.directory = 1;
    
    tmpfs_mount.flags = INO_DIR;
    tmpfs_mount.refcount = -1;
    
    tmpfs_mount.kopen_flags = tmpfs_open;
    tmpfs_mount.kmkdir = tmpfs_mkdir;
    tmpfs_mount.kremove = tmpfs_remove;
    tmpfs_mount.krename = tmpfs_rename;
    
    if (!vfs_mount ("/tmp", &tmpfs_mount)) {
    
        dprintf ("[tmpfs] failed to mount /tmp\n");
        return;
    
    }
    
    tmpfs_root.atime = tmpfs_root.mtime = tmpfs_root.ctime = tmpfs_mount.creation_time;

}
