#include "riscv.h"
#include "memlayout.h"

.section trampsec
.globl trampoline
.globl usertrap
trampoline:
.align 4
.globl uservec
# 用户态下的陷阱处理入口点
uservec:
    csrw sscratch, a0
    li a0, TRAPFRAME
    
    # 保存用户态上下文到 TRAPFRAME
    sd ra, 40(a0)
    sd sp, 48(a0)
    sd gp, 56(a0)
    sd tp, 64(a0)
    sd t0, 72(a0)
    sd t1, 80(a0)
    sd t2, 88(a0)
    sd s0, 96(a0)
    sd s1, 104(a0)
    sd a1, 120(a0)
    sd a2, 128(a0)
    sd a3, 136(a0)
    sd a4, 144(a0)
    sd a5, 152(a0)
    sd a6, 160(a0)
    sd a7, 168(a0)
    sd s2, 176(a0)
    sd s3, 184(a0)
    sd s4, 192(a0)
    sd s5, 200(a0)
    sd s6, 208(a0)
    sd s7, 216(a0)
    sd s8, 224(a0)
    sd s9, 232(a0)
    sd s10, 240(a0)
    sd s11, 248(a0)
    sd t3, 256(a0)
    sd t4, 264(a0)
    sd t5, 272(a0)
    sd t6, 280(a0)

    csrr t0, sscratch
    sd t0, 112(a0)

    # 切换到内核页表并调用 usertrap()
    ld sp, 8(a0)

    #  p->trapframe->kernel_hartid
    ld tp, 32(a0)
    # p->trapframe->kernel_trap
    ld t0, 16(a0)

    # p->trapframe->kernel_satp.
    ld t1, 0(a0)

    sfence.vma zero, zero
    csrw satp, t1
    sfence.vma zero, zero

    # 调用 usertrap()
    jalr t0

.globl userret
userret:
    # 用户态 trap 处理完成后，准备返回用户态

    # 切换回用户页表
    sfence.vma zero, zero
    csrw satp, a0
    sfence.vma zero, zero

    # 从 TRAPFRAME 恢复用户态上下文
    li a0, TRAPFRAME

    ld ra, 40(a0)
    ld sp, 48(a0)
    ld gp, 56(a0)
    ld tp, 64(a0)
    ld t0, 72(a0)
    ld t1, 80(a0)
    ld t2, 88(a0)
    ld s0, 96(a0)
    ld s1, 104(a0)
    ld a1, 120(a0)
    ld a2, 128(a0)
    ld a3, 136(a0)
    ld a4, 144(a0)
    ld a5, 152(a0)
    ld a6, 160(a0)
    ld a7, 168(a0)
    ld s2, 176(a0)
    ld s3, 184(a0)
    ld s4, 192(a0)
    ld s5, 200(a0)
    ld s6, 208(a0)
    ld s7, 216(a0)
    ld s8, 224(a0)
    ld s9, 232(a0)
    ld s10, 240(a0)
    ld s11, 248(a0)
    ld t3, 256(a0)
    ld t4, 264(a0)
    ld t5, 272(a0)
    ld t6, 280(a0)

    # 回复用户的参数
    ld a0, 112(a0)
    
    # 返回用户态
    # usertrapret() 已经设置好了 sstatus 和 sepc
    sret