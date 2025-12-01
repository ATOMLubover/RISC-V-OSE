#include "usrsyscall.h"

// 简单 init 程序：打印启动消息然后循环
int main() {
    sys_print( "[init] starting minimal init...\n" );

    int pid = sys_getpid();

    sys_print( "[init] pid = " );

    // 打印 pid
    int n = pid;

    char buf[32];
    int i = 0;

    if ( n == 0 ) {
        buf[i++] = '0';
    }

    while ( n > 0 ) {
        buf[i++] = '0' + ( n % 10 );
        n /= 10;
    }

    while ( i > 0 ) {
        char c[2] = { buf[--i],0 };
        sys_print( c );
    }

    sys_print( "\n" );
    sys_print( "[init] entering loop.\n" );

    while ( 1 );

    return 0;
}
