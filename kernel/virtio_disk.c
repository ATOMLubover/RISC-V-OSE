#include "virtio.h"
#include "bio.h"
#include "defs.h"

// 磁盘驱动程序
// 基于 qemu 的 virtio 块设备

static struct Disk {
    // 内存映射的寄存器
    volatile u32* addr;
    // 描述符环
    struct virtq_desc* desc;
    // 可用环
    struct virtq_avail* avail;
    // 已用环
    struct virtq_used* used;
    // 我们的空闲描述符列表
    char free[NUM];
    u16 used_idx;

    // 正在进行的请求信息
    struct {
        struct Buf* b;
        char status;
    } info[NUM];

    // 磁盘命令头
    struct virtio_blk_req {
        u32 type;
        u32 reserved;
        u64 sector;
    } ops[NUM];
} Disk;

/// @brief 初始化 virtio 磁盘设备并设置描述符环
void virtio_disk_init( void ) {
    u32 status = 0;

    Disk.addr = ( u32* ) VIRTIO0;

    u32 magic = Disk.addr[VIRTIO_MMIO_MAGIC_VALUE >> 2];
    u32 version = Disk.addr[VIRTIO_MMIO_VERSION >> 2];
    u32 device = Disk.addr[VIRTIO_MMIO_DEVICE_ID >> 2];
    u32 vendor = Disk.addr[VIRTIO_MMIO_VENDOR_ID >> 2];
    printf( "[virtio] probe magic=0x%x ver=0x%x did=0x%x vid=0x%x\n",
        ( unsigned int ) magic,
        ( unsigned int ) version,
        ( unsigned int ) device,
        ( unsigned int ) vendor );
    if ( magic != 0x74726976 || version != 2 || device != 2 || vendor != 0x554d4551 ) {
        panic( "could not find virtio disk" );
    }

    status |= VIRTIO_CONFIG_S_ACKNOWLEDGE;
    Disk.addr[VIRTIO_MMIO_STATUS >> 2] = status;

    status |= VIRTIO_CONFIG_S_DRIVER;
    Disk.addr[VIRTIO_MMIO_STATUS >> 2] = status;

    // 协商设备特性
    // 选择 feature word 0
    Disk.addr[VIRTIO_MMIO_DEVICE_FEATURES_SEL >> 2] = 0;
    u64 features = Disk.addr[VIRTIO_MMIO_DEVICE_FEATURES >> 2];
    features &= ~( 1 << VIRTIO_BLK_F_RO );
    features &= ~( 1 << VIRTIO_BLK_F_SCSI );
    features &= ~( 1 << VIRTIO_BLK_F_CONFIG_WCE );
    features &= ~( 1 << VIRTIO_BLK_F_MQ );
    features &= ~( 1 << VIRTIO_F_ANY_LAYOUT );
    features &= ~( 1 << VIRTIO_RING_F_EVENT_IDX );
    features &= ~( 1 << VIRTIO_RING_F_INDIRECT_DESC );
    Disk.addr[VIRTIO_MMIO_DRIVER_FEATURES_SEL >> 2] = 0;
    Disk.addr[VIRTIO_MMIO_DRIVER_FEATURES >> 2] = features;

    status |= VIRTIO_CONFIG_S_FEATURES_OK;
    Disk.addr[VIRTIO_MMIO_STATUS >> 2] = status;
    // 确认设备接受 FEATURES_OK
    if ( !( Disk.addr[VIRTIO_MMIO_STATUS >> 2] & VIRTIO_CONFIG_S_FEATURES_OK ) ) {
        panic( "virtio FEATURES_OK unset" );
    }

    // Reset software indices
    Disk.used_idx = 0;

    // Select queue 0 and set size
    Disk.addr[VIRTIO_MMIO_QUEUE_SEL >> 2] = 0; // queue 0
    u32 max = Disk.addr[VIRTIO_MMIO_QUEUE_NUM_MAX >> 2];
    if ( max == 0 || max < NUM ) panic( "virtio queue too small" );
    Disk.addr[VIRTIO_MMIO_QUEUE_NUM >> 2] = NUM;

    if ( version == 2 ) {
        // Modern: allocate separate pages and program split addresses
        Disk.desc = ( struct virtq_desc* ) alloc_page();
        Disk.avail = ( struct virtq_avail* ) alloc_page();
        Disk.used = ( struct virtq_used* ) alloc_page();
        if ( !Disk.desc || !Disk.avail || !Disk.used ) panic( "virtio disk kalloc" );
        mem_set( ( void* ) Disk.desc, 0, PAGE_SIZE );
        mem_set( ( void* ) Disk.avail, 0, PAGE_SIZE );
        mem_set( ( void* ) Disk.used, 0, PAGE_SIZE );

        Disk.avail->idx = 0;

        u64 d = ( u64 ) Disk.desc;
        u64 a = ( u64 ) Disk.avail;
        u64 u = ( u64 ) Disk.used;
        Disk.addr[VIRTIO_MMIO_QUEUE_DESC_LOW >> 2] = ( u32 ) d;
        Disk.addr[VIRTIO_MMIO_QUEUE_DESC_HIGH >> 2] = ( u32 ) ( d >> 32 );
        Disk.addr[VIRTIO_MMIO_QUEUE_AVAIL_LOW >> 2] = ( u32 ) a;
        Disk.addr[VIRTIO_MMIO_QUEUE_AVAIL_HIGH >> 2] = ( u32 ) ( a >> 32 );
        Disk.addr[VIRTIO_MMIO_QUEUE_USED_LOW >> 2] = ( u32 ) u;
        Disk.addr[VIRTIO_MMIO_QUEUE_USED_HIGH >> 2] = ( u32 ) ( u >> 32 );

        // Mark queue ready
        Disk.addr[VIRTIO_MMIO_QUEUE_READY >> 2] = 0x1;
    } else {
        // Legacy: allocate single page and pack rings; set small alignment to keep in single page
        addr_t q = alloc_page();
        if ( !q ) panic( "virtio queue alloc" );
        mem_set( q, 0, PAGE_SIZE );

        // Layout within the page
        addr_t base = q;
        Disk.desc = ( struct virtq_desc* ) base;
        addr_t off = ( addr_t ) ( ( char* ) base + sizeof( struct virtq_desc ) * NUM );
        Disk.avail = ( struct virtq_avail* ) off;
        // avail size = 2 + 2 + 2*NUM + 2
        off = ( addr_t ) ( ( char* ) off + ( 2 + 2 + 2 * NUM + 2 ) );
        // align used ring to 2 bytes
        if ( ( ( u64 ) off ) & 1 ) off = ( addr_t ) ( ( ( u64 ) off ) + 1 );
        Disk.used = ( struct virtq_used* ) off;
        Disk.avail->idx = 0;

        // Set alignment to 2 so used ring alignment matches our layout
        Disk.addr[VIRTIO_MMIO_QUEUE_ALIGN >> 2] = 2;
        // Provide PFN (physical frame number)
        Disk.addr[VIRTIO_MMIO_QUEUE_PFN >> 2] = ( ( u64 ) base ) >> 12;
    }

    // All descriptors start free
    for ( int i = 0; i < NUM; i++ ) Disk.free[i] = 1;

    // 完成初始化
    status |= VIRTIO_CONFIG_S_DRIVER_OK;
    Disk.addr[VIRTIO_MMIO_STATUS >> 2] = status;
}

// 查找一个空闲描述符，标记为已占用并返回索引
static int alloc_desc() {
    for ( int i = 0; i < NUM; i++ ) {
        if ( Disk.free[i] ) {
            Disk.free[i] = 0;
            return i;
        }
    }
    return -1;
}

// 释放单个描述符，恢复为空闲
static void free_desc( int i ) {
    if ( i >= NUM )
        panic( "free_desc 1" );
    if ( Disk.free[i] )
        panic( "free_desc 2" );
    Disk.desc[i].addr = 0;
    Disk.desc[i].len = 0;
    Disk.desc[i].flags = 0;
    Disk.desc[i].next = 0;
    Disk.free[i] = 1;
}

// 释放一个描述符链（可能包含多个通过 NEXT 链接的描述符）
static void free_chain( int i ) {
    while ( 1 ) {
        int flag = Disk.desc[i].flags;
        int nxt = Disk.desc[i].next;
        free_desc( i );
        if ( flag & VRING_DESC_F_NEXT )
            i = nxt;
        else
            break;
    }
}

// 分配 3 个描述符（用于命令头、数据缓冲、状态字）
static int alloc3_desc( int* idx ) {
    for ( int i = 0; i < 3; i++ ) {
        idx[i] = alloc_desc();
        if ( idx[i] < 0 ) {
            for ( int j = 0; j < i; j++ )
                free_desc( idx[j] );
            return -1;
        }
    }
    return 0;
}

/// @brief 对缓冲区 `b` 发起读/写请求（同步轮询方式）
/// @param b 目标缓冲区
/// @param write 非零表示写操作，0 表示读操作
void virtio_disk_rw( struct Buf* b, int write ) {
    printf( "[virtio] rw begin block=%d write=%d\n", ( int ) b->blockno, write );
    u64 sector = b->blockno * ( BSIZE / 512 );

    int idx[3];
    while ( 1 ) {
        // 尝试分配 3 个描述符；若暂时没有则循环等待（简单轮询）
        if ( alloc3_desc( idx ) == 0 ) {
            break;
        }
    }

    // 格式化三个描述符：命令头、数据缓冲、状态字。
    // qemu 的 virtio-blk 驱动会读取这些描述符。

    printf( "[virtio] desc idx=%d,%d,%d\n", idx[0], idx[1], idx[2] );

    struct virtio_blk_req* buf0 = &Disk.ops[idx[0]];

    if ( write )
        buf0->type = VIRTIO_BLK_T_OUT; // write the disk
    else
        buf0->type = VIRTIO_BLK_T_IN; // read the disk

    buf0->reserved = 0;
    buf0->sector = sector;

    Disk.desc[idx[0]].addr = ( u64 ) buf0;
    Disk.desc[idx[0]].len = sizeof( struct virtio_blk_req );
    Disk.desc[idx[0]].flags = VRING_DESC_F_NEXT;
    Disk.desc[idx[0]].next = idx[1];

    Disk.desc[idx[1]].addr = ( u64 ) b->data;
    Disk.desc[idx[1]].len = BSIZE;
    if ( write )
        Disk.desc[idx[1]].flags = 0; // device reads b->data
    else
        Disk.desc[idx[1]].flags = VRING_DESC_F_WRITE; // device writes b->data
    Disk.desc[idx[1]].flags |= VRING_DESC_F_NEXT;
    Disk.desc[idx[1]].next = idx[2];

    // 设备会将 status 写为 0 表示成功；初始化为 0xff
    Disk.info[idx[0]].status = 0xff;
    Disk.desc[idx[2]].addr = ( u64 ) &Disk.info[idx[0]].status;
    Disk.desc[idx[2]].len = 1;
    Disk.desc[idx[2]].flags = VRING_DESC_F_WRITE; // device writes the status
    Disk.desc[idx[2]].next = 0;

    // record struct buf for virtio_disk_intr().
    b->disk = 1; // disk is busy
    Disk.info[idx[0]].b = b;

    // 告知设备我们描述符链的起始索引。
    Disk.avail->ring[Disk.avail->idx % NUM] = idx[0];

    // tell the device another avail ring entry is available.
    Disk.avail->idx += 1;

    Disk.addr[VIRTIO_MMIO_QUEUE_NOTIFY >> 2] = 0; // value is queue number

    // 等待请求完成（在单线程下采用轮询简化处理）。
    // 在完整操作系统中应当 sleep 等待中断唤醒，这里简化为轮询以便实验。
    printf( "[virtio] rw wait block=%d write=%d\n", ( int ) b->blockno, write );

    while ( b->disk == 1 ) {
        // 检查设备中断或 used 环的更新
        virtio_disk_intr();
    }

    printf( "[virtio] rw done block=%d write=%d\n", ( int ) b->blockno, write );
}
/// @brief 处理 virtio 磁盘中断/完成事件（解析 used 环）
void virtio_disk_intr( void ) {
    // 告知设备我们已接收中断（清中断位）
    Disk.addr[VIRTIO_MMIO_INTERRUPT_ACK >> 2] = Disk.addr[VIRTIO_MMIO_INTERRUPT_STATUS >> 2] & 0x3;

    // 当设备在 used 环中添加条目时，会增加 used->idx
    while ( Disk.used_idx != Disk.used->idx ) {
        int id = Disk.used->ring[Disk.used_idx % NUM].id;

        if ( Disk.info[id].status != 0 )
            panic( "virtio_disk_intr status" );

        struct Buf* b = Disk.info[id].b;
        b->disk = 0; // 设备已处理完该缓冲区

        Disk.used_idx += 1;

        free_chain( id );
    }
}
