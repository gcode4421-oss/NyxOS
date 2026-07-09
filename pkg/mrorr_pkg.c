/*
 * NyxOS Kernel - mrorr Package Manager Core
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Built-in package manager for mrorr OS.
 * Handles .mpkg binary packages with dependency resolution.
 *
 * Package format (.mpkg):
 *   [Header: 64 bytes]
 *     magic:     4 bytes "MPKG"
 *     version:   4 bytes
 *     name_len:  4 bytes
 *     dep_count: 4 bytes
 *     file_count:4 bytes
 *     total_size:8 bytes
 *     checksum:  4 bytes (CRC32)
 *     reserved:  32 bytes
 *   [Manifest: variable]
 *     name, version, arch, dependencies
 *   [Files: variable]
 *     file entries with path, permissions, data
 */

#include "../include/kernel.h"
#include "../include/types.h"

/* =========================================================================
 * Package Format Definitions
 * ========================================================================= */

#define MPKG_MAGIC              0x4D504B47  /* "MPKG" */
#define MPKG_VERSION            1
#define MPKG_MAX_NAME           128
#define MPKG_MAX_VERSION        32
#define MPKG_MAX_DEPS           64
#define MPKG_MAX_FILES          4096
#define MPKG_MAX_REPOS          16

/* Package header (on-disk format) */
typedef struct PACKED {
    uint32_t magic;
    uint32_t version;
    uint32_t name_len;
    uint32_t dep_count;
    uint32_t file_count;
    uint64_t total_size;
    uint32_t checksum;          /* CRC32 of payload */
    uint32_t header_checksum;   /* CRC32 of header (excluding this field) */
    uint8_t  reserved[28];
} mpkg_header_t;

/* Package manifest */
typedef struct {
    char name[MPKG_MAX_NAME];
    char version[MPKG_MAX_VERSION];
    char arch[16];              /* "x86_64", "arm64", "any" */
    char maintainer[64];
    char description[256];
    char repo[32];              /* Repository name */
    uint64_t installed_size;
    uint64_t download_size;
    uint32_t flags;
} mpkg_manifest_t;

/* Package dependency */
typedef struct {
    char name[MPKG_MAX_NAME];
    char version_op[4];         /* ">=", "<=", "=", "!=" */
    char version[MPKG_MAX_VERSION];
    bool optional;
} mpkg_dep_t;

/* Package file entry */
typedef struct PACKED {
    uint32_t path_len;
    uint32_t data_size;
    uint32_t permissions;
    uint32_t compression;       /* 0=none, 1=lz4, 2=zstd */
    uint32_t original_size;     /* Before compression */
    uint32_t checksum;
    /* Followed by: path[path_len], data[data_size] */
} mpkg_file_entry_t;

/* Installed package record */
typedef struct {
    mpkg_manifest_t manifest;
    mpkg_dep_t deps[MPKG_MAX_DEPS];
    uint32_t dep_count;
    time_t install_time;
    bool installed;
} installed_pkg_t;

/* Repository */
typedef struct {
    char name[32];
    char url[256];
    bool enabled;
    bool local;                 /* USB/SD card repo */
    time_t last_update;
    uint32_t pkg_count;
} pkg_repo_t;

/* =========================================================================
 * Package Manager State
 * ========================================================================= */

static struct {
    /* Installed packages */
    installed_pkg_t *installed;
    uint32_t installed_count;
    uint32_t installed_capacity;

    /* Repositories */
    pkg_repo_t repos[MPKG_MAX_REPOS];
    uint32_t repo_count;

    /* Cache directory */
    char cache_dir[256];

    /* Statistics */
    uint64_t total_installed;
    uint64_t total_removed;
    uint64_t total_downloaded;

    spinlock_t lock;
    bool initialized;
} pkg_mgr;

/* =========================================================================
 * CRC32 Implementation
 * ========================================================================= */

static uint32_t crc32_table[256];
static bool crc32_initialized = false;

static void crc32_init_table(void)
{
    if (crc32_initialized) return;

    for (uint32_t i = 0; i < 256; i++) {
        uint32_t crc = i;
        for (int j = 0; j < 8; j++) {
            if (crc & 1)
                crc = (crc >> 1) ^ 0xEDB88320;
            else
                crc >>= 1;
        }
        crc32_table[i] = crc;
    }
    crc32_initialized = true;
}

static uint32_t crc32(const void *data, size_t length, uint32_t crc)
{
    if (!crc32_initialized)
        crc32_init_table();

    const uint8_t *buf = (const uint8_t *)data;
    crc = ~crc;

    for (size_t i = 0; i < length; i++)
        crc = crc32_table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);

    return ~crc;
}

/* =========================================================================
 * Version Comparison
 * ========================================================================= */

/* Compare version strings (semantic versioning: major.minor.patch) */
static int version_compare(const char *v1, const char *v2)
{
    int a[3] = {0, 0, 0};
    int b[3] = {0, 0, 0};

    /* Parse v1 */
    int idx = 0;
    while (*v1 && idx < 3) {
        if (*v1 == '.') { idx++; v1++; continue; }
        if (*v1 >= '0' && *v1 <= '9')
            a[idx] = a[idx] * 10 + (*v1 - '0');
        v1++;
    }

    /* Parse v2 */
    idx = 0;
    while (*v2 && idx < 3) {
        if (*v2 == '.') { idx++; v2++; continue; }
        if (*v2 >= '0' && *v2 <= '9')
            b[idx] = b[idx] * 10 + (*v2 - '0');
        v2++;
    }

    for (int i = 0; i < 3; i++) {
        if (a[i] != b[i])
            return a[i] - b[i];
    }
    return 0;
}

/* Check if version satisfies a constraint */
static bool version_satisfies(const char *version, const char *op,
                               const char *constraint)
{
    int cmp = version_compare(version, constraint);

    if (op[0] == '=' && op[1] == '\0')
        return cmp == 0;
    if (op[0] == '>' && op[1] == '=')
        return cmp >= 0;
    if (op[0] == '<' && op[1] == '=')
        return cmp <= 0;
    if (op[0] == '>' && op[1] == '\0')
        return cmp > 0;
    if (op[0] == '<' && op[1] == '\0')
        return cmp < 0;
    if (op[0] == '!' && op[1] == '=')
        return cmp != 0;

    return true; /* No constraint */
}

/* =========================================================================
 * Dependency Resolution
 * ========================================================================= */

/* Simple string comparison */
static int str_eq(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}

/* Check if a package is installed */
static installed_pkg_t *find_installed(const char *name)
{
    for (uint32_t i = 0; i < pkg_mgr.installed_count; i++) {
        if (pkg_mgr.installed[i].installed &&
            str_eq(pkg_mgr.installed[i].manifest.name, name))
            return &pkg_mgr.installed[i];
    }
    return NULL;
}

/*
 * Resolve dependencies for a package
 * Returns a list of packages that need to be installed
 * (including the package itself)
 *
 * Uses simple DFS with cycle detection
 */
typedef struct {
    char names[64][MPKG_MAX_NAME];
    int count;
} dep_resolve_list_t;

static int resolve_deps_recursive(const char *name,
                                   dep_resolve_list_t *list,
                                   dep_resolve_list_t *visiting)
{
    /* Check for cycles */
    for (int i = 0; i < visiting->count; i++) {
        if (str_eq(visiting->names[i], name)) {
            kprintf("[MRORR] Circular dependency detected: %s\n", name);
            return STATUS_ERROR;
        }
    }

    /* Already resolved? */
    for (int i = 0; i < list->count; i++) {
        if (str_eq(list->names[i], name))
            return STATUS_OK;
    }

    /* Already installed? */
    installed_pkg_t *inst = find_installed(name);
    if (inst)
        return STATUS_OK;

    /* Add to visiting set */
    if (visiting->count >= 64)
        return STATUS_NO_MEMORY;
    int i = 0;
    while (name[i] && i < MPKG_MAX_NAME - 1) {
        visiting->names[visiting->count][i] = name[i];
        i++;
    }
    visiting->names[visiting->count][i] = '\0';
    visiting->count++;

    /* In a real implementation, we'd look up the package in repos
     * and resolve its dependencies recursively */

    /* Remove from visiting set */
    visiting->count--;

    /* Add to resolve list */
    if (list->count >= 64)
        return STATUS_NO_MEMORY;
    i = 0;
    while (name[i] && i < MPKG_MAX_NAME - 1) {
        list->names[list->count][i] = name[i];
        i++;
    }
    list->names[list->count][i] = '\0';
    list->count++;

    return STATUS_OK;
}

/* =========================================================================
 * Package Operations
 * ========================================================================= */

/*
 * Initialize the package manager
 */
int pkg_init(void)
{
    kprintf("[MRORR] Initializing package manager\n");

    pkg_mgr.installed = NULL;
    pkg_mgr.installed_count = 0;
    pkg_mgr.installed_capacity = 0;
    pkg_mgr.repo_count = 0;
    pkg_mgr.total_installed = 0;
    pkg_mgr.total_removed = 0;
    pkg_mgr.total_downloaded = 0;
    pkg_mgr.lock = (spinlock_t)SPINLOCK_INIT("pkg");

    /* Set cache directory */
    const char *cache = "C:\\SYSTEM\\CACHE\\MRORR";
    int i = 0;
    while (cache[i] && i < 255) {
        pkg_mgr.cache_dir[i] = cache[i];
        i++;
    }
    pkg_mgr.cache_dir[i] = '\0';

    /* Add default repositories */
    const char *default_repos[][2] = {
        {"core",  "http://repo.mrorr-os.org/core"},
        {"extra", "http://repo.mrorr-os.org/extra"},
        {"games", "http://repo.mrorr-os.org/games"},
        {"dev",   "http://repo.mrorr-os.org/dev"},
    };

    for (int r = 0; r < 4; r++) {
        pkg_repo_t *repo = &pkg_mgr.repos[pkg_mgr.repo_count];

        i = 0;
        while (default_repos[r][0][i] && i < 31) {
            repo->name[i] = default_repos[r][0][i];
            i++;
        }
        repo->name[i] = '\0';

        i = 0;
        while (default_repos[r][1][i] && i < 255) {
            repo->url[i] = default_repos[r][1][i];
            i++;
        }
        repo->url[i] = '\0';

        repo->enabled = true;
        repo->local = false;
        repo->last_update = 0;
        repo->pkg_count = 0;

        pkg_mgr.repo_count++;
    }

    /* Allocate installed packages array */
    pkg_mgr.installed_capacity = 256;
    pkg_mgr.installed = (installed_pkg_t *)kcalloc(
        pkg_mgr.installed_capacity, sizeof(installed_pkg_t));

    if (!pkg_mgr.installed)
        return STATUS_NO_MEMORY;

    /* Register core system packages as "installed" */
    const char *core_pkgs[][2] = {
        {"mrorr-shell", "0.1.0"},
        {"mrorr-fs", "0.1.0"},
        {"mrorr-libc", "0.1.0"},
        {"mrorr-kernel", "0.1.0"},
    };

    for (int p = 0; p < 4; p++) {
        installed_pkg_t *pkg = &pkg_mgr.installed[pkg_mgr.installed_count];

        i = 0;
        while (core_pkgs[p][0][i] && i < MPKG_MAX_NAME - 1) {
            pkg->manifest.name[i] = core_pkgs[p][0][i];
            i++;
        }
        pkg->manifest.name[i] = '\0';

        i = 0;
        while (core_pkgs[p][1][i] && i < MPKG_MAX_VERSION - 1) {
            pkg->manifest.version[i] = core_pkgs[p][1][i];
            i++;
        }
        pkg->manifest.version[i] = '\0';

        const char *arch = ARCH_NAME;
        i = 0;
        while (arch[i] && i < 15) {
            pkg->manifest.arch[i] = arch[i];
            i++;
        }
        pkg->manifest.arch[i] = '\0';

        pkg->installed = true;
        pkg_mgr.installed_count++;
    }

    /* Initialize CRC32 table */
    crc32_init_table();

    pkg_mgr.initialized = true;
    return STATUS_OK;
}

/*
 * Install a package
 */
int pkg_install(const char *name)
{
    if (!name || !pkg_mgr.initialized)
        return STATUS_INVALID_ARG;

    spin_lock(&pkg_mgr.lock);

    /* Check if already installed */
    if (find_installed(name)) {
        kprintf("[MRORR] Package %s is already installed\n", name);
        spin_unlock(&pkg_mgr.lock);
        return STATUS_OK;
    }

    /* Resolve dependencies */
    dep_resolve_list_t resolve_list = { .count = 0 };
    dep_resolve_list_t visiting = { .count = 0 };

    int status = resolve_deps_recursive(name, &resolve_list, &visiting);
    if (status != STATUS_OK) {
        spin_unlock(&pkg_mgr.lock);
        return status;
    }

    /* Install each package in order */
    for (int i = 0; i < resolve_list.count; i++) {
        kprintf("[MRORR] Installing %s...\n", resolve_list.names[i]);

        /* Add to installed list */
        if (pkg_mgr.installed_count >= pkg_mgr.installed_capacity) {
            /* Grow array */
            uint32_t new_cap = pkg_mgr.installed_capacity * 2;
            installed_pkg_t *new_arr = (installed_pkg_t *)kcalloc(
                new_cap, sizeof(installed_pkg_t));
            if (!new_arr) {
                spin_unlock(&pkg_mgr.lock);
                return STATUS_NO_MEMORY;
            }

            /* Copy existing entries */
            for (uint32_t j = 0; j < pkg_mgr.installed_count; j++)
                new_arr[j] = pkg_mgr.installed[j];

            kfree(pkg_mgr.installed);
            pkg_mgr.installed = new_arr;
            pkg_mgr.installed_capacity = new_cap;
        }

        installed_pkg_t *pkg = &pkg_mgr.installed[pkg_mgr.installed_count];

        /* Copy name */
        int j = 0;
        while (resolve_list.names[i][j] && j < MPKG_MAX_NAME - 1) {
            pkg->manifest.name[j] = resolve_list.names[i][j];
            j++;
        }
        pkg->manifest.name[j] = '\0';

        /* Default version */
        const char *ver = "0.1.0";
        j = 0;
        while (ver[j] && j < MPKG_MAX_VERSION - 1) {
            pkg->manifest.version[j] = ver[j];
            j++;
        }
        pkg->manifest.version[j] = '\0';

        pkg->installed = true;
        pkg_mgr.installed_count++;
        pkg_mgr.total_installed++;
    }

    spin_unlock(&pkg_mgr.lock);
    return STATUS_OK;
}

/*
 * Remove a package
 */
int pkg_remove(const char *name)
{
    if (!name || !pkg_mgr.initialized)
        return STATUS_INVALID_ARG;

    spin_lock(&pkg_mgr.lock);

    installed_pkg_t *pkg = find_installed(name);
    if (!pkg) {
        kprintf("[MRORR] Package %s is not installed\n", name);
        spin_unlock(&pkg_mgr.lock);
        return STATUS_NOT_FOUND;
    }

    /* Check if any other package depends on this one */
    for (uint32_t i = 0; i < pkg_mgr.installed_count; i++) {
        if (!pkg_mgr.installed[i].installed)
            continue;

        for (uint32_t d = 0; d < pkg_mgr.installed[i].dep_count; d++) {
            if (str_eq(pkg_mgr.installed[i].deps[d].name, name)) {
                kprintf("[MRORR] Cannot remove %s: required by %s\n",
                        name, pkg_mgr.installed[i].manifest.name);
                spin_unlock(&pkg_mgr.lock);
                return STATUS_BUSY;
            }
        }
    }

    /* Mark as removed */
    pkg->installed = false;
    pkg_mgr.total_removed++;

    kprintf("[MRORR] Package %s removed\n", name);

    spin_unlock(&pkg_mgr.lock);
    return STATUS_OK;
}

/*
 * Validate an .mpkg file
 */
int pkg_validate(const void *data, size_t size)
{
    if (!data || size < sizeof(mpkg_header_t))
        return STATUS_INVALID_ARG;

    const mpkg_header_t *header = (const mpkg_header_t *)data;

    /* Check magic */
    if (header->magic != MPKG_MAGIC) {
        kprintf("[MRORR] Invalid package: bad magic\n");
        return STATUS_INVALID_ARG;
    }

    /* Check version */
    if (header->version > MPKG_VERSION) {
        kprintf("[MRORR] Package version %u not supported (max %u)\n",
                header->version, MPKG_VERSION);
        return STATUS_NOT_SUPPORTED;
    }

    /* Verify header checksum */
    uint32_t computed = crc32(data, sizeof(mpkg_header_t) - 4, 0);
    if (computed != header->header_checksum) {
        kprintf("[MRORR] Package header checksum mismatch\n");
        return STATUS_ERROR;
    }

    /* Verify size */
    if (header->total_size > size) {
        kprintf("[MRORR] Package truncated\n");
        return STATUS_ERROR;
    }

    return STATUS_OK;
}

/*
 * Update package lists from repositories
 */
int pkg_update(void)
{
    kprintf("[MRORR] Updating package lists...\n");

    for (uint32_t i = 0; i < pkg_mgr.repo_count; i++) {
        if (!pkg_mgr.repos[i].enabled)
            continue;

        if (pkg_mgr.repos[i].local) {
            kprintf("  Reading local repo: %s\n", pkg_mgr.repos[i].name);
        } else {
            kprintf("  Fetching: %s (%s)\n",
                    pkg_mgr.repos[i].name, pkg_mgr.repos[i].url);
        }

        /* In a real implementation, download and parse package index */
        pkg_mgr.repos[i].last_update = 0; /* Would be current time */
    }

    kprintf("[MRORR] Package lists updated.\n");
    return STATUS_OK;
}

/*
 * Add a repository
 */
int pkg_add_repo(const char *name, const char *url)
{
    if (pkg_mgr.repo_count >= MPKG_MAX_REPOS)
        return STATUS_NO_MEMORY;

    pkg_repo_t *repo = &pkg_mgr.repos[pkg_mgr.repo_count];

    int i = 0;
    while (name && name[i] && i < 31) {
        repo->name[i] = name[i]; i++;
    }
    repo->name[i] = '\0';

    i = 0;
    while (url && url[i] && i < 255) {
        repo->url[i] = url[i]; i++;
    }
    repo->url[i] = '\0';

    repo->enabled = true;
    repo->local = false;
    repo->last_update = 0;
    repo->pkg_count = 0;

    pkg_mgr.repo_count++;

    kprintf("[MRORR] Repository added: %s (%s)\n", name, url);
    return STATUS_OK;
}

/*
 * Get installed package count
 */
uint32_t pkg_get_installed_count(void)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < pkg_mgr.installed_count; i++) {
        if (pkg_mgr.installed[i].installed)
            count++;
    }
    return count;
}
