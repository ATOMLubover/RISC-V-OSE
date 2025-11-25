#include "bio.h"
#include "virtio.h"
#include "defs.h"

#define NBUF 30

struct {
    struct Buf buf[NBUF];
    struct Buf head;
} bcache;

/// @brief 初始化块缓存并构建 LRU 链表
void buf_init( void ) {
    struct Buf* b;

    // 构建双向循环链表作为 LRU 头节点
    bcache.head.prev = &bcache.head;
    bcache.head.next = &bcache.head;
    for ( b = bcache.buf; b < bcache.buf + NBUF; b++ ) {
        b->next = bcache.head.next;
        b->prev = &bcache.head;
        bcache.head.next->prev = b;
        bcache.head.next = b;
    }
}

/// @brief 在缓存中查找指定设备/块号的缓冲块，若不存在则回收空闲缓冲块并返回
static struct Buf* buf_get( u64 dev, u64 blockno ) {
    struct Buf* b;
    // 检查是否已缓存
    for ( b = bcache.head.next; b != &bcache.head; b = b->next ) {
        if ( b->dev == dev && b->blockno == blockno ) {
            b->refcnt++;
            return b;
        }
    }

    // 未命中：从 LRU 末端回收一个未被引用的缓冲块
    for ( b = bcache.head.prev; b != &bcache.head; b = b->prev ) {
        if ( b->refcnt == 0 ) {
            b->dev = dev;
            b->blockno = blockno;
            b->valid = 0;
            b->refcnt = 1;
            return b;
        }
    }

    panic( "buf_get: no buffers" );
    return 0;
}

/// @brief 读取指定设备和块号的数据到缓冲区（如未缓存则从磁盘读取）
struct Buf* buf_read( u64 dev, u64 blockno ) {
    struct Buf* b = buf_get( dev, blockno );

    if ( !b->valid ) {
        virtio_disk_rw( b, 0 );
        b->valid = 1;
    }

    return b;
}

/// @brief 将缓冲区内容写回磁盘（同步）
void buf_write( struct Buf* b ) {
    virtio_disk_rw( b, 1 );
}

/// @brief 释放对缓冲区的引用；若引用计数为 0 则将其移动到 LRU 表头
void buf_release( struct Buf* b ) {
    b->refcnt--;
    if ( b->refcnt == 0 ) {
        // 没有用户在使用，将其从当前位置摘下并插入到 LRU 的头部（最近使用）
        b->next->prev = b->prev;
        b->prev->next = b->next;
        b->next = bcache.head.next;
        b->prev = &bcache.head;
        bcache.head.next->prev = b;
        bcache.head.next = b;
    }
}