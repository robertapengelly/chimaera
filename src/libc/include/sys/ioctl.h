/******************************************************************************
 * @file            ioctl.h
 *****************************************************************************/
#ifndef     _SYS_IOCTL_H
#define     _SYS_IOCTL_H

#define     TCGETS                      0x5401
#define     TCSETS                      0x5402
#define     TIOCSCTTY                   0x540E
#define     TIOCGWINSZ                  0x5413
#define     TIOCSWINSZ                  0x5414
#define     TIOCNOTTY                   0x5422
#define     TIOCGPTPEER                 0x5441

struct winsize {

    unsigned short ws_row;
    unsigned short ws_col;
    unsigned short ws_xpixel;
    unsigned short ws_ypixel;

};

int ioctl (int fd, unsigned long request, ...);

#endif      /* _SYS_IOCTL_H */
