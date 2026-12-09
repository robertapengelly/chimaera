/******************************************************************************
 * @file            main.c
 *****************************************************************************/
#include    <corazon/hid/kbd.h>
#include    <corazon/storage/ata.h>
#include    <corazon/storage/disk.h>
#include    <corazon/utils/misc.h>
#include    <corazon/vfs/msdos.h>
#include    <corazon/vfs/node.h>
#include    <corazon/vfs/vfs.h>
#include    <corazon/acpi.h>
#include    <corazon/console.h>
#include    <corazon/cpu.h>
#include    <corazon/timer.h>

#include    <fcntl.h>
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

extern void mmu_mark_region_unused (uint64_t base, uint64_t length);
extern void mmu_initialize (uint32_t high_mem);

extern int cmos_get_unix_time (uint64_t *seconds);
extern int console_get_char (void);

extern int vfs_root_registered (void);
extern int init_floppies (uint64_t boot_checksum);

extern void hdd_install (uint64_t boot_hash, int disks);
extern struct fs_node *hdd_get_disk (int index, int *number);

__attribute__ ((packed)) struct mem_zone {

    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t attributes;

};

__attribute__ ((packed)) typedef struct mod_info {

    uintptr_t start_address;
    size_t length;

} mod_info_t;

__attribute__ ((packed)) struct boot_info {

    uint64_t boot_checksum;
    
    console_info_t console;
    void *acpi_rsdp;
    
    uint32_t mmap_size;
    void *mmap_addr;
    
    uint32_t mem_upper;
    
    mod_info_t *mod_info;
    uint64_t no_mods;

};

static struct fs_node *select_fixed_disk (void) {

    struct fs_node *node;
    struct disk *disk;
    
    int count, number, ch, escape = 0;
    kprintf ("\nSelect an installation disk\n\n");
    
    for (count = 0; (node = hdd_get_disk (count, &number)); count++) {
    
        disk = (struct disk *) node->data;
        kprintf ("%d. /dev/disk%02d (%lu MiB)\n", count + 1, number, (unsigned long) ((uint64_t) disk->total_sectors * disk->sector_size / (1024 * 1024)));
    
    }
    
    if (!count) {
    
        kprintf ("No fixed disks found.\n");
        return 0;
    
    }
    
    kprintf ("\nSelect a disk (1-%d), or Q to cancel: ", count);
    
    for (;;) {
    
        if ((ch = console_get_char ()) < 0) {
        
            delay (1);
            continue;
        
        }
        
        if (escape == 1) {
        
            escape = ch == '[' ? 2 : 0;
            continue;
        
        }
        
        if (escape == 2) {
        
            if (ch >= 0x40 && ch <= 0x7E) {
                escape = 0;
            }
            
            continue;
        
        }
        
        if (ch == 0x1B) {
        
            escape = 1;
            continue;
        
        }
        
        if (node) {

            if (ch == 'y' || ch == 'Y') {

                kprintf ("%c\n", ch);
                return node;

            }

            if (ch == 'n' || ch == 'N') {

                kprintf ("%c\nInstallation cancelled.\n", ch);
                return 0;

            }

            continue;

        }
        
        if (ch == 'q' || ch == 'Q') {
        
            kprintf ("\nInstallation cancelled.\n");
            return 0;
        
        }
        
        if (ch >= '1' && ch - '1' < count) {
        
            kprintf ("%c\n", ch);
            
            if ((node = hdd_get_disk (ch - '1', &number))) {
                kprintf ("\nAll contents on /dev/disk%02d will be erased and used for the system.\nContinue? [y/n]: ", number);
            }
        
        }
    
    }

}

static unsigned char mbr_sector[] = {

    0xfa, 0xfc, 0xb8, 0xc0, 0x07, 0x8e, 0xd8, 0xb8,
    0x60, 0x00, 0x8e, 0xc0, 0x31, 0xf6, 0x31, 0xff,
    0xb9, 0x00, 0x01, 0xf3, 0xa5, 0xea, 0x1a, 0x00,
    0x60, 0x00, 0x8c, 0xc8, 0x8e, 0xd8, 0x31, 0xc0,
    0x8e, 0xc0, 0x31, 0xc0, 0x8e, 0xd0, 0xbc, 0x00,
    0x06, 0xfb, 0xbf, 0xbe, 0x01, 0xf6, 0x05, 0x80,
    0x75, 0x28, 0x83, 0xc7, 0x10, 0x81, 0xff, 0xfe,
    0x01, 0x72, 0xf2, 0xe8, 0x79, 0x00, 0x4e, 0x6f,
    0x20, 0x61, 0x63, 0x74, 0x69, 0x76, 0x65, 0x20,
    0x70, 0x61, 0x72, 0x74, 0x69, 0x74, 0x69, 0x6f,
    0x6e, 0x20, 0x66, 0x6f, 0x75, 0x6e, 0x64, 0x0d,
    0x0a, 0x00, 0xe8, 0x6f, 0x00, 0x72, 0x14, 0x26,
    0x81, 0x3e, 0xfe, 0x7d, 0x55, 0xaa, 0x75, 0x2f,
    0x8b, 0x5d, 0x08, 0x8b, 0x4d, 0x0a, 0xea, 0x00,
    0x7c, 0x00, 0x00, 0xe8, 0x41, 0x00, 0x52, 0x65,
    0x61, 0x64, 0x20, 0x65, 0x72, 0x72, 0x6f, 0x72,
    0x20, 0x77, 0x68, 0x69, 0x6c, 0x65, 0x20, 0x72,
    0x65, 0x61, 0x64, 0x69, 0x6e, 0x67, 0x20, 0x64,
    0x72, 0x69, 0x76, 0x65, 0x0d, 0x0a, 0x00, 0xe8,
    0x1d, 0x00, 0x56, 0x42, 0x52, 0x20, 0x6d, 0x69,
    0x73, 0x73, 0x69, 0x6e, 0x67, 0x20, 0x41, 0x41,
    0x35, 0x35, 0x20, 0x73, 0x69, 0x67, 0x6e, 0x61,
    0x74, 0x75, 0x72, 0x65, 0x0d, 0x0a, 0x00, 0x5e,
    0xeb, 0x07, 0xb4, 0x0e, 0xbb, 0x07, 0x00, 0xcd,
    0x10, 0xac, 0x08, 0xc0, 0x75, 0xf4, 0x31, 0xc0,
    0xcd, 0x16, 0xcd, 0x19, 0xb4, 0x41, 0xbb, 0xaa,
    0x55, 0xf9, 0xcd, 0x13, 0x72, 0x1e, 0xd1, 0xe9,
    0x81, 0xdb, 0x54, 0xaa, 0x75, 0x16, 0x8b, 0x45,
    0x08, 0xa3, 0x0c, 0x01, 0x8b, 0x45, 0x0a, 0xa3,
    0x0e, 0x01, 0xb8, 0x00, 0x42, 0xbe, 0x04, 0x01,
    0xf9, 0xcd, 0x13, 0xc3, 0xb8, 0x01, 0x02, 0xbb,
    0x00, 0x7c, 0x8b, 0x4d, 0x02, 0x8a, 0x75, 0x01,
    0xf9, 0xcd, 0x13, 0xc3, 0x10, 0x00, 0x01, 0x00,
    0x00, 0x7c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x50, 0x53, 0x51, 0x57,
    0xb1, 0x04, 0xbf, 0x04, 0x00, 0xd3, 0xc0, 0x50,
    0x24, 0x0f, 0x3c, 0x0a, 0x73, 0x04, 0x04, 0x30,
    0xeb, 0x02, 0x04, 0x37, 0xb4, 0x0e, 0xbb, 0x07,
    0x00, 0xcd, 0x10, 0x58, 0x4f, 0x75, 0xe6, 0x5f,
    0x59, 0x5b, 0x58, 0xc3, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00

};

static uint32_t generate_signature (void) {

    uint32_t signature = (uint32_t) get_uptime_milliseconds ();
    uint64_t seconds;
    
    if (cmos_get_unix_time (&seconds)) {
    
        signature ^= (uint32_t) seconds;
        signature *= 16777619U;
        signature ^= (uint32_t) (seconds >> 32);
    
    }
    
    return signature ? signature : 1;

}

static int install_mbr (struct fs_node *node) {

    struct disk *disk;
    
    uint32_t heads, sectors, start, end, chs_end, cylinder;
    unsigned char *scratch, *partition;
    
    int ret;
    
    if (!node || !(disk = (struct disk *) node->data) || !node->write) {
        return 1;
    }
    
    heads = disk->heads_per_cylinder;
    sectors = disk->sectors_per_track;
    
    if (disk->sector_size != 512 || !heads || heads > 256 || !sectors || sectors > 63 || disk->total_sectors <= sectors || disk->total_sectors > 0x100000000ULL) {
        return 1;
    }
    
    start = sectors;
    
    end = (uint32_t) (disk->total_sectors - 1);
    chs_end = heads * sectors * 1024 - 1;
    
    if (!(scratch = kmalloc (disk->sector_size))) {
        return 1;
    }
    
    memset (scratch, 0, disk->sector_size);
    memcpy (scratch, mbr_sector, sizeof (mbr_sector));
    
    int_to_array (scratch + 0x1B8, generate_signature (), 4);
    
    partition = scratch + 0x1BE;
    partition[0] = 0x80;
    partition[1] = (start / sectors) % heads;
    partition[2] = 1;
    partition[3] = start / (heads * sectors);
    partition[4] = end > chs_end ? 0x0C : 0x0B;
    
    int_to_array (partition + 8, start, 4);
    int_to_array (partition + 12, disk->total_sectors - start, 4);
    
    if (end > chs_end) {
        end = chs_end;
    }
    
    cylinder = end / (heads * sectors);
    
    partition[5] = (end / sectors) % heads;
    partition[6] = (end % sectors + 1) | ((cylinder >> 2) & 0xC0);
    partition[7] = cylinder & 0xFF;
    
    scratch[510] = 0x55;
    scratch[511] = 0xAA;
    
    ret = node->write (node, scratch, (uint64_t) 0, (size_t) 1);
    kfree (scratch);
    
    return ret;

}

unsigned char fat32_vbr[] = {

    0xeb, 0x58, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0xfa, 0xfc, 0xea, 0x65, 0x00, 0xc0,
    0x07, 0x00, 0x00, 0x60, 0x00, 0x0e, 0x1f, 0x31,
    0xc0, 0x8e, 0xd0, 0xbd, 0x00, 0x7c, 0x8d, 0x66,
    0xc0, 0xfb, 0x88, 0x56, 0x40, 0xb4, 0x08, 0xcd,
    0x13, 0x72, 0x0c, 0x83, 0xe1, 0x3f, 0x89, 0x4e,
    0x18, 0x88, 0xf1, 0x41, 0x89, 0x4e, 0x1a, 0x8b,
    0x76, 0x1c, 0x8b, 0x7e, 0x1e, 0x03, 0x76, 0x0e,
    0x83, 0xd7, 0x00, 0x89, 0x76, 0xe8, 0x89, 0x7e,
    0xea, 0x8a, 0x46, 0x10, 0x98, 0x50, 0xf7, 0x66,
    0x26, 0x01, 0xc7, 0x58, 0xf7, 0x66, 0x24, 0x01,
    0xf0, 0x11, 0xfa, 0x89, 0x46, 0xec, 0x89, 0x56,
    0xee, 0x8b, 0x46, 0x0b, 0xd1, 0xe8, 0xd1, 0xe8,
    0x48, 0x89, 0x46, 0xf0, 0x31, 0xc9, 0x91, 0x41,
    0x40, 0xd1, 0xe9, 0x83, 0xf9, 0x01, 0x75, 0xf8,
    0x89, 0x46, 0xf2, 0x49, 0x8b, 0x46, 0x2c, 0x8b,
    0x56, 0x2e, 0x52, 0x50, 0xe8, 0x78, 0x00, 0x73,
    0x08, 0xe8, 0x9e, 0x00, 0x4e, 0x46, 0x0d, 0x0a,
    0x00, 0x53, 0xc4, 0x1e, 0x61, 0x00, 0x06, 0xe8,
    0xcc, 0x00, 0x07, 0x52, 0x50, 0x8b, 0x46, 0x0b,
    0xbe, 0xef, 0x01, 0xb9, 0x0b, 0x00, 0x89, 0xc7,
    0x83, 0xef, 0x20, 0xf3, 0xa6, 0x74, 0x12, 0x83,
    0xe8, 0x20, 0x75, 0xec, 0x58, 0x5a, 0x5b, 0x4b,
    0x75, 0xd7, 0x58, 0x5a, 0xe8, 0x80, 0x00, 0xeb,
    0xc1, 0x26, 0x8b, 0x45, 0x0f, 0x26, 0x8b, 0x55,
    0x09, 0x29, 0xdb, 0x30, 0xed, 0x8a, 0x4e, 0x0d,
    0x89, 0xce, 0x83, 0xfe, 0x02, 0x73, 0x03, 0xbe,
    0x02, 0x00, 0x52, 0x50, 0x53, 0xe8, 0x1f, 0x00,
    0x72, 0x16, 0x89, 0xdf, 0x29, 0xde, 0x5b, 0xe8,
    0x7c, 0x00, 0x4f, 0x75, 0xfa, 0x58, 0x5a, 0x21,
    0xf6, 0x74, 0x05, 0xe8, 0x49, 0x00, 0xeb, 0xe2,
    0x8a, 0x4e, 0x40, 0xff, 0x2e, 0x61, 0x00, 0x81,
    0xfa, 0xff, 0x0f, 0x75, 0x07, 0x3d, 0xf8, 0xff,
    0x72, 0x02, 0xf9, 0xc3, 0x89, 0xd1, 0x83, 0xe8,
    0x02, 0x83, 0xd9, 0x00, 0x8a, 0x5e, 0x0d, 0x4b,
    0x28, 0xff, 0x43, 0x91, 0xf7, 0xe3, 0x91, 0xf7,
    0xe3, 0x01, 0xca, 0x03, 0x46, 0xec, 0x03, 0x56,
    0xee, 0xc3, 0x5e, 0xeb, 0x07, 0xb4, 0x0e, 0xbb,
    0x07, 0x00, 0xcd, 0x10, 0xac, 0x20, 0xc0, 0x75,
    0xf4, 0x31, 0xc0, 0xcd, 0x16, 0xcd, 0x19, 0x89,
    0xc7, 0x23, 0x7e, 0xf0, 0x8b, 0x4e, 0xf2, 0xd1,
    0xea, 0xd1, 0xd8, 0xe2, 0xfa, 0xd1, 0xe7, 0xd1,
    0xe7, 0x03, 0x46, 0xe8, 0x13, 0x56, 0xea, 0x06,
    0x53, 0xe8, 0x0a, 0x00, 0x5b, 0x07, 0x26, 0x8b,
    0x05, 0x26, 0x8b, 0x55, 0x02, 0xc3, 0x50, 0x52,
    0xf7, 0x76, 0x18, 0x87, 0xd1, 0x41, 0x31, 0xd2,
    0xf7, 0x76, 0x1a, 0x88, 0xc5, 0xd0, 0xcc, 0xd0,
    0xcc, 0x08, 0xe1, 0x88, 0xd6, 0xb8, 0x01, 0x02,
    0x8a, 0x56, 0x40, 0xcd, 0x13, 0x73, 0x02, 0xcd,
    0x18, 0x8b, 0x46, 0x0b, 0xb1, 0x04, 0xd3, 0xe8,
    0x8c, 0xc1, 0x01, 0xc1, 0x8e, 0xc1, 0x5a, 0x58,
    0x83, 0xc0, 0x01, 0x83, 0xd2, 0x00, 0xc3, 0x4b,
    0x41, 0x49, 0x53, 0x48, 0x49, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x00, 0x00, 0x00, 0x00, 0x55, 0xaa

};

static int format_fat32 (struct fs_node *node, uint32_t *start_sector) {

    struct disk *disk;
    
    uint32_t start, total, sectors_per_cluster, fat_sectors, clusters;
    uint32_t available, divisor, root, sector, count;
    uint32_t reserved = 32, batch = 32;
    
    unsigned char *scratch, *partition;
    int ret = 1;
    
    if (!node || !(disk = (struct disk *) node->data) || !node->read || !node->write || disk->sector_size != sizeof (fat32_vbr)) {
        return 1;
    }
    
    if (!(scratch = kmalloc (batch * disk->sector_size))) {
        return 1;
    }
    
    if (node->read (node, scratch, (uint64_t) 0, (size_t) 1)) {
        goto done;
    }
    
    partition = scratch + 0x1BE;
    
    if (scratch[510] != 0x55 || scratch[511] != 0xAA || partition[0] != 0x80 || (partition[4] != 0x0B && partition[4] != 0x0C)) {
        goto done;
    }
    
    start = (uint32_t) array_to_int (partition + 8, 4);
    total = (uint32_t) array_to_int (partition + 12, 4);
    
    if (!start || start >= disk->total_sectors || total > disk->total_sectors - start || total <= reserved) {
        goto done;
    }
    
    if (start >= 0x10000000UL || total > 0x10000000UL - start) {
        goto done;
    }
    
    if (total <= 532480UL) {
        sectors_per_cluster = 1;
    } else if (total <= 16777216UL) {
        sectors_per_cluster = 8;
    } else if (total <= 33554432UL) {
        sectors_per_cluster = 16;
    } else if (total <= 67108864UL) {
        sectors_per_cluster = 32;
    } else {
        sectors_per_cluster = 64;
    }
    
    available = total - reserved;
    divisor = (disk->sector_size / 4) * sectors_per_cluster + 2;
    
    fat_sectors = available / divisor + 1;
    
    if (available % divisor + sectors_per_cluster >= divisor) {
        fat_sectors++;
    }
    
    if (fat_sectors * 2 >= available) {
        goto done;
    }
    
    clusters = (available - fat_sectors * 2) / sectors_per_cluster;
    
    if (clusters < 65525UL || clusters > 0x0FFFFFEEUL) {
        goto done;
    }
    
    root = reserved + fat_sectors * 2;
    memset (scratch, 0, batch * disk->sector_size);
    
    for (sector = 0; sector < root + sectors_per_cluster; sector += count) {
    
        count = root + sectors_per_cluster - sector;
        
        if (count > batch) {
            count = batch;
        }
        
        if (node->write (node, scratch, (uint64_t) (start + sector), (size_t) count)) {
            goto done;
        }
    
    }
    
    int_to_array (scratch + 0, 0x0FFFFFF8UL, 4);
    int_to_array (scratch + 4, 0x0FFFFFFFUL, 4);
    int_to_array (scratch + 8, 0x0FFFFFFFUL, 4);
    
    if (node->write (node, scratch, (uint64_t) (start + reserved), (size_t) 1) || node->write (node, scratch, (uint64_t) (start + reserved + fat_sectors), (size_t) 1)) {
        goto done;
    }
    
    memset (scratch, 0, disk->sector_size);
    
    int_to_array (scratch + 0,   0x41615252UL, 4);
    int_to_array (scratch + 484, 0x61417272UL, 4);
    int_to_array (scratch + 488, clusters - 1, 4);
    int_to_array (scratch + 492, 3, 4);
    int_to_array (scratch + 508, 0xAA550000UL, 4);
    
    if (node->write (node, scratch, (uint64_t) (start + 1), (size_t) 1) || node->write (node, scratch, (uint64_t) (start + 7), (size_t) 1)) {
        goto done;
    }
    
    memcpy (scratch, fat32_vbr, sizeof (fat32_vbr));
    memcpy (scratch + 3, "CHIMAERA", 8);
    
    int_to_array (scratch + 11, disk->sector_size, 2);
    scratch[13] = sectors_per_cluster;
    
    int_to_array (scratch + 14, reserved, 2);
    
    scratch[16] = 2;
    scratch[21] = 0xF8;
    
    int_to_array (scratch + 24, disk->sectors_per_track, 2);
    int_to_array (scratch + 26, disk->heads_per_cylinder, 2);
    int_to_array (scratch + 28, start, 4);
    int_to_array (scratch + 32, total, 4);
    int_to_array (scratch + 36, fat_sectors, 4);
    int_to_array (scratch + 44, 2, 4);
    int_to_array (scratch + 48, 1, 2);
    int_to_array (scratch + 50, 6, 2);
    
    scratch[64] = 0x80;
    scratch[66] = 0x29;
    
    int_to_array (scratch + 67, generate_signature (), 4);
    
    memcpy (scratch + 71, "NO NAME    ", 11);
    memcpy (scratch + 82, "FAT32   ", 8);
    
    if (node->write (node, scratch, (uint64_t) (start + 6), (size_t) 1) || node->write (node, scratch, (uint64_t) start, (size_t) 1)) {
        goto done;
    }
    
    *start_sector = start;
    ret = 0;

done:

    kfree (scratch);
    return ret;

}

static int mount_fat32 (struct fs_node *node, uint32_t start, const char *path) {

    struct fs_node *child;
    unsigned char scratch[512];
    
    if (node->read (node, scratch, (uint64_t) start, (size_t) 1)) {
        return 1;
    }
    
    if (scratch[510] != 0x55 || scratch[511] != 0xAA || array_to_int (scratch + 28, 4) != start) {
        return 1;
    }
    
    if (!(child = msdos_probe (node, scratch))) {
        return 1;
    }
    
    child->flags = INO_BLK;
    child->creation_time = node->creation_time;
    
    if (!vfs_mount (path, child)) {
    
        kfree (child->data);
        kfree (child);
        
        return 1;
    
    }
    
    return 0;

}

#define     ARCHIVE_BLOCK_SIZE          32768
#define     ARCHIVE_PATH_MAX            4096

struct archive_reader {

    struct fs_node *node;
    unsigned char *buffer;
    
    size_t offset, length;

};

static int archive_read (struct archive_reader *reader, void *data, size_t count) {

    unsigned char *p = (unsigned char *) data;
    
    size_t copy;
    int ret;
    
    while (count) {
    
        if (reader->offset == reader->length) {
        
            if ((ret = vfs_read (reader->node, reader->buffer, ARCHIVE_BLOCK_SIZE)) <= 0 || ret > ARCHIVE_BLOCK_SIZE) {
                return 1;
            }
            
            reader->offset = 0;
            reader->length = (size_t) ret;
        
        }
        
        copy = reader->length - reader->offset;
        
        if (copy > count) {
            copy = count;
        }
        
        memcpy (p, reader->buffer + reader->offset, copy);
        
        reader->offset += copy;
        p += copy;
        count -= copy;
    
    }
    
    return 0;

}

static int archive_path_valid (const char *path, size_t length) {

    size_t i, component = 0;
    unsigned char ch;
    
    for (i = 0; i <= length; i++) {
    
        if (i == length || path[i] == '/') {
        
            if (!component || component > 255 || path[i - 1] == '.' || path[i - 1] == ' ') {
                return 0;
            }
            
            component = 0;
        
        } else {
        
            ch = (unsigned char) path[i];
            
            if (ch < ' ' || ch == 0x7F || strchr ("\\:\"*<>?|", ch)) {
                return 0;
            }
            
            component++;
        
        }
    
    }
    
    return 1;

}

static int archive_decompress (const unsigned char *input, size_t length, unsigned char *output, size_t size) {

    size_t in = 0, out = 0, distance, count;
    unsigned int flags, bit, token;
    
    while (out < size) {
    
        if (in == length) {
            return 1;
        }
        
        flags = input[in++];
        
        for (bit = 0; bit < 8 && out < size; bit++, flags >>= 1) {
        
            if (flags & 1) {
            
                if (in == length) {
                    return 1;
                }
                
                output[out++] = input[in++];
            
            } else {
            
                if (length - in < 2) {
                    return 1;
                }
                
                token = (unsigned int) input[in] | ((unsigned int) input[in + 1] << 8);
                in += 2;
                
                distance = (token >> 4) + 1;
                count = (token & 15) + 3;
                
                if (distance > out || count > size - out) {
                    return 1;
                }
                
                while (count--) {
                
                    output[out] = output[out - distance];
                    out++;
                
                }
            
            }
        
        }
        
        if (flags) {
            return 1;
        }
    
    }
    
    return in != length;

}

static uint32_t archive_crc (uint32_t crc, const unsigned char *data, size_t count) {

    size_t i;
    int bit;
    
    for (i = 0; i < count; i++) {
    
        crc ^= data[i];
        
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320UL : 0);
        }
    
    }
    
    return crc;

}

static int archive_extract_file (struct archive_reader *reader, struct fs_node *file, unsigned char *input, unsigned char *output, uint32_t remaining) {

    unsigned char header[4];
    uint32_t crc = 0xFFFFFFFFUL;
    
    size_t size, length, written;
    int ret;
    
    while (remaining) {
    
        size = remaining > ARCHIVE_BLOCK_SIZE ? ARCHIVE_BLOCK_SIZE : remaining;
        
        if (archive_read (reader, header, 2)) {
            return 1;
        }
        
        length = (size_t) array_to_int (header, 2);
        
        if (length) {
        
            if (length >= size || archive_read (reader, input, length) || archive_decompress (input, length, output, size)) {
                return 1;
            }
        
        } else if (archive_read (reader, output, size)) {
            return 1;
        }
        
        crc = archive_crc (crc, output, size);
        
        for (written = 0; written < size; written += (size_t) ret) {
        
            if ((ret = vfs_write (file, output + written, size - written)) <= 0 || (size_t) ret > size - written) {
                return 1;
            }
        
        }
        
        remaining -= (uint32_t) size;
    
    }
    
    if (archive_read (reader, header, 4)) {
        return 1;
    }
    
    return (crc ^ 0xFFFFFFFFUL) != (uint32_t) array_to_int (header, 4);

}

static int extract_archive (const char *source, const char *destination) {

    struct archive_reader reader = { 0 };
    struct fs_node *file;
    
    unsigned char *scratch, *input, *output;
    unsigned char header[8], type;
    
    char *path;
    size_t prefix, length;
    
    uint32_t size;
    int error, ret = 1;
    
    prefix = strlen (destination);
    
    if (prefix >= ARCHIVE_PATH_MAX - 3 || !(reader.node = vfs_open (source))) {
        return 1;
    }
    
    if (reader.node->flags != INO_REG || !(scratch = kmalloc (3 * ARCHIVE_BLOCK_SIZE + ARCHIVE_PATH_MAX))) {
    
        vfs_close (reader.node);
        return 1;
    
    }
    
    reader.buffer = scratch;
    input = scratch + ARCHIVE_BLOCK_SIZE;
    output = input + ARCHIVE_BLOCK_SIZE;
    path = (char *) (output + ARCHIVE_BLOCK_SIZE);
    
    memcpy (path, destination, prefix);
    path[prefix++] = '/';
    
    if (archive_read (&reader, header, sizeof (header)) || memcmp (header, "CHLZSS", 6) || header[6] != 1 || header[7]) {
        goto done;
    }
    
    for (;;) {
    
        if (archive_read (&reader, &type, 1)) {
            break;
        }
        
        if (!type) {
        
            if (reader.offset == reader.length && !vfs_read (reader.node, reader.buffer, ARCHIVE_BLOCK_SIZE)) {
                ret = 0;
            }
            
            break;
        
        }
        
        if ((type != 1 && type != 2) || archive_read (&reader, header, 2)) {
            break;
        }
        
        length = (size_t) array_to_int (header, 2);
        
        if (!length || length > ARCHIVE_PATH_MAX - prefix - 2 || archive_read (&reader, path + prefix, length) || !archive_path_valid (path + prefix, length)) {
            break;
        }
        
        path[prefix + length] = '\0';
        
        if (type == 1) {
        
            if (vfs_mkdir (path, 0755)) {
            
                kprintf ("Failed to create directory %s.\n", path);
                break;
            
            }
            
            continue;
        
        }
        
        if (archive_read (&reader, header, 4)) {
            break;
        }
        
        size = (uint32_t) array_to_int (header, 4);
        
        if (!(file = vfs_open_flags (path, VFS_O_WRONLY | VFS_O_CREAT | VFS_O_EXCL, &error))) {
        
            kprintf ("Failed to create file %s.\n", path);
            break;
        
        }
        
        kprintf ("Extracting %s\n", path + prefix);
        error = archive_extract_file (&reader, file, input, output, size);
        vfs_close (file);
        
        if (error) {
        
            if (vfs_remove (path, 0)) {
                kprintf ("Failed to remove incomplete file %s.\n", path);
            }
            
            break;
        
        }
    
    }
    
done:

    kfree (scratch);
    vfs_close (reader.node);
    
    return ret;

}

extern void ata_install (void);

void kmain (struct boot_info *info) {

    struct boot_info info_copy = { 0 };
    struct mem_zone *memmap = 0;
    
    int disks;
    uint64_t i;
    
    struct fs_node *target;
    uint32_t start_sector;
    
    memcpy (&info_copy, info, sizeof (info_copy));
    memmap = (struct mem_zone *) info_copy.mmap_addr;
    
    /* Initialize the GDT. */
    gdt_install ();
    
    /* Initialize the IDT. */
    idt_install ();
    
    /* CPU. */
    cpu_install ();
    
    /* FPU/SSE magic */
    fpu_install ();
    
#if     defined (__AMD64__)
    /* PAT. */
    pat_install ();
#endif
    
    /* Initialize the PIC. */
    pic_initialize ();
    
    /* Initialize an early console. */
    console_initialize (&info_copy.console);
    
    /* Initialze memory. */
    mmu_initialize (info_copy.mem_upper);
    
    for (i = 0; i < info_copy.mmap_size; i++) {
    
        if (memmap[i].type == 1) {
            
            uint64_t base = memmap[i].base, length = memmap[i].length;
            mmu_mark_region_unused (base, length);
        
        }
    
    }
    
    /* EFI passes rsdp so check for that. */
    if (info_copy.acpi_rsdp) {
        acpi_set_rsdp (info_copy.acpi_rsdp);
    }
    
    /* Try to initialize the com ports. */
    rs232_port_init ();
    
    /* Setup the timer. */
    timer_install (1000);
    
    /* If ACPI is available then initialize it. */
    if (acpi_available ()) {
        acpi_install ();
    }
    
    /* Initilaize the keyboard. */
    kbd_install ();
    
    /* Enable interrupts. */
    __asm__ __volatile__ ("sti");
    
    /* Initialize the virtual filesystem. */
    vfs_install ();
    
    /* Initialize floppy disks. */
    disks = init_floppies (info_copy.boot_checksum);
    
    /* ... */
    ata_install ();
    
    /* ... */
    hdd_install (info_copy.boot_checksum, disks);
    
    if (!vfs_root_registered ()) {
        kprintf ("Installation media not found.\n");
    } else if ((target = select_fixed_disk ())) {
    
        kprintf ("Installation disk selected.\n");
        
        if (install_mbr (target)) {
            kprintf ("Failed to write MBR.\n");
        } else {
        
            kprintf ("MBR and partition table written.\n");
            kprintf ("Formatting FAT32 partition...\n");
            
            if (format_fat32 (target, &start_sector)) {
                kprintf ("Failed to format FAT32 partition.\n");
            } else {
            
                kprintf ("FAT32 partition formatted.\n");
                
                if (mount_fat32 (target, start_sector, "/target")) {
                    kprintf ("Failed to mount FAT32 partition.\n");
                } else {
                
                    kprintf ("Extracting installation archive...\n");
                    
                    if (extract_archive ("/system.chz", "/target")) {
                        kprintf ("Failed to extract installation archive.\n");
                    } else {
                        kprintf ("Installation complete.\n");
                    }
                
                }
            
            }
        
        }
    
    }
    
    for (;;) {
    
#if     defined (__AMD64__)
        __asm__ __volatile__ ("pause");
#else
        __asm__ __volatile__ ("hlt");
#endif
    
    }

}
