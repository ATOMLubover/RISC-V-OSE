#include "user/usrsyscall.h"
#include "kernel/defs.h"

int main() {
    printf( "=== main() ===\n\n" );

    printf( "Running tests...\n\n" );

    int pid = sys_getpid();

    printf( "Current PID(parent): %d\n", pid );

    int fork_pid = sys_fork();

    printf( "Fork returned: %d\n", fork_pid );

    const int TEST_EXS = 42;

    if ( fork_pid == 0 ) {
        // 子进程
        int child_pid = sys_getpid();

        printf( "In child process. PID: %d\n", child_pid );

        sys_exit( TEST_EXS );

        // 不应该返回
        while ( 1 );
    } else {
        // 父进程
        int status;

        int waited_pid = sys_wait( &status );

        printf( "In parent process. Waited PID: %d, Exit Status: %d\n", waited_pid, status );

        if ( waited_pid != fork_pid || status != TEST_EXS ) {
            printf( "Test failed: unexpected wait results.\n" );
            return -1;
        }
    }

    printf( "All tests passed.\n\n" );

    printf( "--- main() ---\n" );

    return 0;
}
