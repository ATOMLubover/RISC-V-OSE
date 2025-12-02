#include "fs.h"
#include "file.h"
#include "bio.h"
#include "defs.h"
#include "log.h"

void itrunc( struct Inode* ip );

// 理论上每个磁盘设备都有一个超级块，但本内核仅使用单一设备
struct SuperBlock sb;

/// @brief 读取超级块到内存结构
/// @param dev 设备号
/// @param sb 输出的超级块指针
void read_superblock( int dev, struct SuperBlock* sb ) {
    struct Buf* bp;

    bp = buf_read( dev, 1 );

    mem_move( sb, bp->data, sizeof( *sb ) );

    buf_release( bp );
}

/// @brief 将指定块清零并写回磁盘
static void zero_block( int dev, int bno ) {
    struct Buf* bp;
    bp = buf_read( dev, bno );
    mem_set( bp->data, 0, BSIZE );
    buf_write( bp );
    buf_release( bp );
}

/// @brief 分配一个已清零的磁盘数据块并返回块号
static u64 alloc_block( u64 dev ) {
    int b, bi, m;
    struct Buf* bp;

    bp = 0;

    for ( b = 0; b < sb.size; b += BPB ) {
        bp = buf_read( dev, BBLOCK( b, sb ) );

        for ( bi = 0; bi < BPB && b + bi < sb.size; bi++ ) {
            m = 1 << ( bi % 8 );
            if ( ( bp->data[bi / 8] & m ) == 0 ) { // Is block free?
                bp->data[bi / 8] |= m;  // Mark block in use.
                log_write( bp );
                buf_release( bp );
                zero_block( dev, b + bi );
                return b + bi;
            }
        }

        buf_release( bp );
    }

    panic( "alloc_block: out of blocks" );

    return 0;
}

/// @brief 释放磁盘上的数据块（更新位图）
static void free_block( int dev, u64 b ) {
    struct Buf* bp;
    int bi, m;

    bp = buf_read( dev, BBLOCK( b, sb ) );
    bi = b % BPB;
    m = 1 << ( bi % 8 );
    if ( ( bp->data[bi / 8] & m ) == 0 )
        panic( "freeing free block" );
    bp->data[bi / 8] &= ~m;
    log_write( bp );
    buf_release( bp );
}

// inode 缓存
struct {
    struct Inode inode[50];
} icache;

/// @brief 初始化 inode 缓存（单线程环境不需要加锁）
void inode_init() {
    // 单线程：不需要锁
}

static struct Inode* inode_get( u64 dev, u64 inum );

/// @brief 在设备上分配一个 inode，并将其类型设为 type
/// @return 返回已分配并被引用的内存 inode（未上锁）
struct Inode* alloc_inode( u16 dev, short type ) {
    int inum;
    struct Buf* bp;
    struct DiskInode* dip;

    for ( inum = 1; inum < sb.n_inode; inum++ ) {
        bp = buf_read( dev, IBLOCK( inum, sb ) );
        dip = ( struct DiskInode* ) bp->data + inum % IPB;
        if ( dip->type == 0 ) { // a free inode
            mem_set( ( void* ) dip, 0, sizeof( *dip ) );
            dip->type = type;
            log_write( bp ); // mark it allocated on the Disk
            buf_release( bp );
            return inode_get( dev, inum );
        }
        buf_release( bp );
    }
    panic( "alloc_inode: no inodes" );
    return 0;
}

/// @brief 将修改后的内存 inode 同步回磁盘
/// @note 调用者在修改磁盘相关字段后必须调用该函数（写直达策略）
void inode_update( struct Inode* ip ) {
    struct Buf* bp;
    struct DiskInode* dip;

    bp = buf_read( ip->device, IBLOCK( ip->inum, sb ) );
    dip = ( struct DiskInode* ) bp->data + ip->inum % IPB;
    dip->type = ip->type;
    dip->major = ip->major;
    dip->minor = ip->minor;
    dip->n_link = ip->n_link;
    dip->size = ip->size;
    mem_move( dip->addrs, ip->addrs, sizeof( ip->addrs ) );
    log_write( bp );
    buf_release( bp );
}

/// @brief 查找指定设备/编号的 inode 的内存副本
/// @note 不上锁也不从磁盘读取 inode 内容（仅返回缓存或空槽）
static struct Inode* inode_get( u64 dev, u64 inum ) {
    struct Inode* ip, * empty;

    empty = 0;
    for ( ip = &icache.inode[0]; ip < &icache.inode[50]; ip++ ) {
        if ( ip->ref > 0 && ip->device == dev && ip->inum == inum ) {
            ip->ref++;
            return ip;
        }
        if ( empty == 0 && ip->ref == 0 ) // Remember empty slot.
            empty = ip;
    }

    if ( empty == 0 )
        panic( "inode_get: no inodes" );

    ip = empty;
    ip->device = dev;
    ip->inum = inum;
    ip->ref = 1;
    ip->valid = 0;
    return ip;
}

/// @brief 增加 inode 的引用计数并返回该 inode
struct Inode* inode_dup( struct Inode* ip ) {
    ip->ref++;
    return ip;
}

/// @brief 锁定给定的 inode，必要时从磁盘读取实际数据并填充内存结构
void inode_lock( struct Inode* ip ) {
    struct Buf* bp;
    struct DiskInode* dip;

    if ( ip == 0 || ip->ref < 1 )
        panic( "inode_lock" );

    if ( ip->valid == 0 ) {
        bp = buf_read( ip->device, IBLOCK( ip->inum, sb ) );
        dip = ( struct DiskInode* ) bp->data + ip->inum % IPB;
        ip->type = dip->type;
        ip->major = dip->major;
        ip->minor = dip->minor;
        ip->n_link = dip->n_link;
        ip->size = dip->size;
        mem_move( ip->addrs, dip->addrs, sizeof( ip->addrs ) );
        buf_release( bp );
        ip->valid = 1;
        if ( ip->type == 0 )
            panic( "inode_lock: no type" );
    }
}

/// @brief 解锁给定的 inode（单线程实现中为空）
void iunlock( struct Inode* ip ) {
    // 单线程环境下无需实际解锁操作
}

/// @brief 释放对内存 inode 的引用；若引用为 0 且无链接则回收并释放磁盘数据
void inode_put( struct Inode* ip ) {
    if ( ip->ref == 1 && ip->valid && ip->n_link == 0 ) {
        // inode has no links and no other references: truncate and free.
        itrunc( ip );
        ip->type = 0;
        inode_update( ip );
        ip->valid = 0;
    }

    ip->ref--;
}

/// @brief 返回 inode 的第 bn 个逻辑块所对应的磁盘块号，必要时分配新块
static u64 bmap( struct Inode* ip, u64 bn ) {
    u64 addr, * a;
    struct Buf* bp;

    if ( bn < NDIRECT ) {
        if ( ( addr = ip->addrs[bn] ) == 0 )
            ip->addrs[bn] = addr = alloc_block( ip->device );
        return addr;
    }
    bn -= NDIRECT;

    if ( bn < NINDIRECT ) {
        // Load indirect block, allocating if necessary.
        if ( ( addr = ip->addrs[NDIRECT] ) == 0 )
            ip->addrs[NDIRECT] = addr = alloc_block( ip->device );
        bp = buf_read( ip->device, addr );
        a = ( u64* ) bp->data;
        if ( ( addr = a[bn] ) == 0 ) {
            a[bn] = addr = alloc_block( ip->device );
            log_write( bp );
        }
        buf_release( bp );
        return addr;
    }

    panic( "bmap: out of range" );
    return 0;
}

/// @brief 从 inode 中读取数据
/// @param ip 指向已上锁的 inode
/// @param user_dst 用户/内核目标标志（暂未区分）
/// @param dst 目标地址
/// @param off 偏移量
/// @param n 读取字节数
int read_inode( struct Inode* ip, int user_dst, u64 dst, u64 off, u64 n ) {
    // 仅对根 inode 或 size 很小的读取打印调试信息，避免噪声过多
    if ( ip && ip->inum == ROOTINO ) {
        printf( "[fs] read_inode inum=%d off=%d n=%d size=%d\n",
            ( int ) ip->inum, ( int ) off, ( int ) n, ( int ) ip->size );
    }
    u64 tot, m;
    struct Buf* bp;

    if ( off > ip->size || off + n < off )
        return 0;
    if ( off + n > ip->size )
        n = ip->size - off;

    for ( tot = 0; tot < n; tot += m, off += m, dst += m ) {
        bp = buf_read( ip->device, bmap( ip, off / BSIZE ) );
        m = BSIZE - off % BSIZE;
        if ( n - tot < m )
            m = n - tot;
        mem_move( ( void* ) dst, bp->data + ( off % BSIZE ), m );

        buf_release( bp );
    }

    return n;
}

/// @brief 向 inode 写入数据
/// @param ip 指向已上锁的 inode
/// @param user_src 用户/内核来源标志（暂未区分）
/// @param src 源地址
/// @param off 写入偏移
/// @param n 写入字节数
int write_inode( struct Inode* ip, int user_src, u64 src, u64 off, u64 n ) {
    u64 tot, m;
    struct Buf* bp;

    if ( off > ip->size || off + n < off )
        return -1;
    if ( off + n > MAXFILE * BSIZE )
        return -1;

    for ( tot = 0; tot < n; tot += m, off += m, src += m ) {
        bp = buf_read( ip->device, bmap( ip, off / BSIZE ) );
        m = BSIZE - off % BSIZE;
        if ( n - tot < m )
            m = n - tot;
        mem_move( bp->data + ( off % BSIZE ), ( void* ) src, m );
        log_write( bp );
        buf_release( bp );
    }

    if ( n > 0 ) {
        if ( off > ip->size )
            ip->size = off;
        inode_update( ip );
    }
    return n;
}

// 目录相关操作

/// @brief 比较字符串（最多 n 个字符）
static int strncmp( const char* p, const char* q, u64 n ) {
    while ( n > 0 && *p && *p == *q )
        n--, p++, q++;
    if ( n == 0 )
        return 0;
    return ( unsigned char ) *p - ( unsigned char ) *q;
}

/// @brief 复制字符串（最多 n 个字符，不足补零）
static char* strncpy( char* s, const char* t, int n ) {
    char* os;

    os = s;
    while ( n-- > 0 && ( *s++ = *t++ ) != 0 )
        ;
    while ( n-- > 0 )
        *s++ = 0;
    return os;
}

/// @brief 比较两个目录名
int namecmp( const char* s, const char* t ) {
    return strncmp( s, t, DIRSIZ );
}

/// @brief 在目录 `dp` 中查找名字为 `name` 的目录项，找到时返回对应 inode
/// @param poff 可选，返回目录项在目录文件中的偏移
struct Inode* dirlookup( struct Inode* dp, char* name, u64* poff ) {
    u64 off, inum;
    struct DirEntry de;

    if ( dp->type != T_DIR )
        panic( "dirlookup not DIR" );

    printf( "[fs] dirlookup start name='%s' dp.inum=%d size=%d\n",
        name, ( int ) dp->inum, ( int ) dp->size );

    for ( off = 0; off < dp->size; off += sizeof( de ) ) {
        if ( read_inode( dp, 0, ( u64 ) &de, off, sizeof( de ) ) != sizeof( de ) )
            panic( "dirlookup read" );
        if ( de.inum == 0 )
            continue;

        printf( "[fs] dirlookup at off=%d found inum=%d name='%s'\n",
            ( int ) off, ( int ) de.inum, de.name );

        if ( namecmp( name, de.name ) == 0 ) {
            // entry matches path element
            if ( poff )
                *poff = off;
            inum = de.inum;
            return inode_get( dp->device, inum );
        }
    }

    return 0;
}

/// @brief 将一个新的目录项（name, inum）写入目录 dp
int dirlink( struct Inode* dp, char* name, u32 inum ) {
    int off;
    struct DirEntry de;
    struct Inode* ip;

    // Check that name is not present.
    if ( ( ip = dirlookup( dp, name, 0 ) ) != 0 ) {
        inode_put( ip );
        return -1;
    }

    // Look for an empty dirent.
    for ( off = 0; off < dp->size; off += sizeof( de ) ) {
        if ( read_inode( dp, 0, ( u64 ) &de, off, sizeof( de ) ) != sizeof( de ) )
            panic( "dirlink read" );
        if ( de.inum == 0 )
            break;
    }

    strncpy( de.name, name, DIRSIZ );
    de.inum = inum;
    if ( write_inode( dp, 0, ( u64 ) &de, off, sizeof( de ) ) != sizeof( de ) )
        panic( "dirlink" );

    return 0;
}

/// @brief 截断 inode（释放其所有数据块）
void itrunc( struct Inode* ip ) {
    int i, j;
    struct Buf* bp;
    u64* a;

    for ( i = 0; i < NDIRECT; i++ ) {
        if ( ip->addrs[i] ) {
            free_block( ip->device, ip->addrs[i] );
            ip->addrs[i] = 0;
        }
    }

    if ( ip->addrs[NDIRECT] ) {
        bp = buf_read( ip->device, ip->addrs[NDIRECT] );
        a = ( u64* ) bp->data;
        for ( j = 0; j < NINDIRECT; j++ ) {
            if ( a[j] )
                free_block( ip->device, a[j] );
        }
        buf_release( bp );
        free_block( ip->device, ip->addrs[NDIRECT] );
        ip->addrs[NDIRECT] = 0;
    }

    ip->size = 0;
    inode_update( ip );
}

// 路径处理函数

/// @brief 从路径中提取下一个路径段到 name 中，并返回剩余路径的指针
/// @details 返回的路径没有前导斜杠；若没有更多元素则返回 0
static char* skipelem( char* path, char* name ) {
    char* s;
    int len;

    while ( *path == '/' )
        path++;
    if ( *path == 0 )
        return 0;
    s = path;
    while ( *path != '/' && *path != 0 )
        path++;
    len = path - s;
    if ( len >= DIRSIZ )
        mem_move( name, s, DIRSIZ );
    else {
        mem_move( name, s, len );
        name[len] = 0;
    }
    while ( *path == '/' )
        path++;
    return path;
}

/// @brief 根据路径查找并返回对应的 inode
/// @param nameiparent 若为真则返回父目录 inode，并将最后一个路径段复制到 name
static struct Inode* namex( char* path, int nameiparent, char* name ) {
    struct Inode* ip, * next;

    if ( *path == '/' )
        ip = inode_get( ROOTDEV, ROOTINO );
    else
        ip = inode_get( ROOTDEV, ROOTINO ); // Treat relative as absolute for now

    printf( "[fs] namex start path='%s' parent=%d\n", path, nameiparent );
    while ( ( path = skipelem( path, name ) ) != 0 ) {
        printf( "[fs] namex element='%s' remaining='%s' ip.inum=%d\n",
            name, path, ( int ) ip->inum );
        inode_lock( ip );
        if ( ip->type != T_DIR ) {
            iunlock( ip );
            inode_put( ip );
            return 0;
        }
        if ( nameiparent && *path == '\0' ) {
            // Stop one level early.
            iunlock( ip );
            return ip;
        }
        if ( ( next = dirlookup( ip, name, 0 ) ) == 0 ) {
            printf( "[fs] namex dirlookup miss name='%s'\n", name );
            iunlock( ip );
            inode_put( ip );
            return 0;
        }
        iunlock( ip );
        inode_put( ip );
        ip = next;
    }
    if ( nameiparent ) {
        inode_put( ip );
        return 0;
    }
    printf( "[fs] namex final inum=%d\n", ( int ) ip->inum );
    return ip;
}

/// @brief 根据路径返回 inode（等价于 namex(path, 0, name)）
struct Inode* namei( char* path ) {
    char name[DIRSIZ];
    return namex( path, 0, name );
}

/// @brief 查找父目录 inode，并将最后一个路径段复制到 name
struct Inode* nameiparent( char* path, char* name ) {
    return namex( path, 1, name );
}

/// @brief 文件系统全局初始化：读取超级块并初始化 inode 与文件表
void fs_init() {
    printf( "[boot] fs_init begin\n" );
    // 读取超级块到内存
    read_superblock( ROOTDEV, &sb );

    printf( "[boot] fs read superblock from dev=%d\n", ROOTDEV );

    // 初始化 inode 缓存（当前为空实现，保留调用点）
    inode_init();

    printf( "[boot] fs inode cache initialized\n" );

    // 初始化日志系统
    log_init( ROOTDEV );

    printf( "[boot] fs log system initialized\n" );

    // 初始化文件表
    file_init();

    printf( "[boot] fs superblock magic=0x%x size=%d ninode=%d datablocks=%d\n",
        ( unsigned ) sb.magic, ( int ) sb.size, ( int ) sb.n_inode, ( int ) sb.n_blocks );
}
