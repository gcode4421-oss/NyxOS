; =============================================================================
; NyxOS Kernel - x86_64 Bootloader (Multiboot2 Compatible)
; Copyright (c) 2024 NyxOS Contributors
; SPDX-License-Identifier: MIT
;
; This bootloader transitions from 16-bit real mode through 32-bit protected
; mode to 64-bit long mode, sets up initial page tables, GDT, and jumps to
; the kernel's kmain() entry point.
;
; Supports both BIOS (via Multiboot2/GRUB2) and can be extended for UEFI.
; =============================================================================

bits 32

; =============================================================================
; Multiboot2 Header
; =============================================================================
section .multiboot
align 8

MULTIBOOT2_MAGIC        equ 0xE85250D6
MULTIBOOT2_ARCH_I386    equ 0
HEADER_LENGTH           equ multiboot_header_end - multiboot_header

multiboot_header:
    dd MULTIBOOT2_MAGIC             ; Magic number
    dd MULTIBOOT2_ARCH_I386         ; Architecture (i386)
    dd HEADER_LENGTH                ; Header length
    dd -(MULTIBOOT2_MAGIC + MULTIBOOT2_ARCH_I386 + HEADER_LENGTH) ; Checksum

    ; Framebuffer tag
    align 8
    dw 5                            ; Type: framebuffer
    dw 0                            ; Flags
    dd 20                           ; Size
    dd 1024                         ; Width
    dd 768                          ; Height
    dd 32                           ; BPP

    ; Module alignment tag
    align 8
    dw 6
    dw 0
    dd 8

    ; End tag
    align 8
    dw 0                            ; Type: end
    dw 0                            ; Flags
    dd 8                            ; Size
multiboot_header_end:

; =============================================================================
; Constants
; =============================================================================
KERNEL_VIRT_BASE        equ 0xFFFFFFFF80000000
KERNEL_VIRT_OFFSET      equ 0xFFFFFFFF80000000

PAGE_PRESENT            equ (1 << 0)
PAGE_WRITABLE           equ (1 << 1)
PAGE_HUGE               equ (1 << 7)

STACK_SIZE              equ 16384   ; 16KB initial stack

; =============================================================================
; BSS - Uninitialized data
; =============================================================================
section .bss
align 16

; Boot information storage
global boot_info
boot_info:
    resb 256

; Page tables (must be page-aligned)
align 4096
global pml4_table
pml4_table:
    resb 4096

global pdp_table
pdp_table:
    resb 4096

global pd_table_low
pd_table_low:
    resb 4096

global pd_table_high
pd_table_high:
    resb 4096

global pt_table
pt_table:
    resb 4096

; Global Descriptor Table
align 16
gdt64:
    dq 0                            ; Null descriptor (0x00)
.gdt_code:
    dq (1<<43) | (1<<44) | (1<<47) | (1<<53)  ; Code segment (0x08)
.gdt_data:
    dq (1<<44) | (1<<47) | (1<<41)            ; Data segment (0x10)
.user_code:
    dq (1<<43) | (1<<44) | (1<<47) | (1<<53) | (3<<45) ; User code (0x18)
.user_data:
    dq (1<<44) | (1<<47) | (1<<41) | (3<<45)           ; User data (0x20)
.tss_low:
    dq 0                            ; TSS low (0x28)
.tss_high:
    dq 0                            ; TSS high (0x30)
.gdt_end:

.gdt_ptr:
    dw .gdt_end - gdt64 - 1        ; Limit
    dq gdt64                        ; Base

; TSS (Task State Segment)
align 16
tss:
    dd 0                            ; Reserved
    dq 0                            ; RSP0 (kernel stack)
    dq 0                            ; RSP1
    dq 0                            ; RSP2
    dq 0                            ; Reserved
    dq 0                            ; IST1
    dq 0                            ; IST2
    dq 0                            ; IST3
    dq 0                            ; IST4
    dq 0                            ; IST5
    dq 0                            ; IST6
    dq 0                            ; IST7
    dq 0                            ; Reserved
    dw 0                            ; Reserved
    dw 104                          ; IOPB offset
tss_end:

; Kernel stack
align 16
stack_bottom:
    resb STACK_SIZE
global stack_top
stack_top:

; =============================================================================
; Text section - Boot code
; =============================================================================
section .text
global _start
extern kmain

; Entry point - called by GRUB2/Multiboot2 bootloader
; EAX = Multiboot2 magic (0x36D76289)
; EBX = Multiboot2 info struct address
_start:
    ; Disable interrupts
    cli

    ; Save multiboot info
    mov [multiboot_magic], eax
    mov [multiboot_info], ebx

    ; Set up a temporary stack
    mov esp, stack_top

    ; Clear direction flag
    cld

    ; =========================================================================
    ; Detect CPU features
    ; =========================================================================
    call detect_cpuid
    call detect_long_mode

    ; =========================================================================
    ; Set up page tables for identity mapping and higher-half kernel
    ; =========================================================================
    call setup_page_tables

    ; =========================================================================
    ; Enable PAE
    ; =========================================================================
    mov eax, cr4
    or eax, (1 << 5)               ; Set PAE bit
    mov cr4, eax

    ; =========================================================================
    ; Load PML4 table address into CR3
    ; =========================================================================
    mov eax, pml4_table
    mov cr3, eax

    ; =========================================================================
    ; Enable Long Mode via EFER MSR
    ; =========================================================================
    mov ecx, 0xC0000080             ; EFER MSR
    rdmsr
    or eax, (1 << 8)               ; LME (Long Mode Enable)
    or eax, (1 << 11)              ; NXE (No-Execute Enable)
    wrmsr

    ; =========================================================================
    ; Enable paging and enter long mode
    ; =========================================================================
    mov eax, cr0
    or eax, (1 << 31)              ; PG (Paging)
    or eax, (1 << 16)              ; WP (Write Protect)
    or eax, (1 << 0)               ; PE (Protected Mode Enable)
    mov cr0, eax

    ; =========================================================================
    ; Load 64-bit GDT
    ; =========================================================================
    lgdt [gdt64.gdt_ptr]

    ; Set up TSS descriptor in GDT
    call setup_tss_descriptor

    ; =========================================================================
    ; Far jump to 64-bit code segment to activate long mode
    ; =========================================================================
    jmp 0x08:long_mode_start

; =============================================================================
; 64-bit Long Mode Entry
; =============================================================================
bits 64

long_mode_start:
    ; Reload segment registers
    mov ax, 0x10                    ; Data segment selector
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Set up 64-bit stack
    mov rsp, stack_top

    ; Clear registers
    xor rax, rax
    xor rbx, rbx
    xor rcx, rcx
    xor rdx, rdx
    xor rsi, rsi
    xor rdi, rdi
    xor rbp, rbp
    xor r8, r8
    xor r9, r9
    xor r10, r10
    xor r11, r11
    xor r12, r12
    xor r13, r13
    xor r14, r14
    xor r15, r15

    ; Load TSS
    mov ax, 0x28                    ; TSS selector
    ltr ax

    ; Enable SSE
    call enable_sse

    ; =========================================================================
    ; Build boot_info structure
    ; =========================================================================
    call build_boot_info

    ; =========================================================================
    ; Call kernel main
    ; =========================================================================
    ; RDI = boot_info pointer (System V AMD64 ABI)
    lea rdi, [rel boot_info]
    ; RSI = multiboot info pointer
    mov esi, [rel multiboot_info]

    ; Call kmain(boot_info, multiboot_info)
    call kmain

    ; If kmain returns, halt
.halt:
    cli
    hlt
    jmp .halt

; =============================================================================
; Subroutines (32-bit protected mode)
; =============================================================================
bits 32

; Detect CPUID availability
detect_cpuid:
    pushfd
    pop eax
    mov ecx, eax
    xor eax, (1 << 21)             ; Flip ID flag
    push eax
    popfd
    pushfd
    pop eax
    push ecx
    popfd
    cmp eax, ecx
    je .no_cpuid
    ret
.no_cpuid:
    mov dword [boot_error_msg], 'CPUI'
    jmp error_halt

; Detect long mode support
detect_long_mode:
    mov eax, 0x80000001             ; Extended function ID
    cpuid
    test edx, (1 << 29)            ; Test LM bit
    jz .no_long_mode
    ret
.no_long_mode:
    mov dword [boot_error_msg], 'LNGM'
    jmp error_halt

; Set up initial page tables
setup_page_tables:
    ; Clear all page tables
    mov edi, pml4_table
    xor eax, eax
    mov ecx, (4096 * 5) / 4       ; Clear PML4 + PDPT + PD_low + PD_high + PT
    rep stosd

    ; PML4[0] -> PDPT (identity mapping for bootstrap)
    mov eax, pdp_table
    or eax, (PAGE_PRESENT | PAGE_WRITABLE)
    mov [pml4_table], eax

    ; PML4[511] -> PDPT (higher-half kernel at 0xFFFFFFFF80000000)
    mov eax, pdp_table
    or eax, (PAGE_PRESENT | PAGE_WRITABLE)
    mov [pml4_table + 511 * 8], eax

    ; PDPT[0] -> PD_low (first 1GB identity mapped)
    mov eax, pd_table_low
    or eax, (PAGE_PRESENT | PAGE_WRITABLE)
    mov [pdp_table], eax

    ; PDPT[510] -> PD_high (for higher-half -512GB region)
    mov eax, pd_table_high
    or eax, (PAGE_PRESENT | PAGE_WRITABLE)
    mov [pdp_table + 510 * 8], eax

    ; Identity map first 2MB using 2MB huge pages
    ; PD_low: Map 0x00000000 - 0x3FFFFFFF (1GB) using 512 x 2MB pages
    mov ecx, 512
    mov edi, pd_table_low
    xor ebx, ebx
    or ebx, (PAGE_PRESENT | PAGE_WRITABLE | PAGE_HUGE)
.map_pd_low:
    mov [edi], ebx
    add ebx, 0x200000               ; Next 2MB
    add edi, 8
    dec ecx
    jnz .map_pd_low

    ; PD_high: Map first 1GB for higher-half kernel
    ; This maps KERNEL_VIRT_BASE to physical 0
    mov ecx, 512
    mov edi, pd_table_high
    xor ebx, ebx
    or ebx, (PAGE_PRESENT | PAGE_WRITABLE | PAGE_HUGE)
.map_pd_high:
    mov [edi], ebx
    add ebx, 0x200000
    add edi, 8
    dec ecx
    jnz .map_pd_high

    ret

; Set up TSS descriptor in the GDT
setup_tss_descriptor:
    ; Calculate TSS base and limit
    mov eax, tss
    mov ebx, tss_end
    sub ebx, eax                    ; EBX = TSS size

    ; Build TSS descriptor (system segment, 64-bit)
    ; Low 64 bits
    mov ecx, eax                    ; Base address
    mov edx, ebx                    ; Limit

    ; Byte 0-1: Limit low
    mov [gdt64.tss_low], dx
    ; Byte 2-3: Base low
    shr ecx, 16
    mov [gdt64.tss_low + 2], cx
    ; Byte 4: Base mid
    shr ecx, 8
    mov [gdt64.tss_low + 4], cl
    ; Byte 5: Access byte (Present, DPL=0, Type=0x9 TSS Available)
    mov byte [gdt64.tss_low + 5], 0x89
    ; Byte 6: Granularity + limit high
    mov byte [gdt64.tss_low + 6], 0x00
    ; Byte 7: Base high
    mov ecx, eax
    shr ecx, 24
    mov [gdt64.tss_low + 7], cl

    ; High 64 bits: base[32:63]
    mov eax, tss
    shr eax, 32
    mov [gdt64.tss_high], eax
    mov dword [gdt64.tss_high + 4], 0

    ; Set RSP0 in TSS to our kernel stack
    mov qword [tss + 4], stack_top

    ret

; Enable SSE
enable_sse:
    ; Enable SSE in CR0
    mov eax, cr0
    and ax, 0xFFFB                  ; Clear CR0.EM
    or ax, 0x0002                   ; Set CR0.MP
    mov cr0, eax

    ; Enable SSE in CR4
    mov eax, cr4
    or eax, (1 << 9)               ; OSFXSR
    or eax, (1 << 10)              ; OSXMMEXCPT
    mov cr4, eax
    ret

; Build the boot_info structure
build_boot_info:
    ; Magic
    mov dword [boot_info], 0x4E595842   ; "NYXB"
    ; Version
    mov dword [boot_info + 4], 1

    ; Copy framebuffer info from multiboot if available
    ; For now, set defaults
    mov dword [boot_info + 32], 0       ; Framebuffer address (filled by mm init)
    mov dword [boot_info + 40], 1024    ; Width
    mov dword [boot_info + 44], 768     ; Height
    mov dword [boot_info + 48], 4096    ; Pitch
    mov dword [boot_info + 52], 32      ; BPP

    ; CPU count (1 for now, AP detection happens in kernel)
    mov dword [boot_info + 60], 0       ; Boot CPU
    mov dword [boot_info + 64], 1       ; Num CPUs

    ret

; Error halt - display error code
error_halt:
    cli
.hang:
    hlt
    jmp .hang

; =============================================================================
; Data
; =============================================================================
section .data

global multiboot_magic
multiboot_magic:
    dd 0

global multiboot_info
multiboot_info:
    dd 0

boot_error_msg:
    dd 0

; =============================================================================
; AP (Application Processor) Boot Trampoline
; For SMP initialization - placed at known physical address
; =============================================================================
section .ap_trampoline
align 4096

global ap_trampoline_start
global ap_trampoline_end

bits 16
ap_trampoline_start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax

    ; Load GDT
    lgdt [ap_gdt_ptr - ap_trampoline_start + 0x8000]

    ; Enable protected mode
    mov eax, cr0
    or eax, 1
    mov cr0, eax

    ; Jump to 32-bit
    jmp dword 0x08:(ap_32bit - ap_trampoline_start + 0x8000)

bits 32
ap_32bit:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax

    ; Enable PAE
    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax

    ; Load PML4
    mov eax, [pml4_table - ap_trampoline_start + 0x8000]
    mov cr3, eax

    ; Enable long mode
    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8)
    wrmsr

    ; Enable paging
    mov eax, cr0
    or eax, (1 << 31)
    mov cr0, eax

    ; Jump to 64-bit
    jmp dword 0x08:(ap_64bit - ap_trampoline_start + 0x8000)

bits 64
ap_64bit:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax

    ; Get APIC ID and jump to AP entry point
    mov rax, 1
    cpuid
    shr rbx, 24

    ; Jump to kernel AP entry
    mov rax, [ap_entry - ap_trampoline_start + 0x8000]
    jmp rax

align 16
ap_gdt:
    dq 0
    dq (1<<43) | (1<<44) | (1<<47) | (1<<53)
    dq (1<<44) | (1<<47) | (1<<41)
ap_gdt_end:

ap_gdt_ptr:
    dw ap_gdt_end - ap_gdt - 1
    dd ap_gdt - ap_trampoline_start + 0x8000

global ap_entry
ap_entry:
    dq 0

ap_trampoline_end:

; =============================================================================
; Kernel symbol markers for linker
; =============================================================================
section .note.GNU-stack noalloc noexec nowrite progbits
