/******************************************************************************
 * @file            types.h
 *****************************************************************************/
#ifndef     _SYS_TYPES_H
#define     _SYS_TYPES_H

#if     defined (__AMD64__)
typedef     unsigned long long          ino_t;
typedef     signed long long            ssize_t;
#else
typedef     unsigned int                ino_t;
typedef     signed int                  ssize_t;
#endif

#endif      /* _SYS_TYPES_H */
