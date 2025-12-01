#include "defs.h"
#include "memlayout.h"
#include "proc.h"
#include "fs.h"
#include "file.h"

// 来自 vm.c
pgtbl_entry_t* walk( pgtbl_addr_t pgtbl, addr_t va, int alloc );

// 简化版 ELF64 头部/程序头定义（仅用到必要字段）
typedef struct {
    unsigned char e_ident[16];
    unsigned short e_type;
    unsigned short e_machine;
    unsigned int e_version;
    unsigned long long e_entry;
    unsigned long long e_phoff;
    unsigned long long e_shoff;
    unsigned int e_flags;
    unsigned short e_ehsize;
    unsigned short e_phentsize;
    unsigned short e_phnum;
    unsigned short e_shentsize;
    unsigned short e_shnum;
    unsigned short e_shstrndx;
} Elf64_Ehdr;

typedef struct {
    unsigned int p_type;
    unsigned int p_flags;
    unsigned long long p_offset;
    unsigned long long p_vaddr;
    unsigned long long p_paddr;
    unsigned long long p_filesz;
    unsigned long long p_memsz;
    unsigned long long p_align;
} Elf64_Phdr;

#define PT_LOAD 1
#define PF_X 0x1
#define PF_W 0x2
#define PF_R 0x4

extern struct Process* curr_proc;

#define USER_TEXT_BASE 0


/// @brief 将 ELF 文件从 inode 加载进新页表
/// @param ip 已上锁的 inode
/// @param pagetable 目标页表
/// @param entry_out 输出入口地址
/// @param memsz_out 输出总映射内存大小（向上取整页）
/// @return 0 成功，-1 失败
static int load_elf_from_inode( struct Inode* ip, pgtbl_addr_t pagetable, u64* entry_out, u64* memsz_out ) {
    Elf64_Ehdr eh;
    print_kmem( "load_elf: begin" );
    if ( read_inode( ip, 0, ( u64 ) &eh, 0, sizeof( eh ) ) != sizeof( eh ) )
        return -1;
    printf( "[kexec] ELF header read: phnum=%d phentsize=%d entry=0x%x phoff=0x%x\n",
        ( int ) eh.e_phnum, ( int ) eh.e_phentsize, ( unsigned int ) eh.e_entry, ( unsigned int ) eh.e_phoff );
    // 检查 ELF 魔数 '\x7FELF' 和 64-bit little endian（简化不做全部校验）
    if ( !( eh.e_ident[0] == 0x7F && eh.e_ident[1] == 'E' && eh.e_ident[2] == 'L' && eh.e_ident[3] == 'F' ) )
        return -1;

    u64 max_vaddr = 0;
    u64 sz = 0;
    print_kmem( "load_elf: after ELF header" );

    for ( int i = 0; i < eh.e_phnum; i++ ) {
        Elf64_Phdr ph;
        u64 off = eh.e_phoff + ( u64 ) i * eh.e_phentsize;
        if ( read_inode( ip, 0, ( u64 ) &ph, off, sizeof( ph ) ) != sizeof( ph ) )
            return -1;
        print_kmem( "load_elf: after read phdr" );
        if ( ph.p_type != PT_LOAD ) {
            printf( "[kexec] skip ph[%d] type=0x%x\n", i, ph.p_type );
            continue;
        }

        printf( "[kexec] LOAD ph[%d]: vaddr=0x%x memsz=0x%x filesz=0x%x flags=0x%x off=0x%x align=0x%x\n",
            i,
            ( unsigned int ) ph.p_vaddr,
            ( unsigned int ) ph.p_memsz,
            ( unsigned int ) ph.p_filesz,
            ( unsigned int ) ph.p_flags,
            ( unsigned int ) ph.p_offset,
            ( unsigned int ) ph.p_align );

        // xv6 风格的段检查
        if ( ph.p_memsz < ph.p_filesz )
            return -1;
        if ( ph.p_vaddr + ph.p_memsz < ph.p_vaddr )
            return -1;

        // 计算段的结束虚拟地址，并为整个段分配/映射用户空间
        u64 seg_end = ph.p_vaddr + ph.p_memsz;

        int perm = PTE_U | PTE_W; // 装载阶段始终可写
        if ( ph.p_flags & PF_R ) perm |= PTE_R;
        if ( ph.p_flags & PF_X ) perm |= PTE_X;

        u64 newsz = uvm_alloc_range( pagetable, sz, seg_end, perm );
        if ( newsz == 0 )
            return -1;
        sz = newsz;

        print_kmem( "load_elf: after uvm_alloc_range" );

        // 将文件内容加载到段的开头
        if ( load_segment( pagetable, ph.p_vaddr, ip, ph.p_offset, ph.p_filesz ) < 0 )
            return -1;
        printf( "[kexec] segment %d file copy done: %d bytes\n", i, ( int ) ph.p_filesz );
        print_kmem( "load_elf: after copy segment" );

        // 如果该段在 ELF 中不可写，则清除 PTE_W
        if ( ( ph.p_flags & PF_W ) == 0 ) {
            u64 a;
            for ( a = PAGE_ROUNDDOWN( ph.p_vaddr ); a < seg_end; a += PAGE_SIZE ) {
                pgtbl_entry_t* pte = walk( pagetable, ( addr_t ) a, 0 );
                if ( pte && ( *pte & PTE_V ) ) {
                    *pte &= ~PTE_W;
                }
            }
        }

        if ( ph.p_vaddr + ph.p_memsz > max_vaddr )
            max_vaddr = ph.p_vaddr + ph.p_memsz;
    }

    if ( entry_out ) *entry_out = eh.e_entry;
    if ( memsz_out ) *memsz_out = PAGE_ROUNDUP( max_vaddr );
    printf( "[kexec] ELF load complete: entry=0x%x memsz=0x%x (rounded)\n",
        ( unsigned int ) eh.e_entry, ( unsigned int ) ( *memsz_out ) );
    return 0;
}

/// @brief 替换当前进程的映像为指定的用户程序
/// @param path 可执行文件路径（当前未使用，保留用于未来扩展）
/// @param argv 参数列表（当前未使用，保留用于未来扩展）
/// @return 成功返回 0，失败返回 -1
int kexec( const char* path, char* const argv[] ) {
    if ( curr_proc == 0 ) {
        return -1;
    }

    if ( !( path && path[0] ) ) {
        return -1; // 现在必须提供路径，不再支持内置镜像回退
    }

    struct Process* p = curr_proc;

    print_kmem( "kexec begin" );

    // 分配新的页表（包含 trampoline 和 trapframe 映射）
    pgtbl_addr_t new_pgtbl = alloc_proc_pgtbl( p );
    if ( new_pgtbl == 0 ) {
        return -1;
    }

    printf( "[kexec] begin path='%s' pid=%d\n", path, ( int ) p->pid );
    // 查找并加载 ELF 文件
    struct Inode* ip = namei( ( char* ) path );
    if ( !ip ) {
        printf( "[kexec] namei failed for path '%s'\n", path );
        free_proc_pgtbl( new_pgtbl, 0 );
        return -1;
    }
    printf( "[kexec] inode acquired inum=%d\n", ( int ) ip->inum );

    inode_lock( ip );
    u64 entry = 0;
    u64 usersz = 0;
    if ( load_elf_from_inode( ip, new_pgtbl, &entry, &usersz ) != 0 ) {
        printf( "[kexec] load_elf_from_inode failed\n" );
        iunlock( ip );
        inode_put( ip );
        free_proc_pgtbl( new_pgtbl, 0 );
        return -1;
    }
    iunlock( ip );
    inode_put( ip );
    print_kmem( "after ELF load" );
    printf( "[kexec] ELF loaded entry=0x%x usersz=0x%x\n",
        ( unsigned int ) entry, ( unsigned int ) usersz );

    // 分配并映射用户栈
    addr_t stack_base = USER_STACK_TOP - USER_STACK_SIZE;
    print_kmem( "before stack alloc" );
    u64 stack_pages = USER_STACK_SIZE / PAGE_SIZE;
    for ( u64 i = 0; i < stack_pages; i++ ) {
        printf( "[kexec] allocating user stack page %d/%d\n", ( int ) i + 1, ( int ) stack_pages );

        addr_t sp_pa = alloc_page();

        printf( "[kexec] user stack page allocated at pa=%p\n", ( void* ) sp_pa );
        print_kmem( "after alloc one stack page" );

        if ( sp_pa == 0 ) {
            printf( "[kexec] alloc stack page failed at idx=%d\n", ( int ) i );
            // 清理文本与已分配的栈页
            if ( usersz ) {
                uvm_unmap( new_pgtbl, USER_TEXT_BASE, PAGE_ROUNDUP( usersz ) / PAGE_SIZE, 1 );
            }
            if ( i > 0 ) {
                uvm_unmap( new_pgtbl, stack_base, i, 1 );
            }
            free_proc_pgtbl( new_pgtbl, 0 );
            return -1;
        }
        mem_set( sp_pa, 0, PAGE_SIZE );
        if ( map_pages( new_pgtbl, stack_base + i * PAGE_SIZE, PAGE_SIZE, sp_pa, PTE_R | PTE_W | PTE_U ) != 0 ) {
            free_page( sp_pa );
            printf( "[kexec] map stack page failed at idx=%d\n", ( int ) i );
            if ( usersz ) {
                uvm_unmap( new_pgtbl, USER_TEXT_BASE, PAGE_ROUNDUP( usersz ) / PAGE_SIZE, 1 );
            }
            if ( i > 0 ) {
                uvm_unmap( new_pgtbl, stack_base, i, 1 );
            }
            free_proc_pgtbl( new_pgtbl, 0 );
            return -1;
        }
    }
    printf( "[kexec] user stack mapped base=%p top=%p pages=%d\n",
        ( void* ) stack_base, ( void* ) USER_STACK_TOP, ( int ) stack_pages );

    // 保存旧页表和大小
    pgtbl_addr_t old_pgtbl = p->page_table;
    u64 old_size = p->mem_size;

    // 提交到新的用户映像
    p->page_table = new_pgtbl;
    p->mem_size = usersz;
    p->trapframe->epc = entry;
    p->trapframe->sp = USER_STACK_TOP;
    printf( "[kexec] commit new image: epc=%p sp=%p usersz=0x%x pid=%d\n",
        ( void* ) p->trapframe->epc, ( void* ) p->trapframe->sp,
        ( unsigned int ) usersz, ( int ) p->pid );

    // 释放旧页表
    if ( old_pgtbl ) {
        if ( old_size > 0 ) {
            uvm_unmap( old_pgtbl, USER_TEXT_BASE, PAGE_ROUNDUP( old_size ) / PAGE_SIZE, 1 );
        }
        uvm_unmap( old_pgtbl, USER_STACK_TOP - USER_STACK_SIZE, USER_STACK_SIZE / PAGE_SIZE, 1 );
        free_proc_pgtbl( old_pgtbl, old_size );
    }
    printf( "[kexec] old image freed pid=%d\n", ( int ) p->pid );

    return 0;
}