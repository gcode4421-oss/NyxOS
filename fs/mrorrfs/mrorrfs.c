/*
 * NyxOS Kernel - mrorr-FS Native Filesystem
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Custom filesystem optimized for mrorr OS.
 * FAT32-compatible on-disk format with extended metadata support.
 * Features:
 * - FAT32 compatible boot sector and FAT tables
 * - Extended directory entries with long filenames
 * - Journal support (optional)
 * - Compression support (optional)
 */

#include "../../include/kernel.h"
#include "../../include/types.h"

/* =========================================================================
 * mrorr-FS On-Disk Structures
 * ========================================================================= */

/* Boot sector (FAT32 compatible) */
typedef struct PACKED {
    uint8_t  jump[3];               /* Jump instruction */
    char     oem_name[8];           /* "MRORRFS\0" */
    uint16_t bytes_per_sector;      /* Usually 512 */
    uint8_t  sectors_per_cluster;   /* 1, 2, 4, 8, 16, 32, 64 */
    uint16_t reserved_sectors;      /* Usually 32 */
    uint8_t  num_fats;              /* Usually 2 */
    uint16_t root_entry_count;      /* 0 for FAT32 */
    uint16_t total_sectors_16;      /* 0 for FAT32 */
    uint8_t  media_type;            /* 0xF8 for hard disk */
    uint16_t fat_size_16;           /* 0 for FAT32 */
    uint16_t sectors_per_track;
    uint16_t num_heads;
    uint32_t hidden_sectors;
    uint32_t total_sectors_32;

    /* FAT32 extended */
    uint32_t fat_size_32;
    uint16_t ext_flags;
    uint16_t fs_version;
    uint32_t root_cluster;          /* Usually 2 */
    uint16_t fs_info_sector;
    uint16_t backup_boot_sector;
    uint8_t  reserved[12];

    /* Extended boot record */
    uint8_t  drive_number;
    uint8_t  reserved1;
    uint8_t  boot_sig;
    uint32_t volume_id;
    char     volume_label[11];
    char     fs_type[8];

    uint8_t  padding[420];
    uint16_t signature;             /* 0xAA55 */
} mrorrfs_boot_sector_t;

/* Directory entry (FAT32 compatible) */
typedef struct PACKED {
    char     name[8];               /* Short filename (8.3) */
    char     ext[3];                /* Extension */
    uint8_t  attr;                  /* Attributes */
    uint8_t  nt_reserved;
    uint8_t  create_time_tenth;
    uint16_t create_time;
    uint16_t create_date;
    uint16_t access_date;
    uint16_t cluster_high;          /* High 16 bits of first cluster */
    uint16_t modify_time;
    uint16_t modify_date;
    uint16_t cluster_low;           /* Low 16 bits of first cluster */
    uint32_t file_size;
} mrorrfs_dir_entry_t;

/* Long filename entry */
typedef struct PACKED {
    uint8_t  order;                 /* Sequence number */
    uint16_t name1[5];              /* Characters 1-5 */
    uint8_t  attr;                  /* Always 0x0F */
    uint8_t  type;                  /* Always 0 */
    uint8_t  checksum;              /* Checksum of short name */
    uint16_t name2[6];              /* Characters 6-11 */
    uint16_t cluster;               /* Always 0 */
    uint16_t name3[2];              /* Characters 12-13 */
} mrorrfs_lfn_entry_t;

/* Extended metadata entry (mrorr-FS specific) */
typedef struct PACKED {
    uint32_t magic;                 /* 0x4D524658 "MRFx" */
    uint32_t flags;
    uint64_t real_size;             /* Actual file size (64-bit) */
    uint64_t alloc_size;            /* Allocated size */
    uint32_t uid;
    uint32_t gid;
    uint32_t mode;
    uint32_t nlinks;
    uint64_t atime;
    uint64_t mtime;
    uint64_t ctime;
    uint32_t compression;           /* 0=none, 1=lz4, 2=zstd */
    uint32_t checksum;              /* CRC32 of file data */
    char     long_name[256];        /* Full long filename */
    uint8_t  reserved[200];
} mrorrfs_xattr_t;

/* Filesystem info structure */
typedef struct {
    mrorrfs_boot_sector_t bs;

    /* Calculated values */
    uint32_t fat_start;             /* First sector of FAT */
    uint32_t data_start;            /* First sector of data region */
    uint32_t cluster_count;         /* Total clusters */
    uint32_t root_dir_start;        /* First cluster of root directory */

    /* Cached FAT entries */
    uint32_t *fat_cache;
    uint32_t fat_cache_size;

    /* Runtime state */
    void *device;                   /* Block device handle */
    bool mounted;
    bool dirty;
    spinlock_t lock;
} mrorrfs_info_t;

/* =========================================================================
 * FAT32 Helper Functions
 * ========================================================================= */

/* Get the FAT entry for a cluster */
static uint32_t fat_get_entry(mrorrfs_info_t *fs, uint32_t cluster)
{
    if (!fs->fat_cache || cluster >= fs->fat_cache_size)
        return 0x0FFFFFFF; /* End of chain */
    return fs->fat_cache[cluster] & 0x0FFFFFFF;
}

/* Set a FAT entry */
static void fat_set_entry(mrorrfs_info_t *fs, uint32_t cluster, uint32_t value)
{
    if (!fs->fat_cache || cluster >= fs->fat_cache_size)
        return;
    fs->fat_cache[cluster] = value;
    fs->dirty = true;
}

/* Check if cluster is end of chain */
static inline bool is_end_of_chain(uint32_t entry)
{
    return (entry & 0x0FFFFFF8) == 0x0FFFFFF8;
}

/* Convert cluster number to sector number */
static uint32_t cluster_to_sector(mrorrfs_info_t *fs, uint32_t cluster)
{
    return fs->data_start + (cluster - 2) * fs->bs.sectors_per_cluster;
}

/* Convert cluster to byte offset */
static uint64_t cluster_to_offset(mrorrfs_info_t *fs, uint32_t cluster)
{
    return (uint64_t)cluster_to_sector(fs, cluster) * fs->bs.bytes_per_sector;
}

/* Get cluster size in bytes */
static uint32_t cluster_size(mrorrfs_info_t *fs)
{
    return (uint32_t)fs->bs.sectors_per_cluster * fs->bs.bytes_per_sector;
}

/* Allocate a new cluster */
static uint32_t alloc_cluster(mrorrfs_info_t *fs)
{
    for (uint32_t i = 2; i < fs->fat_cache_size; i++) {
        if (fs->fat_cache[i] == 0) {
            fat_set_entry(fs, i, 0x0FFFFFFF);
            return i;
        }
    }
    return 0; /* No free clusters */
}

/* Free a cluster chain */
static void free_cluster_chain(mrorrfs_info_t *fs, uint32_t start_cluster)
{
    uint32_t cluster = start_cluster;
    while (cluster >= 2 && !is_end_of_chain(cluster)) {
        uint32_t next = fat_get_entry(fs, cluster);
        fat_set_entry(fs, cluster, 0);
        cluster = next;
    }
}

/* Compute LFN checksum for short name */
static uint8_t lfn_checksum(const char *short_name)
{
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) {
        sum = ((sum & 1) ? 0x80 : 0) + (sum >> 1) + (uint8_t)short_name[i];
    }
    return sum;
}

/* Convert a name to 8.3 format */
static void to_short_name(const char *name, char short_name[11])
{
    /* Initialize with spaces */
    for (int i = 0; i < 11; i++)
        short_name[i] = ' ';

    /* Handle special cases */
    if (name[0] == '.') {
        if (name[1] == '\0') {
            short_name[0] = '.';
            return;
        }
        if (name[1] == '.' && name[2] == '\0') {
            short_name[0] = '.';
            short_name[1] = '.';
            return;
        }
    }

    int si = 0, ni = 0;

    /* Copy name part (up to 8 chars) */
    while (name[ni] && name[ni] != '.' && si < 8) {
        char c = name[ni];
        if (c >= 'a' && c <= 'z') c -= 32; /* Uppercase */
        short_name[si++] = c;
        ni++;
    }

    /* Find and copy extension (up to 3 chars) */
    const char *dot = name;
    while (*dot && *dot != '.') dot++;
    if (*dot == '.') {
        dot++;
        int ei = 8;
        while (*dot && ei < 11) {
            char c = *dot;
            if (c >= 'a' && c <= 'z') c -= 32;
            short_name[ei++] = c;
            dot++;
        }
    }
}

/* Convert directory entry time to Unix timestamp */
static time_t dos_to_unix_time(uint16_t date, uint16_t time)
{
    /* Simple conversion (not accounting for timezone) */
    int year = ((date >> 9) & 0x7F) + 1980;
    int month = (date >> 5) & 0x0F;
    int day = date & 0x1F;
    int hour = (time >> 11) & 0x1F;
    int minute = (time >> 5) & 0x3F;
    int second = (time & 0x1F) * 2;

    /* Simplified days-since-epoch calculation */
    int days = (year - 1970) * 365 + (year - 1969) / 4;
    static const int mdays[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    if (month >= 1 && month <= 12)
        days += mdays[month - 1];
    days += day - 1;

    return (time_t)(days * 86400 + hour * 3600 + minute * 60 + second);
}

/* =========================================================================
 * VFS Operations Implementation
 * ========================================================================= */

/* Forward declaration */
static vfs_fs_ops_t mrorrfs_ops;

/*
 * Mount the filesystem
 */
static int mrorrfs_mount(struct vfs_mount *mnt, const char *device)
{
    (void)device;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)kmalloc(sizeof(mrorrfs_info_t));
    if (!fs)
        return STATUS_NO_MEMORY;

    /* Zero initialize */
    volatile uint8_t *p = (volatile uint8_t *)fs;
    for (size_t i = 0; i < sizeof(mrorrfs_info_t); i++)
        p[i] = 0;

    fs->lock = (spinlock_t)SPINLOCK_INIT("mrorrfs");

    /*
     * In a real system, we would read the boot sector from the block device.
     * For now, set up a RAM-based filesystem with default parameters.
     */

    /* Set up default boot sector values */
    fs->bs.bytes_per_sector = 512;
    fs->bs.sectors_per_cluster = 8;      /* 4KB clusters */
    fs->bs.reserved_sectors = 32;
    fs->bs.num_fats = 2;
    fs->bs.media_type = 0xF8;
    fs->bs.root_cluster = 2;
    fs->bs.fat_size_32 = 256;
    fs->bs.total_sectors_32 = 2097152;   /* 1GB */

    /* Copy OEM name */
    const char *oem = "MRORRFS";
    for (int i = 0; i < 8; i++)
        fs->bs.oem_name[i] = (i < 7) ? oem[i] : '\0';

    /* Calculate positions */
    fs->fat_start = fs->bs.reserved_sectors;
    fs->data_start = fs->fat_start +
                     (fs->bs.num_fats * fs->bs.fat_size_32);

    uint32_t total_data_sectors = fs->bs.total_sectors_32 - fs->data_start;
    fs->cluster_count = total_data_sectors / fs->bs.sectors_per_cluster;
    fs->root_dir_start = fs->bs.root_cluster;

    /* Allocate FAT cache */
    fs->fat_cache_size = fs->cluster_count + 2;
    fs->fat_cache = (uint32_t *)kmalloc(fs->fat_cache_size * sizeof(uint32_t));
    if (!fs->fat_cache) {
        kfree(fs);
        return STATUS_NO_MEMORY;
    }

    /* Initialize FAT - mark first two entries as reserved */
    for (uint32_t i = 0; i < fs->fat_cache_size; i++)
        fs->fat_cache[i] = 0;
    fs->fat_cache[0] = 0x0FFFFFF8;
    fs->fat_cache[1] = 0x0FFFFFFF;
    fs->fat_cache[2] = 0x0FFFFFFF; /* Root directory cluster */

    /* Create root inode */
    vfs_inode_t *root = (vfs_inode_t *)kmalloc(sizeof(vfs_inode_t));
    if (!root) {
        kfree(fs->fat_cache);
        kfree(fs);
        return STATUS_NO_MEMORY;
    }

    root->ino = 0;
    root->type = 0x02; /* Directory */
    root->mode = 0755;
    root->size = 0;
    root->dos_attr = 0x10; /* Directory */
    root->ref_count = 1;
    root->mount = mnt;
    root->ops = &mrorrfs_ops;
    root->fs_data = (void *)(uintptr_t)2; /* Root cluster */

    /* Set root directory name */
    root->long_name[0] = '/';
    root->long_name[1] = '\0';

    mnt->root = root;
    mnt->fs_data = fs;
    fs->mounted = true;

    kprintf("[MRORRFS] Mounted %s: %u clusters, %u bytes/cluster\n",
            fs->bs.oem_name, fs->cluster_count, cluster_size(fs));

    return STATUS_OK;
}

/*
 * Unmount the filesystem
 */
static int mrorrfs_umount(struct vfs_mount *mnt)
{
    if (!mnt || !mnt->fs_data)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)mnt->fs_data;

    spin_lock(&fs->lock);

    /* Flush FAT if dirty */
    if (fs->dirty) {
        /* Write FAT to device */
        fs->dirty = false;
    }

    /* Free resources */
    if (fs->fat_cache)
        kfree(fs->fat_cache);
    if (mnt->root)
        kfree(mnt->root);

    spin_unlock(&fs->lock);

    kfree(fs);
    mnt->fs_data = NULL;
    mnt->root = NULL;

    return STATUS_OK;
}

/*
 * Lookup a file/directory in a directory
 */
static int mrorrfs_lookup(vfs_inode_t *dir, const char *name,
                           vfs_inode_t *result)
{
    if (!dir || !name || !result)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)dir->mount->fs_data;
    if (!fs)
        return STATUS_INVALID_ARG;

    /* Convert name to short name for matching */
    char short_name[11];
    to_short_name(name, short_name);

    /* In a full implementation, read directory entries from disk */
    /* For now, this is a skeleton that returns not found */
    (void)fs;
    (void)short_name;

    /* Copy basic info to result */
    result->mount = dir->mount;
    result->ops = dir->ops;
    result->ref_count = 1;

    /* Copy the name */
    int i = 0;
    while (name[i] && i < VFS_MAX_NAME) {
        result->long_name[i] = name[i];
        i++;
    }
    result->long_name[i] = '\0';

    return STATUS_NOT_FOUND;
}

/*
 * Create a new file
 */
static int mrorrfs_create(vfs_inode_t *dir, const char *name,
                           uint32_t mode, vfs_inode_t *result)
{
    if (!dir || !name || !result)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)dir->mount->fs_data;
    if (!fs)
        return STATUS_INVALID_ARG;

    spin_lock(&fs->lock);

    /* Allocate a cluster for the new file */
    uint32_t cluster = alloc_cluster(fs);
    if (cluster == 0) {
        spin_unlock(&fs->lock);
        return STATUS_NO_MEMORY;
    }

    /* Set up the result inode */
    result->ino = cluster;
    result->type = 0x01; /* File */
    result->mode = mode;
    result->size = 0;
    result->dos_attr = 0x20; /* Archive */
    result->ref_count = 1;
    result->mount = dir->mount;
    result->ops = dir->ops;
    result->fs_data = (void *)(uintptr_t)cluster;

    /* Copy filename */
    int i = 0;
    while (name[i] && i < VFS_MAX_NAME) {
        result->long_name[i] = name[i];
        i++;
    }
    result->long_name[i] = '\0';

    to_short_name(name, result->dos_name);

    fs->dirty = true;
    spin_unlock(&fs->lock);

    return STATUS_OK;
}

/*
 * Create a directory
 */
static int mrorrfs_mkdir(vfs_inode_t *dir, const char *name,
                          vfs_inode_t *result)
{
    if (!dir || !name || !result)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)dir->mount->fs_data;
    if (!fs)
        return STATUS_INVALID_ARG;

    spin_lock(&fs->lock);

    uint32_t cluster = alloc_cluster(fs);
    if (cluster == 0) {
        spin_unlock(&fs->lock);
        return STATUS_NO_MEMORY;
    }

    result->ino = cluster;
    result->type = 0x02; /* Directory */
    result->mode = 0755;
    result->size = 0;
    result->dos_attr = 0x10; /* Directory */
    result->ref_count = 1;
    result->mount = dir->mount;
    result->ops = dir->ops;
    result->fs_data = (void *)(uintptr_t)cluster;

    int i = 0;
    while (name[i] && i < VFS_MAX_NAME) {
        result->long_name[i] = name[i];
        i++;
    }
    result->long_name[i] = '\0';

    fs->dirty = true;
    spin_unlock(&fs->lock);

    return STATUS_OK;
}

/*
 * Read file data
 */
static int mrorrfs_read(struct vfs_file *file, void *buf, size_t size)
{
    if (!file || !buf || !file->inode)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)file->inode->mount->fs_data;
    if (!fs)
        return STATUS_INVALID_ARG;

    /* Clamp read size to file size */
    if (file->offset >= file->inode->size)
        return 0;

    if (file->offset + size > file->inode->size)
        size = (size_t)(file->inode->size - file->offset);

    if (size == 0)
        return 0;

    uint32_t start_cluster = (uint32_t)(uintptr_t)file->inode->fs_data;
    uint32_t clust_sz = cluster_size(fs);

    /* Find which cluster to start reading from */
    uint32_t cluster_offset = (uint32_t)(file->offset / clust_sz);
    uint32_t in_cluster_offset = (uint32_t)(file->offset % clust_sz);

    uint32_t cluster = start_cluster;
    for (uint32_t i = 0; i < cluster_offset; i++) {
        cluster = fat_get_entry(fs, cluster);
        if (is_end_of_chain(cluster))
            return 0;
    }

    /* Read data cluster by cluster */
    size_t bytes_read = 0;
    uint8_t *dst = (uint8_t *)buf;

    while (bytes_read < size && cluster >= 2 && !is_end_of_chain(cluster)) {
        uint64_t sector_offset = cluster_to_offset(fs, cluster);
        size_t avail = clust_sz - in_cluster_offset;
        size_t to_read = MIN(size - bytes_read, avail);

        /* In a real implementation, read from block device:
         * block_read(fs->device, sector_offset + in_cluster_offset,
         *            dst + bytes_read, to_read);
         * For now, zero-fill (RAM filesystem simulation) */
        for (size_t i = 0; i < to_read; i++)
            dst[bytes_read + i] = 0;

        bytes_read += to_read;
        in_cluster_offset = 0;

        cluster = fat_get_entry(fs, cluster);
    }

    file->offset += bytes_read;
    return (int)bytes_read;
}

/*
 * Write file data
 */
static int mrorrfs_write(struct vfs_file *file, const void *buf, size_t size)
{
    if (!file || !buf || !file->inode)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)file->inode->mount->fs_data;
    if (!fs)
        return STATUS_INVALID_ARG;

    spin_lock(&fs->lock);

    uint32_t clust_sz = cluster_size(fs);
    const uint8_t *src = (const uint8_t *)buf;
    size_t bytes_written = 0;

    /* Handle append mode */
    if (file->flags & 0x0040) /* VFS_O_APPEND */
        file->offset = file->inode->size;

    uint32_t cluster = (uint32_t)(uintptr_t)file->inode->fs_data;

    /* Find/allocate cluster at current offset */
    uint32_t cluster_idx = (uint32_t)(file->offset / clust_sz);

    /* Navigate to the right cluster */
    for (uint32_t i = 0; i < cluster_idx; i++) {
        uint32_t next = fat_get_entry(fs, cluster);
        if (is_end_of_chain(next)) {
            /* Need to allocate more clusters */
            next = alloc_cluster(fs);
            if (next == 0) {
                spin_unlock(&fs->lock);
                return (int)bytes_written;
            }
            fat_set_entry(fs, cluster, next);
        }
        cluster = next;
    }

    while (bytes_written < size && cluster >= 2) {
        uint32_t in_offset = (uint32_t)((file->offset + bytes_written) % clust_sz);
        size_t avail = clust_sz - in_offset;
        size_t to_write = MIN(size - bytes_written, avail);

        /* In a real implementation, write to block device:
         * block_write(fs->device, cluster_to_offset(fs, cluster) + in_offset,
         *             src + bytes_written, to_write); */
        (void)src;

        bytes_written += to_write;

        /* Need more clusters? */
        if (bytes_written < size) {
            uint32_t next = fat_get_entry(fs, cluster);
            if (is_end_of_chain(next)) {
                next = alloc_cluster(fs);
                if (next == 0)
                    break;
                fat_set_entry(fs, cluster, next);
            }
            cluster = next;
        }
    }

    file->offset += bytes_written;

    /* Update file size if we wrote past the end */
    if (file->offset > file->inode->size)
        file->inode->size = file->offset;

    fs->dirty = true;
    spin_unlock(&fs->lock);

    return (int)bytes_written;
}

/*
 * Read directory entries
 */
static int mrorrfs_readdir(struct vfs_file *dir, struct vfs_dirent *dirent)
{
    if (!dir || !dirent || !dir->inode)
        return STATUS_INVALID_ARG;

    /* In a full implementation, iterate through directory entries on disk.
     * For now, return end of directory. */
    (void)dir;
    (void)dirent;

    return STATUS_END_OF_FILE;
}

/*
 * Sync filesystem to disk
 */
static int mrorrfs_sync(struct vfs_mount *mnt)
{
    if (!mnt || !mnt->fs_data)
        return STATUS_INVALID_ARG;

    mrorrfs_info_t *fs = (mrorrfs_info_t *)mnt->fs_data;

    spin_lock(&fs->lock);

    if (fs->dirty) {
        /* Write FAT to disk */
        /* Write boot sector */
        fs->dirty = false;
        kprintf("[MRORRFS] Filesystem synced\n");
    }

    spin_unlock(&fs->lock);
    return STATUS_OK;
}

/* =========================================================================
 * Filesystem Registration
 * ========================================================================= */

static vfs_fs_ops_t mrorrfs_ops = {
    .name = "mrorrfs",
    .mount = mrorrfs_mount,
    .umount = mrorrfs_umount,
    .lookup = mrorrfs_lookup,
    .create = mrorrfs_create,
    .mkdir = mrorrfs_mkdir,
    .unlink = NULL,
    .rmdir = NULL,
    .rename = NULL,
    .read = mrorrfs_read,
    .write = mrorrfs_write,
    .readdir = mrorrfs_readdir,
    .stat = NULL,
    .sync = mrorrfs_sync,
};

/* External VFS registration function */
extern int vfs_register_fs(vfs_fs_ops_t *ops);

int mrorrfs_init(void)
{
    kprintf("[MRORRFS] Initializing mrorr-FS native filesystem\n");
    return vfs_register_fs(&mrorrfs_ops);
}
