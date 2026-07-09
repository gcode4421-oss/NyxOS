#!/bin/bash
# =============================================================================
# NyxOS - Cross-Compilation Toolchain Setup
# Installs required cross-compilers for all target architectures
# =============================================================================

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
CYAN='\033[0;36m'
NC='\033[0m'

echo -e "${CYAN}"
echo "  NyxOS Cross-Compilation Toolchain Setup"
echo "  ═══════════════════════════════════════"
echo -e "${NC}"

# Detect package manager
if command -v apt >/dev/null 2>&1; then
    PKG="apt"
    INSTALL="sudo apt install -y"
elif command -v dnf >/dev/null 2>&1; then
    PKG="dnf"
    INSTALL="sudo dnf install -y"
elif command -v pacman >/dev/null 2>&1; then
    PKG="pacman"
    INSTALL="sudo pacman -S --noconfirm"
else
    echo -e "${RED}Error: No supported package manager found${NC}"
    echo "Supported: apt (Debian/Ubuntu), dnf (Fedora), pacman (Arch)"
    exit 1
fi

echo "  Package manager: ${PKG}"
echo ""

install_x86_64() {
    echo -e "${CYAN}[INSTALL] x86_64 toolchain${NC}"

    case "$PKG" in
        apt)
            $INSTALL build-essential nasm qemu-system-x86 \
                     grub-pc-bin grub-common xorriso mtools
            ;;
        dnf)
            $INSTALL gcc gcc-c++ make nasm qemu-system-x86 \
                     grub2-tools-extra xorriso mtools
            ;;
        pacman)
            $INSTALL base-devel nasm qemu-system-x86 \
                     grub xorriso mtools
            ;;
    esac

    echo -e "${GREEN}  [OK] x86_64 toolchain installed${NC}"
}

install_arm64() {
    echo -e "${CYAN}[INSTALL] ARM64 (aarch64) toolchain${NC}"

    case "$PKG" in
        apt)
            $INSTALL gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
                     qemu-system-arm
            ;;
        dnf)
            $INSTALL gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu \
                     qemu-system-aarch64
            ;;
        pacman)
            $INSTALL aarch64-linux-gnu-gcc aarch64-linux-gnu-binutils \
                     qemu-system-aarch64
            ;;
    esac

    echo -e "${GREEN}  [OK] ARM64 toolchain installed${NC}"
}

install_armv7() {
    echo -e "${CYAN}[INSTALL] ARMv7 toolchain${NC}"

    case "$PKG" in
        apt)
            $INSTALL gcc-arm-linux-gnueabihf binutils-arm-linux-gnueabihf \
                     qemu-system-arm
            ;;
        dnf)
            $INSTALL gcc-arm-linux-gnu binutils-arm-linux-gnu \
                     qemu-system-arm
            ;;
        pacman)
            $INSTALL arm-linux-gnueabihf-gcc arm-linux-gnueabihf-binutils \
                     qemu-system-arm
            ;;
    esac

    echo -e "${GREEN}  [OK] ARMv7 toolchain installed${NC}"
}

install_common() {
    echo -e "${CYAN}[INSTALL] Common tools${NC}"

    case "$PKG" in
        apt)
            $INSTALL git make cmake clang llvm gdb
            ;;
        dnf)
            $INSTALL git make cmake clang llvm gdb
            ;;
        pacman)
            $INSTALL git make cmake clang llvm gdb
            ;;
    esac

    echo -e "${GREEN}  [OK] Common tools installed${NC}"
}

# Parse arguments
ACTION="${1:-help}"

case "$ACTION" in
    --install-all)
        install_common
        install_x86_64
        install_arm64
        install_armv7
        echo ""
        echo -e "${GREEN}All toolchains installed!${NC}"
        echo "You can now build with: make ARCH=<arch> all"
        ;;
    --install-x86_64)
        install_common
        install_x86_64
        ;;
    --install-arm64)
        install_arm64
        ;;
    --install-armv7)
        install_armv7
        ;;
    --check)
        echo "Checking installed toolchains..."
        echo ""

        echo "  x86_64:"
        command -v gcc >/dev/null 2>&1 && echo "    [OK] gcc $(gcc --version | head -1)" || echo "    [MISSING] gcc"
        command -v nasm >/dev/null 2>&1 && echo "    [OK] nasm $(nasm --version)" || echo "    [MISSING] nasm"
        command -v qemu-system-x86_64 >/dev/null 2>&1 && echo "    [OK] qemu-system-x86_64" || echo "    [MISSING] qemu-system-x86_64"
        echo ""

        echo "  ARM64:"
        command -v aarch64-linux-gnu-gcc >/dev/null 2>&1 && echo "    [OK] aarch64-linux-gnu-gcc" || echo "    [MISSING] aarch64-linux-gnu-gcc"
        command -v qemu-system-aarch64 >/dev/null 2>&1 && echo "    [OK] qemu-system-aarch64" || echo "    [MISSING] qemu-system-aarch64"
        echo ""

        echo "  ARMv7:"
        command -v arm-linux-gnueabihf-gcc >/dev/null 2>&1 && echo "    [OK] arm-linux-gnueabihf-gcc" || echo "    [MISSING] arm-linux-gnueabihf-gcc"
        command -v qemu-system-arm >/dev/null 2>&1 && echo "    [OK] qemu-system-arm" || echo "    [MISSING] qemu-system-arm"
        echo ""

        echo "  Common:"
        command -v clang >/dev/null 2>&1 && echo "    [OK] clang $(clang --version | head -1)" || echo "    [MISSING] clang"
        command -v gdb >/dev/null 2>&1 && echo "    [OK] gdb" || echo "    [MISSING] gdb"
        ;;
    --help|help)
        echo "Usage: $0 [action]"
        echo ""
        echo "Actions:"
        echo "  --install-all      Install all toolchains"
        echo "  --install-x86_64   Install x86_64 toolchain"
        echo "  --install-arm64    Install ARM64 toolchain"
        echo "  --install-armv7    Install ARMv7 toolchain"
        echo "  --check            Check installed toolchains"
        echo "  --help             Show this help"
        ;;
    *)
        echo "Unknown action: $ACTION"
        echo "Run '$0 --help' for usage"
        exit 1
        ;;
esac
