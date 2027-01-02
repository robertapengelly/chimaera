/******************************************************************************
 * @file            set-resolution.c
 *****************************************************************************/
#include    <sys/ioctl.h>

#include    <errno.h>
#include    <fcntl.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <unistd.h>

#include    <corazon/video/disp.h>
#include    <zaslon.h>

int main (int argc, char **argv) {

    display_resolution_t res = { 0 };
    int fd, ret, error;
    
    if (argc != 3) {
    
        fprintf (stderr, "set-resolution: Usage set-resolution WIDTH HEIGHT\n");
        return 1;
    
    }
    
    res.width = atoi (argv[1]);
    res.height = atoi (argv[2]);
    
    if (res.width == 0 || res.height == 0) {
    
        fprintf (stderr, "set-resolution: failed to get width and height\n");
        return 1;
    
    }
    
    if ((fd = open ("/dev/display", O_RDONLY)) < 0) {
    
        fprintf (stderr, "set-resolution: failed to open /dev/display\n");
        return 1;
    
    }
    
    ret = ioctl (fd, DISPLAY_SET_RESOLUTION, &res);
    
    error = errno;
    close (fd);
    
    if (ret < 0 && error == EBUSY) {
        ret = zaslon_set_resolution (res.width, res.height);
    }
    
    if (ret) {
        fprintf (stderr, "set-resolution: unable to change display resolution.\n");
    }
    
    return ret != 0;

}
