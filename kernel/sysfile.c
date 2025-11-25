#include "defs.h"
#include "syscall.h"
#include "file.h"
#include "fs.h"
#include "proc.h"
#include "fcntl.h"

extern struct Process* curr_proc;

/// @brief 获取第 n 个系统调用参数并将其解释为文件描述符，返回对应的 `struct File*`
/// @param n 参数索引
/// @param pfd 可选，返回实际的文件描述符索引
/// @param pf 可选，返回对应的 `struct File*`
static int argfd( int n, int* pfd, struct File** pf ) {
    int fd;
    struct File* f;

    argint( n, &fd );
    if ( fd < 0 || fd >= NOFILE || ( f = curr_proc->ofile[fd] ) == 0 )
        return -1;
    if ( pfd )
        *pfd = fd;
    if ( pf )
        *pf = f;
    return 0;
}

/// @brief 为给定的 `struct File*` 分配一个文件描述符，成功时接管调用者的引用
static int fdalloc( struct File* f ) {
    int fd;
    struct Process* p = curr_proc;

    for ( fd = 0; fd < NOFILE; fd++ ) {
        if ( p->ofile[fd] == 0 ) {
            p->ofile[fd] = f;
            return fd;
        }
    }
    return -1;
}

/// @brief 为路径分配一个 inode（暂不把 inode 链接到目录）
static struct Inode* create( char* path, short type, short major, short minor ) {
    struct Inode* ip, * dp;
    char name[DIRSIZ];

    if ( ( dp = namei( "/" ) ) == 0 )
        // TODO: 正确处理父目录查找
        return 0;

    // 当前简化：直接在 root 下分配 inode，但不完成目录项链接
    ip = alloc_inode( ROOTDEV, type );
    return ip;
}

/// @brief dup 系统调用：复制文件描述符
u64 sys_dup( void ) {
    struct File* f;
    int fd;

    if ( argfd( 0, 0, &f ) < 0 )
        return -1;
    if ( ( fd = fdalloc( f ) ) < 0 )
        return -1;

    duplicate_file( f );

    return fd;
}

/// @brief read 系统调用：从文件读取数据
u64 sys_read( void ) {
    struct File* f;
    int n;
    u64 p;

    if ( argfd( 0, 0, &f ) < 0 || argint( 1, &n ) < 0 || argaddr( 2, &p ) < 0 )
        return -1;

    return read_file( f, p, n, 0 );
}

/// @brief write 系统调用：向文件写入数据
u64 sys_write( void ) {
    struct File* f;
    int n;
    u64 p;

    if ( argfd( 0, 0, &f ) < 0 || argint( 1, &n ) < 0 || argaddr( 2, &p ) < 0 )
        return -1;

    return write_file( f, p, n, 0 );
}

/// @brief close 系统调用：关闭文件描述符
u64 sys_close( void ) {
    int fd;
    struct File* f;

    if ( argfd( 0, &fd, &f ) < 0 )
        return -1;
    
    curr_proc->ofile[fd] = 0;

    close_file( f );

    return 0;
}

/// @brief open 系统调用：打开或创建文件并返回文件描述符
u64 sys_open( void ) {
    char path[128]; // MAXPATH
    int fd, omode;
    struct File* f;
    struct Inode* ip;
    int n;

    argaddr( 0, ( u64* ) &n ); // pointer to string
    // fetch string from user
    if ( copy_u2k( curr_proc->page_table, ( addr_t ) path, ( addr_t ) n, 128 ) != 0 )
        return -1;

    argint( 1, &omode );

    if ( omode & O_CREATE ) {
        ip = create( path, T_FILE, 0, 0 );
        if ( ip == 0 )
            return -1;
    } else {
        if ( ( ip = namei( path ) ) == 0 )
            return -1;
        inode_lock( ip );
        if ( ip->type == T_DIR && omode != O_RDONLY ) {
            iunlock( ip );
            inode_put( ip );
            return -1;
        }
    }

    if ( ( f = alloc_file() ) == 0 || ( fd = fdalloc( f ) ) < 0 ) {
        if ( f )
            close_file( f );
        iunlock( ip );
        inode_put( ip );
        return -1;
    }

    if ( ip->type == T_DEVICE ) {
        f->type = FILE_INODE; // TODO: FILE_DEVICE
        f->ip = ip;
    } else {
        f->type = FILE_INODE;
        f->ip = ip;
        f->off = 0;
    }
    f->readable = !( omode & O_WRONLY );
    f->writable = ( omode & O_WRONLY ) || ( omode & O_RDWR );

    if ( ( omode & O_TRUNC ) && ip->type == T_FILE ) {
        // itrunc(ip);
        ip->size = 0;
        inode_update( ip );
    }

    iunlock( ip );

    return fd;
}
