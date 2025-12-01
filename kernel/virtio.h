#ifndef _VIRTIO_H_
#define _VIRTIO_H_

#include "defs.h"

// virtio MMIO 接口寄存器定义
#define VIRTIO0 0x10001000
#define VIRTIO0_IRQ 1

#define VIRTIO_MMIO_MAGIC_VALUE		0x000 // 魔数 0x74726976
#define VIRTIO_MMIO_VERSION		0x004
#define VIRTIO_MMIO_DEVICE_ID		0x008 // 设备 ID（例如块设备为 2）
#define VIRTIO_MMIO_VENDOR_ID		0x00c
#define VIRTIO_MMIO_DEVICE_FEATURES	0x010
#define VIRTIO_MMIO_DEVICE_FEATURES_SEL	0x014
#define VIRTIO_MMIO_DRIVER_FEATURES	0x020
#define VIRTIO_MMIO_DRIVER_FEATURES_SEL	0x024
#define VIRTIO_MMIO_GUEST_PAGE_SIZE	0x028
#define VIRTIO_MMIO_QUEUE_SEL		0x030
#define VIRTIO_MMIO_QUEUE_NUM_MAX	0x034
#define VIRTIO_MMIO_QUEUE_NUM		0x038
#define VIRTIO_MMIO_QUEUE_ALIGN		0x03c
#define VIRTIO_MMIO_QUEUE_PFN		0x040
#define VIRTIO_MMIO_QUEUE_READY		0x044
#define VIRTIO_MMIO_QUEUE_NOTIFY	0x050
#define VIRTIO_MMIO_INTERRUPT_STATUS	0x060
#define VIRTIO_MMIO_INTERRUPT_ACK	0x064
#define VIRTIO_MMIO_STATUS		0x070

// Virtio 1.0 queue address registers (split addresses)
#define VIRTIO_MMIO_QUEUE_DESC_LOW   0x080
#define VIRTIO_MMIO_QUEUE_DESC_HIGH  0x084
#define VIRTIO_MMIO_QUEUE_AVAIL_LOW  0x090
#define VIRTIO_MMIO_QUEUE_AVAIL_HIGH 0x094
#define VIRTIO_MMIO_QUEUE_USED_LOW   0x0A0
#define VIRTIO_MMIO_QUEUE_USED_HIGH  0x0A4

// 状态寄存器位定义（来源于 qemu 的 virtio_config.h）
#define VIRTIO_CONFIG_S_ACKNOWLEDGE	1
#define VIRTIO_CONFIG_S_DRIVER		2
#define VIRTIO_CONFIG_S_DRIVER_OK	4
#define VIRTIO_CONFIG_S_FEATURES_OK	8

// virtio-blk 请求类型：读/写
#define VIRTIO_BLK_T_IN  0 // 读磁盘
#define VIRTIO_BLK_T_OUT 1 // 写磁盘

// 设备特性位
#define VIRTIO_BLK_F_RO              5	/* 只读磁盘 */
#define VIRTIO_BLK_F_SCSI            7	/* 支持 SCSI 命令透传 */
#define VIRTIO_BLK_F_CONFIG_WCE     11	/* 配置可用写回缓存 */
#define VIRTIO_BLK_F_MQ             12	/* 支持多个队列 */
#define VIRTIO_F_ANY_LAYOUT         27
#define VIRTIO_RING_F_INDIRECT_DESC 28
#define VIRTIO_RING_F_EVENT_IDX     29

// virtio 描述符数（必须为 2 的幂）
#define NUM 8

struct virtq_desc {
    u64 addr;
    u32 len;
    u16 flags;
    u16 next;
};

#define VRING_DESC_F_NEXT  1 // 描述符链：后续描述符存在
#define VRING_DESC_F_WRITE 2 // 设备写入该描述符对应缓冲区（与设备读取相对）

struct virtq_avail {
    u16 flags;
    u16 idx;
    u16 ring[NUM];
    u16 unused;
};

struct virtq_used_elem {
    u32 id;
    u32 len;
};

struct virtq_used {
    u16 flags;
    u16 idx;
    struct virtq_used_elem ring[NUM];
};

struct Buf;

void virtio_disk_init( void );
void virtio_disk_rw( struct Buf* b, int write );
void virtio_disk_intr( void );

#endif // _VIRTIO_H_
