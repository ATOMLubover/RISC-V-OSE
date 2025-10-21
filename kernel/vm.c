#include "defs.h"
#include "memlayout.h"

/// @brief etext 在 kernel.ld 中定义，表示内核代码段结束位置
extern char etext[];

/// @brief kernel_pgtbl 是内核的根页表
pgtbl_addr_t kernel_pgtbl;

int pagetbl_cnt = 0;

/// @brief 遍历页表 pg_tbl，找到虚拟地址 va 对应的页表项
/// @brief 如果中间的页表不存在且 alloc 非 0，则分配新的页表
/// @param pgtbl 出发页表
/// @param va 要查找页表项的虚拟地址
/// @param alloc 是否允许分配新的页表
/// @return 找到的页表项指针，失败则返回 0
pgtbl_entry_t* walk( pgtbl_addr_t pgtbl, addr_t va, int alloc )
{
    if ( va >= ( addr_t ) MAXVA )
    {
        // 虚拟地址超过最大值，非法
        panic( "walk" );
    }

    //printf( "walk va %x, alloc: %d\n", va, alloc );

    // 最多遍历两级页表
    for ( int level = 2; level > 0; level-- )
    {
        //printf( "walk level %d, pgtbl addr: %x\n", level, pgtbl );

        pgtbl_entry_t* p_pte = &pgtbl[ PX( level, va ) ];

        //printf( "PTE addr: %x\n", p_pte );

        if ( *p_pte & PTE_V )
        {
            // printf( "walk pte valid: %x, va: %x, level: %d, pte2pa: %x\n",
            //     *p_pte, va, level, PTE2PA( *p_pte ) );

            // PTE_V 位为 1，表示该页表项有效，继续向下查找
            pgtbl = ( pgtbl_addr_t ) PTE2PA( *p_pte );

            continue;
        }

        //printf( "PTE value invalid: %x\n", *p_pte );

        // PTE_V 位为 0，表示该页表项无效，尝试分配
        if ( ( alloc == 0 ) || ( pgtbl = ( pgtbl_addr_t ) alloc_page() ) == 0 )
        {
            printf( "walk alloc failed for alloc: %d, pgtbl: %x, level: %d\n",
                alloc, pgtbl, level );

            // 不允许分配新页表，或者分配失败，返回 0
            return 0;
        }

        // printf( "walk alloc new pgtbl at: %x, level: %d, page_cnt = %d\n",
        //     pgtbl, level, ++pagetbl_cnt );

        // 分配到的新页表的内存必须清零
        memset( pgtbl, 0, PAGE_SIZE );

        // 将新分配的页内存的物理地址写入该页表项，并设置 PTE_V 位为 1
        *p_pte = ( PA2PTE( pgtbl ) | PTE_V );
    }

    return &pgtbl[ PX( 0, va ) ];
}

/// @brief 将 va 地址开始的 size 大小的虚拟地址映射到物理地址 pa 开始 size 大小的内存上
/// @param pgtbl 要记录的基础页表（应该是根页表）
/// @param va 虚拟空间的起始地址
/// @param size 要映射的大小
/// @param pa 物理空间的起始地址
/// @param perm 页表项的权限
/// @return 错误码，0 表示成功，-1 表示失败
int map_pages( pgtbl_addr_t pgtbl, addr_t va, u64 size, addr_t pa, int perm )
{
    if ( ( ( u64 ) va % PAGE_SIZE ) != 0 )
    {
        // va 必须是页对齐的
        panic( "mappages: va not aligned" );
    }

    if ( size == 0 )
    {
        // 映射大小不能为 0
        panic( "mappages: size is 0" );
    }

    if ( ( ( u64 ) size % PAGE_SIZE ) != 0 )
    {
        // size 必须是页对齐的
        panic( "mappages: size not aligned" );
    }

    //printf( "map_pages va %x, size %d, pa %x, perm %x\n", va, size, pa, perm );

    addr_t curr_va = va;
    addr_t last_va = va + size - PAGE_SIZE;
    addr_t curr_pa = pa;

    //printf( "map_pages loop variables: curr_va %x, last_va %x, curr_pa %x\n", curr_va, last_va, curr_pa );

    pgtbl_entry_t* p_new_pte;

    // 对给定的范围中的每一页都进行映射
    // 本质上是在页表中找到一个地方，放置一个 va -> pa 的映射
    // 使用 do while，表示至少进行一次映射
    do
    {
        //printf( "map_pages loop for curr_va %x, curr_pa %x\n", curr_va, curr_pa );

        // 在指定页表上进行遍历，尝试分配一个新的 PTE
        if ( ( p_new_pte = walk( pgtbl, curr_va, 1 ) ) == 0 )
        {
            printf( "map_pages: walk failed for va %x\n", curr_va );

            return -1;
        }

        if ( *p_new_pte & PTE_V )
        {
            // 映射到了已占用的 page，panic
            panic( "mappages: remap" );
        }

        // printf( "newly mapped va %x\n", curr_va );

        // 将物理地址 pa 和权限 perm 写入该页表项，并设置 PTE_V 位为 1
        *p_new_pte = PA2PTE( curr_pa ) | perm | PTE_V;

        if ( curr_va == last_va )
        {
            break;
        }

        curr_va += PAGE_SIZE;
        curr_pa += PAGE_SIZE;

    } while ( 1 );

    return 0;
}

/// @brief 激活当前 hart 的内核页表
void kvm_init_hart( void )
{
    // 使用屏障指令确保页表修改生效，理论上在单核情况下不需要
    sfence_vma();

    write_satp( MAKE_SATP( kernel_pgtbl ) );

    sfence_vma();
}

/// @brief 将内核的虚拟地址 va 映射到物理地址 pa 上，大小为 size，权限为 perm
/// @param pgtbl 根页表
/// @param va 虚拟地址
/// @param pa 物理地址
/// @param size 映射大小
/// @param perm 权限
void kvm_map( pgtbl_addr_t pgtbl, addr_t va, addr_t pa, u64 size, int perm )
{
    if ( map_pages( pgtbl, va, size, pa, perm ) != 0 )
    {
        panic( "kvm_map" );
    }
}

pgtbl_addr_t kvm_make( void )
{
    // 为根页表分配一个物理页
    pgtbl_addr_t kpgtbl = ( pgtbl_addr_t ) alloc_page();

    memset( kpgtbl, 0, PAGE_SIZE );

    // 初始化 UART，可读写
    kvm_map(
        kpgtbl, ( addr_t ) UART0, ( addr_t ) UART0,
        PAGE_SIZE,
        PTE_R | PTE_W
    );

    //printf( "UART mapped.\n" );

    // 初始化 kernel text 段，只读、可执行
    kvm_map(
        kpgtbl, ( addr_t ) KERNBASE, ( addr_t ) KERNBASE,
        ( u64 ) etext - KERNBASE,
        PTE_R | PTE_X
    );

    //printf( "Kernel text mapped.\n" );

    // 初始化 kernel data 段，可读写
    // NOTICE: 恒等映射 PHTSTOP - etext，则物理内存不够
    // 因此，修改 kmem_init 使其匹配虚拟内存的大小
    kvm_map(
        kpgtbl, ( addr_t ) etext, ( addr_t ) etext,
        PHYSTOP - ( u64 ) etext,
        PTE_R | PTE_W
    );

    //printf( "Kernel data mapped.\n" );

    return kpgtbl;
}

void kvm_init( void )
{
    kernel_pgtbl = kvm_make();

    kvm_init_hart();
}
