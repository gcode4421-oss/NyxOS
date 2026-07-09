# mrorr OS (NyxOS Kernel)

<div align="center">

**A modern, MS-DOS inspired operating system with a hybrid microkernel architecture**

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![Version](https://img.shields.io/badge/version-0.1.0--alpha-orange)
![Architectures](https://img.shields.io/badge/arch-x86__64%20|%20ARM64%20|%20ARMv7-green)

</div>

---

## Overview

**mrorr OS** is a from-scratch operating system kernel that combines the nostalgic feel of MS-DOS with modern multitasking underneath. Built with a **hybrid microkernel** architecture, it delivers monolithic performance with microkernel stability.

### Key Features

- 🖥️ **MS-DOS Compatible Shell** — `C:\>` prompt with DIR, CD, COPY, TYPE commands
- 🚀 **Modern Multitasking** — CFS-lite preemptive scheduler underneath the DOS facade
- 📦 **Built-in Package Manager** — `mrorr install/remove/update` with `.mpkg` format
- 🎮 **Gaming Support** — Low-latency mode, framebuffer access, USB gamepad support
- 🗂️ **Dual Path Support** — Both `C:\DIR\FILE` and `/unix/style` paths work
- 💾 **Memory Efficient** — < 200MB RAM total budget at idle
- 🔧 **Multi-Architecture** — x86_64, x86, ARM64, ARMv7

## Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                    User Applications                        │
├─────────────────────────────────────────────────────────────┤
│  mrorr-shell  │  mrorr Package Manager  │  DOS Compat Layer │
├─────────────────────────────────────────────────────────────┤
│                    System Call Interface                    │
│              (int 0x80 / SYSCALL / SVC)                    │
├─────────────────────────────────────────────────────────────┤
│                    NyxOS Kernel Core                        │
│  ┌──────────┬──────────┬──────────┬──────────┬──────────┐  │
│  │Scheduler │   VMM    │   PMM    │   VFS    │   IPC    │  │
│  │ (CFS)    │ (Paging) │ (Buddy)  │          │          │  │
│  └──────────┴──────────┴──────────┴──────────┴──────────┘  │
├─────────────────────────────────────────────────────────────┤
│                    Driver Subsystem                         │
│  VGA │ PS/2 │ ATA/SATA │ NVMe │ USB │ Network │ UART     │
├─────────────────────────────────────────────────────────────┤
│              Hardware Abstraction Layer                     │
│          x86_64  │  x86  │  ARM64  │  ARMv7               │
└─────────────────────────────────────────────────────────────┘
```

## Quick Start

### Prerequisites

```bash
# Debian/Ubuntu
sudo apt install build-essential nasm qemu-system-x86 \
                 grub-pc-bin grub-common xorriso

# For ARM64 cross-compilation
sudo apt install gcc-aarch64-linux-gnu qemu-system-arm

# For ARMv7 cross-compilation
sudo apt install gcc-arm-linux-gnueabihf
```

### Build & Run

```bash
# Build for x86_64 (default)
make ARCH=x86_64 all

# Create bootable ISO
make ARCH=x86_64 image

# Run in QEMU
make ARCH=x86_64 qemu

# Or use the one-command build script
./build.sh build
./build.sh qemu
```

### Build for Other Architectures

```bash
# ARM64
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- all
make ARCH=arm64 qemu

# ARMv7
make ARCH=armv7 CROSS_COMPILE=arm-linux-gnueabihf- all
make ARCH=armv7 qemu

# x86 (32-bit)
make ARCH=x86 all
```

### Install to Real Hardware

```bash
# WARNING: This will overwrite the target device!
make ARCH=x86_64 install DEV=/dev/sdX
```

## Project Structure

```
mrorr-os/
├── arch/                       # Architecture-specific code
│   ├── x86_64/
│   │   ├── boot/boot.asm       # Multiboot2 bootloader (NASM)
│   │   ├── mm/                 # x86_64 paging, GDT, IDT
│   │   ├── cpu/                # CPUID, MSR, FPU
│   │   └── linker.ld           # Linker script (higher-half)
│   ├── arm64/
│   │   ├── boot/boot.S         # U-Boot/UEFI boot entry (GAS)
│   │   ├── mm/                 # AArch64 translation tables
│   │   └── linker.ld
│   ├── armv7/
│   └── arm32/
│
├── kernel/                     # Core kernel
│   ├── main.c                  # kmain() entry point
│   ├── panic.c                 # Kernel panic handler
│   ├── syscall.c               # System call dispatcher
│   ├── sched/
│   │   ├── scheduler.c         # CFS-lite scheduler
│   │   ├── process.c           # PCB management
│   │   └── thread.c            # Kernel threads
│   ├── mm/
│   │   ├── pmm.c               # Buddy allocator (physical)
│   │   ├── vmm.c               # Virtual memory + heap
│   │   ├── heap.c              # Slab + dlmalloc hybrid
│   │   └── slab.c              # Slab allocator
│   └── ipc/
│       ├── pipe.c              # Unix pipes
│       ├── signal.c            # POSIX signals
│       └── semaphore.c         # Counting semaphores
│
├── drivers/                    # Device drivers
│   ├── video/
│   │   ├── vga.c               # VGA text mode (80x25)
│   │   ├── vesa.c              # VESA framebuffer
│   │   └── fbdev.c             # Generic framebuffer
│   ├── input/
│   │   ├── ps2_kbd.c           # PS/2 keyboard
│   │   ├── ps2_mouse.c         # PS/2 mouse
│   │   └── usb_hid.c           # USB HID devices
│   ├── storage/
│   │   ├── ata.c               # ATA/IDE (PIO mode)
│   │   ├── sata.c              # AHCI SATA
│   │   ├── nvme.c              # NVMe
│   │   └── sdcard.c            # SD/MMC (ARM)
│   ├── net/
│   │   ├── rtl8139.c           # Realtek RTL8139
│   │   ├── virtio_net.c        # VirtIO network
│   │   └── eth_core.c          # Ethernet core
│   └── uart/
│       ├── uart_x86.c          # 16550 UART (x86)
│       └── uart_arm.c          # PL011 UART (ARM)
│
├── fs/                         # Filesystems
│   ├── vfs.c                   # VFS abstraction layer
│   ├── mrorrfs/mrorrfs.c       # Native filesystem (FAT32 compat)
│   ├── fat32/fat32.c           # FAT16/FAT32
│   ├── ext2/ext2.c             # ext2 (read-only)
│   └── iso9660/iso9660.c       # ISO 9660 (CD-ROM)
│
├── shell/                      # mrorr-shell
│   ├── mrorr_shell.c           # Shell main loop
│   ├── builtins.c              # Built-in commands
│   ├── parser.c                # Command parser
│   └── scripting.c             # .msh script engine
│
├── pkg/                        # mrorr Package Manager
│   ├── mrorr_pkg.c             # Package manager core
│   ├── resolver.c              # Dependency resolver
│   ├── repo.c                  # Repository handler
│   └── mpkg_format.h           # .mpkg format specification
│
├── libc/                       # Kernel C library
│   ├── string.c                # String/memory functions
│   ├── stdio.c                 # Formatted I/O
│   ├── stdlib.c                # General utilities
│   ├── math.c                  # Math functions
│   └── syscall_wrappers.c      # Syscall wrappers
│
├── include/                    # Public headers
│   ├── kernel.h                # Main kernel header
│   ├── types.h                 # Type definitions
│   └── arch.h                  # Architecture abstraction
│
├── tools/                      # Build tools
│   ├── cross-compile.sh        # Toolchain setup
│   ├── mkmpkg                  # Package builder
│   ├── mkimage                 # Disk image creator
│   └── boot_test.sh            # Automated boot tests
│
├── Makefile                    # Master build system
├── build.sh                    # One-command build script
├── CMakeLists.txt              # CMake alternative
└── README.md                   # This file
```

## Shell Commands

### DOS Commands
| Command | Description |
|---------|-------------|
| `HELP` | Display help |
| `DIR` | List directory |
| `CD` | Change directory |
| `COPY` | Copy files |
| `DEL` | Delete files |
| `TYPE` | Display file contents |
| `MKDIR` | Create directory |
| `REN` | Rename files |
| `VER` | OS version |
| `DATE` | Current date |
| `TIME` | Current time |
| `ECHO` | Display message |
| `SET` | Environment variables |
| `CLS` | Clear screen |

### Unix Commands
| Command | Description |
|---------|-------------|
| `ls` | List directory (detailed) |
| `cat` | Display file contents |
| `grep` | Search patterns |
| `ps` | List processes |
| `kill` | Terminate process |
| `free` | Memory usage |
| `uptime` | System uptime |
| `uname` | System info |

### Package Manager
```
C:\> mrorr install vim
C:\> mrorr remove vim
C:\> mrorr update
C:\> mrorr upgrade
C:\> mrorr search editor
C:\> mrorr list
```

## Memory Budget

| Component | RAM Budget |
|-----------|-----------|
| Kernel core | ≤ 16 MB |
| VFS + Filesystem | ≤ 8 MB |
| Driver subsystem | ≤ 16 MB |
| Shell + builtins | ≤ 4 MB |
| Package manager | ≤ 8 MB |
| Network stack | ≤ 16 MB |
| Page/slab allocators | ≤ 8 MB |
| Kernel stacks | ≤ 16 MB |
| Buffer/cache pool | ≤ 32 MB |
| **Total Kernel** | **≤ 124 MB** |
| User space reserve | ≤ 76 MB |
| **Grand Total** | **< 200 MB** |

## Boot Sequence

```
[BIOS/UEFI] → [GRUB2/Multiboot2] → [boot.asm/boot.S]
    ↓
1. CPU detection (CPUID / MIDR_EL1)
2. Mode transition (Real → Protected → Long Mode / EL3 → EL1)
3. Page table setup (4-level / AArch64 TTBR)
4. GDT/IDT or Vector Table init
5. PMM init (buddy allocator)
6. VMM init (virtual memory)
7. Heap init (slab allocator)
8. IRQ/Timer init (1ms resolution)
9. Driver initialization
10. VFS mount root filesystem
11. Shell launch

mrorr OS v0.1.0-alpha [x86_64]
RAM: 4096MB | CPU: Intel Core i7
────────────────────────────────
Welcome to mrorr OS!
Type 'help' for commands

C:\> _
```

## Coding Standards

- **Language**: C11 + Assembly (AT&T syntax for x86, GAS for ARM)
- **Style**: Linux kernel style (tabs, 80-char lines)
- **No C++** in kernel core
- **Every function** documented with comments
- **No dynamic memory** in interrupt handlers
- **Spinlocks** for SMP safety
- **Testing**: QEMU for all architectures

## Gaming Support

- ✅ Direct framebuffer access
- ✅ 1ms timer resolution
- ✅ Low-latency scheduler mode (`gaming on`)
- ✅ USB HID gamepad support
- ✅ PC Speaker + AC97 audio
- 🔄 Software OpenGL rasterizer (planned)
- 🔄 DOS game compatibility layer (planned)

## License

MIT License - see [LICENSE](LICENSE) for details.

## Contributing

Contributions are welcome! Please:
1. Follow the coding standards above
2. Test on QEMU before submitting
3. Document all public functions
4. Keep the memory budget in mind

## Acknowledgments

- OSDev Wiki (wiki.osdev.org)
- Linux kernel (architecture inspiration)
- FreeDOS (DOS compatibility reference)
- The OS development community

---

<div align="center">

**Built with ❤️ and assembly language**

`make ARCH=x86_64 && make ARCH=x86_64 qemu`

</div>
