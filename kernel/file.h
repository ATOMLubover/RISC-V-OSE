#ifndef _FILE_H_
#define _FILE_H_

#include "defs.h"

enum EnumFileType {
    FILE_NONE,
    FILE_PIPE,
    FILE_INODE
};

/// @brief 文件结构（表示内核中的打开文件）
struct File {
    enum EnumFileType type;   // 文件类型
    int ref;                  // 引用计数
    char readable;            // 是否可读
    char writable;            // 是否可写
    struct Inode* ip;         // 关联的 inode（若为 FILE_INODE）
    u64 off;                  // 当前文件偏移
};

/// @brief 内存中的 Inode 副本结构（用于缓存）
struct Inode {
    u16 device;
    u16 inum;
    int ref;
    int valid;
    short type;
    short major;
    short minor;
    short n_link;
    u64 size;
    u64 addrs[NDIRECT + 1];
};

// inode 相关接口
struct Inode* alloc_inode( u16 dev, short type );
void inode_update( struct Inode* ip );
struct Inode* inode_dup( struct Inode* ip );
void inode_lock( struct Inode* ip );
void iunlock( struct Inode* ip );
void inode_put( struct Inode* ip );
int read_inode( struct Inode* ip, int user_dst, u64 dst, u64 off, u64 n );
int write_inode( struct Inode* ip, int user_src, u64 src, u64 off, u64 n );
struct Inode* namei( char* path );
struct Inode* nameiparent( char* path, char* name );
struct Inode* dirlookup( struct Inode* dp, char* name, u64* poff );
int dirlink( struct Inode* dp, char* name, u32 inum );
void read_superblock( int dev, struct SuperBlock* sb );

// file table 相关接口
struct File* alloc_file();
void close_file( struct File* f );
struct File* duplicate_file( struct File* f );
int read_file( struct File* f, addr_t addr, u64 len, u64 offset );
int write_file( struct File* f, addr_t addr, u64 len, u64 offset );

#endif // !_FILE_H_