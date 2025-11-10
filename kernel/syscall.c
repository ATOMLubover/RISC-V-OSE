#include "syscall.h"
#include "defs.h"

extern struct Process* curr_proc;

/// @brief 获取第 n 个系统调用参数的原始值
/// @param n 参数索引
/// @return 
static u64 argraw( int n ) {
    struct Process* proc = curr_proc;

    switch ( n ) {
        case 0:
            return proc->trapframe->a0;
        case 1:
            return proc->trapframe->a1;
        case 2:
            return proc->trapframe->a2;
        case 3:
            return proc->trapframe->a3;
        case 4:
            return proc->trapframe->a4;
        case 5:
            return proc->trapframe->a5;
    }

    panic( "argraw" );

    return -1;
}

void argint( int n, int* ip ) {
    *ip = argraw( n );
}

void argaddr( int n, u64* ip ) {
    *ip = argraw( n );
}

u64 syscall_fork() {
    return (u64) kfork();
}

u64 syscall_exit() {
    int status;

    argint( 0, &status );

    kexit( status );

    return 0;
}

u64 syscall_wait() {
    u64* status;

    argaddr( 0, ( u64* ) &status );

    return kwait( status );
}

u64 syscall_getpid() {
    return ( u64 ) curr_proc->pid;
}

/// @brief 系统调用处理函数指针数组
static u64( *syscalls[] )( void ) = {
    [SYSCALL_FORK] syscall_fork,
    [SYSCALL_WAIT] syscall_wait,
    [SYSCALL_EXIT] syscall_exit,
    [SYSCALL_GETPID] syscall_getpid,
};

void syscall() {
    struct Process* proc = curr_proc;

    u64 syscall_num = proc->trapframe->a7;

    if (syscall_num <= 0 || syscall_num >= NELEM( syscalls ) || syscalls[syscall_num] == 0) {
        printf( "Unknown syscall %d from process %d\n", syscall_num, proc->pid );

        proc->trapframe->a0 = ( u64 ) -1;

        return;
    }

    proc->trapframe->a0 = syscalls[syscall_num]();
}    