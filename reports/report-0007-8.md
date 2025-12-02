# 实验 7：进程管理与调度 & 实验 6：系统调用

## 启动方式

由于调试日志太多，所以本次命令中使用 grep 过滤出有价值的日志。

```bash
>> make fs | grep -F '[test]'
```

## 系统设计部分

### 系统架构部分

文件列表如下：

```text
.
├── LICENSE
├── Makefile
├── fs.img
├── init.elf
├── kernel
│   ├── bio.c
│   ├── bio.h
│   ├── console.c
│   ├── defs.h
│   ├── entry.S
│   ├── fcntl.h
│   ├── file.c
│   ├── file.h
│   ├── fs.c
│   ├── fs.h
│   ├── kalloc.c
│   ├── kernelvec.S
│   ├── kexec.c
│   ├── log.c
│   ├── log.h
│   ├── memlayout.h
│   ├── printf.c
│   ├── proc.c
│   ├── proc.h
│   ├── riscv.c
│   ├── riscv.h
│   ├── start.c
│   ├── swtch.S
│   ├── syscall.c
│   ├── syscall.h
│   ├── sysfile.c
│   ├── trampoline.S
│   ├── trap.c
│   ├── uart.c
│   ├── userprog.c
│   ├── userprog.h
│   ├── userprog_data.h
│   ├── virtio.h
│   ├── virtio_disk.c
│   └── vm.c
├── kernel.bin
├── kernel.elf
├── kernel.ld
├── main.c
├── mkfs
├── mkfs.c
├── reports
│   ├── draft.md
│   ├── img
│   │   ├── experiment_1_result_picture.png
│   │   ├── experiment_2_result_picture.png
│   │   ├── experiment_3-1_result_picture.png
│   │   ├── experiment_3-2_result_picture.png
│   │   ├── experiment_4-1_result_picture.png
│   │   ├── experiment_4-2_result_picture.png
│   │   └── experiment_5_result_picture.png
│   ├── report-0001.md
│   ├── report-0002.md
│   ├── report-0003.md
│   ├── report-0004.md
│   ├── report-0005-6.md
│   └── report-0007-8.md
├── scripts
│   ├── bin2c.sh
│   └── tree.bash
├── test.md
├── test_sizes
├── test_sizes.c
└── user
    ├── _start.S
    ├── init.c
    ├── types.h
    ├── usrsyscall.c
    └── usrsyscall.h
```

其中核心文件如下：

- fs.c：磁盘文件系统核心逻辑。
- file.c：文件相关抽象。
- bio.c：文件缓冲区核心逻辑。
- log.c：预写日志实现。
- virtio_disk.c/virtio.c：QEMU 相关磁盘交互抽象。
- sysfile.c：单独摘出的文件相关系统调用。
- user/init.c：用户态的 init ELF 源文件。

另外，还有如下文件经过大改：

- vm.c：着重修改了 copy_k2u & copy_u2k 的相关逻辑，防止页表的以外交叉。
- syscall.c/usrsyscall.c：添加文件相关操作。

### 与 xv6 设计区别

- 部分锁的省略，如 log 部分 begin_op 的锁由于是非抢占式单线程 OS，所以略去了锁。
- 部分缓冲区的缩小，因为我暂时不支持动态内存分配，也无法动态增长 stack 的长度，为了防止栈溢出，所以限制了诸多局部缓冲区的大小。

### 实验步骤

由于本次内容同样极多，所以采用自下向上的说明方式，并辅以优化的说明方法来插入如 WAL 部分的内容。

#### 1）磁盘驱动部分

由于 virtio 是一套虚拟设备的规范协议，QEMU 依赖其中的 virtio-blk 子协议提供磁盘虚拟服务，这一块基本按照 xv6 的协议应用方式重构。

对磁盘的核心抽象组件如下：

```c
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

    // ...
} Disk
```

它存储了关于磁盘的核心元数据，以供在 IO 时辅助进行操作。

而 IO 的核心函数为：

```c
/// @brief 对缓冲区 `b` 发起读/写请求（同步轮询方式）
/// @param b 目标缓冲区
/// @param write 非零表示写操作，0 表示读操作
void virtio_disk_rw( struct Buf* b, int write ) {
    int idx[3];
    while ( 1 ) {
        // 尝试分配 3 个描述符；若暂时没有则循环等待（简单轮询）
        if ( alloc3_desc( idx ) == 0 ) {
            break;
        }
    }

    // 格式化三个描述符：命令头、数据缓冲、状态字。
    // qemu 的 virtio-blk 驱动会读取这些描述符。

    struct virtio_blk_req* buf0 = &Disk.ops[idx[0]];

    // 根据 write 位确定是否是写还是读
    if ( write )
        buf0->type = VIRTIO_BLK_T_OUT;
    else
        buf0->type = VIRTIO_BLK_T_IN;

    // 等待请求完成（在单线程下采用轮询简化处理）
    // ...

    while ( b->disk == 1 ) {
        // 检查设备中断或 used 环的更新
        virtio_disk_intr();
    }

    // ...
}
```

在单线程下，采用了类似 UART 中的等待方式，也就是直接轮询等待外设就绪。

#### 2）缓冲块部分

##### 缓存块

正如内存使用 page 作为管理的最小单位（目前），磁盘使用 block 作为最小的存储单位。而 block 的内存结构被抽象为缓冲块 buf，其定义如下：

```c
struct Buf {
    int valid;
    int Disk;          // 标记是否是脏页（需要写回磁盘）

    u64 dev;           // 设备号
    u64 blockno;       // 块号
    u16 refcnt;        // 引用计数

    struct Buf* prev;  // LRU 链表前驱
    struct Buf* next;  // LRU 链表后继

    char data[BSIZE];
};
```

每个 buf 都存储了指定 dev 中指定 blockno 的一块存储内容。整个 bio 就是基于一个包装了 LRU 缓存队列的 buf 池。

##### 与磁盘的交互

类似网络系统中缓存与数据库之间的 write/read through 模式，实际上 OS 是面向 bio 间接操作磁盘存储的。实际上等于 bio 封装了磁盘操作，提供了基于 buf 的磁盘 IO 策略。

其操作方式类似传统的 ref pool，关键操作接口如下：

```c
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
```

正如常见的 database connection pool，bio 采用的是先申请（get）后操作（write、read）的操作方式。

#### 3）文件系统部分

在 bio 封装完成针对磁盘的操作接口后，现在就有了针对磁盘的存储进行读写的能力，进而可以开始编写使用磁盘空间的协议，也就是文件系统了。

正如操作系统为了方便使用内存，会人为地划出 stack、heap 等概念，文件系统为了更好地操作磁盘空间，也会将磁盘存储划分为不同的区域并赋予不同的功能。

##### 磁盘的总体布局

在磁盘上，总体的相对布局如下：

```text
[ 引导块 | 超级块 | 日志区 | inode 块 | 空闲位图 | 数据块 ]
```

为了适配各种磁盘系统，需要一些元数据来记录各个区域的起始点，这一部分内容被放在整个磁盘的 0 号块中，被称之为 superblock，其结构如下：

```c
struct SuperBlock {
    u64 magic;       // 超级块魔数，应等于 FSMAGIC
    u64 size;        // 文件系统镜像总块数
    u64 n_blocks;    // 数据块数量
    u64 n_inode;     // inode 数量
    u64 n_log;       // 日志块数量
    u64 log_start;   // 日志区起始块号
    u64 inode_start; // inode 区起始块号
    u64 bitmap_start;// 位图区起始块号
};
```

经过 fs 的抽象，磁盘空间就不再被解读为一个个孤立的 block，而是承载了特殊含义的 inode、bitmap 等内容。

##### 文件抽象

在 fs 中，磁盘上一段逻辑上聚合的空间的元数据被抽象为 Inode，其定义如下：

```c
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
```

而对这段聚合的空间赋予可读可写属性的结构体被称之为 File，其定义如下：

```c
struct File {
    enum EnumFileType type;   // 文件类型
    int ref;                  // 引用计数
    char readable;            // 是否可读
    char writable;            // 是否可写
    struct Inode* ip;         // 关联的 inode（若为 FILE_INODE）
    u64 off;                  // 当前文件偏移
};
```

其中，Inode 存储的是聚合空间的元数据，存储在 inode 区，而它其中的索引指向数据区的若干数据块。

##### 封装磁盘文件系统

有了 inode 这些 data 后，还需要 code 才能让程序真正运行起来。

而 fs 本身的函数则就是这部分 code。关于 inode 的 CRU 接口如下：

```c
// inode 缓存
struct {
    struct Inode inode[50];
} icache;

/// @brief 在设备上分配一个 inode，并将其类型设为 type
/// @return 返回已分配并被引用的内存 inode（未上锁）
struct Inode* alloc_inode( u16 dev, short type ) {
    // ...
}

/// @brief 将修改后的内存 inode 同步回磁盘
/// @note 调用者在修改磁盘相关字段后必须调用该函数（写直达策略）
void inode_update( struct Inode* ip ) {
    // ...
}

/// @brief 查找指定设备/编号的 inode 的内存副本
/// @note 不上锁也不从磁盘读取 inode 内容（仅返回缓存或空槽）
static struct Inode* inode_get( u64 dev, u64 inum ) {
    // ...
}
```

icache 是对磁盘上 inode 区域的简单缓存，因此没有实现 D 接口，一个内存 inode 在 ref 为 0 后，会在其他进程申请 inode 时自动被重新利用。

对于外部，提供基于 path 的搜索获取 inode 函数：

```c
/// @brief 在目录 `dp` 中查找名字为 `name` 的目录项，找到时返回对应 inode
/// @param poff 可选，返回目录项在目录文件中的偏移
struct Inode* dirlookup( struct Inode* dp, char* name, u64* poff ) {
    u64 off, inum;
    struct DirEntry de;

    if ( dp->type != T_DIR )
        panic( "dirlookup not DIR" );

    for ( off = 0; off < dp->size; off += sizeof( de ) ) {
        if ( read_inode( dp, 0, ( u64 ) &de, off, sizeof( de ) ) != sizeof( de ) )
            panic( "dirlookup read" );

        // ...

        if ( namecmp( name, de.name ) == 0 ) {
            // ...
            return inode_get( dp->device, inum );
        }
    }

    return 0;
}
```

##### 封装内存文件系统

由于光有 inode 不方便使用，因此还需要提供一套基于 File 的接口。

可以类比得到 CRUD 接口如下：

```c
struct {
    struct File file[FILE_TABLE_SIZE];
} ftable;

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

/// @brief 关闭文件（减少引用计数，必要时释放资源）
void close_file( struct File* f ) {
    struct File ff;

    // ...

    if ( ff.type == FILE_INODE ) {
        begin_op();
        inode_put( ff.ip );
        end_op();
    }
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
        begin_op();

        // ...

        if ( ( r = read_inode( f->ip, 0, ( u64 ) addr, f->off, len ) ) > 0 )
            f->off += r;

        end_op();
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
        begin_op();
        inode_lock( f->ip );
        if ( ( r = write_inode( f->ip, 0, ( u64 ) addr, f->off, len ) ) > 0 )
            f->off += r;
        iunlock( f->ip );
        end_op();
    }
    return r;
}
```

#### 4）系统调用部分

在构建了基于 File 的接口后，就可以设计 syscall 开始让用户态程序进行调用了。

其实现如下：

```c
/// @brief read 系统调用：从文件读取数据
u64 sys_read( void ) {
    struct File* f;
    int n;
    u64 p;

    // 参数顺序：a0=fd, a1=buf, a2=n
    if ( argfd( 0, 0, &f ) < 0 || argaddr( 1, &p ) < 0 || argint( 2, &n ) < 0 )
        return -1;

    int tot = 0;

    while ( tot < n ) {
        // ...

        if ( copy_k2u( curr_proc->page_table, ( addr_t ) ( p + tot ), ( addr_t ) sysfile_buf, r ) != 0 )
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

    // 参数顺序：a0=fd, a1=buf, a2=n
    if ( argfd( 0, 0, &f ) < 0 || argaddr( 1, &p ) < 0 || argint( 2, &n ) < 0 )
        return -1;

    int tot = 0;

    while ( tot < n ) {
        // ...

        if ( copy_u2k( curr_proc->page_table, ( addr_t ) sysfile_buf, ( addr_t ) ( p + tot ), chunk ) != 0 )
            return -1;

        int r = write_file( f, ( addr_t ) sysfile_buf, chunk, 0 );

        // ...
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
    int fd, omode;
    struct File* f;
    struct Inode* ip;
    u64 n;

    argaddr( 0, &n ); 

    if ( copy_u2k( curr_proc->page_table, ( addr_t ) sysfile_path, ( addr_t ) n, 128 ) < 0 )
        return -1;

    sysfile_path[127] = 0;

    argint( 1, &omode );

    begin_op();

    if ( omode & O_CREATE ) {
        // create() 内部不再调用 begin_op/end_op，由调用者管理
        ip = create( sysfile_path, T_FILE, 0, 0 );

        if ( ip == 0 ) {
            end_op();
            return -1;
        }
    } else {
        if ( ( ip = namei( sysfile_path ) ) == 0 ) {
            end_op();
            return -1;
        }
       // ...
    }

    if ( ( f = alloc_file() ) == 0 || ( fd = fdalloc( f ) ) < 0 ) {
        if ( f )
            close_file( f );
        iunlock( ip );
        inode_put( ip );
        end_op();
        return -1;
    }

    // ...

    return fd;
}
```

#### 5）mkfs 创建磁盘镜像

最后按照 xv6 的方式创建磁盘镜像，填充超级块、日志区、inode 区等，并连接到 QEMU 中供 OS 使用。其实现如下：

```c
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
```

#### 优化：预写日志部分

在很多追求一致性或者容错性的系统设计中都有 write-ahead log，比如追求 CP 的分布式共识协议 Raft 中保证一致性的核心机制就是写前日志。

同样的，在 OS 中由于很多文件的大小不止一个 block，因此在写操作时不可避免地会涉及到一些多块写入的操作。为了能够保证多块写入的原子性不被宕机、失效所破坏，所以 OS 需要设计一种保证原子性的机制，也就是 log。

##### 启动事务

log 系统能够保证多个写操作可以被包裹在一个 transaction 中，要么批操作全部成功，要么全部失败。其核心函数如下：

```c
/// @brief 开始一个文件系统操作（事务）
void begin_op( void ) {
    // 单线程简化：不需要加锁
    while ( log.committing ) {
        panic( "begin_op: committing" );
    }

    // 单线程环境下，outstanding 通常为 0 或 1
    log.outstanding += 1;
}
```

需要注意的是，虽然 xv6 中写了 log 有为了 FS 的并发而考虑，但是在我们的单线程 OS 中不会有并发操作，所以 outstanding 计数器的值只有 0 或 1。

##### 注册脏 buf 块

在开启事务后，就可以开始 register 需要日志系统保证原子性的操作，其核心函数如下：

```c
/// @brief 将脏缓冲区块号记录到日志（延迟写入）
/// @param bp 缓冲区指针
void log_write( struct Buf* bp ) {
    int i;

    if ( log.lh.n >= LOGBLOCKS || log.lh.n >= sb.n_log - 1 )
        panic( "log_write: transaction too big" );
    if ( log.outstanding < 1 )
        panic( "log_write: outside of transaction" );

    // 检查是否已经记录过这个块
    for ( i = 0; i < log.lh.n; i++ ) {
        if ( log.lh.block[i] == bp->blockno )
            break;
    }

    // 如果未记录，则添加到日志
    if ( i == log.lh.n ) {
        log.lh.block[i] = bp->blockno;
        log.lh.n++;
    }
}
```

它的核心是追踪那些 buf 块被包含进了当前的事务中，以在事务提交时统一进行 **日志区** 写入。

##### 结束事务并提交

事务只有在所有等级的 op 都明确说明结束时才触发：

```c
/// @brief 结束一个文件系统操作（事务）
void end_op( void ) {
    int do_commit = 0;

    log.outstanding -= 1;
    if ( log.outstanding < 0 )
        panic( "end_op: outstanding < 0" );

    if ( log.outstanding == 0 ) {
        do_commit = 1;
        log.committing = 1;
    }

    if ( do_commit ) {
        commit_transaction();
        log.committing = 0;
    }
}

/// @brief 提交当前事务
static void commit_transaction( void ) {
    if ( log.lh.n > 0 ) {
        write_log();           // 将缓冲区拷贝到日志区
        write_log_header();    // 写日志头（提交点）
        install_trans();       // 将日志拷贝到真实位置

        log.lh.n = 0;
        write_log_header();    // 清空日志头
    }
}
```

它的核心逻辑是，在 commit 时，事务元数据会写入 log header，即使在 install 过程中发生崩溃，当磁盘上的 log header 被重载时，所有该次事务的必要元数据都可以被回复，再通过 log 区的数据，即可以完成 recover。

## 测试验证部分

编写一个 init.c，最终 mkfs 为 ELF 文件并放入磁盘空间，同时其中尝试调用 sys_open、sys_write 等文件系统操作函数测试。

其结果图如下：

![experiment_7_result_picture](./img/experiment_7_result_picture.png)
