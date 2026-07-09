/*
 * NyxOS Kernel - Virtual File System (VFS) Layer
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Provides a unified interface for all filesystem types.
 * Supports both DOS-style paths (C:\DIR\FILE.TXT) and Unix-style (/dir/file).
 */

#include "../include/kernel.h"
#include "../include/types.h"

/* =========================================================================
 * VFS Constants
 * ========================================================================= */

#define VFS_MAX_MOUNTS          32
#define VFS_MAX_FILESYSTEMS     16
#define VFS_MAX_OPEN_FILES      1024
#define VFS_MAX_PATH            260     /* DOS MAX_PATH */
#define VFS_MAX_NAME            255
#define VFS_MAX_DRIVES          26      /* A: through Z: */

/* File types */
#define VFS_TYPE_FILE           0x01
#define VFS_TYPE_DIRECTORY      0x02
#define VFS_TYPE_SYMLINK        0x04
#define VFS_TYPE_DEVICE         0x08
#define VFS_TYPE_PIPE           0x10

/* File open flags */
#define VFS_O_READ              0x0001
#define VFS_O_WRITE             0x0002
#define VFS_O_RDWR             (VFS_O_READ | VFS_O_WRITE)
#define VFS_O_CREATE            0x0010
#define VFS_O_TRUNC             0x0020
#define VFS_O_APPEND            0x0040
#define VFS_O_EXCL              0x0080
#define VFS_O_DIRECTORY         0x0100

/* File seek modes */
#define VFS_SEEK_SET            0
#define VFS_SEEK_CUR            1
#define VFS_SEEK_END            2

/* File permissions */
#define VFS_PERM_READ           0x04
#define VFS_PERM_WRITE          0x02
#define VFS_PERM_EXEC           0x01

/* DOS file attributes */
#define DOS_ATTR_READONLY       0x01
#define DOS_ATTR_HIDDEN         0x02
#define DOS_ATTR_SYSTEM         0x04
#define DOS_ATTR_VOLUME         0x08
#define DOS_ATTR_DIRECTORY      0x10
#define DOS_ATTR_ARCHIVE        0x20

/* =========================================================================
 * VFS Data Structures
 * ========================================================================= */

/* Filesystem operations - implemented by each filesystem driver */
struct vfs_inode;
struct vfs_file;
struct vfs_dirent;

typedef struct vfs_fs_ops {
    const char *name;
    int (*mount)(struct vfs_mount *mnt, const char *device);
    int (*umount)(struct vfs_mount *mnt);
    int (*read_inode)(struct vfs_inode *inode);
    int (*write_inode)(struct vfs_inode *inode);
    int (*lookup)(struct vfs_inode *dir, const char *name, struct vfs_inode *result);
    int (*create)(struct vfs_inode *dir, const char *name, uint32_t mode, struct vfs_inode *result);
    int (*mkdir)(struct vfs_inode *dir, const char *name, struct vfs_inode *result);
    int (*unlink)(struct vfs_inode *dir, const char *name);
    int (*rmdir)(struct vfs_inode *dir, const char *name);
    int (*rename)(struct vfs_inode *old_dir, const char *old_name,
                  struct vfs_inode *new_dir, const char *new_name);
    int (*read)(struct vfs_file *file, void *buf, size_t size);
    int (*write)(struct vfs_file *file, const void *buf, size_t size);
    int (*readdir)(struct vfs_file *dir, struct vfs_dirent *dirent);
    int (*stat)(struct vfs_inode *inode, struct vfs_stat *stat);
    int (*sync)(struct vfs_mount *mnt);
} vfs_fs_ops_t;

/* Inode - represents a file or directory */
typedef struct vfs_inode {
    ino_t ino;                  /* Inode number */
    uint32_t type;              /* File type */
    uint32_t mode;              /* Permissions */
    uint32_t uid;
    uint32_t gid;
    uint64_t size;
    time_t atime;
    time_t mtime;
    time_t ctime;
    uint32_t nlinks;
    uint32_t dos_attr;          /* DOS attributes */

    /* Filesystem-specific data */
    void *fs_data;
    struct vfs_mount *mount;
    struct vfs_fs_ops *ops;

    /* Reference counting */
    int ref_count;

    /* 8.3 DOS filename */
    char dos_name[13];          /* e.g., "FILENAME.TXT" */
    char long_name[VFS_MAX_NAME + 1];
} vfs_inode_t;

/* Open file descriptor */
typedef struct vfs_file {
    vfs_inode_t *inode;
    uint64_t offset;            /* Current position */
    uint32_t flags;             /* Open flags */
    int ref_count;

    /* For directory iteration */
    uint32_t dir_index;

    /* Filesystem-specific data */
    void *fs_data;
} vfs_file_t;

/* Directory entry */
typedef struct vfs_dirent {
    ino_t ino;
    uint32_t type;
    uint32_t dos_attr;
    uint64_t size;
    char name[VFS_MAX_NAME + 1];
    char dos_name[13];
    time_t mtime;
} vfs_dirent_t;

/* File stat structure */
typedef struct vfs_stat {
    ino_t ino;
    uint32_t type;
    uint32_t mode;
    uint64_t size;
    uint32_t blocks;
    uint32_t block_size;
    time_t atime;
    time_t mtime;
    time_t ctime;
    uint32_t uid;
    uint32_t gid;
    uint32_t nlinks;
    uint32_t dos_attr;
} vfs_stat_t;

/* Mount point */
typedef struct vfs_mount {
    char device[VFS_MAX_PATH];          /* Device name or path */
    char mount_point[VFS_MAX_PATH];     /* Mount point path */
    char fs_type[32];                   /* Filesystem type name */
    char drive_letter;                  /* Drive letter (A-Z) or 0 */

    vfs_inode_t *root;                  /* Root inode of mounted fs */
    vfs_fs_ops_t *ops;                  /* Filesystem operations */
    void *fs_data;                      /* FS-specific data */

    uint32_t flags;
    bool active;
} vfs_mount_t;

/* =========================================================================
 * Global VFS State
 * ========================================================================= */

static struct {
    /* Registered filesystem types */
    vfs_fs_ops_t *fs_types[VFS_MAX_FILESYSTEMS];
    int num_fs_types;

    /* Active mount points */
    vfs_mount_t mounts[VFS_MAX_MOUNTS];
    int num_mounts;

    /* Drive letter mapping (DOS compatibility) */
    vfs_mount_t *drive_map[VFS_MAX_DRIVES];

    /* Open file table */
    vfs_file_t *open_files[VFS_MAX_OPEN_FILES];
    int num_open;

    /* Root filesystem */
    vfs_mount_t *root_mount;

    /* Current working directory (per-process in real impl) */
    char cwd[VFS_MAX_PATH];

    spinlock_t lock;
    bool initialized;
} vfs;

/* =========================================================================
 * Path Handling
 * ========================================================================= */

/* Convert DOS path to Unix-style internal path */
static void normalize_path(const char *input, char *output, size_t max_len)
{
    size_t j = 0;

    /* Handle drive letter (e.g., C:\DIR\FILE -> /C/DIR/FILE) */
    if (input[0] && input[1] == ':') {
        if (j + 2 < max_len) {
            output[j++] = '/';
            char letter = input[0];
            if (letter >= 'a' && letter <= 'z')
                letter -= 32;
            output[j++] = letter;
        }
        input += 2;
        if (*input == '\\' || *input == '/')
            input++;
    }

    while (*input && j < max_len - 1) {
        if (*input == '\\') {
            output[j++] = '/';
        } else {
            output[j++] = *input;
        }
        input++;
    }
    output[j] = '\0';

    /* Remove trailing slash */
    if (j > 1 && output[j - 1] == '/')
        output[j - 1] = '\0';
}

/* Get the drive letter from a path (returns 0 if no drive specified) */
static char get_drive_letter(const char *path)
{
    if (path[0] && path[1] == ':') {
        char letter = path[0];
        if (letter >= 'a' && letter <= 'z')
            letter -= 32;
        if (letter >= 'A' && letter <= 'Z')
            return letter;
    }
    return 0;
}

/* Find the mount point for a given path */
static vfs_mount_t *find_mount(const char *path)
{
    char letter = get_drive_letter(path);

    if (letter) {
        int idx = letter - 'A';
        if (idx >= 0 && idx < VFS_MAX_DRIVES && vfs.drive_map[idx])
            return vfs.drive_map[idx];
    }

    /* Try to find longest matching mount point */
    vfs_mount_t *best = NULL;
    int best_len = 0;

    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (!vfs.mounts[i].active)
            continue;

        int len = 0;
        const char *mp = vfs.mounts[i].mount_point;
        while (mp[len] && path[len] && mp[len] == path[len])
            len++;

        if (len > best_len && (path[len] == '/' || path[len] == '\0' || len == 0)) {
            best_len = len;
            best = &vfs.mounts[i];
        }
    }

    return best ? best : vfs.root_mount;
}

/* =========================================================================
 * Public VFS API
 * ========================================================================= */

/*
 * Initialize the VFS layer
 */
int vfs_init(void)
{
    kprintf("[VFS] Initializing Virtual File System\n");

    /* Clear all structures */
    for (int i = 0; i < VFS_MAX_FILESYSTEMS; i++)
        vfs.fs_types[i] = NULL;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
        vfs.mounts[i].active = false;
    for (int i = 0; i < VFS_MAX_DRIVES; i++)
        vfs.drive_map[i] = NULL;
    for (int i = 0; i < VFS_MAX_OPEN_FILES; i++)
        vfs.open_files[i] = NULL;

    vfs.num_fs_types = 0;
    vfs.num_mounts = 0;
    vfs.num_open = 0;
    vfs.root_mount = NULL;
    vfs.lock = (spinlock_t)SPINLOCK_INIT("vfs");

    /* Set default CWD */
    const char *default_cwd = "C:\\";
    int i = 0;
    while (default_cwd[i] && i < VFS_MAX_PATH - 1) {
        vfs.cwd[i] = default_cwd[i];
        i++;
    }
    vfs.cwd[i] = '\0';

    vfs.initialized = true;

    return STATUS_OK;
}

/*
 * Register a filesystem type
 */
int vfs_register_fs(vfs_fs_ops_t *ops)
{
    if (!ops || !ops->name)
        return STATUS_INVALID_ARG;

    if (vfs.num_fs_types >= VFS_MAX_FILESYSTEMS)
        return STATUS_NO_MEMORY;

    /* Check for duplicate */
    for (int i = 0; i < vfs.num_fs_types; i++) {
        /* Simple string compare */
        const char *a = vfs.fs_types[i]->name;
        const char *b = ops->name;
        bool match = true;
        while (*a && *b) {
            if (*a != *b) { match = false; break; }
            a++; b++;
        }
        if (match && *a == '\0' && *b == '\0')
            return STATUS_BUSY; /* Already registered */
    }

    vfs.fs_types[vfs.num_fs_types++] = ops;
    kprintf("[VFS] Registered filesystem: %s\n", ops->name);
    return STATUS_OK;
}

/*
 * Find a registered filesystem by name
 */
static vfs_fs_ops_t *find_fs_type(const char *name)
{
    for (int i = 0; i < vfs.num_fs_types; i++) {
        const char *a = vfs.fs_types[i]->name;
        const char *b = name;
        bool match = true;
        while (*a && *b) {
            if (*a != *b) { match = false; break; }
            a++; b++;
        }
        if (match && *a == '\0' && *b == '\0')
            return vfs.fs_types[i];
    }
    return NULL;
}

/*
 * Mount a filesystem
 *
 * @param device    Device name or identifier
 * @param mount_pt  Mount point path
 * @param fs_type   Filesystem type name (e.g., "mrorrfs", "fat32")
 * @param drive     Drive letter (A-Z) for DOS compatibility, or 0
 */
int vfs_mount(const char *device, const char *mount_pt,
              const char *fs_type, char drive)
{
    if (vfs.num_mounts >= VFS_MAX_MOUNTS)
        return STATUS_NO_MEMORY;

    vfs_fs_ops_t *ops = find_fs_type(fs_type);
    if (!ops) {
        kprintf("[VFS] Unknown filesystem type: %s\n", fs_type);
        return STATUS_NOT_FOUND;
    }

    /* Find a free mount slot */
    int slot = -1;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++) {
        if (!vfs.mounts[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0)
        return STATUS_NO_MEMORY;

    vfs_mount_t *mnt = &vfs.mounts[slot];

    /* Copy device and mount point */
    int i = 0;
    while (device && device[i] && i < VFS_MAX_PATH - 1) {
        mnt->device[i] = device[i]; i++;
    }
    mnt->device[i] = '\0';

    i = 0;
    while (mount_pt && mount_pt[i] && i < VFS_MAX_PATH - 1) {
        mnt->mount_point[i] = mount_pt[i]; i++;
    }
    mnt->mount_point[i] = '\0';

    i = 0;
    while (fs_type && fs_type[i] && i < 31) {
        mnt->fs_type[i] = fs_type[i]; i++;
    }
    mnt->fs_type[i] = '\0';

    mnt->ops = ops;
    mnt->drive_letter = drive;

    /* Call filesystem-specific mount */
    if (ops->mount) {
        int status = ops->mount(mnt, device);
        if (status != STATUS_OK)
            return status;
    }

    mnt->active = true;
    vfs.num_mounts++;

    /* Set up drive letter mapping */
    if (drive >= 'A' && drive <= 'Z') {
        vfs.drive_map[drive - 'A'] = mnt;
    } else if (drive >= 'a' && drive <= 'z') {
        vfs.drive_map[drive - 'a'] = mnt;
    }

    /* Set as root mount if mounting at / */
    if (mount_pt[0] == '/' && mount_pt[1] == '\0')
        vfs.root_mount = mnt;

    kprintf("[VFS] Mounted %s on %s (type: %s, drive: %c:)\n",
            device, mount_pt, fs_type, drive ? drive : '-');

    return STATUS_OK;
}

/*
 * Open a file
 */
vfs_file_t *vfs_open(const char *path, uint32_t flags)
{
    if (!path)
        return NULL;

    /* Normalize path */
    char norm_path[VFS_MAX_PATH];
    normalize_path(path, norm_path, VFS_MAX_PATH);

    /* Find mount point */
    vfs_mount_t *mnt = find_mount(path);
    if (!mnt || !mnt->ops)
        return NULL;

    /* Allocate file structure */
    vfs_file_t *file = (vfs_file_t *)kmalloc(sizeof(vfs_file_t));
    if (!file)
        return NULL;

    file->offset = 0;
    file->flags = flags;
    file->ref_count = 1;
    file->dir_index = 0;
    file->fs_data = NULL;

    /* Allocate inode */
    file->inode = (vfs_inode_t *)kmalloc(sizeof(vfs_inode_t));
    if (!file->inode) {
        kfree(file);
        return NULL;
    }

    file->inode->mount = mnt;
    file->inode->ops = mnt->ops;
    file->inode->ref_count = 1;

    /* Use filesystem's lookup to find the file */
    if (mnt->ops->lookup && mnt->root) {
        int status = mnt->ops->lookup(mnt->root, norm_path, file->inode);
        if (status != STATUS_OK && !(flags & VFS_O_CREATE)) {
            kfree(file->inode);
            kfree(file);
            return NULL;
        }
    }

    /* Register in open file table */
    spin_lock(&vfs.lock);
    for (int i = 0; i < VFS_MAX_OPEN_FILES; i++) {
        if (!vfs.open_files[i]) {
            vfs.open_files[i] = file;
            vfs.num_open++;
            break;
        }
    }
    spin_unlock(&vfs.lock);

    return file;
}

/*
 * Close a file
 */
int vfs_close(vfs_file_t *file)
{
    if (!file)
        return STATUS_INVALID_ARG;

    file->ref_count--;
    if (file->ref_count > 0)
        return STATUS_OK;

    /* Remove from open file table */
    spin_lock(&vfs.lock);
    for (int i = 0; i < VFS_MAX_OPEN_FILES; i++) {
        if (vfs.open_files[i] == file) {
            vfs.open_files[i] = NULL;
            vfs.num_open--;
            break;
        }
    }
    spin_unlock(&vfs.lock);

    if (file->inode) {
        file->inode->ref_count--;
        if (file->inode->ref_count <= 0)
            kfree(file->inode);
    }

    kfree(file);
    return STATUS_OK;
}

/*
 * Read from a file
 */
int vfs_read(vfs_file_t *file, void *buf, size_t size)
{
    if (!file || !buf || !file->inode || !file->inode->ops)
        return STATUS_INVALID_ARG;

    if (file->inode->ops->read)
        return file->inode->ops->read(file, buf, size);

    return STATUS_NOT_SUPPORTED;
}

/*
 * Write to a file
 */
int vfs_write(vfs_file_t *file, const void *buf, size_t size)
{
    if (!file || !buf || !file->inode || !file->inode->ops)
        return STATUS_INVALID_ARG;

    if (file->inode->ops->write)
        return file->inode->ops->write(file, buf, size);

    return STATUS_NOT_SUPPORTED;
}

/*
 * Seek within a file
 */
int64_t vfs_seek(vfs_file_t *file, int64_t offset, int whence)
{
    if (!file || !file->inode)
        return STATUS_INVALID_ARG;

    int64_t new_offset;

    switch (whence) {
    case VFS_SEEK_SET:
        new_offset = offset;
        break;
    case VFS_SEEK_CUR:
        new_offset = (int64_t)file->offset + offset;
        break;
    case VFS_SEEK_END:
        new_offset = (int64_t)file->inode->size + offset;
        break;
    default:
        return STATUS_INVALID_ARG;
    }

    if (new_offset < 0)
        return STATUS_INVALID_ARG;

    file->offset = (uint64_t)new_offset;
    return new_offset;
}

/*
 * Read a directory entry
 */
int vfs_readdir(vfs_file_t *dir, vfs_dirent_t *dirent)
{
    if (!dir || !dirent || !dir->inode || !dir->inode->ops)
        return STATUS_INVALID_ARG;

    if (dir->inode->type != VFS_TYPE_DIRECTORY)
        return STATUS_INVALID_ARG;

    if (dir->inode->ops->readdir)
        return dir->inode->ops->readdir(dir, dirent);

    return STATUS_NOT_SUPPORTED;
}

/*
 * Get file status
 */
int vfs_stat(const char *path, vfs_stat_t *stat)
{
    if (!path || !stat)
        return STATUS_INVALID_ARG;

    vfs_file_t *file = vfs_open(path, VFS_O_READ);
    if (!file)
        return STATUS_NOT_FOUND;

    if (file->inode->ops->stat) {
        int status = file->inode->ops->stat(file->inode, stat);
        vfs_close(file);
        return status;
    }

    /* Fallback: fill from inode */
    stat->ino = file->inode->ino;
    stat->type = file->inode->type;
    stat->mode = file->inode->mode;
    stat->size = file->inode->size;
    stat->atime = file->inode->atime;
    stat->mtime = file->inode->mtime;
    stat->ctime = file->inode->ctime;
    stat->dos_attr = file->inode->dos_attr;

    vfs_close(file);
    return STATUS_OK;
}

/*
 * Change current working directory
 */
int vfs_chdir(const char *path)
{
    if (!path)
        return STATUS_INVALID_ARG;

    /* Normalize and store */
    spin_lock(&vfs.lock);

    int i = 0;
    while (path[i] && i < VFS_MAX_PATH - 1) {
        vfs.cwd[i] = path[i];
        i++;
    }
    vfs.cwd[i] = '\0';

    spin_unlock(&vfs.lock);
    return STATUS_OK;
}

/*
 * Get current working directory
 */
const char *vfs_getcwd(void)
{
    return vfs.cwd;
}

/*
 * Create a directory
 */
int vfs_mkdir(const char *path, uint32_t mode)
{
    if (!path)
        return STATUS_INVALID_ARG;

    vfs_mount_t *mnt = find_mount(path);
    if (!mnt || !mnt->ops || !mnt->ops->mkdir)
        return STATUS_NOT_SUPPORTED;

    vfs_inode_t result;
    result.mount = mnt;
    result.ops = mnt->ops;

    char norm_path[VFS_MAX_PATH];
    normalize_path(path, norm_path, VFS_MAX_PATH);

    return mnt->ops->mkdir(mnt->root, norm_path, &result);
}

/*
 * Delete a file
 */
int vfs_unlink(const char *path)
{
    if (!path)
        return STATUS_INVALID_ARG;

    vfs_mount_t *mnt = find_mount(path);
    if (!mnt || !mnt->ops || !mnt->ops->unlink)
        return STATUS_NOT_SUPPORTED;

    char norm_path[VFS_MAX_PATH];
    normalize_path(path, norm_path, VFS_MAX_PATH);

    return mnt->ops->unlink(mnt->root, norm_path);
}
