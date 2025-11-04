#include "proc.h"
#include "memlayout.h"

// 定义在 trampoline.S 中
extern char trampoline[];
extern char userret[];

/// @brief 由于是单线程程序，所以直接使用全局变量保存当前进程指针
struct Process* curr_proc;
/// @brief scheduler 调用时的上下文
struct Context* sched_context;

/// @brief 从 kernel trap 返回 user space 后的第一个函数，它会在第一次调度时被调用
/// @param  
void forkret( void ) {
    static int first = 1;

    if ( first ) {
        first = 0;

        // TODO：初始进程的省略
    }

    prepare_return();

    u64 satp = MAKE_SATP( curr_proc->page_table );

    // 计算出 trampoline 中 userret 部分代码的地址
    addr_t trampoline_userret = TRAMPOLINE + ( userret - trampoline );

    ( ( void ( * )( u64 ) ) trampoline_userret )( satp );
}

struct Process processes[ NPROC ];

struct Process* init_process;

/// @brief 初始化进程子系统，将所有进程结构体标记为 UNUSED 状态
void process_init() {
    struct Process* proc;

    for ( proc = &processes[ 0 ]; proc < &processes[ NPROC ]; proc++ ) {
        proc->state = UNUSED;
        proc->kstack = KSTACK( ( int ) ( proc - processes ) );
    }
}

/// @brief 在内核页表中为每个进程映射内核栈，并设置其权限为 RW
/// @param kpgtbl 
void proc_map_stack( pgtbl_addr_t kpgtbl ) {
    struct Process* proc;

    for ( proc = &processes[ 0 ]; proc < &processes[ NPROC ]; proc++ ) {
        addr_t pa = alloc_page();

        if ( pa == 0 ) {
            panic( "proc_map_statck: alloc_page failed" );
        }

        addr_t va = KSTACK( ( int ) ( proc - processes ) );

        kvm_map( kpgtbl, va, pa, PAGE_SIZE, PTE_R | PTE_W );
    }
}

int next_pid = 1;

int alloc_pid( void ) {
    return next_pid++;
}

/// @brief 分配一个新的进程页表
/// @param p 
/// @return 如果分配失败，返回 0
pgtbl_addr_t alloc_proc_pgtbl( struct Process* p ) {
    pgtbl_addr_t pgtbl = uvm_make();

    if ( pgtbl == 0 ) {
        return 0;
    }

    // 静态映射 trampoline 代码段
    if ( map_pages(
        pgtbl,
        ( addr_t ) TRAMPOLINE,
        PAGE_SIZE,
        ( addr_t ) trampoline,
        PTE_R | PTE_X ) != 0 ) {
        // trampoline 映射失败，可以直接 free 页表
        uvm_free( pgtbl, PAGE_SIZE );

        return 0;
    }

    // 映射本进程的 trapframe
    if ( map_pages(
        pgtbl,
        ( addr_t ) TRAPFRAME,
        PAGE_SIZE,
        ( addr_t ) p->trapframe,
        PTE_R | PTE_W ) != 0 ) {
        // 由于在这一步 trampoline 已经映射成功，因此需要先解除映射
        uvm_unmap( pgtbl, ( u64 ) TRAMPOLINE, 1, 0 );

        uvm_free( pgtbl, PAGE_SIZE );

        return 0;
    }

    return pgtbl;
}
/// @brief 释放一个进程页表
/// @param pgtbl
void free_proc_pgtbl( pgtbl_addr_t pgtbl ) {
    uvm_unmap( pgtbl, ( u64 ) TRAMPOLINE, 1, 0 );
    uvm_unmap( pgtbl, ( u64 ) TRAPFRAME, 1, 0 );
    uvm_free( pgtbl, PAGE_SIZE );
}

/// @brief 在分配成功后初始化一个进程结构体
/// @param p 
/// @return 如果初始化失败返回 0
int init_process( struct Process* proc ) {
    if ( !proc ) {
        return 0;
    }

    proc->state = USED;
    proc->pid = alloc_pid();

    // 为本进程 trapframe 分配实际的物理页
    if ( ( proc->trapframe = ( struct TrapFrame* ) alloc_page() ) == 0 ) {
        free_process( proc );
        return 0;
    }

    // 为本进程分配页表
    // 需要注意的是，对于任何进程来说，trapframe 的虚拟地址
    // 实际上都是相同的，只是实际的物理页不同而已
    if ( ( proc->page_table = alloc_proc_pgtbl( proc ) ) == 0 ) {
        free_process( proc );
        return 0;
    }

    // 清空 context 结构体
    memset( ( addr_t ) &proc->context, 0, sizeof( struct Context ) );

    // 设置进程的返回地址为 forkret 函数
    proc->context.ra = ( u64 ) forkret;
    // 设置进程的栈指针为进程结构体的顶部
    proc->context.sp = ( u64 ) ( proc->kstack + PAGE_SIZE );

    return proc;
}

/// @brief 分配一个新的进程结构体
/// @return 返回分配到的进程结构体指针，分配失败则返回 0
struct Process* alloc_process( void ) {
    // 从静态的 processes 数组中分配一个进程结构体
    for ( int i = 0; i < NPROC; i++ ) {
        struct Process* p = &processes[ i ];

        if ( p->state != UNUSED ) {
            continue;
        }

        if ( init_process( p ) != 0 ) {
            return 0;
        }
    }

    return 0;
}

/// @brief 释放一个进程及其相关资源
void free_process( struct Process* p ) {
    if ( !p ) {
        return;
    }

    free_proc_pgtbl( p->page_table );

    free_page( ( addr_t ) p->trapframe );

    p->trapframe = 0;
    p->exit_state = 0;
    p->is_killed = 0;
    p->parent = 0;
    p->state = UNUSED;
}

struct Process* init_proc = 0;

void user_init() {
    init_proc = alloc_process();

    init_proc->state = RUNNABLE;
}

int kfork() {
    struct Process* np = alloc_process();

    if ( np == 0 ) {
        return -1;
    }

    // 复制父进程的页表内容到子进程
    if ( uvm_copy( curr_proc->page_table, np->page_table, curr_proc->mem_size ) != 0 ) {
        free_process( np );
        return -1;
    }

    np->mem_size = curr_proc->mem_size;

    // 复制父进程的 trapframe 内容到子进程
    *( np->trapframe ) = *( curr_proc->trapframe );

    // 设置子进程的 a0 寄存器为 0，以便区分父子进程
    np->trapframe->a0 = 0;

    np->parent = curr_proc;

    np->trapframe->epc = curr_proc->trapframe->epc;

    np->state = RUNNABLE;

    return np->pid;
}

extern void swtch( struct Context* old, struct Context* new );

/// @brief 核心调度函数，负责在各个进程之间进行切换
/// @param  
void scheduler( void ) {
    curr_proc = 0;

    struct Process* p;

    for ( ;;) {
        // 启动以防止死锁
        intr_on();

        // 关闭以防止 WFI 和中断之间的竞争条件
        intr_off();

        int found = 0;

        for ( p = processes; p < &processes[ NPROC ]; p++ ) {
            if ( p->state == RUNNABLE ) {
                p->state = RUNNING;

                curr_proc = p;

                swtch( sched_context, &p->context );

                // 在这里进程已经完成运行
                curr_proc = 0;

                found = 1;
            }
        }

        if ( found == 0 ) {
            // 无可调用进程，等待中断唤醒
            asm volatile( "wfi" );
        }
    }
}

/// @brief 切换到 scheduler 进行调度
/// @param  
void sched( void ) {
    int intena;

    // if ( !holding( &p->lock ) )
    //     panic( "sched p->lock" );
    // if ( mycpu()->noff != 1 )
    //     panic( "sched locks" );
    if ( curr_proc->state == RUNNING )
        panic( "sched RUNNING" );
    if ( is_interupt_on() )
        panic( "sched interruptible" );

    // intena = mycpu()->intena;

    swtch( &curr_proc->context, sched_context );

    // mycpu()->intena = intena;
}

/// @brief 让出 CPU，进入调度状态
/// @param  
void yield( void ) {
    curr_proc->state = RUNNABLE;

    sched();
}