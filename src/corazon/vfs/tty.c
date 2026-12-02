/******************************************************************************
 * @file            tty.c
 *****************************************************************************/
#include    <corazon/utils/misc.h>
#include    <corazon/vfs/tty.h>
#include    <corazon/vfs/vfs.h>

#include    <sys/ioctl.h>

#include    <errno.h>
#include    <limits.h>
#include    <string.h>
#include    <termios.h>

#define     PTY_CAPACITY                4096

struct pty_queue {

    size_t head, count;
    uint8_t buffer[PTY_CAPACITY];

};

struct pty_data {

    struct fs_node master, slave;
    struct pty_queue input, output;
    
    uint8_t eof[PTY_CAPACITY];
    size_t ready;
    
    struct termios termios;
    struct winsize size;
    
    int peer_opened, master_nonblock;

};

void tty_set (struct process *process, struct fs_node *node) {

    struct fs_node *previous = process->tty;
    
    if (previous != node) {
    
        vfs_retain (node);
        process->tty = node;
        
        vfs_close (previous);
    
    }

}

int tty_control (struct fs_node *node, unsigned long request) {

    struct process *process = thread_get_current ()->owner;
    
    if (request == TIOCSCTTY) {
    
        tty_set (process, node);
        return 0;
    
    }
    
    if (request == TIOCNOTTY) {
    
        if (process->tty != node) {
            return -ENOTTY;
        }
        
        tty_set (process, 0);
        return 0;
    
    }
    
    return -ENOTTY;

}

static struct fs_node *tty_open (void *data, const char *path, size_t depth, int flags, int *error) {

    struct thread *thread = thread_get_current ();
    
    (void) data;
    (void) path;
    (void) flags;
    
    if (depth) {
    
        *error = -ENOTDIR;
        return 0;
    
    }
    
    if (!thread || !thread->owner || !thread->owner->tty) {
    
        *error = -ENODEV;
        return 0;
    
    }
    
    return thread->owner->tty;

}

static void pty_close (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    struct pty_data *pty = (struct pty_data *) node->data;
    
    if (!pty->master.refcount && !pty->slave.refcount) {
        kfree (pty);
    }

}

static void pty_enqueue (struct pty_queue *queue, uint8_t ch) {

    queue->buffer[(queue->head + queue->count) % PTY_CAPACITY] = ch;
    queue->count++;

}

static int pty_copy (struct thread *thread, struct pty_queue *queue, uintptr_t address, size_t count, int write) {

    size_t offset, first;
    
    offset = write ? (queue->head + queue->count) % PTY_CAPACITY : queue->head;
    first = PTY_CAPACITY - offset;
    
    if (first > count) {
        first = count;
    }
    
    if (thread->user_mode) {
    
        if (!mmu_copy_user (thread->owner->pd, address, queue->buffer + offset, first, !write) ||
            (count > first && !mmu_copy_user (thread->owner->pd, address + first, queue->buffer, count - first, !write))) {
            return -EFAULT;
        }
    
    } else if (write) {
    
        memcpy (queue->buffer + offset, (void *) address, first);
        
        if (count > first) {
            memcpy (queue->buffer, (void *) (address + first), count - first);
        }
    
    } else {
    
        memcpy ((void *) address, queue->buffer + offset, first);
        
        if (count > first) {
            memcpy ((void *) (address + first), queue->buffer, count - first);
        }
    
    }
    
    return 0;

}

static int pty_input (struct pty_data *pty, uint8_t ch) {

    struct pty_queue *input = &pty->input, *output = &pty->output;
    
    int canonical = (pty->termios.c_lflag & ICANON) != 0;
    int echo = (pty->termios.c_lflag & ECHO) != 0;
    int eof;
    
    size_t offset;
    
    if (ch == '\r' && (pty->termios.c_iflag & ICRNL)) {
        ch = '\n';
    }
    
    if (ch == '\x03' && (pty->termios.c_lflag & ISIG)) {
    
        if (echo && PTY_CAPACITY - output->count < 3) {
            return -EAGAIN;
        }
        
        input->head = input->count = pty->ready = 0;
        
        if (echo) {
        
            pty_enqueue (output, '^');
            pty_enqueue (output, 'C');
            pty_enqueue (output, '\n');
        
        }
        
        process_interrupt_tty (&pty->slave);
        return 0;
    
    }
    
    if (canonical && (ch == '\b' || ch == 127)) {
    
        if (input->count > pty->ready) {
        
            if (echo && PTY_CAPACITY - output->count < 3) {
                return -EAGAIN;
            }
            
            input->count--;
            
            if (echo) {
            
                pty_enqueue (output, '\b');
                pty_enqueue (output, ' ');
                pty_enqueue (output, '\b');
            
            }
        
        }
        
        return 0;
    
    }
    
    eof = canonical && pty->termios.c_cc[VEOF] && ch == pty->termios.c_cc[VEOF];
    
    if (canonical && !eof && ch != '\n' && input->count >= PTY_CAPACITY - 1) {
        return pty->ready ? -EAGAIN : 0;
    }
    
    if (input->count == PTY_CAPACITY || (echo && !eof && output->count == PTY_CAPACITY)) {
        return -EAGAIN;
    }
    
    offset = (input->head + input->count) % PTY_CAPACITY;
    pty->eof[offset] = (uint8_t) eof;
    
    pty_enqueue (input, ch);
    
    if (!canonical || eof || ch == '\n') {
        pty->ready = input->count;
    }
    
    if (echo && !eof) {
        pty_enqueue (output, ch);
    }
    
    return 0;

}

static int pty_transfer (struct thread *thread, struct fs_node *node, uintptr_t address, size_t count, int write) {

    struct pty_data *pty = (struct pty_data *) node->data;
    struct pty_queue *queue;
    
    size_t available, consumed, i, offset;
    
    int master = node == &pty->master;
    int ret;
    
    if (write && (master ? !pty->slave.refcount : !pty->master.refcount)) {
        return -EIO;
    }
    
    if (write && master) {
    
        uint8_t ch;
        
        for (i = 0; i < count; i++) {
        
            if (thread->user_mode) {
            
                if (!mmu_copy_user (thread->owner->pd, address + i, &ch, 1, 0)) {
                    return i ? (int) i : -EFAULT;
                }
            
            } else {
                ch = *((uint8_t *) address + i);
            }
            
            if ((ret = pty_input (pty, ch))) {
                return i ? (int) i : ret;
            }
        
        }
        
        return (int) count;
    
    }
    
    queue = write || master ? &pty->output : &pty->input;
    
    if (write) {
        available = PTY_CAPACITY - queue->count;
    } else if (master) {
        available = queue->count;
    } else {
        available = pty->master.refcount ? pty->ready : queue->count;
    }
    
    if (!available) {
    
        if (!write && (master ? (pty->peer_opened && !pty->slave.refcount) : !pty->master.refcount)) {
            return 0;
        }
        
        return -EAGAIN;
    
    }
    
    if (count > available) {
        count = available;
    }
    
    consumed = count;
    
    if (!write && !master) {
    
        for (i = 0; i <= count && i < available; i++) {
        
            offset = (queue->head + i) % PTY_CAPACITY;
            
            if (pty->eof[offset]) {
            
                count = i;
                consumed = i + 1;
                break;
            
            }
            
            if (i < count && (pty->termios.c_lflag & ICANON) && queue->buffer[offset] == '\n') {
            
                count = consumed = i + 1;
                break;
            
            }
        
        }
    
    }
    
    if (count && (ret = pty_copy (thread, queue, address, count, write))) {
        return ret;
    }
    
    if (write) {
        queue->count += count;
    } else {
    
        queue->head = (queue->head + consumed) % PTY_CAPACITY;
        queue->count -= consumed;
        
        if (!master) {
            pty->ready = consumed < pty->ready ? pty->ready - consumed : 0;
        }
    
    }
    
    return (int) count;

}

static int pty_io (struct fs_node *node, uintptr_t address, size_t count, int write) {

    struct thread *thread = thread_get_current ();
    
    struct pty_data *pty = (struct pty_data *) node->data;
    int ret;
    
    if (count > INT_MAX) {
        return -EINVAL;
    }
    
    if (!count) {
        return 0;
    }
    
    if (!address || count > (uintptr_t) -1 - address || (thread->user_mode && !mmu_user_buffer_valid (thread->owner->pd, address, count, !write))) {
        return -EFAULT;
    }
    
    ret = pty_transfer (thread, node, address, count, write);
    
    if (ret == -EAGAIN && thread->user_mode && !(node == &pty->master && pty->master_nonblock)) {
    
        thread->tty_io.node = node;
        thread->tty_io.write = write;
        thread->tty_io.address = address;
        thread->tty_io.length = count;
        
        thread_set_state (thread, TS_TTY);
    
    }
    
    return ret;

}

static int pty_read (void *data, void *buf, size_t count) {
    return pty_io (data, (uintptr_t) buf, count, 0);
}

static int pty_write (void *data, void *buf, size_t count) {
    return pty_io (data, (uintptr_t) buf, count, 1);
}

static int pty_poll (void *data) {

    struct fs_node *node = (struct fs_node *) data;
    struct pty_data *pty = (struct pty_data *) node->data;
    
    int events = 0;
    
    if (node == &pty->master) {
    
        if (pty->output.count || (pty->peer_opened && !pty->slave.refcount)) {
            events |= VFS_POLLIN;
        }
        
        if (!pty->slave.refcount || (pty->input.count < PTY_CAPACITY && (!(pty->termios.c_lflag & ECHO) || PTY_CAPACITY - pty->output.count >= 3))) {
            events |= VFS_POLLOUT;
        }
    
    } else {
    
        if (pty->ready || !pty->master.refcount) {
            events |= VFS_POLLIN;
        }
        
        if (pty->output.count < PTY_CAPACITY || !pty->master.refcount) {
            events |= VFS_POLLOUT;
        }
    
    }
    
    return events;

}

static int pty_ioctl (void *data, unsigned long request, void *arg) {

    struct fs_node *node = (struct fs_node *) data;
    struct pty_data *pty = (struct pty_data *) node->data;
    struct thread *thread = thread_get_current ();
    
    struct termios attrs;
    struct winsize size;
    
    void *buffer;
    size_t length;
    
    int ret, get;
    
    if (request == TIOCGPTPEER && node == &pty->master) {
    
        if ((uintptr_t) arg != VFS_O_RDWR) {
            return -EINVAL;
        }
        
        if (pty->peer_opened && !pty->slave.refcount) {
            return -EIO;
        }
        
        if ((ret = process_add_file (thread->owner, &pty->slave)) < 0) {
            return ret;
        }
        
        vfs_retain (&pty->slave);
        pty->peer_opened = 1;
        
        return ret;
    
    }
    
    if (request == TIOCSCTTY || request == TIOCNOTTY) {
        return node == &pty->slave ? tty_control (node, request) : -ENOTTY;
    }
    
    switch (request) {
    
        case TCGETS:    case TCSETS:
        
            attrs = pty->termios;
            
            buffer = &attrs;
            length = sizeof (attrs);
            
            get = request == TCGETS;
            break;
        
        case TIOCGWINSZ:    case TIOCSWINSZ:
        
            size = pty->size;
            
            buffer = &size;
            length = sizeof (size);
            
            get = request == TIOCGWINSZ;
            break;
        
        default:
        
            return -ENOTTY;
    
    }
    
    if (!arg) {
        return -EFAULT;
    }
    
    if (thread->user_mode) {
    
        if (!mmu_copy_user (thread->owner->pd, (uintptr_t) arg, buffer, length, get)) {
            return -EFAULT;
        }
    
    } else if (get) {
        memcpy (arg, buffer, length);
    } else {
        memcpy (buffer, arg, length);
    }
    
    if (request == TCSETS) {
    
        if (!(attrs.c_lflag & ICANON) && (attrs.c_cc[VMIN] != 1 || attrs.c_cc[VTIME] != 0)) {
            return -EINVAL;
        }
        
        pty->termios = attrs;
        
        if (!(attrs.c_lflag & ICANON)) {
            pty->ready = pty->input.count;
        }
    
    } else if (request == TIOCSWINSZ) {
        pty->size = size;
    }
    
    return 0;

}

static void pty_initialize_node (struct fs_node *node, struct pty_data *pty) {

    node->data   = pty;
    node->flags  = INO_CHR;
    node->kclose = pty_close;
    node->kioctl = pty_ioctl;
    node->kpoll  = pty_poll;
    node->kread  = pty_read;
    node->kwrite = pty_write;

}

static struct fs_node *pty_open (void *data, const char *path, size_t depth, int flags, int *error) {

    struct pty_data *pty;
    
    (void) data;
    (void) path;
    
    if (depth) {
    
        *error = -ENOTDIR;
        return 0;
    
    }
    
    if ((flags & VFS_O_ACCMODE) != VFS_O_RDWR) {
    
        *error = -EINVAL;
        return 0;
    
    }
    
    if (!(pty = kmalloc (sizeof (*pty)))) {
    
        *error = -ENOMEM;
        return 0;
    
    }
    
    memset (pty, 0, sizeof (*pty));
    pty->master_nonblock = (flags & VFS_O_NONBLOCK) != 0;
    
    pty->termios.c_iflag = ICRNL;
    pty->termios.c_lflag = ICANON | ECHO | ISIG;
    
    pty->termios.c_cc[VEOF] = 4;
    pty->termios.c_cc[VMIN] = 1;
    
    pty_initialize_node (&pty->master, pty);
    pty_initialize_node (&pty->slave, pty);
    
    return &pty->master;

}

void tty_update (struct thread *thread) {

    int ret;
    
    if (thread->state != TS_TTY) {
        return;
    }
    
    ret = pty_transfer (thread, thread->tty_io.node, thread->tty_io.address, thread->tty_io.length, thread->tty_io.write);
    
    if (ret == -EAGAIN) {
        return;
    }
    
    thread->tty_io.node = 0;
    thread_set_state (thread, TS_RUN);
    
#if     defined (__AMD64__)
    thread->regs.rax = (uintptr_t) ret;
#else
    thread->regs.eax = (uintptr_t) ret;
#endif

}

void tty_install (void) {

    struct process *process = thread_get_current ()->owner;
    struct fs_node *node;
    
    node = process_get_file (process, 0);
    
    if (node && node != (struct fs_node *) -1) {
        tty_set (process, node);
    }
    
    if ((node = kmalloc (sizeof (*node)))) {
    
        memset (node, 0, sizeof (*node));
        
        node->flags = INO_CHR;
        node->kopen_flags = tty_open;
        
        vfs_mount ("/dev/tty", node);
    
    }
    
    if ((node = kmalloc (sizeof (*node)))) {
    
        memset (node, 0, sizeof (*node));
        
        node->flags = INO_CHR;
        node->kopen_flags = pty_open;
        
        vfs_mount ("/dev/ptmx", node);
    
    }

}
