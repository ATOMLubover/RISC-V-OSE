#ifndef _BIO_H_
#define _BIO_H_

#include "defs.h"

struct Buf {
    int valid;
    int disk;          // 标记是否是脏页（需要写回磁盘）

    u64 dev;           // 设备号
    u64 blockno;       // 块号
    u16 refcnt;        // 引用计数

    struct Buf* prev;  // LRU 链表前驱
    struct Buf* next;  // LRU 链表后继

    char data[BSIZE];
};

/// @brief 初始化缓冲区缓存（buffer cache）
void buf_init( void );

/// @brief 从设备读取指定块到缓冲区（如已缓存则直接返回）
struct Buf* buf_read( u64 dev, u64 blockno );

/// @brief 将缓冲区内容写回磁盘（同步调用）
void buf_write( struct Buf* b );

/// @brief 释放对缓冲区的引用，若引用计数为 0 则放回 LRU 链表
void buf_release( struct Buf* b );

#endif // !_BIO_H_
