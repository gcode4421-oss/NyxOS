/*
 * NyxOS Kernel - ATA/IDE Storage Driver
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * ATA PIO mode driver for IDE/SATA storage devices.
 * Supports ATA-6 (LBA48), IDENTIFY DEVICE, and basic read/write operations.
 * DMA support can be added later for performance.
 */

#include "../../include/kernel.h"
#include "../../include/arch.h"
#include "../../include/types.h"

#if defined(ARCH_X86_64) || defined(ARCH_X86)

/* =========================================================================
 * ATA I/O Port Definitions
 * ========================================================================= */

/* Primary ATA bus (IRQ 14) */
#define ATA_PRIMARY_IO          0x1F0
#define ATA_PRIMARY_CTRL        0x3F6
#define ATA_PRIMARY_IRQ         14

/* Secondary ATA bus (IRQ 15) */
#define ATA_SECONDARY_IO        0x170
#define ATA_SECONDARY_CTRL      0x376
#define ATA_SECONDARY_IRQ       15

/* ATA Register Offsets (from base I/O) */
#define ATA_REG_DATA            0x00
#define ATA_REG_ERROR           0x01
#define ATA_REG_FEATURES        0x01
#define ATA_REG_SECTORS         0x02
#define ATA_REG_LBA_LOW         0x03
#define ATA_REG_LBA_MID         0x04
#define ATA_REG_LBA_HIGH        0x05
#define ATA_REG_DRIVE           0x06
#define ATA_REG_STATUS          0x07
#define ATA_REG_COMMAND         0x07

/* Control Register Bits */
#define ATA_CTRL_NIEN           0x02    /* No Interrupt */
#define ATA_CTRL_SRST           0x04    /* Software Reset */
#define ATA_CTRL_HOB            0x80    /* High Order Byte */

/* Status Register Bits */
#define ATA_SR_BSY              0x80    /* Busy */
#define ATA_SR_DRDY             0x40    /* Drive Ready */
#define ATA_SR_DF               0x20    /* Drive Fault */
#define ATA_SR_DSC              0x10    /* Drive Seek Complete */
#define ATA_SR_DRQ              0x08    /* Data Request */
#define ATA_SR_CORR             0x04    /* Corrected Data */
#define ATA_SR_IDX              0x02    /* Index */
#define ATA_SR_ERR              0x01    /* Error */

/* Error Register Bits */
#define ATA_ER_BBK              0x80    /* Bad Block */
#define ATA_ER_UNC              0x40    /* Uncorrectable Data */
#define ATA_ER_MC               0x20    /* Media Changed */
#define ATA_ER_IDNF             0x10    /* ID Not Found */
#define ATA_ER_MCR              0x08    /* Media Change Request */
#define ATA_ER_ABRT             0x04    /* Aborted Command */
#define ATA_ER_TK0NF            0x02    /* Track 0 Not Found */
#define ATA_ER_AMNF             0x01    /* Address Mark Not Found */

/* ATA Commands */
#define ATA_CMD_READ_SECTORS    0x20    /* Read sectors (PIO, LBA28) */
#define ATA_CMD_READ_EXT        0x24    /* Read sectors (PIO, LBA48) */
#define ATA_CMD_WRITE_SECTORS   0x30    /* Write sectors (PIO, LBA28) */
#define ATA_CMD_WRITE_EXT       0x34    /* Write sectors (PIO, LBA48) */
#define ATA_CMD_FLUSH           0xE7    /* Flush cache (LBA28) */
#define ATA_CMD_FLUSH_EXT       0xEA    /* Flush cache (LBA48) */
#define ATA_CMD_IDENTIFY        0xEC    /* Identify device */
#define ATA_CMD_IDENTIFY_PACKET 0xA1    /* Identify packet device (CDROM) */
#define ATA_CMD_PACKET          0xA0    /* Send packet (CDROM) */

/* Drive Select */
#define ATA_DRIVE_MASTER        0x00
#define ATA_DRIVE_SLAVE         0x10

/* Maximum drives supported */
#define ATA_MAX_DRIVES          4

/* =========================================================================
 * ATA Device Structure
 * ========================================================================= */

typedef struct {
    bool present;
    bool is_atapi;              /* CD-ROM / DVD */
    bool lba48;                 /* Supports 48-bit LBA */
    bool dma;                   /* Supports DMA */

    uint16_t io_base;           /* I/O port base */
    uint16_t ctrl_base;         /* Control port base */
    uint8_t  drive;             /* 0 = Master, 1 = Slave */
    uint8_t  irq;               /* IRQ number */

    /* Device information (from IDENTIFY) */
    char model[41];
    char serial[21];
    char firmware[9];

    uint64_t sectors;           /* Total sectors */
    uint32_t sector_size;       /* Bytes per sector (usually 512) */
    uint32_t max_lba28;         /* Max sectors for LBA28 */

    /* Capabilities */
    uint16_t capabilities;
    uint16_t multiword_dma;
    uint16_t pio_modes;

    /* Statistics */
    uint64_t read_count;
    uint64_t write_count;
    uint64_t error_count;
} ata_drive_t;

/* =========================================================================
 * Global State
 * ========================================================================= */

static ata_drive_t drives[ATA_MAX_DRIVES];
static spinlock_t ata_lock = SPINLOCK_INIT("ata");

/* =========================================================================
 * Low-Level ATA I/O Functions
 * ========================================================================= */

/* Wait for BSY to clear, return status */
static uint8_t ata_wait_bsy(uint16_t io_base)
{
    uint8_t status;
    int timeout = 100000;

    do {
        status = inb(io_base + ATA_REG_STATUS);
        if (!(status & ATA_SR_BSY))
            return status;
        io_wait();
    } while (--timeout > 0);

    return status;
}

/* Wait for DRQ (Data Request) to be set */
static uint8_t ata_wait_drq(uint16_t io_base)
{
    uint8_t status;
    int timeout = 100000;

    do {
        status = inb(io_base + ATA_REG_STATUS);
        if (status & ATA_SR_ERR)
            return status;
        if (status & ATA_SR_DF)
            return status;
        if (status & ATA_SR_DRQ)
            return status;
        io_wait();
    } while (--timeout > 0);

    return status;
}

/* Wait for drive to be ready (DRDY set, BSY clear) */
static uint8_t ata_wait_ready(uint16_t io_base)
{
    uint8_t status;
    int timeout = 100000;

    do {
        status = inb(io_base + ATA_REG_STATUS);
        if (!(status & ATA_SR_BSY) && (status & ATA_SR_DRDY))
            return status;
        io_wait();
    } while (--timeout > 0);

    return status;
}

/* Select a drive on the bus */
static void ata_select_drive(ata_drive_t *drv)
{
    uint8_t drive_sel = ATA_DRIVE_MASTER;
    if (drv->drive == 1)
        drive_sel = ATA_DRIVE_SLAVE;

    outb(drv->io_base + ATA_REG_DRIVE, 0xE0 | drive_sel);

    /* Wait 400ns for drive selection to settle */
    io_wait();
    io_wait();
    io_wait();
    io_wait();
}

/* Software reset the ATA bus */
static void ata_software_reset(uint16_t ctrl_base)
{
    outb(ctrl_base, ATA_CTRL_SRST);
    io_wait();
    io_wait();
    io_wait();
    io_wait();
    outb(ctrl_base, 0);

    /* Wait for BSY to clear after reset */
    int timeout = 10000;
    while (timeout-- > 0) {
        uint8_t status = inb(ctrl_base - 0x1A + ATA_REG_STATUS);
        if (!(status & ATA_SR_BSY))
            break;
    }
}

/* =========================================================================
 * IDENTIFY DEVICE
 * ========================================================================= */

static int ata_identify(ata_drive_t *drv)
{
    uint16_t buf[256];

    /* Select drive */
    uint8_t drive_sel = (drv->drive == 0) ? 0xA0 : 0xB0;
    outb(drv->io_base + ATA_REG_DRIVE, drive_sel);

    /* Clear sector count and LBA registers */
    outb(drv->io_base + ATA_REG_SECTORS, 0);
    outb(drv->io_base + ATA_REG_LBA_LOW, 0);
    outb(drv->io_base + ATA_REG_LBA_MID, 0);
    outb(drv->io_base + ATA_REG_LBA_HIGH, 0);

    /* Send IDENTIFY command */
    outb(drv->io_base + ATA_REG_COMMAND, ATA_CMD_IDENTIFY);
    io_wait();

    /* Check if drive exists */
    uint8_t status = inb(drv->io_base + ATA_REG_STATUS);
    if (status == 0)
        return STATUS_NOT_FOUND;

    /* Wait for BSY to clear */
    status = ata_wait_bsy(drv->io_base);

    /* Check for ATAPI (LBA_MID=0x14, LBA_HIGH=0xEB) */
    uint8_t lba_mid = inb(drv->io_base + ATA_REG_LBA_MID);
    uint8_t lba_high = inb(drv->io_base + ATA_REG_LBA_HIGH);

    if (lba_mid == 0x14 && lba_high == 0xEB) {
        /* ATAPI device (CD/DVD) - try IDENTIFY PACKET */
        drv->is_atapi = true;
        outb(drv->io_base + ATA_REG_COMMAND, ATA_CMD_IDENTIFY_PACKET);
        io_wait();
        status = ata_wait_bsy(drv->io_base);
    } else if (lba_mid != 0x00 || lba_high != 0x00) {
        /* Unknown device type */
        return STATUS_NOT_SUPPORTED;
    }

    /* Wait for DRQ or ERR */
    status = ata_wait_drq(drv->io_base);

    if (status & ATA_SR_ERR) {
        return STATUS_ERROR;
    }

    if (!(status & ATA_SR_DRQ)) {
        return STATUS_TIMEOUT;
    }

    /* Read 256 words of identification data */
    for (int i = 0; i < 256; i++)
        buf[i] = inw(drv->io_base + ATA_REG_DATA);

    /* Extract model string (words 27-46, 40 chars, byte-swapped) */
    for (int i = 0; i < 20; i++) {
        drv->model[i * 2] = (buf[27 + i] >> 8) & 0xFF;
        drv->model[i * 2 + 1] = buf[27 + i] & 0xFF;
    }
    drv->model[40] = '\0';
    /* Trim trailing spaces */
    for (int i = 39; i >= 0 && drv->model[i] == ' '; i--)
        drv->model[i] = '\0';

    /* Extract serial number (words 10-19, 20 chars) */
    for (int i = 0; i < 10; i++) {
        drv->serial[i * 2] = (buf[10 + i] >> 8) & 0xFF;
        drv->serial[i * 2 + 1] = buf[10 + i] & 0xFF;
    }
    drv->serial[20] = '\0';

    /* Extract firmware revision (words 23-26, 8 chars) */
    for (int i = 0; i < 4; i++) {
        drv->firmware[i * 2] = (buf[23 + i] >> 8) & 0xFF;
        drv->firmware[i * 2 + 1] = buf[23 + i] & 0xFF;
    }
    drv->firmware[8] = '\0';

    /* Capabilities */
    drv->capabilities = buf[49];

    /* Check LBA48 support (bit 10 of word 83) */
    drv->lba48 = (buf[83] & (1 << 10)) != 0;

    /* Get total sectors */
    if (drv->lba48) {
        /* LBA48: 48-bit sector count in words 100-103 */
        drv->sectors = (uint64_t)buf[100] |
                       ((uint64_t)buf[101] << 16) |
                       ((uint64_t)buf[102] << 32) |
                       ((uint64_t)buf[103] << 48);
    } else {
        /* LBA28: 28-bit sector count in words 60-61 */
        drv->sectors = (uint32_t)buf[60] | ((uint32_t)buf[61] << 16);
        drv->max_lba28 = (uint32_t)drv->sectors;
    }

    drv->sector_size = 512;
    drv->present = true;

    return STATUS_OK;
}

/* =========================================================================
 * Read/Write Operations
 * ========================================================================= */

/*
 * Read sectors from drive using PIO mode
 *
 * @param drv       Drive to read from
 * @param lba       Logical Block Address (starting sector)
 * @param count     Number of sectors to read
 * @param buffer    Destination buffer (must be count * 512 bytes)
 * @return          STATUS_OK on success
 */
int ata_read_sectors(ata_drive_t *drv, uint64_t lba, uint32_t count,
                     void *buffer)
{
    if (!drv || !drv->present || !buffer || count == 0)
        return STATUS_INVALID_ARG;

    if (count > 256)
        return STATUS_INVALID_ARG;

    spin_lock(&ata_lock);

    ata_select_drive(drv);
    ata_wait_ready(drv->io_base);

    if (drv->lba48 && (lba + count > 0x0FFFFFFF || count > 255)) {
        /* LBA48 mode */
        outb(drv->io_base + ATA_REG_SECTORS, (count >> 8) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_LOW, (lba >> 24) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_MID, (lba >> 32) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_HIGH, (lba >> 40) & 0xFF);
        outb(drv->io_base + ATA_REG_SECTORS, count & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_LOW, lba & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_MID, (lba >> 8) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_HIGH, (lba >> 16) & 0xFF);
        outb(drv->io_base + ATA_REG_DRIVE,
             0x40 | (drv->drive ? ATA_DRIVE_SLAVE : ATA_DRIVE_MASTER));

        outb(drv->io_base + ATA_REG_COMMAND, ATA_CMD_READ_EXT);
    } else {
        /* LBA28 mode */
        outb(drv->io_base + ATA_REG_SECTORS, count & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_LOW, lba & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_MID, (lba >> 8) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_HIGH, (lba >> 16) & 0xFF);
        outb(drv->io_base + ATA_REG_DRIVE,
             0xE0 | (drv->drive ? ATA_DRIVE_SLAVE : ATA_DRIVE_MASTER) |
             ((lba >> 24) & 0x0F));

        outb(drv->io_base + ATA_REG_COMMAND, ATA_CMD_READ_SECTORS);
    }

    /* Read data sector by sector */
    uint16_t *buf = (uint16_t *)buffer;

    for (uint32_t s = 0; s < count; s++) {
        /* Wait for DRQ */
        uint8_t status = ata_wait_drq(drv->io_base);

        if (status & (ATA_SR_ERR | ATA_SR_DF)) {
            drv->error_count++;
            spin_unlock(&ata_lock);
            return STATUS_IO_ERROR;
        }

        /* Read 256 words (512 bytes) */
        for (int i = 0; i < 256; i++)
            buf[s * 256 + i] = inw(drv->io_base + ATA_REG_DATA);
    }

    drv->read_count += count;
    spin_unlock(&ata_lock);
    return STATUS_OK;
}

/*
 * Write sectors to drive using PIO mode
 */
int ata_write_sectors(ata_drive_t *drv, uint64_t lba, uint32_t count,
                      const void *buffer)
{
    if (!drv || !drv->present || !buffer || count == 0)
        return STATUS_INVALID_ARG;

    if (count > 256)
        return STATUS_INVALID_ARG;

    spin_lock(&ata_lock);

    ata_select_drive(drv);
    ata_wait_ready(drv->io_base);

    if (drv->lba48 && (lba + count > 0x0FFFFFFF || count > 255)) {
        /* LBA48 mode */
        outb(drv->io_base + ATA_REG_SECTORS, (count >> 8) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_LOW, (lba >> 24) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_MID, (lba >> 32) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_HIGH, (lba >> 40) & 0xFF);
        outb(drv->io_base + ATA_REG_SECTORS, count & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_LOW, lba & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_MID, (lba >> 8) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_HIGH, (lba >> 16) & 0xFF);
        outb(drv->io_base + ATA_REG_DRIVE,
             0x40 | (drv->drive ? ATA_DRIVE_SLAVE : ATA_DRIVE_MASTER));

        outb(drv->io_base + ATA_REG_COMMAND, ATA_CMD_WRITE_EXT);
    } else {
        /* LBA28 mode */
        outb(drv->io_base + ATA_REG_SECTORS, count & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_LOW, lba & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_MID, (lba >> 8) & 0xFF);
        outb(drv->io_base + ATA_REG_LBA_HIGH, (lba >> 16) & 0xFF);
        outb(drv->io_base + ATA_REG_DRIVE,
             0xE0 | (drv->drive ? ATA_DRIVE_SLAVE : ATA_DRIVE_MASTER) |
             ((lba >> 24) & 0x0F));

        outb(drv->io_base + ATA_REG_COMMAND, ATA_CMD_WRITE_SECTORS);
    }

    /* Write data sector by sector */
    const uint16_t *buf = (const uint16_t *)buffer;

    for (uint32_t s = 0; s < count; s++) {
        /* Wait for DRQ */
        uint8_t status = ata_wait_drq(drv->io_base);

        if (status & (ATA_SR_ERR | ATA_SR_DF)) {
            drv->error_count++;
            spin_unlock(&ata_lock);
            return STATUS_IO_ERROR;
        }

        /* Write 256 words (512 bytes) */
        for (int i = 0; i < 256; i++)
            outw(drv->io_base + ATA_REG_DATA, buf[s * 256 + i]);

        /* Wait for drive to process */
        ata_wait_bsy(drv->io_base);
    }

    /* Flush write cache */
    outb(drv->io_base + ATA_REG_COMMAND,
         drv->lba48 ? ATA_CMD_FLUSH_EXT : ATA_CMD_FLUSH);
    ata_wait_bsy(drv->io_base);

    drv->write_count += count;
    spin_unlock(&ata_lock);
    return STATUS_OK;
}

/* =========================================================================
 * ATA Initialization
 * ========================================================================= */

int ata_init(void)
{
    kprintf("[ATA] Scanning for ATA devices...\n");

    /* Initialize drive structures */
    for (int i = 0; i < ATA_MAX_DRIVES; i++) {
        drives[i].present = false;
        drives[i].is_atapi = false;
        drives[i].lba48 = false;
        drives[i].dma = false;
        drives[i].read_count = 0;
        drives[i].write_count = 0;
        drives[i].error_count = 0;
    }

    /* Primary bus: Master + Slave */
    drives[0].io_base = ATA_PRIMARY_IO;
    drives[0].ctrl_base = ATA_PRIMARY_CTRL;
    drives[0].drive = 0;
    drives[0].irq = ATA_PRIMARY_IRQ;

    drives[1].io_base = ATA_PRIMARY_IO;
    drives[1].ctrl_base = ATA_PRIMARY_CTRL;
    drives[1].drive = 1;
    drives[1].irq = ATA_PRIMARY_IRQ;

    /* Secondary bus: Master + Slave */
    drives[2].io_base = ATA_SECONDARY_IO;
    drives[2].ctrl_base = ATA_SECONDARY_CTRL;
    drives[2].drive = 0;
    drives[2].irq = ATA_SECONDARY_IRQ;

    drives[3].io_base = ATA_SECONDARY_IO;
    drives[3].ctrl_base = ATA_SECONDARY_CTRL;
    drives[3].drive = 1;
    drives[3].irq = ATA_SECONDARY_IRQ;

    /* Software reset both buses */
    ata_software_reset(ATA_PRIMARY_CTRL);
    ata_software_reset(ATA_SECONDARY_CTRL);

    /* Identify each drive */
    int found = 0;
    for (int i = 0; i < ATA_MAX_DRIVES; i++) {
        if (ata_identify(&drives[i]) == STATUS_OK) {
            found++;
            if (drives[i].is_atapi) {
                kprintf("[ATA] Drive %d: %s (ATAPI/CDROM, FW %s)\n",
                        i, drives[i].model, drives[i].firmware);
            } else {
                uint64_t size_mb = (drives[i].sectors * 512) / (1024 * 1024);
                kprintf("[ATA] Drive %d: %s (%llu MB, %s, %s)\n",
                        i, drives[i].model, size_mb,
                        drives[i].lba48 ? "LBA48" : "LBA28",
                        drives[i].firmware);
            }
        }
    }

    if (found == 0) {
        kprintf("[ATA] No ATA devices found\n");
        return STATUS_NOT_FOUND;
    }

    kprintf("[ATA] Found %d ATA device(s)\n", found);
    return STATUS_OK;
}

/* Get drive by index */
ata_drive_t *ata_get_drive(int index)
{
    if (index < 0 || index >= ATA_MAX_DRIVES)
        return NULL;
    if (!drives[index].present)
        return NULL;
    return &drives[index];
}

/* Get drive by letter (A=0, B=1, C=2, etc.) */
ata_drive_t *ata_get_drive_by_letter(char letter)
{
    int index;
    if (letter >= 'A' && letter <= 'D')
        index = letter - 'A';
    else if (letter >= 'a' && letter <= 'd')
        index = letter - 'a';
    else
        return NULL;

    return ata_get_drive(index);
}

#else /* Non-x86 architectures */

int ata_init(void)
{
    kprintf("[ATA] ATA driver not available on this architecture\n");
    return STATUS_NOT_SUPPORTED;
}

#endif /* Architecture selection */
