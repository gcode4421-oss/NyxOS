/*
 * NyxOS - .mpkg Package Format Specification
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef _MPKG_FORMAT_H
#define _MPKG_FORMAT_H

#include "../include/types.h"

/*
 * .mpkg Binary Package Format
 *
 * ┌─────────────────────────────────────────┐
 * │ Header (64 bytes)                       │
 * │   magic:      "MPKG" (4 bytes)         │
 * │   version:    format version (4 bytes)  │
 * │   name_len:   package name length       │
 * │   dep_count:  number of dependencies    │
 * │   file_count: number of files           │
 * │   total_size: total package size        │
 * │   checksum:   CRC32 of payload          │
 * │   reserved:   28 bytes                  │
 * ├─────────────────────────────────────────┤
 * │ Manifest (variable)                     │
 * │   name:     package name (name_len)     │
 * │   version:  semantic version string     │
 * │   arch:     target architecture         │
 * │   deps:     dependency list             │
 * │   desc:     description string          │
 * ├─────────────────────────────────────────┤
 * │ File Entries (variable)                 │
 * │   For each file:                        │
 * │     path_len:  path string length       │
 * │     data_size: file data size           │
 * │     perms:     file permissions         │
 * │     comp:      compression type         │
 * │     orig_size: original size            │
 * │     checksum:  file CRC32              │
 * │     path:      file path string         │
 * │     data:      file content             │
 * ├─────────────────────────────────────────┤
 * │ Signature (optional, 256 bytes)         │
 * │   Ed25519 signature of package hash     │
 * └─────────────────────────────────────────┘
 */

#define MPKG_MAGIC_VALUE        0x4D504B47  /* "MPKG" */
#define MPKG_FORMAT_VERSION     1
#define MPKG_HEADER_SIZE        64

/* Compression types */
#define MPKG_COMP_NONE          0
#define MPKG_COMP_LZ4           1
#define MPKG_COMP_ZSTD          2

/* Package flags */
#define MPKG_FLAG_SIGNED        (1 << 0)
#define MPKG_FLAG_SYSTEM        (1 << 1)    /* System package, cannot remove */
#define MPKG_FLAG_ESSENTIAL     (1 << 2)    /* Essential, never auto-remove */
#define MPKG_FLAG_SCRIPT        (1 << 3)    /* Has install/remove scripts */

/* Architecture identifiers */
#define MPKG_ARCH_ANY           0
#define MPKG_ARCH_X86_64        1
#define MPKG_ARCH_X86           2
#define MPKG_ARCH_ARM64         3
#define MPKG_ARCH_ARMV7         4
#define MPKG_ARCH_ARM32         5

/* Package header */
typedef struct PACKED {
    uint32_t magic;             /* Must be MPKG_MAGIC_VALUE */
    uint32_t version;           /* Format version */
    uint32_t name_len;          /* Length of package name */
    uint32_t dep_count;         /* Number of dependencies */
    uint32_t file_count;        /* Number of files in package */
    uint64_t total_size;        /* Total size of package file */
    uint32_t checksum;          /* CRC32 of all data after header */
    uint32_t header_checksum;   /* CRC32 of header (this field = 0 during calc) */
    uint32_t flags;             /* Package flags */
    uint32_t arch;              /* Target architecture */
    uint8_t  reserved[16];
} mpkg_header_v1_t;

/* Dependency entry in manifest */
typedef struct PACKED {
    uint32_t name_len;
    uint32_t version_constraint_len;
    uint8_t  op;                /* 0=any, 1=>=, 2=<=, 3==, 4=!= */
    uint8_t  optional;          /* 1 if dependency is optional */
    uint8_t  reserved[2];
    /* Followed by: name[name_len], version_constraint[...] */
} mpkg_dep_entry_t;

/* File entry header */
typedef struct PACKED {
    uint32_t path_len;          /* Length of file path */
    uint32_t data_size;         /* Compressed data size */
    uint32_t original_size;     /* Original (uncompressed) size */
    uint32_t permissions;       /* Unix-style permissions */
    uint16_t compression;       /* MPKG_COMP_* */
    uint16_t file_type;         /* 0=regular, 1=directory, 2=symlink */
    uint32_t checksum;          /* CRC32 of original data */
    uint64_t mtime;             /* Modification time (Unix timestamp) */
    /* Followed by: path[path_len], data[data_size] */
} mpkg_file_header_t;

/* Install script hook types */
#define MPKG_HOOK_PRE_INSTALL   0
#define MPKG_HOOK_POST_INSTALL  1
#define MPKG_HOOK_PRE_REMOVE    2
#define MPKG_HOOK_POST_REMOVE   3

/* Repository index entry */
typedef struct PACKED {
    uint32_t name_len;
    uint32_t version_len;
    uint32_t desc_len;
    uint32_t download_size;
    uint32_t installed_size;
    uint32_t checksum;
    uint16_t arch;
    uint16_t flags;
    /* Followed by: name, version, description */
} mpkg_repo_entry_t;

#endif /* _MPKG_FORMAT_H */
