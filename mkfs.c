#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <assert.h>

// 宿主机工具：类型定义（不依赖内核头文件）
typedef unsigned long long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

// 文件系统常量定义（从 kernel/fs.h 复制）
#define ROOTINO 1
#define BSIZE 4096
#define FSSIZE 1000
#define FSMAGIC 0x10203040

#define NDIRECT 12
#define NINDIRECT (BSIZE / sizeof(u64))
#define MAXFILE (NDIRECT + NINDIRECT)

// 超级块结构
struct SuperBlock {
    u64 magic;
    u64 size;
    u64 n_blocks;
    u64 n_inode;
    u64 n_log;
    u64 log_start;
    u64 inode_start;
    u64 bitmap_start;
};

// 磁盘 inode 结构（128 字节对齐）
struct DiskInode {
    u16 type;
    u16 major;
    u16 minor;
    u16 n_link;
    u64 size;
    u64 addrs[NDIRECT + 1];
    u64 pad;  // 填充到 128 字节
};

// 目录项结构
#define DIRSIZ 14
struct DirEntry {
    u16 inum;
    char name[DIRSIZ];
};

// 辅助宏
#define IPB (BSIZE / sizeof(struct DiskInode))
#define IBLOCK(i, sb) ((i) / IPB + sb.inode_start)

// 文件类型
#define T_DIR 1
#define T_FILE 2
#define T_DEVICE 3

#define NINODES 200

// 磁盘布局：
// [ 引导块 | 超级块 | 日志区 | inode 块 | 空闲位图 | 数据块 ]

int nbitmap = FSSIZE / ( BSIZE * 8 ) + 1;
int ninodeblocks = NINODES / IPB + 1;
int nlog = 30;
int nmeta;    // 元数据块数量（boot, super, log, inode, bitmap）
int nblocks;  // 数据块数量

int fsfd;
struct SuperBlock sb;
char zeroes[BSIZE];
u32 freeinode = 1;
u32 freeblock;
// 简单内存位图缓存（适用于小镜像）
unsigned char* bitmap;

void wsect( u32, void* );
void winode( u32, struct DiskInode* );
u32 alloc_inode( u16 type );
u32 alloc_block();
void write_bitmap();
void add_dirent( u32 dir_inum, u32 inum, const char* name );
void write_file( u32 inum, int hostfd, u64 size );

// Convert to intel byte order
u16 xshort( u16 x ) {
    u16 y;
    u8* a = ( u8* ) &y;
    a[0] = x;
    a[1] = x >> 8;
    return y;
}

u32 xint( u32 x ) {
    u32 y;
    u8* a = ( u8* ) &y;
    a[0] = x;
    a[1] = x >> 8;
    a[2] = x >> 16;
    a[3] = x >> 24;
    return y;
}

u64 xlong( u64 x ) {
    u64 y;
    u8* a = ( u8* ) &y;
    a[0] = x;
    a[1] = x >> 8;
    a[2] = x >> 16;
    a[3] = x >> 24;
    a[4] = x >> 32;
    a[5] = x >> 40;
    a[6] = x >> 48;
    a[7] = x >> 56;
    return y;
}

// 前向声明
static void balloc_mark( u32 bno );

/// @brief mkfs 主程序：创建一个简单的文件系统镜像 fs.img
int main( int argc, char* argv[] ) {
    int i;
    u32 rootino;
    char buf[BSIZE];
    struct DiskInode din;

    if ( argc < 2 ) {
        fprintf( stderr, "Usage: mkfs fs.img files...\n" );
        exit( 1 );
    }

    assert( ( BSIZE % sizeof( struct DiskInode ) ) == 0 );
    assert( ( BSIZE % sizeof( struct DirEntry ) ) == 0 );

    fsfd = open( argv[1], O_RDWR | O_CREAT | O_TRUNC, 0666 );
    if ( fsfd < 0 ) {
        perror( argv[1] );
        exit( 1 );
    }

    // 约定：1 个文件系统块等于 1 个磁盘扇区
    nmeta = 2 + nlog + ninodeblocks + nbitmap;
    nblocks = FSSIZE - nmeta;

    sb.magic = xlong( FSMAGIC );
    sb.size = xlong( FSSIZE );
    sb.n_blocks = xlong( nblocks );
    sb.n_inode = xlong( NINODES );
    sb.n_log = xlong( nlog );
    sb.log_start = xlong( 2 );
    sb.inode_start = xlong( 2 + nlog );
    sb.bitmap_start = xlong( 2 + nlog + ninodeblocks );

    printf( "nmeta %d (boot, super, log blocks %u inode blocks %u, bitmap blocks %u) blocks %d total %d\n",
        nmeta, nlog, ninodeblocks, nbitmap, nblocks, FSSIZE );

    freeblock = nmeta;     // 第一个可以分配的数据块号

    // 分配位图缓存
    bitmap = ( unsigned char* ) calloc( nbitmap * BSIZE, 1 );
    if ( !bitmap ) { perror( "calloc bitmap" ); exit( 1 ); }

    // 标记所有元数据块为已使用（boot, super, log, inodes, bitmap）
    for ( i = 0; i < nmeta; i++ ) {
        balloc_mark( i );
    }

    for ( i = 0; i < FSSIZE; i++ )
        wsect( i, zeroes );

    memset( buf, 0, sizeof( buf ) );
    memmove( buf, &sb, sizeof( sb ) );
    wsect( 1, buf );

    rootino = alloc_inode( T_DIR );
    assert( rootino == ROOTINO );

    // 创建根目录，分配一个数据块并写入 . 和 ..
    memset( &din, 0, sizeof( din ) );
    din.type = xshort( T_DIR );
    din.n_link = xshort( 2 );
    din.size = xlong( 0 );
    u32 rootblk = alloc_block();
    din.addrs[0] = xlong( rootblk );
    winode( ROOTINO, &din );

    // 写 . 和 .. 两个目录项
    struct DirEntry de;
    char dbuf[BSIZE];
    memset( dbuf, 0, sizeof( dbuf ) );
    de.inum = xshort( ROOTINO ); strncpy( de.name, ".", DIRSIZ );
    memmove( dbuf + 0 * sizeof( de ), &de, sizeof( de ) );
    de.inum = xshort( ROOTINO ); strncpy( de.name, "..", DIRSIZ );
    memmove( dbuf + 1 * sizeof( de ), &de, sizeof( de ) );
    wsect( rootblk, dbuf );
    din.size = xlong( 2 * sizeof( de ) );
    winode( ROOTINO, &din );

    // 如果提供了额外文件参数，将它们打包到根目录
    for ( int ai = 2; ai < argc; ai++ ) {
        const char* hostpath = argv[ai];
        int hfd = open( hostpath, O_RDONLY );
        if ( hfd < 0 ) { perror( hostpath ); exit( 1 ); }
        // 获取文件大小
        off_t sz = lseek( hfd, 0, SEEK_END );
        lseek( hfd, 0, SEEK_SET );
        if ( sz < 0 ) { perror( "lseek" ); exit( 1 ); }

        u32 inum = alloc_inode( T_FILE );
        write_file( inum, hfd, ( u64 ) sz );

        // 取基名作为目标文件名，截断到 DIRSIZ
        const char* base = strrchr( hostpath, '/' );
        base = base ? base + 1 : hostpath;
        add_dirent( ROOTINO, inum, base );
        close( hfd );
    }

    // 写出位图到磁盘
    write_bitmap();

    exit( 0 );
}

/// @brief 将一块数据写入磁盘镜像的指定扇区
void wsect( u32 sec, void* buf ) {
    if ( lseek( fsfd, sec * BSIZE, 0 ) != sec * BSIZE ) {
        perror( "lseek" );
        exit( 1 );
    }
    if ( write( fsfd, buf, BSIZE ) != BSIZE ) {
        perror( "write" );
        exit( 1 );
    }
}

/// @brief 将一个磁盘 inode 写入到磁盘上的对应 inode 块
void winode( u32 inum, struct DiskInode* ip ) {
    char buf[BSIZE];
    u32 bn;
    struct DiskInode* dip;

    bn = IBLOCK( inum, sb );
    if ( lseek( fsfd, bn * BSIZE, 0 ) != bn * BSIZE ) {
        perror( "lseek" );
        exit( 1 );
    }
    if ( read( fsfd, buf, BSIZE ) != BSIZE ) {
        perror( "read" );
        exit( 1 );
    }
    dip = ( ( struct DiskInode* ) buf ) + ( inum % IPB );
    *dip = *ip;
    if ( lseek( fsfd, bn * BSIZE, 0 ) != bn * BSIZE ) {
        perror( "lseek" );
        exit( 1 );
    }
    if ( write( fsfd, buf, BSIZE ) != BSIZE ) {
        perror( "write" );
        exit( 1 );
    }
}

/// @brief 为新文件分配一个 inode，并在磁盘上写入初始 inode 内容
u32 alloc_inode( u16 type ) {
    u32 inum = freeinode++;
    struct DiskInode din;

    memset( &din, 0, sizeof( din ) );
    din.type = xshort( type );
    din.n_link = xshort( 1 );
    din.size = xlong( 0 );
    winode( inum, &din );
    return inum;
}

/// @brief 设置位图中某个块为已分配
static void balloc_mark( u32 bno ) {
    u32 bi = bno;
    u32 byte = bi / 8;
    u32 bit = bi % 8;
    bitmap[byte] |= ( 1 << bit );
}

/// @brief 分配一个数据块：设置位图并返回块号
u32 alloc_block() {
    if ( freeblock >= FSSIZE ) { fprintf( stderr, "out of blocks\n" ); exit( 1 ); }
    u32 b = freeblock++;
    balloc_mark( b );
    char z[BSIZE]; memset( z, 0, sizeof( z ) );
    wsect( b, z );
    return b;
}

/// @brief 将内存中的位图写到磁盘
void write_bitmap() {
    for ( int i = 0; i < nbitmap; i++ ) {
        wsect( ( u32 ) ( ( u64 ) sb.bitmap_start + i ), bitmap + i * BSIZE );
    }
}

/// @brief 追加目录项到指定目录（仅支持根目录简单场景）
void add_dirent( u32 dir_inum, u32 inum, const char* name ) {
    char dbuf[BSIZE];
    struct DiskInode din;
    // 读目录 inode
    char ibuf[BSIZE];
    u32 bn = IBLOCK( dir_inum, sb );
    if ( lseek( fsfd, bn * BSIZE, 0 ) != bn * BSIZE || read( fsfd, ibuf, BSIZE ) != BSIZE ) { perror( "dir winode read" ); exit( 1 ); }
    struct DiskInode* dip = ( ( struct DiskInode* ) ibuf ) + ( dir_inum % IPB );
    din = *dip;

    u32 dblk = din.addrs[0];
    if ( lseek( fsfd, dblk * BSIZE, 0 ) != dblk * BSIZE || read( fsfd, dbuf, BSIZE ) != BSIZE ) { perror( "dir data read" ); exit( 1 ); }

    struct DirEntry de;
    de.inum = xshort( inum );
    char nm[DIRSIZ]; memset( nm, 0, sizeof( nm ) );
    strncpy( nm, name, DIRSIZ );
    memmove( de.name, nm, DIRSIZ );

    // 追加到当前 size 偏移
    u64 off = din.size;
    if ( off + sizeof( de ) > BSIZE ) { fprintf( stderr, "dir overflow\n" ); exit( 1 ); }
    memmove( dbuf + off, &de, sizeof( de ) );
    wsect( dblk, dbuf );

    din.size = xlong( ( u64 ) ( off + sizeof( de ) ) );
    winode( dir_inum, &din );
}

/// @brief 将宿主文件内容写入到指定 inum 的数据块中（仅直接块，足够小）
void write_file( u32 inum, int hostfd, u64 size ) {
    struct DiskInode din;
    // 读取 inode 块
    char ibuf[BSIZE];
    u32 bn = IBLOCK( inum, sb );
    if ( lseek( fsfd, bn * BSIZE, 0 ) != bn * BSIZE || read( fsfd, ibuf, BSIZE ) != BSIZE ) { perror( "inode read" ); exit( 1 ); }
    struct DiskInode* dip = ( ( struct DiskInode* ) ibuf ) + ( inum % IPB );
    din = *dip;

    u64 remaining = size;
    u64 off = 0;
    char fbuf[BSIZE];
    int blk_idx = 0;
    while ( remaining > 0 && blk_idx < NDIRECT ) {
        u32 b = alloc_block();
        din.addrs[blk_idx] = xlong( b );
        int n = remaining > BSIZE ? BSIZE : ( int ) remaining;
        int r = read( hostfd, fbuf, n );
        if ( r != n ) { perror( "host read" ); exit( 1 ); }
        // 填充不足部分为 0
        if ( n < BSIZE ) memset( fbuf + n, 0, BSIZE - n );
        wsect( b, fbuf );
        remaining -= n;
        off += n;
        blk_idx++;
    }

    din.size = xlong( size );
    winode( inum, &din );
}
