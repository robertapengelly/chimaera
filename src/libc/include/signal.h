/******************************************************************************
 * @file            signal.h
 *****************************************************************************/
#ifndef     _SIGNAL_H
#define     _SIGNAL_H

#include    <sys/types.h>

#define     SIGINT                      2
#define     SIGKILL                     9
#define     SIGPIPE                     13
#define     SIGTERM                     15

int kill (pid_t __pid, int __sig);

#endif      /* _SIGNAL_H */
