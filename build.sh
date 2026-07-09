#!/bin/bash
# =============================================================================
# NyxOS - One-Command Build Script
# Copyright (c) 2024 NyxOS Contributors
# SPDX-License-Identifier: MIT
# =============================================================================

set -e

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
CYAN='\033[0;36m'
YELLOW='\033[1;33m'
NC='\033[0m'

# Defaults
ARCH="${ARCH:-x86_64}"
ACTION="${1:-build}"
DEBUG="${DEBUG:-0}"

print_banner() {
    echo -e "${CYAN}"
    echo "  _   _              ___  ____  "
    echo " | \ | |_   _  ___  / _ \/ ___| "
    echo " |  \| | | | |/ _ \| | | \___ \ "
    echo " | |\  | |_| | (_) | |_| |___) |"
    echo " |_| \_|\__, |\___/ \___/|____/ "
    echo "         |___/                   "
    echo -e "${NC}"
    echo -e "  ${YELLOW}Build System v1.0${NC}"
    echo "  Architecture: ${ARCH}"
    echo ""
}

check_toolchain() {
    echo -e "${CYAN}[CHECK] Verifying toolchain...${NC}"

    local MISSING=0

    case "$ARCH" in
        x86_64|x86)
            command -v gcc >/dev/null 2>&1 || { echo -e "${RED}  [MISSING] gcc${NC}"; MISSING=1; }
            command -v nasm >/dev/null 2>&1 || { echo -e "${RED}  [MISSING] nasm${NC}"; MISSING=1; }
            command -v ld >/dev/null 2>&1 || { echo -e "${RED}  [MISSING] ld${NC}"; MISSING=1; }
            command -v objcopy >/dev/null 2>&1 || { echo -e "${RED}  [MISSING] objcopy${NC}"; MISSING=1; }
            command -v grub-mkrescue >/dev/null 2>&1 || { echo -e "${YELLOW}  [OPTIONAL] grub-mkrescue (for ISO creation)${NC}"; }
            ;;
        arm64)
            CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
            command -v ${CROSS_COMPILE}gcc >/dev/null 2>&1 || { echo -e "${RED}  [MISSING] ${CROSS_COMPILE}gcc${NC}"; MISSING=1; }
            ;;
        armv7)
            CROSS_COMPILE="${CROSS_COMPILE:-arm-linux-gnueabihf-}"
            command -v ${CROSS_COMPILE}gcc >/dev/null 2>&1 || { echo -e "${RED}  [MISSING] ${CROSS_COMPILE}gcc${NC}"; MISSING=1; }
            ;;
    esac

    if [ $MISSING -eq 1 ]; then
        echo -e "\n${RED}Required tools are missing. Install them and try again.${NC}"
        echo "  Debian/Ubuntu: sudo apt install build-essential nasm grub-pc-bin xorriso"
        echo "  For ARM64:     sudo apt install gcc-aarch64-linux-gnu"
        echo "  For ARMv7:     sudo apt install gcc-arm-linux-gnueabihf"
        exit 1
    fi

    echo -e "${GREEN}  [OK] Toolchain verified${NC}\n"
}

do_build() {
    print_banner
    check_toolchain

    echo -e "${CYAN}[BUILD] Building NyxOS for ${ARCH}...${NC}"
    echo ""

    MAKE_ARGS="ARCH=${ARCH}"

    if [ "$CROSS_COMPILE" != "" ]; then
        MAKE_ARGS="$MAKE_ARGS CROSS_COMPILE=${CROSS_COMPILE}"
    fi

    if [ "$DEBUG" = "1" ]; then
        MAKE_ARGS="$MAKE_ARGS DEBUG=1"
    fi

    make $MAKE_ARGS all

    echo ""
    echo -e "${GREEN}╔══════════════════════════════════════╗${NC}"
    echo -e "${GREEN}║  Build successful!                   ║${NC}"
    echo -e "${GREEN}╚══════════════════════════════════════╝${NC}"
    echo ""
    echo "  Next steps:"
    echo "    make ARCH=${ARCH} image    # Create bootable image"
    echo "    make ARCH=${ARCH} qemu     # Run in QEMU"
    echo ""
}

do_image() {
    echo -e "${CYAN}[IMAGE] Creating bootable image for ${ARCH}...${NC}"
    make ARCH=${ARCH} image
}

do_qemu() {
    echo -e "${CYAN}[QEMU] Starting emulator...${NC}"
    make ARCH=${ARCH} qemu
}

do_clean() {
    echo -e "${CYAN}[CLEAN] Removing build artifacts...${NC}"
    make clean-all
    echo -e "${GREEN}  Clean complete${NC}"
}

do_help() {
    print_banner
    echo "Usage: $0 [action] [options]"
    echo ""
    echo "Actions:"
    echo "  build     Build the kernel (default)"
    echo "  image     Create bootable ISO/image"
    echo "  qemu      Run in QEMU emulator"
    echo "  clean     Remove build artifacts"
    echo "  check     Check toolchain availability"
    echo "  help      Show this help"
    echo ""
    echo "Environment variables:"
    echo "  ARCH           Target architecture (x86_64, x86, arm64, armv7)"
    echo "  CROSS_COMPILE  Cross-compiler prefix"
    echo "  DEBUG          Enable debug build (DEBUG=1)"
    echo ""
    echo "Examples:"
    echo "  $0                              # Build for x86_64"
    echo "  ARCH=arm64 $0 build             # Build for ARM64"
    echo "  ARCH=arm64 $0 qemu              # Run ARM64 in QEMU"
    echo "  ARCH=x86_64 DEBUG=1 $0 build    # Debug build"
    echo ""
}

# Main
case "$ACTION" in
    build)  do_build ;;
    image)  do_image ;;
    qemu)   do_qemu ;;
    clean)  do_clean ;;
    check)  check_toolchain ;;
    help)   do_help ;;
    *)      echo "Unknown action: $ACTION"; do_help; exit 1 ;;
esac
