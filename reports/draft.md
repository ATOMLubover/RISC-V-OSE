**Filesystem Design — Draft Summary**

- **Scope & Context:** 总结覆盖自 commit `c30162b9739b0da03b612152cc25a150bc450da3`（不含）之后的所有与文件系统（fs）相关的开发与修复工作。目标是把实施细节、设计取舍、关键 bug 与修复、以及验证结果以便于写入最终报告或用于答辩。

- **总体设计目标:**
  - 在 xv6 风格的单线程 RISC-V OS 上实现可靠的文件系统修改，加入用户态的文件读写系统调用，并使用写前日志（WAL）保证元数据一致性与崩溃恢复。
  - 保持实现尽量简单、与现有 codebase 风格一致，同时修复在实现过程中暴露出来的内核/工具链 bug（如 mkfs、vm、copy_k2u 等）。

**一、磁盘与在盘布局（简述）**
- 采用 xv6 近似布局：
  - Block 0: boot
  - Block 1: superblock
  - Block 2..(1+LOGBLOCKS): log 区（LOGBLOCKS = 30）
  - inode blocks, bitmap, data blocks 随后排列
- 注意：mkfs 必须在位图中把所有元数据块（boot、super、log、inode、bitmap）标为已占用，避免 alloc_block 分配这些块为文件数据（这是一个关键 bug 修复点）。

**二、写前日志（WAL）设计要点**
- 目的：在写入磁盘前先将要修改的 block 记录到 log 中，事务提交时把 log 内容写回磁盘并安装（install_trans）。这样崩溃恢复时可以通过 log 恢复一致性。
- 关键结构与函数（在 `kernel/log.c` / `kernel/log.h`）:
  - `log_init()`：初始化日志结构
  - `begin_op()` / `end_op()`：事务边界（计数未完成操作），保证在 commit 阶段写入一致
  - `log_write(struct buf*)`：向日志注册对某个缓冲区的修改（不直接写数据到磁盘数据区）
  - `commit_transaction()` / `write_log()` / `install_trans()`：完成写入/安装过程
- 事务计数与并发：为简化实现（单线程内核），通过计数器管理并发事务，确保在 commit 时不会与新事务冲突。

**三、内核层的接口改动（syscalls 与文件操作）**
- 新增用户态系统调用：`sys_open`, `sys_read`, `sys_write`, `sys_close`（用户端封装在 `user/usrsyscall.c` / 头文件）。
- 内核接口实现位于 `kernel/sysfile.c`：
  - 将原先 stack 上大缓冲区移到静态全局（如 `sysfile_buf[BSIZE]`），避免 8KB 内核栈溢出（原来在 `sys_read/sys_write` 与 `load_segment` 中有 4KB 的局部数组，导致 kmem.head corruption）。
  - 保证 syscall 的参数顺序正确（a0=fd, a1=buf, a2=n），修正了之前的 `argint/argaddr` 索引错误。
  - 在合适位置使用 `begin_op()` / `end_op()` 来包裹可能会触发磁盘分配或写入的操作（例如 `open`/`create`/`write` 路径），避免事务计数不平衡。

**四、文件内部与元数据读写（`kernel/file.c`, `kernel/fs.c`）**
- 读操作：`read_file` 在内部可能需要调用 `bmap()`（这在某些实现中会分配块），因此对读操作也需要小心事务边界。已在需要的路径上添加 `begin_op()` / `end_op()`。
- 写与元数据修改：
  - 把所有直接写入磁盘数据区的路径由原来的 `buf_write()` 替换为 `log_write()`，以便把修改先记录到 WAL（见 `fs.c` 中的 `alloc_block`, `free_block`, `inode_update`, `bmap`, `write_inode` 等）。
  - commit 时 `write_log()` 将日志写到 log 区，再通过 `install_trans()` 将修改写入数据区，最后清理日志头。

**五、mkfs 与位图初始化（关键修复）**
- 问题描述：mkfs 之前设置 `freeblock = nmeta`（表示数据块开始索引），但没有在位图（bitmap）中把 0..(nmeta-1) 标记为已占用。结果 `alloc_block()` 会扫描并分配这些元数据块作为用户数据块，导致文件数据覆盖 superblock 或 log 区，出现“写了但读出全 0”或 kmem 崩溃等严重问题。
- 修复措施：在 `mkfs.c` 中添加循环 `for (i = 0; i < nmeta; i++) balloc_mark(i);`，把所有元数据块标为已占用。

**六、虚拟内存与数据拷贝相关修复**
- 修复 `copy_k2u` / `copy_u2k` 中指针推进的 bug：原实现拷贝 n 字节后把指针推进到 `va0 + PAGE_SIZE`（错误），应推进为 `dst = dst + n`。该 bug 会导致数据落在错误的地址，表现为读写数据错位或读取垃圾。
- 因为内核栈限制，把 `load_segment` 使用的页面大小缓冲区也移到静态 `vm_load_buf[PAGE_SIZE]`，避免栈溢出。

**七、调试、测试与验证**
- 编写用户测试程序 `user/init.c`：创建 `/testfile.txt`，写入字符串 "Hello, RISC-V OS File System!\n"，关闭、重新打开并读取以验证读写一致性。
- 常见测试命令：
  ```bash
  make clean && make fs
  ```
  `make fs` 会构建内核并生成文件系统镜像并运行测试，成功时打印 `SUCCESS: Data matches!`。
- 在开发过程中加入了若干短期调试输出（如 `read_inode` 首块打印、`sys_read` 首次打印等），在验证完成后已清理以避免噪音。

**八、设计权衡与注意点**
- WAL 实现：为保证一致性，选择把所有对磁盘上可变块的写操作通过 `log_write()` 注册，再在事务结束时统一提交。优点是实现崩溃恢复和简单的事务边界；缺点是增加了写路径的复杂度与额外写入（log 区）。对于单线程 / 低并发教学内核是可接受的权衡。
- 事务边界管理：不得混淆 `begin_op/end_op` 的调用层级（例如不得在 `create()` 内部和 `sys_open()` 外部重复管理），否则会出现 `outstanding < 0` 等计数失衡 panic。
- 内核栈限制：因为内核栈只有 8KB，所有大缓冲区必须避免放在栈上；常见办法是使用静态或分配页来保存大数据。

**九、后续建议（可选）**
- 增加单元/回归测试：把 `user/init.c` 的测试场景加入 CI 或自动化脚本，确保 mkfs、log、读写、事务在回归时不被破坏。
- 提炼 WAL 接口：把 `log_write()` 的接口与 `buf` 管理做更明确的契约（例如，记录哪些字段会被修改，避免重复注册同一 buf）。
- 性能优化：当前实现写每个事务会写入 log 区并安装，后续可考虑合并小事务或延迟写入以减少 I/O。

-- END DRAFT --
