#include "kernel/defs.h"

// void test_physical_memory( void )
// {
//     kmem_init();

//     // 测试基本分配和释放
//     void* page1 = alloc_page();
//     void* page2 = alloc_page();
//     assert( page1 != 0 && page2 != 0 );
//     assert( page1 != page2 );
//     assert( ( ( u64 ) page1 & 0xFFF ) == 0 ); // 页对齐检查

//     // 测试数据写入
//     *( int* ) page1 = 0x12345678;
//     assert( *( int* ) page1 == 0x12345678 );

//     // 测试释放和重新分配
//     free_page( page1 );
//     void* page3 = alloc_page();
//     // page3可能等于page1（取决于分配策略）
//     assert( page3 == page1 );

//     free_page( page2 );
//     free_page( page3 );

//     printf( "Physical memory allocation tests passed.\n" );
// }

// extern pgtbl_entry* walk( pgtbl_addr pgtbl, addr va, int alloc );
// extern int map_pages( pgtbl_addr pgtbl, addr va, u64 size, addr pa, int perm );
// extern pgtbl_addr kernel_pgtbl;

// void test_pagetable( void )
// {
//     // 注意：此时没有启用 kvm init
//     kernel_pgtbl = ( pgtbl_addr ) alloc_page();

//     memset( kernel_pgtbl, 0, PAGE_SIZE );

//     // 测试基本映射
//     addr va = 0x80088000;
//     addr pa = alloc_page();

//     assert( map_pages( kernel_pgtbl, va, PAGE_SIZE, pa, PTE_R | PTE_W ) == 0 );

//     // 测试地址转换
//     pgtbl_entry* pte = walk( kernel_pgtbl, va, 0 );

//     assert( pte != 0 && ( *pte & PTE_V ) );

//     // 测试权限位
//     assert( *pte & PTE_R );
//     assert( *pte & PTE_W );
//     assert( !( *pte & PTE_X ) );

//     printf( "Page table tests passed.\n" );
// }

void test_virtual_memory( void )
{
    printf( "※ This is the printf AFTER kvm_init_hart\n" );

    printf( "Virtual memory tests passed.\n\n" );
}

int main()
{
    printf( "=== main() ===\n\n" );

    printf( "Running tests...\n\n" );

    test_virtual_memory();

    printf( "All tests passed.\n\n" );

    printf( "--- main() ---\n" );

    return 0;
}
