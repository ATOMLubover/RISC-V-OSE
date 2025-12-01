#ifndef _FS_H_
#define _FS_H_

#include "defs.h"

#define ROOTINO 1  // 根目录 inode 编号
#define BSIZE 4096 // 块大小

// 磁盘布局：
// [ 引导块 | 超级块 | 日志区 | inode 块 | 空闲位图 | 数据块 ]
//
// mkfs 会计算超级块并构建初始文件系统。超级块描述了磁盘的布局：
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

/// @brief 文件系统魔数
#define FSMAGIC 0x10203040

/// @brief 文件系统镜像默认块数（mkfs 用到的简化常量）
#define FSSIZE 1000

#define NDIRECT 12
#define NINDIRECT (BSIZE / sizeof(u64))
#define MAXFILE (NDIRECT + NINDIRECT)

// 磁盘上的 inode 结构（以磁盘字节序保存，128 字节对齐）
struct DiskInode {
    u16 type;           // 文件类型
    u16 major;          // 设备主号（仅 T_DEVICE 有意义）
    u16 minor;          // 设备次号（仅 T_DEVICE 有意义）
    u16 n_link;         // 链接数量
    u64 size;           // 文件字节数
    u64 addrs[NDIRECT + 1];   // 数据块地址（直接 + 间接）
    u64 pad;            // 填充到 128 字节
};

// 每块包含的 inode 数量
#define IPB (BSIZE / sizeof(struct DiskInode))

// 计算 inode i 所在的磁盘块号
#define IBLOCK(i, sb) ((i) / IPB + sb.inode_start)

// 每块位图可表示的块数（位数）
#define BPB (BSIZE*8)

// 包含块 b 的位的位图块号
#define BBLOCK(b, sb) ((b)/BPB + sb.bitmap_start)

// 目录在磁盘上由一系列 DirEntry 结构组成
#define DIRSIZ 14

#define T_DIR     1   // 目录
#define T_FILE    2   // 普通文件
#define T_DEVICE  3   // 设备文件

#define ROOTDEV 1

struct DirEntry {
    u16 inum;              // inode 编号
    char name[DIRSIZ];     // 文件名（固定长度）
};

#endif // !_FS_H_
