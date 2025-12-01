#include "user/usrsyscall.h"
#include "reports/kernel/defs.h"

void print_int( int n ) {
    char buf[20];
    int i = 0;
    if ( n == 0 ) {
        sys_print( "0" );
        return;
    }
    if ( n < 0 ) {
        sys_print( "-" );
        n = -n;
    }
    while ( n > 0 ) {
        buf[i++] = '0' + n % 10;
        n /= 10;
    }
    while ( i > 0 ) {
        char c[2] = { buf[--i], '\0' };
        sys_print( c );
    }
}

int main() {
    sys_print( "=== main() ===\n\n" );

    sys_print( "Running tests...\n\n" );

    int pid = sys_getpid();

    sys_print( "Current PID(parent): " );
    print_int( pid );
    sys_print( "\n" );

    int fork_pid = sys_fork();

    sys_print( "Fork returned: " );
    print_int( fork_pid );
    sys_print( "\n" );

    const int TEST_EXS = 42;

    if ( fork_pid == 0 ) {
        // 子进程
        int child_pid = sys_getpid();

        sys_print( "In child process. PID: " );
        print_int( child_pid );
        sys_print( "\n" );

        sys_exit( TEST_EXS );

        // 不应该返回
        sys_print( "Child process should not reach here!\n" );

        while ( 1 );
    } else {
        // 父进程
        int status;

        sys_print( "In parent process. About to wait for child to exit...\n" );

        int waited_pid = sys_wait( &status );

        sys_print( "In parent process. Waited PID: " );
        print_int( waited_pid );
        sys_print( ", Exit Status: " );
        print_int( status );
        sys_print( "\n" );

        if ( waited_pid != fork_pid || status != TEST_EXS ) {
            sys_print( "Test failed: unexpected wait results.\n" );
            return -1;
        }
    }

    sys_print( "All tests passed.\n\n" );

    sys_print( "--- main() ---\n" );

    // 由于当前用户 main 是寄生在 init_proc 中的，所以不可以退出
    while ( 1 );

    return 0;
}
