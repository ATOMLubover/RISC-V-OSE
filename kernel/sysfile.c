#include "defs.h"
#include "syscall.h"
#include "file.h"
#include "fs.h"
#include "proc.h"
#include "fcntl.h"

// 声明 syscall.c 中的参数获取函数
int argint( int n, int* ip );
int argaddr( int n, u64* ip );

extern struct Process* curr_proc;

// 内部辅助函数：在给定路径创建新 inode（若不存在）
static struct Inode* create( char* path, short type, short major, short minor ) {
    struct Inode* ip, * dp;
    char name[DIRSIZ];

    if ( ( dp = nameiparent( path, name ) ) == 0 )
        return 0;

    inode_lock( dp );

    // 若已存在同名条目
    if ( ( ip = dirlookup( dp, name, 0 ) ) != 0 ) {
        iunlock( dp );
        inode_put( dp );
        inode_lock( ip );
        if ( type == T_FILE && ( ip->type == T_FILE || ip->type == T_DIR ) )
            return ip;
        inode_put( ip );
        return 0;
    }

    // 分配新 inode
    if ( ( ip = alloc_inode( dp->device, type ) ) == 0 ) {
        iunlock( dp );
        inode_put( dp );
        return 0;
    }

    inode_lock( ip );
    ip->major = major;
    ip->minor = minor;
    ip->n_link = 1;
    inode_update( ip );

    // 若是目录，则创建 . 和 ..
    if ( type == T_DIR ) {
        dp->n_link++; // for ".."
        inode_update( dp );

        if ( dirlink( ip, ".", ip->inum ) < 0 || dirlink( ip, "..", dp->inum ) < 0 )
            panic( "create: dirlink" );
    }

    if ( dirlink( dp, name, ip->inum ) < 0 )
        panic( "create: dirlink" );

    iunlock( dp );
    inode_put( dp );

    return ip;
}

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

    int tot = 0;
    char buf[BSIZE];

    while ( tot < n ) {
        int chunk = n - tot;
        if ( chunk > ( int ) sizeof( buf ) )
            chunk = sizeof( buf );

        int r = read_file( f, ( addr_t ) buf, chunk, 0 );
        if ( r < 0 )
            return -1;
        if ( r == 0 )
            break;

        if ( copy_k2u( curr_proc->page_table, ( addr_t ) ( p + tot ), ( addr_t ) buf, r ) != 0 )
            return -1;

        tot += r;
    }

    return tot;
}

/// @brief write 系统调用：向文件写入数据
u64 sys_write( void ) {
    struct File* f;
    int n;
    u64 p;

    if ( argfd( 0, 0, &f ) < 0 || argint( 1, &n ) < 0 || argaddr( 2, &p ) < 0 )
        return -1;

    int tot = 0;
    char buf[BSIZE];

    while ( tot < n ) {
        int chunk = n - tot;
        if ( chunk > ( int ) sizeof( buf ) )
            chunk = sizeof( buf );

        if ( copy_u2k( curr_proc->page_table, ( addr_t ) buf, ( addr_t ) ( p + tot ), chunk ) != 0 )
            return -1;

        int r = write_file( f, ( addr_t ) buf, chunk, 0 );
        if ( r < 0 )
            return -1;
        if ( r == 0 )
            break;

        tot += r;
    }

    return tot;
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
    u64 n;

    argaddr( 0, &n ); // pointer to string
    // fetch string from user
    // TODO: implement fetchstr properly. For now assume copy_u2k works for string if we copy max length.
    // But copy_u2k copies fixed length. If string is shorter, it's fine as long as we check null terminator.
    if ( copy_u2k( curr_proc->page_table, ( addr_t ) path, ( addr_t ) n, 128 ) < 0 )
        return -1;
    // Ensure null termination
    path[127] = 0;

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
