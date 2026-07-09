# =============================================================================
# NyxOS Kernel - Master Build System
# Copyright (c) 2024 NyxOS Contributors
# SPDX-License-Identifier: MIT
#
# Usage:
#   make ARCH=x86_64 all          # Build for x86_64
#   make ARCH=arm64 all           # Build for ARM64
#   make ARCH=x86_64 qemu         # Run in QEMU
#   make ARCH=x86_64 image        # Create bootable image
#   make ARCH=x86_64 clean        # Clean build artifacts
#   make help                     # Show all targets
# =============================================================================

# Project information
PROJECT         := mrorr-os
KERNEL_NAME     := nyxos-kernel
VERSION         := 0.1.0-alpha

# Architecture selection (default: x86_64)
ARCH            ?= x86_64

# Cross-compilation prefix
CROSS_COMPILE   ?=

# Build directory
BUILD_DIR       := build/$(ARCH)
OBJ_DIR         := $(BUILD_DIR)/obj
BIN_DIR         := $(BUILD_DIR)/bin
ISO_DIR         := $(BUILD_DIR)/iso

# Toolchain detection
ifeq ($(ARCH),x86_64)
    CC          := $(CROSS_COMPILE)gcc
    AS          := nasm
    LD          := $(CROSS_COMPILE)ld
    OBJCOPY     := $(CROSS_COMPILE)objcopy
    AR          := $(CROSS_COMPILE)ar
    QEMU        := qemu-system-x86_64
    ARCH_DIR    := arch/x86_64
    ARCH_FLAGS  := -m64 -mno-red-zone -mno-mmx -mno-sse -mno-sse2
    LD_FLAGS    := -m elf_x86_64
    AS_FLAGS    := -f elf64
    QEMU_FLAGS  := -m 256M -serial stdio -no-reboot
    ISO_TOOL    := grub-mkrescue
endif

ifeq ($(ARCH),x86)
    CC          := $(CROSS_COMPILE)gcc
    AS          := nasm
    LD          := $(CROSS_COMPILE)ld
    OBJCOPY     := $(CROSS_COMPILE)objcopy
    AR          := $(CROSS_COMPILE)ar
    QEMU        := qemu-system-i386
    ARCH_DIR    := arch/x86
    ARCH_FLAGS  := -m32 -mno-red-zone -mno-mmx -mno-sse -mno-sse2
    LD_FLAGS    := -m elf_i386
    AS_FLAGS    := -f elf32
    QEMU_FLAGS  := -m 128M -serial stdio -no-reboot
    ISO_TOOL    := grub-mkrescue
endif

ifeq ($(ARCH),arm64)
    CC          := $(CROSS_COMPILE)gcc
    AS          := $(CROSS_COMPILE)as
    LD          := $(CROSS_COMPILE)ld
    OBJCOPY     := $(CROSS_COMPILE)objcopy
    AR          := $(CROSS_COMPILE)ar
    QEMU        := qemu-system-aarch64
    ARCH_DIR    := arch/arm64
    ARCH_FLAGS  := -mcpu=cortex-a53 -mgeneral-regs-only
    LD_FLAGS    :=
    AS_FLAGS    := -mcpu=cortex-a53
    QEMU_FLAGS  := -M virt -cpu cortex-a53 -m 256M -serial stdio -no-reboot
    ISO_TOOL    :=
endif

ifeq ($(ARCH),armv7)
    CC          := $(CROSS_COMPILE)gcc
    AS          := $(CROSS_COMPILE)as
    LD          := $(CROSS_COMPILE)ld
    OBJCOPY     := $(CROSS_COMPILE)objcopy
    AR          := $(CROSS_COMPILE)ar
    QEMU        := qemu-system-arm
    ARCH_DIR    := arch/armv7
    ARCH_FLAGS  := -mcpu=cortex-a15 -mthumb -mgeneral-regs-only
    LD_FLAGS    :=
    AS_FLAGS    := -mcpu=cortex-a15
    QEMU_FLAGS  := -M virt -cpu cortex-a15 -m 128M -serial stdio -no-reboot
    ISO_TOOL    :=
endif

# Compiler flags
CFLAGS          := -std=c11 -ffreestanding -fno-builtin -fno-stack-protector \
                   -fno-pic -fno-pie -nostdlib -nostdinc \
                   -Wall -Wextra -Werror=implicit-function-declaration \
                   -Wno-unused-parameter -Wno-unused-variable \
                   -O2 -g \
                   $(ARCH_FLAGS) \
                   -I include

# Debug build
ifdef DEBUG
    CFLAGS      += -DDEBUG -O0 -g3
endif

# Linker flags
LDFLAGS         := $(LD_FLAGS) -nostdlib -T $(ARCH_DIR)/linker.ld

# Source files
KERNEL_C_SRCS   := kernel/main.c \
                   kernel/mm/pmm.c \
                   kernel/mm/vmm.c \
                   kernel/sched/scheduler.c \
                   kernel/panic.c \
                   kernel/syscall.c \
                   kernel/ipc/pipe.c \
                   kernel/ipc/signal.c \
                   kernel/ipc/semaphore.c

DRIVER_C_SRCS   := drivers/video/vga.c \
                   drivers/video/vesa.c \
                   drivers/video/fbdev.c \
                   drivers/input/ps2_kbd.c \
                   drivers/input/ps2_mouse.c \
                   drivers/input/usb_hid.c \
                   drivers/storage/ata.c \
                   drivers/storage/sata.c \
                   drivers/storage/nvme.c \
                   drivers/storage/sdcard.c \
                   drivers/net/rtl8139.c \
                   drivers/net/virtio_net.c \
                   drivers/net/eth_core.c \
                   drivers/uart/uart_x86.c \
                   drivers/uart/uart_arm.c

FS_C_SRCS       := fs/vfs.c \
                   fs/mrorrfs/mrorrfs.c \
                   fs/fat32/fat32.c \
                   fs/ext2/ext2.c \
                   fs/iso9660/iso9660.c

SHELL_C_SRCS    := shell/mrorr_shell.c \
                   shell/builtins.c \
                   shell/parser.c \
                   shell/scripting.c

PKG_C_SRCS      := pkg/mrorr_pkg.c \
                   pkg/resolver.c \
                   pkg/repo.c

LIBC_C_SRCS     := libc/string.c \
                   libc/stdio.c \
                   libc/stdlib.c \
                   libc/math.c \
                   libc/syscall_wrappers.c

ALL_C_SRCS      := $(KERNEL_C_SRCS) $(DRIVER_C_SRCS) $(FS_C_SRCS) \
                   $(SHELL_C_SRCS) $(PKG_C_SRCS) $(LIBC_C_SRCS)

# Assembly sources (architecture-specific)
ifeq ($(ARCH),x86_64)
    ASM_SRCS    := arch/x86_64/boot/boot.asm
    ASM_OBJS    := $(patsubst %.asm,$(OBJ_DIR)/%.o,$(ASM_SRCS))
endif

ifeq ($(ARCH),arm64)
    ASM_SRCS    := arch/arm64/boot/boot.S
    ASM_OBJS    := $(patsubst %.S,$(OBJ_DIR)/%.o,$(ASM_SRCS))
endif

# Object files
C_OBJS          := $(patsubst %.c,$(OBJ_DIR)/%.o,$(ALL_C_SRCS))
ALL_OBJS        := $(ASM_OBJS) $(C_OBJS)

# Kernel binary
KERNEL_BIN      := $(BIN_DIR)/$(KERNEL_NAME).bin
KERNEL_ELF      := $(BIN_DIR)/$(KERNEL_NAME).elf
KERNEL_ISO      := $(BIN_DIR)/$(PROJECT)-$(VERSION)-$(ARCH).iso
KERNEL_IMG      := $(BIN_DIR)/$(PROJECT)-$(VERSION)-$(ARCH).img

# =============================================================================
# Targets
# =============================================================================

.PHONY: all clean qemu image install help dirs check-toolchain

# Default target
all: dirs $(KERNEL_ELF) $(KERNEL_BIN)
	@echo ""
	@echo "╔══════════════════════════════════════════════╗"
	@echo "║  mrorr OS v$(VERSION) - Build Complete    ║"
	@echo "║  Architecture: $(ARCH)                         ║"
	@echo "║  Kernel: $(KERNEL_ELF)  ║"
	@echo "╚══════════════════════════════════════════════╝"

# Create build directories
dirs:
	@mkdir -p $(OBJ_DIR)/arch/x86_64/boot
	@mkdir -p $(OBJ_DIR)/arch/arm64/boot
	@mkdir -p $(OBJ_DIR)/kernel/mm
	@mkdir -p $(OBJ_DIR)/kernel/sched
	@mkdir -p $(OBJ_DIR)/kernel/ipc
	@mkdir -p $(OBJ_DIR)/drivers/video
	@mkdir -p $(OBJ_DIR)/drivers/input
	@mkdir -p $(OBJ_DIR)/drivers/storage
	@mkdir -p $(OBJ_DIR)/drivers/net
	@mkdir -p $(OBJ_DIR)/drivers/uart
	@mkdir -p $(OBJ_DIR)/fs/mrorrfs
	@mkdir -p $(OBJ_DIR)/fs/fat32
	@mkdir -p $(OBJ_DIR)/fs/ext2
	@mkdir -p $(OBJ_DIR)/fs/iso9660
	@mkdir -p $(OBJ_DIR)/shell
	@mkdir -p $(OBJ_DIR)/pkg
	@mkdir -p $(OBJ_DIR)/libc
	@mkdir -p $(BIN_DIR)
	@mkdir -p $(ISO_DIR)/boot/grub

# Compile C source files
$(OBJ_DIR)/%.o: %.c
	@echo "  CC    $<"
	@$(CC) $(CFLAGS) -c $< -o $@

# Assemble NASM files (x86)
$(OBJ_DIR)/%.o: %.asm
	@echo "  AS    $<"
	@$(AS) $(AS_FLAGS) $< -o $@

# Assemble GAS files (ARM)
$(OBJ_DIR)/%.o: %.S
	@echo "  AS    $<"
	@$(CC) $(CFLAGS) -c $< -o $@

# Link kernel ELF
$(KERNEL_ELF): $(ALL_OBJS) $(ARCH_DIR)/linker.ld
	@echo "  LD    $@"
	@$(LD) $(LDFLAGS) -o $@ $(ALL_OBJS)

# Create flat binary
$(KERNEL_BIN): $(KERNEL_ELF)
	@echo "  BIN   $@"
	@$(OBJCOPY) -O binary $< $@

# Create bootable ISO (x86_64/x86 only)
image: all
ifeq ($(ARCH),x86_64)
	@echo "  ISO   Creating bootable ISO..."
	@cp $(KERNEL_ELF) $(ISO_DIR)/boot/$(KERNEL_NAME).elf
	@echo 'set timeout=3' > $(ISO_DIR)/boot/grub/grub.cfg
	@echo 'set default=0' >> $(ISO_DIR)/boot/grub/grub.cfg
	@echo '' >> $(ISO_DIR)/boot/grub/grub.cfg
	@echo 'menuentry "mrorr OS $(VERSION)" {' >> $(ISO_DIR)/boot/grub/grub.cfg
	@echo '    multiboot2 /boot/$(KERNEL_NAME).elf' >> $(ISO_DIR)/boot/grub/grub.cfg
	@echo '    boot' >> $(ISO_DIR)/boot/grub/grub.cfg
	@echo '}' >> $(ISO_DIR)/boot/grub/grub.cfg
	@$(ISO_TOOL) -o $(KERNEL_ISO) $(ISO_DIR) 2>/dev/null || \
		echo "  [WARN] grub-mkrescue not found, ISO not created"
	@echo "  ISO   $(KERNEL_ISO)"
else
	@echo "  IMG   Creating disk image..."
	@dd if=/dev/zero of=$(KERNEL_IMG) bs=1M count=64 2>/dev/null
	@echo "  IMG   $(KERNEL_IMG)"
endif

# Run in QEMU
qemu: image
ifeq ($(ARCH),x86_64)
	@echo "  QEMU  Starting x86_64 VM..."
	$(QEMU) $(QEMU_FLAGS) \
		-cdrom $(KERNEL_ISO) \
		-vga std \
		-display sdl
else ifeq ($(ARCH),x86)
	@echo "  QEMU  Starting x86 VM..."
	$(QEMU) $(QEMU_FLAGS) \
		-cdrom $(KERNEL_ISO)
else ifeq ($(ARCH),arm64)
	@echo "  QEMU  Starting ARM64 VM..."
	$(QEMU) $(QEMU_FLAGS) \
		-kernel $(KERNEL_ELF) \
		-nographic
else ifeq ($(ARCH),armv7)
	@echo "  QEMU  Starting ARMv7 VM..."
	$(QEMU) $(QEMU_FLAGS) \
		-kernel $(KERNEL_ELF) \
		-nographic
endif

# Run QEMU in debug mode (GDB)
qemu-debug: image
	$(QEMU) $(QEMU_FLAGS) -s -S \
		-cdrom $(KERNEL_ISO)

# Run QEMU headless (no GUI)
qemu-nographic: image
	$(QEMU) $(QEMU_FLAGS) \
		-kernel $(KERNEL_ELF) \
		-nographic

# Install to device
install: all
ifdef DEV
	@echo "  INSTALL Writing to $(DEV)..."
	@dd if=$(KERNEL_BIN) of=$(DEV) bs=512 status=progress
	@echo "  INSTALL Complete"
else
	@echo "Error: specify device with DEV=/dev/sdX"
	@exit 1
endif

# Check toolchain availability
check-toolchain:
	@echo "Checking toolchain for $(ARCH)..."
	@which $(CC) >/dev/null 2>&1 && echo "  [OK] $(CC)" || echo "  [MISSING] $(CC)"
	@which $(LD) >/dev/null 2>&1 && echo "  [OK] $(LD)" || echo "  [MISSING] $(LD)"
	@which $(AS) >/dev/null 2>&1 && echo "  [OK] $(AS)" || echo "  [MISSING] $(AS)"
	@which $(OBJCOPY) >/dev/null 2>&1 && echo "  [OK] $(OBJCOPY)" || echo "  [MISSING] $(OBJCOPY)"
	@which $(QEMU) >/dev/null 2>&1 && echo "  [OK] $(QEMU)" || echo "  [MISSING] $(QEMU)"

# Clean build artifacts
clean:
	@echo "  CLEAN $(BUILD_DIR)"
	@rm -rf $(BUILD_DIR)

# Clean all architectures
clean-all:
	@echo "  CLEAN all builds"
	@rm -rf build/

# Generate compile_commands.json for IDE support
compile-commands:
	@echo "[" > compile_commands.json
	@for f in $(ALL_C_SRCS); do \
		echo "  {\"directory\": \"$$(pwd)\", \"file\": \"$$f\", \"command\": \"$(CC) $(CFLAGS) -c $$f\"}," >> compile_commands.json; \
	done
	@echo "]" >> compile_commands.json

# Run tests
test: all
	@echo "Running kernel tests..."
	@bash tools/boot_test.sh $(ARCH) $(KERNEL_ELF)

# Show help
help:
	@echo ""
	@echo "mrorr OS Build System"
	@echo "══════════════════════════════════════════════"
	@echo ""
	@echo "Targets:"
	@echo "  all            Build kernel (default)"
	@echo "  image          Create bootable ISO/image"
	@echo "  qemu           Run in QEMU emulator"
	@echo "  qemu-debug     Run QEMU with GDB server"
	@echo "  qemu-nographic Run QEMU headless"
	@echo "  install        Install to device (DEV=/dev/sdX)"
	@echo "  clean          Clean build artifacts"
	@echo "  clean-all      Clean all architectures"
	@echo "  check-toolchain Verify toolchain availability"
	@echo "  test           Run boot tests"
	@echo "  help           Show this help"
	@echo ""
	@echo "Variables:"
	@echo "  ARCH           Target architecture (x86_64, x86, arm64, armv7)"
	@echo "  CROSS_COMPILE  Cross-compiler prefix"
	@echo "  DEBUG          Enable debug build (DEBUG=1)"
	@echo "  DEV            Target device for install"
	@echo ""
	@echo "Examples:"
	@echo "  make ARCH=x86_64 all"
	@echo "  make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- all"
	@echo "  make ARCH=armv7 CROSS_COMPILE=arm-linux-gnueabihf- all"
	@echo "  make ARCH=x86_64 DEBUG=1 qemu"
	@echo "  make ARCH=x86_64 image"
	@echo "  make ARCH=x86_64 install DEV=/dev/sdX"
	@echo ""

# Dependency tracking (auto-generated)
-include $(ALL_OBJS:.o=.d)

# Generate dependency files
$(OBJ_DIR)/%.d: %.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -MM -MT $(@:.d=.o) $< > $@
