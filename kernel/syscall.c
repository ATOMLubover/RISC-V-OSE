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
    // debug: syscall entry
    // printf( "syscall_fork: called by pid %d\n", curr_proc->pid );

    return ( u64 ) kfork();
}

u64 syscall_exit() {
    // printf( "syscall_exit: called by pid %d\n", curr_proc->pid );

    int status;

    argint( 0, &status );

    kexit( status );

    return 0;
}

u64 syscall_wait() {
    // printf( "syscall_wait: called by pid %d\n", curr_proc->pid );

    u64* status;

    argaddr( 0, ( u64* ) &status );

    return kwait( status );
}

u64 syscall_getpid() {
    // printf( "syscall_getpid: returning pid %d\n", curr_proc->pid );

    return ( u64 ) curr_proc->pid;
}

u64 syscall_print() {
    char* s;

    argaddr( 0, ( u64* ) &s );
    
    char buf[256];
    
    if ( copy_u2k( curr_proc->page_table, ( addr_t ) buf, ( addr_t ) s, sizeof( buf ) ) != 0 ) {
        return -1;
    }
    
    printf( "%s", buf );

    return 0;
}

extern u64 sys_open(void);
extern u64 sys_read(void);
extern u64 sys_write(void);
extern u64 sys_close(void);
extern u64 sys_dup(void);

/// @brief 系统调用处理函数指针数组
static u64( *syscalls[] )( void ) = {
    [SYSCALL_FORK] syscall_fork,
    [SYSCALL_WAIT] syscall_wait,
    [SYSCALL_EXIT] syscall_exit,
    [SYSCALL_GETPID] syscall_getpid,
    [SYSCALL_PRINT] syscall_print,
    [SYSCALL_OPEN] sys_open,
    [SYSCALL_READ] sys_read,
    [SYSCALL_WRITE] sys_write,
    [SYSCALL_CLOSE] sys_close,
    [SYSCALL_DUP] sys_dup,
};

void syscall() {
    struct Process* proc = curr_proc;
    u64 syscall_num = proc->trapframe->a7;

    if ( syscall_num <= 0 || syscall_num >= NELEM( syscalls ) || syscalls[syscall_num] == 0 ) {
        printf( "Unknown syscall %d from process %d\n", (int)syscall_num, proc->pid );

        proc->trapframe->a0 = ( u64 ) -1;

        return;
    }

    u64 sstatus = read_sstatus();
    write_sstatus( sstatus | SSTATUS_SUM );

    proc->trapframe->a0 = syscalls[syscall_num]();

    write_sstatus( sstatus );
}    