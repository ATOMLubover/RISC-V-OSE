# 工具链配置
TOOLCHAIN = riscv64-unknown-elf-
CC = $(TOOLCHAIN)gcc
LD = $(TOOLCHAIN)ld
OBJCOPY = $(TOOLCHAIN)objcopy

# 编译选项
CFLAGS = -Wall -O2 -fno-omit-frame-pointer -ggdb
CFLAGS += -march=rv64g -mabi=lp64d
CFLAGS += -mcmodel=medany -ffreestanding -nostdlib
CFLAGS += -Ikernel/

# 用户程序编译选项
USER_CFLAGS = -Wall -O2 -march=rv64g -mabi=lp64d -nostdlib -ffreestanding -Iuser/ -Ikernel/

# 源文件
KERNEL_SRCS = \
	kernel/entry.S \
	kernel/kernelvec.S \
	kernel/swtch.S \
	kernel/trampoline.S \
	kernel/start.c \
	kernel/uart.c \
	kernel/console.c \
	kernel/printf.c \
	kernel/kalloc.c \
	kernel/vm.c \
	kernel/riscv.c \
	kernel/trap.c \
	kernel/proc.c \
	kernel/syscall.c \
	kernel/kexec.c \
	kernel/bio.c \
	kernel/fs.c \
	kernel/file.c \
	kernel/log.c \
	kernel/virtio_disk.c \
	kernel/sysfile.c

# 用户程序对象文件（独立 ELF，不再嵌入内核）
INIT_OBJS = user/_start.o user/init.o user/usrsyscall.o

# 目标文件
OBJS = $(patsubst %.S,%.o,$(patsubst %.c,%.o,$(KERNEL_SRCS)))

# 默认目标
all: kernel.bin init.elf

# 编译规则
%.o: %.S
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

user/%.o: user/%.c
	$(CC) $(USER_CFLAGS) -c $< -o $@

user/%.o: user/%.S
	$(CC) $(USER_CFLAGS) -c $< -o $@

init.elf: $(INIT_OBJS)
	# Link user init ELF; use custom _start that initializes gp
	$(LD) -Ttext=0 -e _start -o $@ $^

# 默认目标
all: kernel.bin init.elf

# 链接内核
kernel.elf: $(OBJS) kernel.ld
	$(LD) -T kernel.ld -o $@ $(OBJS)

# 生成原始二进制
kernel.bin: kernel.elf
	$(OBJCOPY) -O binary $< $@

# 清理
clean:
	rm -f kernel.elf kernel.bin $(OBJS) init.elf user/_start.o user/init.o user/usrsyscall.o fs.img mkfs

# 运行QEMU
run: kernel.bin fs.img
	qemu-system-riscv64 -machine virt -bios none \
		-kernel kernel.bin \
		-m 256M \
		-nographic \
		-global virtio-mmio.force-legacy=false \
		-drive file=fs.img,if=none,format=raw,id=x0 \
		-device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0

mkfs: mkfs.c
	gcc -Werror -Wall -o mkfs mkfs.c

fs.img: mkfs init.elf
	./mkfs fs.img init.elf

.PHONY: fs
fs:
	$(MAKE) clean && $(MAKE) kernel.bin init.elf fs.img && $(MAKE) run

