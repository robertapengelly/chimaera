/******************************************************************************
 * @file            inotify.c
 *****************************************************************************/
#include    <corazon/utils/misc.h>
#include    <corazon/vfs/inotify.h>
#include    <corazon/vfs/vfs.h>

#include    <errno.h>
#include    <limits.h>
#include    <string.h>

#define     INOTIFY_EVENTS              (IN_MODIFY | IN_ATTRIB | IN_MOVED_FROM | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_DELETE_SELF | IN_MOVE_SELF)
#define     INOTIFY_FLAGS               (IN_ONLYDIR | IN_MASK_CREATE | IN_MASK_ADD | IN_ONESHOT)
#define     INOTIFY_QUEUE_CAPACITY      (PAGE_SIZE * 4)

struct inotify_watch {

    const void *fs;
    
    uint64_t id;
    int wd;
    
    uint32_t mask;
    struct inotify_watch *next;

};

struct inotify_instance {

    struct fs_node node;
    struct inotify_instance *next;
    struct inotify_watch *watches;
    
    uint32_t next_wd;
    
    size_t head, count;
    int overflow;
    
    uint8_t buffer[INOTIFY_QUEUE_CAPACITY];

};

static struct inotify_instance *instances = 0;
static spin_lock_t inotify_lock = { 0 };
static uint32_t next_cookie = 0;

static uintptr_t inotify_lock_irq (void) {

    uintptr_t flags;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("pushfq");
#else
    __asm__ __volatile__ ("pushfd");
#endif
    
    __asm__ __volatile__ ("pop %0" : "=r" (flags) : : "memory");
    __asm__ __volatile__ ("cli");
    
    spin_lock (&inotify_lock);
    return flags;

}

static void inotify_unlock_irq (uintptr_t flags) {

    spin_unlock (&inotify_lock);
    __asm__ __volatile__ ("push %0" : : "r" (flags) : "memory");
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("popfq");
#else
    __asm__ __volatile__ ("popfd");
#endif

}

static void inotify_queue (struct inotify_instance *instance, int wd, uint32_t mask, uint32_t cookie, const char *name) {

    struct inotify_event event;
    
    size_t length = name ? strlen (name) + 1 : 0;
    size_t padded = (length + sizeof (event) - 1) & ~(sizeof (event) - 1);
    size_t size = sizeof (event) + padded;
    
    uint8_t *dest;
    
    if (instance->count > INOTIFY_QUEUE_CAPACITY - sizeof (event) || size > INOTIFY_QUEUE_CAPACITY - sizeof (event) - instance->count) {
    
        if (instance->overflow) {
            return;
        }
        
        instance->overflow = 1;
        wd = -1;
        
        mask = IN_Q_OVERFLOW;
        cookie = 0;
        
        length = padded = 0;
        size = sizeof (event);
    
    }
    
    if (instance->head + instance->count + size > INOTIFY_QUEUE_CAPACITY) {
    
        memmove (instance->buffer, instance->buffer + instance->head, instance->count);
        instance->head = 0;
    
    }
    
    event.wd = wd;
    event.mask = mask;
    event.cookie = cookie;
    event.len = (uint32_t) padded;
    
    dest = instance->buffer + instance->head + instance->count;
    memcpy (dest, &event, sizeof (event));
    
    if (length) {
    
        memcpy (dest + sizeof (event), name, length);
        memset (dest + sizeof (event) + length, 0, padded - length);
    
    }
    
    instance->count += size;

}

static void inotify_remove_watch (struct inotify_instance *instance, struct inotify_watch **link) {

    struct inotify_watch *watch = *link;
    
    inotify_queue (instance, watch->wd, IN_IGNORED, 0, 0);
    *link = watch->next;
    
    kfree (watch);

}

static void inotify_emit (const void *fs, uint64_t id, uint32_t mask, uint32_t cookie, const char *name) {

    struct inotify_instance *instance;
    struct inotify_watch **link, *watch;
    
    for (instance = instances; instance; instance = instance->next) {
    
        for (link = &instance->watches; (watch = *link); ) {
        
            if (watch->fs == fs && watch->id == id && (watch->mask & mask & INOTIFY_EVENTS)) {
            
                inotify_queue (instance, watch->wd, mask, cookie, name);
                
                if (watch->mask & IN_ONESHOT) {
                
                    inotify_remove_watch (instance, link);
                    continue;
                
                }
            
            }
            
            link = &watch->next;
        
        }
    
    }

}

static void inotify_invalidate (const void *fs, uint64_t id, uint32_t mask) {

    struct inotify_instance *instance;
    struct inotify_watch **link, *watch;
    
    for (instance = instances; instance; instance = instance->next) {
    
        for (link = &instance->watches; (watch = *link); ) {
        
            if (watch->fs == fs && (mask == IN_UNMOUNT || watch->id == id)) {
            
                if (mask == IN_UNMOUNT || (watch->mask & mask)) {
                    inotify_queue (instance, watch->wd, mask, 0, 0);
                }
                
                inotify_remove_watch (instance, link);
                continue;
            
            }
            
            link = &watch->next;
        
        }
    
    }

}

void inotify_notify (const void *fs, uint64_t id, uint32_t mask, const char *name) {

    uintptr_t flags = inotify_lock_irq ();
    
    inotify_emit (fs, id, mask, 0, name);
    inotify_unlock_irq (flags);

}

void inotify_delete (const void *fs, uint64_t parent, uint64_t id, int directory, const char *name) {

    uintptr_t flags = inotify_lock_irq ();
    inotify_emit (fs, parent, IN_DELETE | (directory ? IN_ISDIR : 0), 0, name);
    
    if (directory) {
        inotify_invalidate (fs, id, IN_DELETE_SELF);
    }
    
    inotify_unlock_irq (flags);

}

void inotify_rename (const void *fs, uint64_t old_parent, const char *old_name, uint64_t new_parent, const char *new_name, uint64_t id, int directory, int replaced, uint64_t replaced_id) {

    uintptr_t flags = inotify_lock_irq ();
    uint32_t type = directory ? IN_ISDIR : 0;
    
    if (++next_cookie == 0) {
        next_cookie++;
    }
    
    if (replaced && directory) {
        inotify_invalidate (fs, replaced_id, IN_DELETE_SELF);
    }
    
    inotify_emit (fs, old_parent, IN_MOVED_FROM | type, next_cookie, old_name);
    inotify_emit (fs, new_parent, IN_MOVED_TO | type, next_cookie, new_name);
    
    if (directory) {
        inotify_emit (fs, id, IN_MOVE_SELF, 0, 0);
    }
    
    inotify_unlock_irq (flags);

}

void inotify_unmount (const void *fs) {

    uintptr_t flags = inotify_lock_irq ();
    
    inotify_invalidate (fs, 0, IN_UNMOUNT);
    inotify_unlock_irq (flags);

}

static void inotify_close (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    
    struct inotify_instance *instance = node->data, **link;
    struct inotify_watch *watch;
    
    uintptr_t flags = inotify_lock_irq ();
    
    for (link = &instances; *link; link = &((*link)->next)) {
    
        if (*link == instance) {
        
            *link = instance->next;
            break;
        
        }
    
    }
    
    while ((watch = instance->watches)) {
    
        instance->watches = watch->next;
        kfree (watch);
    
    }
    
    kfree (instance);
    inotify_unlock_irq (flags);

}

static int inotify_poll (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    struct inotify_instance *instance = node->data;
    
    uintptr_t flags = inotify_lock_irq ();
    int ret = instance->count ? VFS_POLLIN : 0;
    
    inotify_unlock_irq (flags);
    return ret;

}

static int inotify_transfer (struct thread *thread, struct fs_node *node, uintptr_t address, size_t count) {

    struct inotify_instance *instance = node->data;
    struct inotify_event event;
    
    size_t size, written = 0;
    int ret = -EAGAIN;
    
    while (instance->count) {
    
        memcpy (&event, instance->buffer + instance->head, sizeof (event));
        size = sizeof (event) + event.len;
        
        if (size > count - written) {
        
            ret = -EINVAL;
            break;
        
        }
        
        if (!mmu_copy_user (thread->owner->pd, address + written, instance->buffer + instance->head, size, 1)) {
        
            ret = -EFAULT;
            break;
        
        }
        
        if (event.mask == IN_Q_OVERFLOW) {
            instance->overflow = 0;
        }
        
        instance->head += size;
        instance->count -= size;
        written += size;
        
        if (!instance->count) {
            instance->head = 0;
        }
    
    }
    
    return written ? (int) written : ret;

}

static int inotify_read (void *data, void *buf, size_t count) {

    struct thread *thread = thread_get_current ();
    
    uintptr_t address = (uintptr_t) buf, flags;
    int ret;
    
    if (count < sizeof (struct inotify_event) || count > INT_MAX) {
        return -EINVAL;
    }
    
    if (!mmu_user_buffer_valid (thread->owner->pd, address, count, 1)) {
        return -EFAULT;
    }
    
    flags = inotify_lock_irq ();
    ret = inotify_transfer (thread, data, address, count);
    
    if (ret == -EAGAIN) {
    
        thread->inotify.node = data;
        thread->inotify.address = address;
        thread->inotify.length = count;
        
        thread_set_state (thread, TS_INOTIFY);
    
    }
    
    inotify_unlock_irq (flags);
    return ret;

}

void kinotify_update (struct thread *thread) {

    uintptr_t flags;
    size_t i;
    
    int ret = -EBADF;
    
    if (thread->state != TS_INOTIFY) {
        return;
    }
    
    flags = inotify_lock_irq ();
    
    for (i = 0; i < sizeof (thread->owner->fd) / sizeof (thread->owner->fd[0]); i++) {
    
        if (thread->owner->fd[i] == thread->inotify.node) {
        
            ret = inotify_transfer (thread, thread->inotify.node, thread->inotify.address, thread->inotify.length);
            break;
        
        }
    
    }
    
    if (ret != -EAGAIN) {
    
        thread->inotify.node = 0;
        thread_set_state (thread, TS_RUN);
        
#if     defined (__AMD64__)
        thread->regs.rax = (uintptr_t) ret;
#else
        thread->regs.eax = (uintptr_t) ret;
#endif
    
    }
    
    inotify_unlock_irq (flags);

}

static struct fs_node *inotify_get_node (int fd, int *error) {

    struct fs_node *node = process_get_file (thread_get_current ()->owner, fd);
    
    if (!node || node == (struct fs_node *) -1) {
    
        *error = -EBADF;
        return 0;
    
    }
    
    if (node->kclose != inotify_close) {
    
        *error = -EINVAL;
        return 0;
    
    }
    
    return node;

}

int kinotify_init (void) {

    struct inotify_instance *instance;
    
    uintptr_t flags;
    int fd;
    
    if (!(instance = kmalloc (sizeof (*instance)))) {
        return -ENOMEM;
    }
    
    memset (instance, 0, sizeof (*instance));
    
    instance->next_wd = 1;
    instance->node.refcount = 1;
    instance->node.flags = INO_FIFO;
    instance->node.data = instance;
    instance->node.kclose = inotify_close;
    instance->node.kread = inotify_read;
    instance->node.kpoll = inotify_poll;
    
    if ((fd = process_add_file (thread_get_current ()->owner, &instance->node)) < 0) {
    
        kfree (instance);
        return fd;
    
    }
    
    flags = inotify_lock_irq ();
    
    instance->next = instances;
    instances = instance;
    
    inotify_unlock_irq (flags);
    return fd;

}

int inotify_add_directory (struct fs_node *node, struct fs_node *directory, uint32_t mask) {

    struct inotify_instance *instance = node->data;
    
    struct inotify_watch *watch;
    uintptr_t flags;
    
    int ret;
    
    if (directory->flags != INO_DIR) {
        return mask & IN_ONLYDIR ? -ENOTDIR : -EINVAL;
    }
    
    if (!directory->watch_fs) {
        return -ENOSYS;
    }
    
    flags = inotify_lock_irq ();
    
    for (watch = instance->watches; watch; watch = watch->next) {
    
        if (watch->fs == directory->watch_fs && watch->id == directory->watch_id) {
        
            if (mask & IN_MASK_CREATE) {
            
                ret = -EEXIST;
                goto done;
            
            }
            
            if (mask & IN_MASK_ADD) {
                watch->mask |= mask & (INOTIFY_EVENTS | IN_ONESHOT);
            } else {
                watch->mask = mask & (INOTIFY_EVENTS | IN_ONESHOT);
            }
            
            ret = watch->wd;
            goto done;
        
        }
    
    }
    
    if (instance->next_wd > INT_MAX) {
        ret = -ENOSPC;
    } else if (!(watch = kmalloc (sizeof (*watch)))) {
        ret = -ENOMEM;
    } else {
    
        watch->fs = directory->watch_fs;
        watch->id = directory->watch_id;
        watch->wd = (int) instance->next_wd++;
        watch->mask = mask & (INOTIFY_EVENTS | IN_ONESHOT);
        
        watch->next = instance->watches;
        instance->watches = watch;
        ret = watch->wd;
    
    }
    
done:
    
    inotify_unlock_irq (flags);
    return ret;

}

int kinotify_add_watch (int fd, uintptr_t address, uint32_t mask) {

    struct process *process = thread_get_current ()->owner;
    
    struct fs_node *node;
    char path[PROCESS_CWD_MAX];
    
    size_t i;
    int ret;
    
    if (!(node = inotify_get_node (fd, &ret))) {
        return ret;
    }
    
    if (!(mask & INOTIFY_EVENTS) || (mask & ~(INOTIFY_EVENTS | INOTIFY_FLAGS)) || ((mask & IN_MASK_CREATE) && (mask & IN_MASK_ADD))) {
        return -EINVAL;
    }
    
    if (!address) {
        return -EFAULT;
    }
    
    for (i = 0; i < sizeof (path); i++) {
    
        if (address > (uintptr_t) -1 - i || !mmu_copy_user (process->pd, address + i, path + i, 1, 0)) {
            return -EFAULT;
        }
        
        if (!path[i]) {
            break;
        }
    
    }
    
    if (i == sizeof (path)) {
        return -ENAMETOOLONG;
    }
    
    if (!i) {
        return -ENOENT;
    }
    
    return vfs_watch_directory (node, path, mask);

}

int kinotify_rm_watch (int fd, int wd) {

    struct fs_node *node;
    
    struct inotify_instance *instance;
    struct inotify_watch **link;
    
    uintptr_t flags;
    int ret;
    
    if (!(node = inotify_get_node (fd, &ret))) {
        return ret;
    }
    
    instance = node->data;
    
    flags = inotify_lock_irq ();
    ret = -EINVAL;
    
    for (link = &instance->watches; *link; link = &((*link)->next)) {
    
        if ((*link)->wd == wd) {
        
            inotify_remove_watch (instance, link);
            
            ret = 0;
            break;
        
        }
    
    }
    
    inotify_unlock_irq (flags);
    return ret;

}
