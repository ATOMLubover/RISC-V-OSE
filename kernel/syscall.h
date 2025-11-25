#ifndef _SYSCALL_H_
#define _SYSCALL_H_

#include "defs.h"

#define SYSCALL_FORK 1
#define SYSCALL_WAIT 2
#define SYSCALL_EXIT 3
#define SYSCALL_GETPID 4
#define SYSCALL_PRINT 5
#define SYSCALL_OPEN 6
#define SYSCALL_READ 7
#define SYSCALL_WRITE 8
#define SYSCALL_CLOSE 9
#define SYSCALL_MKNOD 10
#define SYSCALL_MKDIR 11
#define SYSCALL_DUP 12

void syscall();

#endif // !_SYSCALL_H_