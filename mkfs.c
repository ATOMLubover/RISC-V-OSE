#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <assert.h>

#define u64 unsigned long long
#define u32 unsigned int
#define u16 unsigned short
#define u8 unsigned char
#define addr_t u64

#include "kernel/fs.h"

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

void wsect( u32, void* );
void winode( u32, struct DiskInode* );
u32 alloc_inode( u16 type );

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

/// @brief mkfs 主程序：创建一个简单的文件系统镜像 fs.img
int main( int argc, char* argv[] ) {
    int i, cc, fd;
    u32 rootino, inum, off;
    struct DirEntry de;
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

    sb.magic = xint( FSMAGIC );
    sb.size = xint( FSSIZE );
    sb.n_blocks = xint( nblocks );
    sb.n_inode = xint( NINODES );
    sb.n_log = xint( nlog );
    sb.log_start = xint( 2 );
    sb.inode_start = xint( 2 + nlog );
    sb.bitmap_start = xint( 2 + nlog + ninodeblocks );

    printf( "nmeta %d (boot, super, log blocks %u inode blocks %u, bitmap blocks %u) blocks %d total %d\n",
        nmeta, nlog, ninodeblocks, nbitmap, nblocks, FSSIZE );

    freeblock = nmeta;     // 第一个可以分配的数据块号

    for ( i = 0; i < FSSIZE; i++ )
        wsect( i, zeroes );

    memset( buf, 0, sizeof( buf ) );
    memmove( buf, &sb, sizeof( sb ) );
    wsect( 1, buf );

    rootino = alloc_inode( T_DIR );
    assert( rootino == ROOTINO );

    struct DirEntry root_de;
    root_de.inum = xshort( rootino );
    strcpy( root_de.name, "." );
    // append to root dir... simplified

    // 创建一个空的根目录 inode，并为其分配一个数据块
    zero_block( &din, sizeof( din ) );
    din.type = xshort( T_DIR );
    din.n_link = xshort( 1 );
    din.size = xlong( 0 ); // 空目录
    din.addrs[0] = xlong( freeblock++ ); // 为根目录分配一个数据块
    winode( ROOTINO, &din );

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
