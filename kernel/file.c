#include "file.h"
#include "fs.h"
#include "defs.h"

#define FILE_TABLE_SIZE 16

struct {
    struct File file[FILE_TABLE_SIZE];
} ftable;

/// @brief 初始化文件表（单线程无需锁）
void file_init( void ) {
    // 单线程：不需要锁
}

/// @brief 从内核文件表中分配一个 `struct File`
struct File* alloc_file() {
    struct File* f;

    for ( f = ftable.file; f < ftable.file + FILE_TABLE_SIZE; f++ ) {
        if ( f->ref == 0 ) {
            f->ref = 1;
            return f;
        }
    }
    return 0;
}

/// @brief 增加文件引用计数并返回该文件指针
struct File* duplicate_file( struct File* f ) {
    if ( f->ref < 1 )
        panic( "filedup" );
    f->ref++;
    return f;
}

/// @brief 关闭文件（减少引用计数，必要时释放资源）
void close_file( struct File* f ) {
    struct File ff;

    if ( f->ref < 1 )
        panic( "fileclose" );
    f->ref--;
    if ( f->ref > 0 )
        return;

    ff = *f;
    f->ref = 0;
    f->type = FILE_NONE;

    if ( ff.type == FILE_INODE ) {
        // begin_op();
        inode_put( ff.ip );
        // end_op();
    }
}

/// @brief 获取文件元信息并复制到用户空间（暂留占位）
int filestat( struct File* f, u64 addr ) {
    // struct stat st;

    if ( f->type == FILE_INODE ) {
        inode_lock( f->ip );
        // stati(f->ip, &st);
        iunlock( f->ip );
        // if(copyout(myproc()->pagetable, addr, (char *)&st, sizeof(st)) < 0)
        //   return -1;
        return 0;
    }
    return -1;
}

/// @brief 从打开的文件中读取数据
/// @param f 文件对象
/// @param addr 目的内存地址（内核虚拟地址）
/// @param len 要读取的字节数
int read_file( struct File* f, addr_t addr, u64 len, u64 offset_ignored ) {
    int r = 0;

    if ( f->readable == 0 )
        return -1;

    if ( f->type == FILE_INODE ) {
        inode_lock( f->ip );
        if ( ( r = read_inode( f->ip, 1, addr, f->off, len ) ) > 0 )
            f->off += r;
        iunlock( f->ip );
    }
    return r;
}

/// @brief 向打开的文件写入数据
/// @param f 文件对象
/// @param addr 源内存地址（内核虚拟地址）
/// @param len 要写入的字节数
int write_file( struct File* f, addr_t addr, u64 len, u64 offset_ignored ) {
    int r = 0;

    if ( f->writable == 0 )
        return -1;

    if ( f->type == FILE_INODE ) {
        // begin_op();
        inode_lock( f->ip );
        if ( ( r = write_inode( f->ip, 1, addr, f->off, len ) ) > 0 )
            f->off += r;
        iunlock( f->ip );
        // end_op();
    }
    return r;
}

