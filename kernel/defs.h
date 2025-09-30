#ifndef _DEFS_H_
#define _DEFS_H_

typedef unsigned long long u64;

typedef void* addr;

/// @brief pgtbl_entry 表示页表项
typedef u64 pgtbl_entry;
/// @brief pgtbl_addr 表示页表的起始地址
typedef pgtbl_entry* pgtbl_addr;

#define PAGE_SIZE 4096

#define PAGE_ROUNDUP(a)  (((a)+PAGE_SIZE-1) & ~(PAGE_SIZE-1))
#define PAGE_ROUNDDOWN(a) (((a)) & ~(PAGE_SIZE-1))

#define PTE_V (1L << 0) // valid
#define PTE_R (1L << 1)
#define PTE_W (1L << 2)
#define PTE_X (1L << 3)
#define PTE_U (1L << 4) // user can access

#define PA2PTE(pa) ((((u64)pa) >> 12) << 10)
#define PTE2PA(pte) (((pte) >> 10) << 12)
#define PTE_FLAGS(pte) ((pte) & 0x3FF)
#define PXMASK          0x1FF // 9 bits
#define PXSHIFT(level)  (12+(9*(level)))
#define PX(level, va) ((((u64) (va)) >> PXSHIFT(level)) & PXMASK)

#define MAXVA (1L << (9 + 9 + 9 + 12 - 1))

#define SATP_SV39 (8L << 60)
#define MAKE_SATP(pgtbl) (SATP_SV39 | (((u64)pgtbl) >> 12))

// uart.c
void uart_init( void );
void uart_putc( char c );
void uart_puts( char* s );

// console.c
void console_putc( char c );

// printf.c
void printf( const char* fmt, ... );
void panic( char* ) __attribute__( ( noreturn ) );

// kalloc.c
addr memset( addr dst, char c, u64 size );
void kmem_init( void );
addr alloc_page();
void free_page( addr pa );

// vm.c
void kvm_init( void );
void kvm_init_hart( void );
void kvm_map( pgtbl_addr pgtbl, addr va, addr pa, u64 size, int perm );

/// @brief 写 satp 寄存器
/// @param x 
static inline void w_satp( u64 x )
{
    asm volatile( "csrw satp, %0" : : "r" ( x ) );
}

/// @brief 刷新页表
static inline void sfence_vma()
{
    // the zero, zero means flush all TLB entries.
    asm volatile( "sfence.vma zero, zero" );
}

#define assert(expr) \
    do { \
        if (!(expr)) { \
            printf("Assertion failed: %s, file %s, line %d\n", \
                   #expr, __FILE__, __LINE__); \
            while (1); \
        } \
    } while (0)

#endif // !_DEFS_H_