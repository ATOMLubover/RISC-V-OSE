#include "defs.h"

extern char _bss_start[], _bss_end[];

int main();

// stack0 的值（地址）由链接器自动确定，其定义为数组的根本原因只是为了
// 在 .bss 段中分配一份足够大的空间作为栈空间而已
__attribute__( ( aligned( 16 ) ) ) char stack0[4096];

/// @brief 清零 .bss 段
void cleanup_bss() {
    for ( char* p = _bss_start; p < _bss_end; p++ ) {
        *p = 0;
    }
}

/// @brief 在 S 模式下调用的主函数入口，负责初始化各个子系统并进入调度
void call_main() {
    // 初始化 UART
    uart_init();
    printf( "[boot] uart initialized\n" );

    // 初始化内存分配器
    kmem_init();
    printf( "[boot] kmem initialized\n" );

    // 初始化内核页表
    kvm_init();
    printf( "[boot] kvm initialized\n" );

    // 初始化 trap（中断/异常）处理
    trap_init();
    printf( "[boot] trap initialized\n" );

    // 初始化进程子系统
    process_init();
    printf( "[boot] process table initialized\n" );

    // 初始化 virtio 磁盘、块缓存、inode 与文件表
    virtio_disk_init();

    buf_init();

    printf( "[boot] virtio+buf initialized\n" );

    // 初始化文件系统（读取超级块等）
    fs_init();

    printf( "[boot] fs initialized\n" );

    // 初始化用户进程和启动调度
    user_init();

    printf( "[boot] user_init finished\n" );

    // 进入调度循环（正常不应返回）
    scheduler();

    while ( 1 );
}

/// @brief 配置 mstatus 使得 mret 跳转到 S 模式并设置返回地址为 call_main
void perm_init() {
    u64 mstatus = read_mstatus();

    mstatus = ( mstatus & ~MSTATUS_MPP_MASK ) | MSTATUS_MPP_S;

    write_mstatus( mstatus );

    // 设置 mret 返回地址为 call_main
    write_mepc( ( u64 ) call_main );
}

/// @brief 初始化中断委托与 S 模式下的中断使能
void intr_init() {
    // 将常见中断/异常委托到 S 模式处理
    write_medeleg( 0xffff );
    write_mideleg( 0xffff );

    // 使能 S 模式下的定时器中断（外部中断暂未使用）
    write_sie( read_sie() | SIE_STIE );

    // 打开 S 模式的中断开关
    write_sstatus( read_sstatus() | SSTATUS_SIE );
}

/// @brief 启用物理内存保护的 PMP 配置
void enable_physical_protection() {
    write_pmpaddr0( 0x3fffffffffffffull );
    write_pmpcfg0( 0xf );
}

/// @brief 初始化机器模式计时器并允许 S 模式访问计数器
void timer_init() {
    // 使能机器模式下的定时器中断
    write_mie( read_mie() | MIE_STIE );

    // 允许 S 模式访问机器计数器寄存器
    write_menvcfg( read_menvcfg() | ( 1L << 63 ) );

    // 允许 S 模式读取 time 寄存器
    write_mcounteren( read_mcounteren() | 1L << 1 );

    // 设置初始的下一个时钟中断（相对较远，便于启动完成）
    write_stimecmp( read_time() + 10000000 );
}

/// @brief 内核入口函数，完成各种组件初始化
void start() {
    // 清零 .bss 段
    cleanup_bss();
    printf( "[boot] bss cleaned\n" );

    // 初始化委托中断和异常
    intr_init();
    printf( "[boot] intr delegated\n" );

    // 禁止页表转换
    write_satp( 0 );
    printf( "[boot] satp cleared\n" );

    // 应用物理内存保护
    enable_physical_protection();
    printf( "[boot] PMP enabled\n" );

    // 初始化定时器
    timer_init();
    printf( "[boot] timer initialized\n" );

    perm_init();
    printf( "[boot] perm initialized mret->S\n" );

    // 这里应该会以 S 模式（MPP设定）进入 call_main 函数
    asm volatile( "mret" );
}
