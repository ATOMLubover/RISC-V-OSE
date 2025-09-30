#include "defs.h"

extern char _bss_start[], _bss_end[];

void main();

// stack0 的值（地址）由链接器自动确定，其定义为数组的根本原因只是为了
// 在 .bss 段中分配一份足够大的空间作为栈空间而已
__attribute__( ( aligned( 16 ) ) ) char stack0[ 4096 ];

/// @brief 内核入口函数，完成各种组件初始化，然后调用 main
void start()
{
    // 清零 .bss 段
    for ( char* p = _bss_start; p < _bss_end; p++ )
    {
        *p = 0;
    }

    // 初始化 UART
    uart_init();

    printf( "UART initialized.\n" );

    // 初始化内存分配器
    kmem_init();

    printf( "Memory allocator initialized.\n" );

    printf( "※ This is the printf BEFORE kvm_init_hart\n" );

    // 初始化内核页表
    kvm_init();

    printf( "Kernel page table initialized.\n" );

    main();
}
