/******************************************************************************
 * @file            strerror.c
 *****************************************************************************/
#include    <errno.h>
#include    <string.h>

__attribute__ ((dllexport)) char *strerror (int errnum) {

    switch (errnum) {
    
        case 0:
        
            return "Success";
        
        case E2BIG:
        
            return "Argument list too long";
        
        case EACCES:
        
            return "Permission denied";
        
        case EAGAIN:
        
            return "Resource unavailable, try again";
        
        case EBADF:
        
            return "Bad file descriptor";
        
        case EBUSY:
        
            return "Device or resource busy";
        
        case ECHILD:
        
            return "No child processes";
        
        case EDEADLK:
        
            return "Resource deadlock would occur";
        
        case EEXIST:
        
            return "File exists";
        
        case EFAULT:
        
            return "Bad address";
        
        case EFBIG:
        
            return "File too large";
        
        case EINTR:
        
            return "Interrupted function";
        
        case EINVAL:
        
            return "Invalid argument";
        
        case EIO:
        
            return "I/O error";
        
        case EISDIR:
        
            return "Is a directory";
        
        case ELOOP:
        
            return "Too many levels of symbolic links";
        
        case EMFILE:
        
            return "Too many open files";
        
        case ENAMETOOLONG:
        
            return "Filename too long";
        
        case ENODEV:
        
            return "No such device";
        
        case ENOENT:
        
            return "No such file or directory";
        
        case ENOEXEC:
        
            return "Executable file format error";
        
        case ENOMEM:
        
            return "Not enough memory";
        
        case ENOSPC:
        
            return "No space left on device";
        
        case ENOSYS:
        
            return "Function not implemented";
        
        case ENOTDIR:
        
            return "Not a directory";
        
        case ENOTEMPTY:
        
            return "Directory not empty";
        
        case ENOTTY:
        
            return "Inappropriate I/O control operation";
        
        case EOVERFLOW:
        
            return "Value too large to be stored in data type";
        
        case EPERM:
        
            return "Operation not permitted";
        
        case EPIPE:
        
            return "Broken pipe";
        
        case ERANGE:
        
            return "Result too large";
        
        case EROFS:
        
            return "Read-only file system";
        
        case ESPIPE:
        
            return "Invalid seek";
        
        case ESRCH:
        
            return "No such process";
        
        case EXDEV:
        
            return "Cross-device link";
        
        default:
        
            return "Unknown error";
    
    }

}
