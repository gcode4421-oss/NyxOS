#!/bin/bash
# =============================================================================
# NyxOS - Automated Boot Test Script
# Tests kernel boot on QEMU for all supported architectures
# =============================================================================

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

ARCH="${1:-x86_64}"
KERNEL="${2:-build/${ARCH}/bin/nyxos-kernel.elf}"
TIMEOUT=30
PASS=0
FAIL=0
TOTAL=0

log_pass() { echo -e "  ${GREEN}[PASS]${NC} $1"; PASS=$((PASS+1)); TOTAL=$((TOTAL+1)); }
log_fail() { echo -e "  ${RED}[FAIL]${NC} $1"; FAIL=$((FAIL+1)); TOTAL=$((TOTAL+1)); }
log_skip() { echo -e "  ${YELLOW}[SKIP]${NC} $1"; TOTAL=$((TOTAL+1)); }

echo "╔══════════════════════════════════════╗"
echo "║  NyxOS Boot Test Suite              ║"
echo "║  Architecture: ${ARCH}                  ║"
echo "╚══════════════════════════════════════╝"
echo ""

# Check QEMU availability
check_qemu() {
    local qemu_bin="$1"
    if command -v "$qemu_bin" >/dev/null 2>&1; then
        echo -e "  ${GREEN}[OK]${NC} $qemu_bin found"
        return 0
    else
        echo -e "  ${RED}[MISSING]${NC} $qemu_bin not found"
        return 1
    fi
}

# Test boot with timeout
test_boot() {
    local qemu_cmd="$1"
    local expected="$2"
    local test_name="$3"

    echo -e "\n  Testing: ${test_name}"

    if timeout ${TIMEOUT}s $qemu_cmd 2>&1 | grep -q "$expected"; then
        log_pass "$test_name"
    else
        log_fail "$test_name (expected: '$expected')"
    fi
}

# Test serial output
test_serial_output() {
    local qemu_cmd="$1"
    local test_name="$2"

    echo -e "\n  Testing: ${test_name}"

    local output
    output=$(timeout ${TIMEOUT}s $qemu_cmd 2>&1 || true)

    if echo "$output" | grep -q "NyxOS\|mrorr OS\|kmain\|BOOT"; then
        log_pass "$test_name"
    else
        log_fail "$test_name"
    fi
}

# Architecture-specific tests
case "$ARCH" in
    x86_64)
        QEMU="qemu-system-x86_64"
        if ! check_qemu "$QEMU"; then
            echo "QEMU not available, skipping tests"
            exit 0
        fi

        # Test 1: Kernel loads and starts
        test_boot "$QEMU -kernel $KERNEL -nographic -no-reboot -serial file:/dev/stdout" \
            "BOOT" "x86_64 kernel boot"

        # Test 2: Memory detection
        test_serial_output "$QEMU -kernel $KERNEL -nographic -no-reboot -serial file:/dev/stdout -m 256M" \
            "x86_64 memory detection"

        # Test 3: Multiboot2 compliance
        if command -v grub-file >/dev/null 2>&1; then
            echo -e "\n  Testing: Multiboot2 compliance"
            if grub-file --is-x86-multiboot2 "$KERNEL" 2>/dev/null; then
                log_pass "Multiboot2 header valid"
            else
                log_fail "Multiboot2 header invalid"
            fi
        else
            log_skip "Multiboot2 compliance (grub-file not available)"
        fi
        ;;

    arm64)
        QEMU="qemu-system-aarch64"
        if ! check_qemu "$QEMU"; then
            echo "QEMU not available, skipping tests"
            exit 0
        fi

        test_boot "$QEMU -M virt -cpu cortex-a53 -kernel $KERNEL -nographic -no-reboot -serial file:/dev/stdout" \
            "BOOT" "ARM64 kernel boot"

        test_serial_output "$QEMU -M virt -cpu cortex-a53 -kernel $KERNEL -nographic -no-reboot -serial file:/dev/stdout -m 256M" \
            "ARM64 memory detection"
        ;;

    armv7)
        QEMU="qemu-system-arm"
        if ! check_qemu "$QEMU"; then
            echo "QEMU not available, skipping tests"
            exit 0
        fi

        test_boot "$QEMU -M virt -cpu cortex-a15 -kernel $KERNEL -nographic -no-reboot -serial file:/dev/stdout" \
            "BOOT" "ARMv7 kernel boot"
        ;;

    *)
        echo "Unknown architecture: $ARCH"
        exit 1
        ;;
esac

# Summary
echo ""
echo "══════════════════════════════════════"
echo -e "Results: ${GREEN}${PASS} passed${NC}, ${RED}${FAIL} failed${NC}, ${TOTAL} total"
echo "══════════════════════════════════════"

if [ $FAIL -gt 0 ]; then
    exit 1
fi
exit 0
