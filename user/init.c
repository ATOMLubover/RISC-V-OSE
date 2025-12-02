#include "usrsyscall.h"

// 简单的字符串长度函数
int strlen( const char* s ) {
    int n;
    for ( n = 0; s[n]; n++ )
        ;
    return n;
}

// 简单的字符串比较函数
int strcmp( const char* p, const char* q ) {
    while ( *p && *p == *q )
        p++, q++;
    return ( unsigned char ) *p - ( unsigned char ) *q;
}

// init 程序：测试文件系统系统调用
int main() {
    sys_print( "[init] File System Test Starting...\n" );

    // 测试 1: 创建并写入文件
    sys_print( "[test] Opening file for write (create)...\n" );
    int fd = sys_open( "/testfile.txt", O_CREATE | O_WRONLY );
    if ( fd < 0 ) {
        sys_print( "[test] ERROR: Failed to create file!\n" );
        sys_exit( -1 );
    }
    sys_print( "[test] File opened successfully, fd = " );
    char fd_str[2] = { '0' + fd, 0 };
    sys_print( fd_str );
    sys_print( "\n" );

    // 写入测试数据
    const char* test_data = "Hello, RISC-V OS File System!\n";
    int write_len = strlen( test_data );
    sys_print( "[test] Writing data to file...\n" );
    int n = sys_write( fd, test_data, write_len );
    if ( n != write_len ) {
        sys_print( "[test] ERROR: Write failed!\n" );
        sys_close( fd );
        sys_exit( -1 );
    }
    sys_print( "[test] Write successful!\n" );

    // 关闭文件
    sys_print( "[test] Closing file...\n" );
    if ( sys_close( fd ) < 0 ) {
        sys_print( "[test] ERROR: Close failed!\n" );
        sys_exit( -1 );
    }
    sys_print( "[test] File closed successfully!\n" );

    // 测试 2: 读取文件
    sys_print( "[test] Opening file for read...\n" );
    fd = sys_open( "/testfile.txt", O_RDONLY );
    if ( fd < 0 ) {
        sys_print( "[test] ERROR: Failed to open file for reading!\n" );
        sys_exit( -1 );
    }
    sys_print( "[test] File opened for reading, fd = " );
    fd_str[0] = '0' + fd;
    sys_print( fd_str );
    sys_print( "\n" );

    // 读取数据
    char read_buf[64];
    sys_print( "[test] Reading data from file...\n" );
    n = sys_read( fd, read_buf, 64 );
    if ( n < 0 ) {
        sys_print( "[test] ERROR: Read failed!\n" );
        sys_close( fd );
        sys_exit( -1 );
    }
    read_buf[n] = 0; // null terminate

    sys_print( "[test] Read " );
    // 打印读取字节数
    char num_buf[16];
    int i = 0;
    int num = n;
    if ( num == 0 ) {
        num_buf[i++] = '0';
    } else {
        int divisor = 1;
        while ( num / divisor >= 10 )
            divisor *= 10;
        while ( divisor > 0 ) {
            num_buf[i++] = '0' + ( num / divisor );
            num %= divisor;
            divisor /= 10;
        }
    }
    num_buf[i] = 0;
    sys_print( num_buf );
    sys_print( " bytes\n" );
    sys_print( "[test] Expected: " );
    sys_print( test_data );
    sys_print( "[test] Got:      " );
    sys_print( read_buf );

    // 验证数据
    if ( strcmp( read_buf, test_data ) == 0 ) {
        sys_print( "[test] SUCCESS: Data matches!\n" );
    } else {
        sys_print( "[test] ERROR: Data mismatch!\n" );
        sys_exit( -1 );
    }

    // 关闭文件
    sys_print( "[test] Closing file...\n" );
    if ( sys_close( fd ) < 0 ) {
        sys_print( "[test] ERROR: Close failed!\n" );
        sys_exit( -1 );
    }

    sys_print( "[test] All tests passed!\n" );
    sys_print( "[init] Entering infinite loop...\n" );

    while ( 1 );

    return 0;
}
