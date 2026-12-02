/******************************************************************************
 * @file            tty.h
 *****************************************************************************/
#ifndef     _TTY_H
#define     _TTY_H

#include    <corazon/tasking/process.h>

#define     TIOCSCTTY                   0x540E
#define     TIOCSWINSZ                  0x5414
#define     TIOCNOTTY                   0x5422
#define     TIOCGPTPEER                 0x5441

void tty_install (void);
void tty_set (struct process *process, struct fs_node *node);

void tty_update (struct thread *thread);
int tty_control (struct fs_node *node, unsigned long request);

void process_interrupt_tty (struct fs_node *tty);

#endif      /* _TTY_H */
