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

extern void kbd_wait_key (void);
extern void kbd_reset_system (void);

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

static int show_welcome (void) {

    const char *title = "Chimaera OS Setup";
    uint32_t columns = console_get_width (), rows = console_get_height ();
    
    int ch, escape = 0, ret = 0;
    
    console_puts ("\x1B[0m\x1B[?25l");
    console_clear ();
    
    if (columns >= 40 && rows >= 10) {
    
        console_puts ("\x1B[30;46m\x1B[2K");
        console_move_cursor ((columns - strlen (title)) / 2, 0);
        console_puts (title);
        
        console_move_cursor (2, 3);
        console_puts ("\x1B[0m\x1B[96mWelcome to Chimaera OS\x1B[0m");
        
        console_move_cursor (2, 5);
        console_puts ("ENTER   Begin installation");
        
        console_move_cursor (2, 7);
        console_puts ("F3      Exit without installing");
        
        console_move_cursor (0, rows - 1);
        console_puts ("\x1B[30;46m\x1B[2K ENTER: Continue   F3: Exit");
    
    } else {
    
        console_puts (title);
        console_puts ("\n\nENTER: Begin installation\nF3: Exit without installing\n");
    
    }
    
    for (;;) {
    
        if ((ch = console_get_char ()) < 0) {
        
            delay (1);
            continue;
        
        }
        
        if (ch == 0x1B) {
        
            escape = 1;
            continue;
        
        }
        
        if (escape == 1) {
        
            if (ch == 'O' || ch == '[') {
            
                escape = ch == 'O' ? 2 : 3;
                continue;
            
            }
            
            escape = 0;
        
        }
        
        if (escape == 2) {
        
            if (ch == 'R') {
                break;
            }
            
            escape = 0;
            continue;
        
        }
        
        if (escape == 3) {
        
            if (ch >= 0x40 && ch <= 0x7E) {
                escape = 0;
            }
            
            continue;
        
        }
        
        if (ch == '\n' || ch == '\r') {
        
            ret = 1;
            break;
        
        }
    
    }
    
    console_puts ("\x1B[0m");
    console_clear ();
    console_puts ("\x1B[?25h");
    
    return ret;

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
    0x55, 0x52, 0x57, 0x1e, 0x06, 0xf9, 0xcd, 0x13,
    0x07, 0x1f, 0x5f, 0x5a, 0x72, 0x29, 0xd1, 0xe9,
    0x81, 0xdb, 0x54, 0xaa, 0x75, 0x21, 0x8b, 0x45,
    0x08, 0xa3, 0x78, 0x01, 0x8b, 0x45, 0x0a, 0xa3,
    0x7a, 0x01, 0xb8, 0x00, 0x42, 0xbe, 0x70, 0x01,
    0xe8, 0x5c, 0x00, 0x72, 0x0a, 0x26, 0x81, 0x3e,
    0xfe, 0x7d, 0x55, 0xaa, 0x75, 0x01, 0xc3, 0x52,
    0x57, 0x1e, 0x06, 0xb4, 0x08, 0xf9, 0xcd, 0x13,
    0x07, 0x1f, 0x5f, 0x72, 0x55, 0x89, 0xce, 0x83,
    0xe6, 0x3f, 0x74, 0x4e, 0x31, 0xc0, 0x88, 0xf0,
    0x40, 0xf7, 0xe6, 0x89, 0xc3, 0x8b, 0x45, 0x08,
    0x8b, 0x55, 0x0a, 0x39, 0xda, 0x73, 0x3b, 0xf7,
    0xf3, 0x3d, 0xff, 0x03, 0x77, 0x34, 0x89, 0xc1,
    0x89, 0xd0, 0x31, 0xd2, 0xf7, 0xf6, 0x88, 0xc6,
    0x88, 0xe8, 0xd0, 0xc8, 0xd0, 0xc8, 0x88, 0xcd,
    0x88, 0xd1, 0xfe, 0xc1, 0x08, 0xc1, 0x58, 0x88,
    0xc2, 0xb8, 0x01, 0x02, 0xbb, 0x00, 0x7c, 0x26,
    0xc7, 0x06, 0xfe, 0x7d, 0x00, 0x00, 0x52, 0x57,
    0x1e, 0x06, 0xf9, 0xcd, 0x13, 0x07, 0x1f, 0x5f,
    0x5a, 0xc3, 0x5a, 0xf9, 0xc3, 0x00, 0x00, 0x00,
    0x10, 0x00, 0x01, 0x00, 0x00, 0x7c, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x50, 0x53, 0x51, 0x57, 0xb1, 0x04, 0xbf, 0x04,
    0x00, 0xd3, 0xc0, 0x50, 0x24, 0x0f, 0x3c, 0x0a,
    0x73, 0x04, 0x04, 0x30, 0xeb, 0x02, 0x04, 0x37,
    0xb4, 0x0e, 0xbb, 0x07, 0x00, 0xcd, 0x10, 0x58,
    0x4f, 0x75, 0xe6, 0x5f, 0x59, 0x5b, 0x58, 0xc3,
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

#define     SETUP_KEY_UP                0x100
#define     SETUP_KEY_DOWN              0x101
#define     SETUP_KEY_F3                0x102

#define     SETUP_PARTITION_COUNT       4
#define     SETUP_MBR_TABLE             0x1BE

#define     SETUP_ITEM_DISK             (-3)
#define     SETUP_ITEM_UNSUPPORTED      (-2)
#define     SETUP_ITEM_FREE             (-1)

struct setup_disk {

    struct fs_node *node;
    int number, table;
    unsigned char mbr[512];

};

struct setup_item {

    struct setup_disk *disk;
    int slot;
    uint32_t start, total;

};

struct fat32_geometry {

    uint32_t sectors_per_cluster;
    uint32_t fat_sectors;
    uint32_t clusters;

};

static int setup_get_key (void) {

    int ch, escape = 0, parameters = 0;
    
    for (;;) {
    
        if ((ch = console_get_char ()) < 0) {
        
            delay (1);
            continue;
        
        }
        
        if (ch == 0x1B) {
        
            escape = 1;
            parameters = 0;
            continue;
        
        }
        
        if (escape == 1) {
        
            if (ch == 'O' || ch == '[') {
            
                escape = ch == 'O' ? 2 : 3;
                continue;
            
            }
            
            escape = 0;
        
        }
        
        if (escape == 2) {
        
            if (ch == 'R') {
                return SETUP_KEY_F3;
            }
            
            escape = 0;
            continue;
        
        }
        
        if (escape == 3) {
        
            if (ch >= 0x40 && ch <= 0x7E) {
            
                if (!parameters && ch == 'A') {
                    return SETUP_KEY_UP;
                }
                
                if (!parameters && ch == 'B') {
                    return SETUP_KEY_DOWN;
                }
                
                escape = 0;
            
            } else {
                parameters = 1;
            }
            
            continue;
        
        }
        
        return ch;
    
    }

}

static int fat32_get_geometry (struct disk *disk, uint32_t start, uint32_t total, struct fat32_geometry *geometry) {

    uint32_t available, divisor, sectors_per_cluster, fat_sectors, clusters;
    
    if (!disk || disk->sector_size != 512 || !start || start >= disk->total_sectors || total > disk->total_sectors - start || total <= 32) {
        return 1;
    }
    
    if (start >= 0x10000000UL || total > 0x10000000UL - start) {
        return 1;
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
    
    available = total - 32;
    divisor = (disk->sector_size / 4) * sectors_per_cluster + 2;
    
    fat_sectors = available / divisor + 1;
    
    if (available % divisor + sectors_per_cluster >= divisor) {
        fat_sectors++;
    }
    
    if (fat_sectors * 2 >= available) {
        return 1;
    }
    
    clusters = (available - fat_sectors * 2) / sectors_per_cluster;
    
    if (clusters < 65525UL || clusters > 0x0FFFFFEEUL) {
        return 1;
    }
    
    geometry->sectors_per_cluster = sectors_per_cluster;
    geometry->fat_sectors = fat_sectors;
    geometry->clusters = clusters;
    
    return 0;

}

static unsigned char *setup_partition_entry (unsigned char *mbr, int slot) {
    return mbr + SETUP_MBR_TABLE + slot * 16;
}

static int setup_extended_partition (unsigned char type) {
    return type == 0x05 || type == 0x0F || type == 0x85;
}

static int setup_read_table (struct setup_disk *target) {

    struct fs_node *node = target->node;
    struct disk *disk = (struct disk *) node->data;
    
    unsigned char scratch[512], *p, *q;
    uint64_t start, total, other, length;
    
    int i, j;
    
    if (!disk || !node->read || !node->write || disk->sector_size != sizeof (target->mbr) || disk->total_sectors <= disk->sectors_per_track || disk->total_sectors > 0x10000000ULL || !disk->heads_per_cylinder || disk->heads_per_cylinder > 256 || !disk->sectors_per_track || disk->sectors_per_track > 63) {
        return -1;
    }
    
    if (node->read (node, target->mbr, (uint64_t) 0, (size_t) 1)) {
        return -1;
    }
    
    if (node->read (node, scratch, (uint64_t) 1, (size_t) 1) || !memcmp (scratch, "EFI PART", 8) || node->read (node, scratch, (uint64_t) (disk->total_sectors - 1), (size_t) 1) || !memcmp (scratch, "EFI PART", 8)) {
        return -1;
    }
    
    if (target->mbr[510] != 0x55 || target->mbr[511] != 0xAA) {
    
        for (i = 0; i < (int) sizeof (target->mbr); i++) {
        
            if (target->mbr[i]) {
                return -1;
            }
        
        }
        
        return 0;
    
    }
    
    if (!memcmp (target->mbr + 3, "NTFS    ", 8) || !memcmp (target->mbr + 3, "EXFAT   ", 8) || !memcmp (target->mbr + 54, "FAT", 3) || !memcmp (target->mbr + 82, "FAT", 3)) {
        return -1;
    }
    
    for (i = 0; i < SETUP_PARTITION_COUNT; i++) {
    
        p = setup_partition_entry (target->mbr, i);
        start = array_to_int (p + 8, 4);
        total = array_to_int (p + 12, 4);
        
        if (!p[4]) {
        
            if (p[0] || start || total) {
                return -1;
            }
            
            continue;
        
        }
        
        if ((p[0] != 0 && p[0] != 0x80) || p[4] == 0xEE || !start || !total || start >= disk->total_sectors || total > disk->total_sectors - start) {
            return -1;
        }
        
        for (j = 0; j < i; j++) {
        
            q = setup_partition_entry (target->mbr, j);
            
            if (!q[4]) {
                continue;
            }
            
            other = array_to_int (q + 8, 4);
            length = array_to_int (q + 12, 4);
            
            if (start < other + length && other < start + total) {
                return -1;
            }
        
        }
    
    }
    
    return 1;

}

static int setup_write_table (struct setup_disk *target, unsigned char *mbr) {

    unsigned char scratch[512];
    struct fs_node *node = target->node;
    
    if (node->read (node, scratch, (uint64_t) 0, (size_t) 1) || memcmp (scratch, target->mbr, sizeof (scratch))) {
        return 1;
    }
    
    if (!memcmp (scratch, mbr, sizeof (scratch))) {
        return 0;
    }
    
    if (node->write (node, mbr, (uint64_t) 0, (size_t) 1)) {
        return 1;
    }
    
    if (node->read (node, scratch, (uint64_t) 0, (size_t) 1) || memcmp (scratch, mbr, sizeof (scratch))) {
        return 1;
    }
    
    memcpy (target->mbr, mbr, sizeof (target->mbr));
    target->table = 1;
    
    return 0;

}

static void setup_add_item (struct setup_item *items, size_t *count, struct setup_disk *disk, int slot, uint32_t start, uint32_t total) {

    struct setup_item *item = &items[(*count)++];
    
    item->disk = disk;
    item->slot = slot;
    item->start = start;
    item->total = total;

}

static size_t setup_list_partitions (struct setup_disk *disks, size_t disk_count, struct setup_item *items) {

    struct disk *disk;
    unsigned char *p;
    
    uint32_t cursor, start, total, next, length;
    size_t i, count = 0;
    
    int j, slot, seen;
    
    for (i = 0; i < disk_count; i++) {
    
        disk = (struct disk *) disks[i].node->data;
        disks[i].table = setup_read_table (&disks[i]);
        
        setup_add_item (items, &count, &disks[i], SETUP_ITEM_DISK, 0, disk->total_sectors);
        
        if (disks[i].table < 0) {
        
            setup_add_item (items, &count, &disks[i], SETUP_ITEM_UNSUPPORTED, 0, 0);
            continue;
        
        }
        
        cursor = disk->sectors_per_track;
        seen = 0;
        
        for (;;) {
        
            slot = -1;
            
            next = disk->total_sectors;
            length = 0;
            
            if (disks[i].table) {
            
                for (j = 0; j < SETUP_PARTITION_COUNT; j++) {
                
                    p = setup_partition_entry (disks[i].mbr, j);
                    
                    if (!p[4] || (seen & (1 << j))) {
                        continue;
                    }
                    
                    start = (uint32_t) array_to_int (p + 8, 4);
                    total = (uint32_t) array_to_int (p + 12, 4);
                    
                    if (start < next) {
                    
                        slot = j;
                        
                        next = start;
                        length = total;
                    
                    }
                
                }
            
            }
            
            if (next > cursor) {
                setup_add_item (items, &count, &disks[i], SETUP_ITEM_FREE, cursor, next - cursor);
            }
            
            if (slot < 0) {
                break;
            }
            
            setup_add_item (items, &count, &disks[i], slot, next, length);
            seen |= 1 << slot;
            
            if (cursor < next + length) {
                cursor = next + length;
            }
        
        }
    
    }
    
    return count;

}

static void setup_draw_line (uint32_t row, const char *colour, const char *text) {

    uint32_t columns = console_get_width ();
    
    console_move_cursor (0, row);
    console_puts (colour);
    console_puts ("\x1B[2K");
    
    while (*text && columns > 1) {
    
        console_put_char (*text++);
        columns--;
    
    }
    
    console_puts ("\x1B[0m");

}

static void setup_move_centered (uint32_t column, uint32_t row, uint32_t height) {

    console_t *console = console_get_current ();
    console_move_cursor (column, row + (height - 1) / 2);
    
    if (console && !(height & 1)) {
        console->cursor_y += console->cell_height / 2;
    }

}

static uint32_t setup_band_height (uint32_t rows) {
    return rows >= 45 ? 3 : rows >= 24 ? 2 : 1;
}

static void setup_draw_centered (uint32_t row, uint32_t height, const char *colour, const char *text) {

    uint32_t columns = console_get_width (), i;
    size_t length = strlen (text);
    
    for (i = 0; i < height; i++) {
        setup_draw_line (row + i, colour, "");
    }
    
    if (length < columns) {
    
        setup_move_centered ((columns - length) / 2, row, height);
        
        console_puts (colour);
        console_puts (text);
        
        console_puts ("\x1B[0m");
    
    }

}

static void setup_draw_banner (uint32_t row, uint32_t height, const char *text) {
    setup_draw_centered (row, height, "\x1B[30;46m", text);
}

static void setup_draw_header (const char *title) {

    console_puts ("\x1B[0m\x1B[?25l");
    console_clear ();
    setup_draw_banner (0, 1, title);

}

static void setup_draw_table_row (uint32_t row, uint32_t height, const char *colour, const char *label, const char *size) {

    uint32_t columns = console_get_width (), margin, width, i, j;
    size_t length = strlen (size), available;
    
    margin = columns <= 40 ? 1 : columns / 20;
    width = columns - 2 * margin;
    
    for (i = 0; i < height; i++) {
    
        console_move_cursor (margin, row + i);
        console_puts (colour);
        
        for (j = 0; j < width; j++) {
            console_put_char (' ');
        }
    
    }
    
    available = width - 2;
    
    if (length && length + 1 < available) {
        available -= length + 1;
    } else {
        length = 0;
    }
    
    setup_move_centered (margin + 1, row, height);
    
    while (*label && available) {
    
        console_put_char (*label++);
        available--;
    
    }
    
    if (length) {
    
        setup_move_centered (columns - margin - length - 1, row, height);
        console_puts (size);
    
    }
    
    console_puts ("\x1B[0m");

}

static void setup_draw_item (struct setup_item *item, uint32_t row, uint32_t height, int selected) {

    const char *colour = selected ? "\x1B[30;46m" : "\x1B[0m";
    struct disk *disk = (struct disk *) item->disk->node->data;
    
    char label[64], size[32];
    unsigned char *p;
    
    size[0] = 0;
    
    if (item->slot == SETUP_ITEM_DISK) {
    
        snprintf (label, sizeof (label), "Disk %02d%s", item->disk->number, item->disk->table > 0 ? " (MBR)" : "");
        colour = "\x1B[96m";
    
    } else if (item->slot == SETUP_ITEM_FREE) {
        snprintf (label, sizeof (label), "  %02d / Unallocated space", item->disk->number);
    } else if (item->slot == SETUP_ITEM_UNSUPPORTED) {
        snprintf (label, sizeof (label), "  %02d / Unsupported disk/table", item->disk->number);
    } else {
    
        p = setup_partition_entry (item->disk->mbr, item->slot);
        
        if (setup_extended_partition (p[4])) {
            snprintf (label, sizeof (label), "  %02d / P%d  Extended (locked)", item->disk->number, item->slot + 1);
        } else if (p[4] == 0x0B || p[4] == 0x0C) {
            snprintf (label, sizeof (label), "  %02d / P%d  FAT32 type%s", item->disk->number, item->slot + 1, p[0] == 0x80 ? " *" : "");
        } else {
            snprintf (label, sizeof (label), "  %02d / P%d  Type %02X%s", item->disk->number, item->slot + 1, (unsigned int) p[4], p[0] == 0x80 ? " *" : "");
        }
    
    }
    
    if (item->slot != SETUP_ITEM_UNSUPPORTED) {
    
        if (item->total < 2048) {
            snprintf (size, sizeof (size), "%lu KiB", (unsigned long) ((uint64_t) item->total * disk->sector_size / 1024));
        } else {
            snprintf (size, sizeof (size), "%lu MiB", (unsigned long) ((uint64_t) item->total * disk->sector_size / (1024 * 1024)));
        }
    
    }
    
    setup_draw_table_row (row, height, colour, label, size);

}

static void setup_draw_partitions (struct setup_item *items, size_t count, size_t selected, size_t top, const char *status, uint32_t height, uint32_t visible) {

    uint32_t rows = console_get_height (), row;
    size_t i;
    
    console_puts ("\x1B[0m\x1B[?25l");
    console_clear ();
    
    setup_draw_banner (0, height, "Chimaera OS Setup");
    
    setup_draw_table_row (2 * height, 1, "\x1B[96m", "Select an installation destination", "");
    setup_draw_table_row (3 * height, 1, "\x1B[0m", "UP/DOWN: Move    * Active partition", "");
    setup_draw_table_row (5 * height, height, "\x1B[30;46m", "Disk / Partition", "Size");
    
    for (i = top, row = 6 * height; i < count && i - top < visible; i++, row += height) {
        setup_draw_item (&items[i], row, height, i == selected);
    }
    
    setup_draw_table_row (rows - height - 1, 1, "\x1B[93m", status ? status : "", "");
    setup_draw_banner (rows - height, height, console_get_width () >= 52 ? "ENTER: Install    C: Create    D: Delete    F3: Exit" : "ENTER:Install C:Create D:Delete F3:Exit");

}

static int setup_confirm (struct setup_item *item, const char *title, const char *message) {

    char text[80];
    int ch;
    
    setup_draw_header (title);
    
    if (item->slot == SETUP_ITEM_FREE) {
        snprintf (text, sizeof (text), " Disk %02d / New partition", item->disk->number);
    } else {
        snprintf (text, sizeof (text), " Disk %02d / Partition %d", item->disk->number, item->slot + 1);
    }
    
    setup_draw_line (2, "\x1B[96m", text);
    snprintf (text, sizeof (text), " Size: %lu MiB", (unsigned long) (item->total / 2048));
    
    setup_draw_line (3, "\x1B[0m", text);
    setup_draw_line (4, "\x1B[0m", message);
    setup_draw_line (6, "\x1B[0m", " Confirm? [Y/N]");
    setup_draw_line (console_get_height () - 1, "\x1B[30;46m", " Y: Confirm   N: Cancel");
    
    for (;;) {
    
        ch = setup_get_key ();
        
        if (ch == 'y' || ch == 'Y') {
            return 1;
        }
        
        if (ch == 'n' || ch == 'N' || ch == SETUP_KEY_F3) {
            return 0;
        }
    
    }

}

static uint32_t setup_partition_size (struct setup_item *item) {

    char text[64], input[11] = { 0 };
    
    uint32_t maximum = item->total / 2048;
    uint64_t value;
    
    size_t used = 0, i;
    int ch;
    
    setup_draw_header ("Create partition");
    snprintf (text, sizeof (text), " Disk %02d - maximum %lu MiB", item->disk->number, (unsigned long) maximum);
    
    setup_draw_line (2, "\x1B[96m", text);
    setup_draw_line (4, "\x1B[0m", " Enter partition size in MiB.");
    setup_draw_line (5, "\x1B[0m", " Leave empty to use all free space.");
    
    setup_draw_line (console_get_height () - 1, "\x1B[30;46m", " ENTER: Create   F3: Cancel");
    
    for (;;) {
    
        snprintf (text, sizeof (text), " Size: %s", input);
        setup_draw_line (7, "\x1B[0m", text);
        
        ch = setup_get_key ();
        
        if (ch == SETUP_KEY_F3) {
            return 0;
        }
        
        if (ch == '\n' || ch == '\r') {
        
            if (!used) {
                return item->total;
            }
            
            for (i = 0, value = 0; i < used; i++) {
                value = value * 10 + (input[i] - '0');
            }
            
            if (value && value <= maximum) {
                return (uint32_t) value * 2048;
            }
            
            setup_draw_line (9, "\x1B[93m", " Invalid partition size.");
        
        } else if (ch >= '0' && ch <= '9' && used < sizeof (input) - 1) {
        
            input[used++] = (char) ch;
            input[used] = 0;
        
        } else if ((ch == 127 || ch == '\b') && used) {
            input[--used] = 0;
        }
    
    }

}

static void setup_encode_chs (unsigned char *entry, uint32_t lba, uint32_t heads, uint32_t sectors) {

    uint32_t cylinder = lba / (heads * sectors);
    
    if (cylinder > 1023) {
        lba = heads * sectors * 1024 - 1;
    }
    
    cylinder = lba / (heads * sectors);
    
    entry[0] = (lba / sectors) % heads;
    entry[1] = (lba % sectors + 1) | ((cylinder >> 2) & 0xC0);
    entry[2] = cylinder & 0xFF;

}

static unsigned char setup_fat32_type (struct disk *disk, uint32_t start, uint32_t total) {
    return start + total - 1 >= (uint32_t) disk->heads_per_cylinder * disk->sectors_per_track * 1024 ? 0x0C : 0x0B;
}

static int setup_change_partition (struct setup_item *item, int slot, uint32_t total) {

    struct setup_disk *target = item->disk;
    struct disk *disk = (struct disk *) target->node->data;
    
    unsigned char scratch[512], *p;
    memcpy (scratch, target->mbr, sizeof (scratch));
    
    if (!target->table) {
    
        memcpy (scratch, mbr_sector, sizeof (mbr_sector));
        int_to_array (scratch + 0x1B8, generate_signature (), 4);
        
        scratch[510] = 0x55;
        scratch[511] = 0xAA;
    
    }
    
    p = setup_partition_entry (scratch, slot);
    
    if (!total) {
        memset (p, 0, 16);
    } else if (item->slot == SETUP_ITEM_FREE) {
    
        memset (p, 0, 16);
        
        setup_encode_chs (p + 1, item->start, disk->heads_per_cylinder, disk->sectors_per_track);
        setup_encode_chs (p + 5, item->start + total - 1, disk->heads_per_cylinder, disk->sectors_per_track);
        
        p[4] = setup_fat32_type (disk, item->start, total);
        
        int_to_array (p + 8, item->start, 4);
        int_to_array (p + 12, total, 4);
    
    } else {
        p[4] = setup_fat32_type (disk, item->start, total);
    }
    
    return setup_write_table (target, scratch);

}

static struct fs_node *select_partition (int *partition, uint32_t *start_sector, uint32_t *total_sectors) {

    struct setup_disk *disks;
    struct setup_item *items, *item;
    
    struct fs_node *node, *target = 0;
    struct fat32_geometry geometry;
    
    size_t disk_count, count, i, selected = 1, top = 0, previous;
    uint32_t rows = console_get_height (), height, visible, total;
    
    int slot, ch;
    const char *status = 0;
    
    if (console_get_width () < 40 || rows < 12) {
    
        kprintf ("Screen too small for partition selection.\n");
        return 0;
    
    }
    
    for (disk_count = 0; hdd_get_disk ((int) disk_count, 0); disk_count++) {}
    
    if (!disk_count) {
    
        kprintf ("No fixed disks found.\n");
        return 0;
    
    }
    
    if (!(disks = kmalloc (disk_count * sizeof (*disks)))) {
        return 0;
    }
    
    if (!(items = kmalloc (disk_count * (SETUP_PARTITION_COUNT * 2 + 2) * sizeof (*items)))) {
    
        kfree (disks);
        return 0;
    
    }
    
    for (i = 0; i < disk_count; i++) {
        disks[i].node = hdd_get_disk ((int) i, &disks[i].number);
    }
    
    height = setup_band_height (rows);
    visible = (rows - 7 * height - 1) / height;
    
refresh:
    
    count = setup_list_partitions (disks, disk_count, items);
    
    if (selected >= count) {
        selected = count - 1;
    }
    
    if (items[selected].slot == SETUP_ITEM_DISK) {
    
        if (selected + 1 < count) {
            selected++;
        } else {
            selected--;
        }
    
    }
    
redraw:
    
    if (selected < top) {
        top = selected;
    } else if (selected - top >= visible) {
        top = selected - visible + 1;
    }
    
    if (top && items[top - 1].slot == SETUP_ITEM_DISK && selected - (top - 1) < visible) {
        top--;
    
    }
    
    setup_draw_partitions (items, count, selected, top, status, height, visible);
    
    for (;;) {
    
        item = &items[selected];
        ch = setup_get_key ();
        
        if (ch == SETUP_KEY_F3) {
            break;
        }
        
        if (ch == SETUP_KEY_UP || ch == SETUP_KEY_DOWN) {
        
            previous = selected;
            
            if (ch == SETUP_KEY_UP && selected > 1) {
            
                selected--;
                
                if (items[selected].slot == SETUP_ITEM_DISK) {
                    selected--;
                }
            
            } else if (ch == SETUP_KEY_DOWN && selected + 1 < count) {
            
                selected++;
                
                if (items[selected].slot == SETUP_ITEM_DISK) {
                    selected++;
                }
            
            }
            
            if (selected != previous && status) {
            
                status = 0;
                setup_draw_table_row (rows - height - 1, 1, "\x1B[0m", "", "");
            
            }
            
            if (selected < top || selected - top >= visible) {
                goto redraw;
            }
            
            if (selected != previous) {
            
                setup_draw_item (&items[previous], (6 + (uint32_t) (previous - top)) * height, height, 0);
                setup_draw_item (&items[selected], (6 + (uint32_t) (selected - top)) * height, height, 1);
            
            }
            
            continue;
        
        }
        
        if (ch != 'c' && ch != 'C' && ch != 'd' && ch != 'D' && ch != '\n' && ch != '\r') {
            continue;
        }
        
        status = 0;
        
        if (item->slot == SETUP_ITEM_UNSUPPORTED || (item->slot >= 0 && setup_extended_partition (setup_partition_entry (item->disk->mbr, item->slot)[4]))) {
        
            status = " This item cannot be modified.";
            goto redraw;
        
        }
        
        node = item->disk->node;
        
        if (item->slot == SETUP_ITEM_FREE) {
        
            if (ch == 'd' || ch == 'D') {
            
                status = " Select an existing partition.";
                goto redraw;
            
            }
            
            for (slot = 0; slot < SETUP_PARTITION_COUNT; slot++) {
            
                if (!setup_partition_entry (item->disk->mbr, slot)[4]) {
                    break;
                }
            
            }
            
            if (slot == SETUP_PARTITION_COUNT) {
            
                status = " No free primary partition entries.";
                goto redraw;
            
            }
            
            if (ch == 'c' || ch == 'C') {
            
                if (!(total = setup_partition_size (item))) {
                    goto redraw;
                }
            
            } else {
                total = item->total;
            }
            
            if (fat32_get_geometry ((struct disk *) node->data, item->start, total, &geometry)) {
            
                status = " Size not supported by FAT32 setup.";
                goto redraw;
            
            }
            
            if (ch == 'c' || ch == 'C') {
            
                if (setup_change_partition (item, slot, total)) {
                    status = " Failed to create partition.";
                }
                
                goto refresh;
            
            }
            
            if (!setup_confirm (item, "Install Chimaera OS", " Use all selected unallocated space?")) {
                goto redraw;
            }
            
            if (setup_change_partition (item, slot, total)) {
            
                status = " Failed to create partition.";
                goto refresh;
            
            }
            
            *partition = slot;
            *start_sector = item->start;
            *total_sectors = total;
            
            target = node;
            break;
        
        }
        
        if (ch == 'c' || ch == 'C') {
        
            status = " Select unallocated space.";
            goto redraw;
        
        }
        
        slot = item->slot;
        
        if (ch == 'd' || ch == 'D') {
        
            if (setup_confirm (item, "Delete partition", " This will destroy all partition data.")) {
            
                if (setup_change_partition (item, slot, 0)) {
                    status = " Failed to delete partition.";
                }
                
                goto refresh;

            }

            goto redraw;

        }
        
        if (fat32_get_geometry ((struct disk *) node->data, item->start, item->total, &geometry)) {
        
            status = " Size not supported by FAT32 setup.";
            goto redraw;
        
        }
        
        if (!setup_confirm (item, "Install Chimaera OS", " This will destroy all partition data.")) {
            goto redraw;
        }
        
        if (setup_change_partition (item, slot, item->total)) {
        
            status = " Failed to update partition table.";
            goto refresh;
        
        }
        
        *partition = slot;
        
        *start_sector = item->start;
        *total_sectors = item->total;
        
        target = node;
        break;
    
    }
    
    kfree (items);
    kfree (disks);
    
    console_puts ("\x1B[0m");
    console_clear ();
    console_puts ("\x1B[?25h");
    
    return target;

}

static int setup_activate_partition (struct fs_node *node, int slot, uint32_t start, uint32_t total) {

    struct setup_disk target;
    
    unsigned char scratch[512], *p;
    int i, ch;
    
    target.node = node;
    
    if ((target.table = setup_read_table (&target)) != 1) {
        return 1;
    }
    
    p = setup_partition_entry (target.mbr, slot);
    
    if (array_to_int (p + 8, 4) != start || array_to_int (p + 12, 4) != total) {
        return 1;
    }
    
    if (p[0] == 0x80) {
        return 0;
    }
    
    kprintf ("\nMake the installed partition active? [y/n]: ");
    
    for (;;) {
    
        ch = setup_get_key ();
        
        if (ch == 'n' || ch == 'N' || ch == SETUP_KEY_F3) {
        
            kprintf ("No\n");
            return 0;
        
        }
        
        if (ch == 'y' || ch == 'Y') {
        
            kprintf ("Yes\n");
            break;
        
        }
    
    }
    
    memcpy (scratch, target.mbr, sizeof (scratch));
    
    for (i = 0; i < SETUP_PARTITION_COUNT; i++) {
    
        p = setup_partition_entry (scratch, i);
        p[0] = i == slot ? 0x80 : 0;
    
    }
    
    return setup_write_table (&target, scratch);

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

static int format_fat32 (struct fs_node *node, int slot, uint32_t start, uint32_t total) {

    struct disk *disk;
    
    struct fat32_geometry geometry;
    struct setup_disk target;
    
    uint32_t sectors_per_cluster, fat_sectors, clusters;
    uint32_t root, sector, count;
    uint32_t reserved = 32, batch = 32;
    
    unsigned char *scratch, *partition;
    int ret = 1;
    
    if (!node || !(disk = (struct disk *) node->data) || !node->read || !node->write || disk->sector_size != sizeof (fat32_vbr) || slot < 0 || slot >= SETUP_PARTITION_COUNT || fat32_get_geometry (disk, start, total, &geometry)) {
        return 1;
    }
    
    target.node = node;
    
    if (setup_read_table (&target) != 1) {
        return 1;
    }
    
    partition = setup_partition_entry (target.mbr, slot);
    
    if ((partition[4] != 0x0B && partition[4] != 0x0C) || array_to_int (partition + 8, 4) != start || array_to_int (partition + 12, 4) != total) {
        return 1;
    }
    
    if (!(scratch = kmalloc (batch * disk->sector_size))) {
        return 1;
    }
    
    sectors_per_cluster = geometry.sectors_per_cluster;
    fat_sectors = geometry.fat_sectors;
    clusters = geometry.clusters;
    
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

static void setup_install_status (const char *action, const char *name) {

    uint32_t columns = console_get_width (), rows = console_get_height ();
    uint32_t height = setup_band_height (rows);
    
    size_t remaining = columns - 2, length = strlen (name);
    
    setup_move_centered (1, rows - height, height);
    console_puts ("\x1B[30;46m");
    
    while (*action && remaining) {
    
        console_put_char (*action++);
        remaining--;
    
    }
    
    if (length > remaining && remaining > 3) {
    
        console_puts ("...");
        remaining -= 3;
        
        name += length - remaining;
    
    }
    
    while (*name && remaining) {
    
        console_put_char (*name++);
        remaining--;
    
    }
    
    while (remaining) {
    
        console_put_char (' ');
        remaining--;
    
    }
    
    console_puts ("\x1B[0m");

}

static void setup_install_progress (int previous, int percent) {

    uint32_t columns = console_get_width (), rows = console_get_height ();
    uint32_t height = setup_band_height (rows), width = columns - columns / 4;
    uint32_t x = (columns - width) / 2, y = rows / 2;
    uint32_t filled = percent > 0 ? (uint32_t) ((uint64_t) width * percent / 100) : 0;
    uint32_t old = previous > 0 ? (uint32_t) ((uint64_t) width * previous / 100) : 0;
    uint32_t i, j;
    
    char text[16];
    
    if (previous == percent) {
        return;
    }
    
    if (percent < 0) {
        strcpy (text, "--%");
    } else {
        snprintf (text, sizeof (text), "%d%%", percent);
    }
    
    setup_draw_centered (y - height, 1, "\x1B[0m", text);
    height = height > 1 ? height - 1 : 1;
    
    if (previous < 0 || filled < old) {
    
        for (i = 0; i < height; i++) {
        
            console_move_cursor (x, y + i);
            console_puts ("\x1B[100m");
            
            for (j = 0; j < width; j++) {
                console_put_char (' ');
            }
        
        }
        
        old = 0;
    
    }
    
    if (filled > old) {
    
        for (i = 0; i < height; i++) {
        
            console_move_cursor (x + old, y + i);
            console_puts ("\x1B[46m");
            
            for (j = old; j < filled; j++) {
                console_put_char (' ');
            }
        
        }
    
    }
    
    console_puts ("\x1B[0m");

}

static void setup_install_screen (void) {

    uint32_t rows = console_get_height (), height = setup_band_height (rows);
    
    console_puts ("\x1B[0m\x1B[?25l");
    console_clear ();
    
    setup_draw_banner (0, height, "Chimaera OS Setup");
    setup_draw_banner (rows - height, height, "");
    
    setup_draw_centered (rows / 4, 1, "\x1B[96m", "Installing Chimaera OS");
    setup_draw_centered (rows / 4 + height, 1, "\x1B[0m", "Please wait while files are installed.");
    
    setup_install_progress (-1, 0);

}

static void setup_install_failed (void) {

    uint32_t rows = console_get_height (), height = setup_band_height (rows);
    
    setup_draw_centered (rows / 4, 1, "\x1B[91m", "Installation failed.");
    setup_draw_centered (rows / 4 + height, 1, "\x1B[0m", "See the status bar for details.");

}

static void setup_install_complete (int activation_failed) {

    uint32_t rows = console_get_height (), height = setup_band_height (rows);
    
    console_puts ("\x1B[0m\x1B[?25l");
    console_clear ();
    
    setup_draw_banner (0, height, "Chimaera OS Setup");
    setup_draw_centered (rows / 4, 1, "\x1B[96m", "Installation complete.");
    
    if (activation_failed) {
        setup_draw_centered (rows / 4 + height, 1, "\x1B[93m", "Failed to activate partition.");
    }
    
    setup_draw_centered (rows / 2, 1, "\x1B[0m", "Remove all installation media.");
    setup_draw_banner (rows - height, height, "Press any key to restart");
    
    kbd_wait_key ();
    setup_draw_banner (rows - height, height, "Restarting...");
    
    kbd_reset_system ();
    
    setup_draw_centered (rows / 2 + height, 1, "\x1B[91m", "Automatic restart failed.");
    setup_draw_banner (rows - height, height, "Restart the computer manually");
    
}

#define     ARCHIVE_BLOCK_SIZE          32768
#define     ARCHIVE_PATH_MAX            4096

struct archive_reader {

    struct fs_node *node;
    unsigned char *buffer;
    
    size_t offset, length;
    
    uint64_t consumed;
    uint32_t total;
    
    int percent;

};

static void archive_update_progress (struct archive_reader *reader) {

    int percent = -1;
    
    if (reader->total) {
        percent = reader->consumed >= reader->total ? 99 : (int) (reader->consumed * 100 / reader->total);
    }
    
    setup_install_progress (reader->percent, percent);
    reader->percent = percent;

}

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
        reader->consumed += copy;
        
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
        archive_update_progress (reader);
    
    }
    
    if (archive_read (reader, header, 4)) {
        return 1;
    }
    
    return (crc ^ 0xFFFFFFFFUL) != (uint32_t) array_to_int (header, 4);

}

static int extract_archive (const char *source, const char *destination) {

    struct archive_reader reader = { 0 };
    
    struct fs_node *file;
    struct stat st;
    
    unsigned char *scratch, *input, *output;
    unsigned char header[8], type;
    
    char *path;
    size_t prefix, length;
    
    uint32_t size;
    int error, ret = 1;
    
    prefix = strlen (destination);
    
    if (prefix >= ARCHIVE_PATH_MAX - 3 || !(reader.node = vfs_open (source))) {
    
        setup_install_status ("Cannot open installation archive.", "");
        return 1;
    
    }
    
    if (reader.node->flags != INO_REG || !(scratch = kmalloc (3 * ARCHIVE_BLOCK_SIZE + ARCHIVE_PATH_MAX))) {
    
        setup_install_status ("Cannot read installation archive.", "");
        vfs_close (reader.node);
        
        return 1;
    
    }
    
    if (!vfs_stat (reader.node, &st) && st.st_size > 0 && (uint64_t) st.st_size <= UINT32_MAX) {
        reader.total = (uint32_t) st.st_size;
    }
    
    archive_update_progress (&reader);
    reader.buffer = scratch;
    
    input = scratch + ARCHIVE_BLOCK_SIZE;
    output = input + ARCHIVE_BLOCK_SIZE;
    
    path = (char *) (output + ARCHIVE_BLOCK_SIZE);
    
    memcpy (path, destination, prefix);
    path[prefix++] = '/';
    
    if (archive_read (&reader, header, sizeof (header)) || memcmp (header, "CHLZSS", 6) || header[6] != 1 || header[7]) {
    
        setup_install_status ("Invalid or unreadable archive.", "");
        goto done;
    
    }
    
    for (;;) {
    
        if (archive_read (&reader, &type, 1)) {
        
            setup_install_status ("Invalid or unreadable archive.", "");
            break;
        
        }
        
        if (!type) {
        
            if (reader.offset == reader.length && !vfs_read (reader.node, reader.buffer, ARCHIVE_BLOCK_SIZE)) {
            
                setup_install_progress (reader.percent, 100);
                ret = 0;
            
            } else {
                setup_install_status ("Invalid archive end.", "");
            }
            
            break;
        
        }
        
        if ((type != 1 && type != 2) || archive_read (&reader, header, 2)) {
        
            setup_install_status ("Invalid or unreadable archive.", "");
            break;
        
        }
        
        length = (size_t) array_to_int (header, 2);
        
        if (!length || length > ARCHIVE_PATH_MAX - prefix - 2 || archive_read (&reader, path + prefix, length) || !archive_path_valid (path + prefix, length)) {
        
            setup_install_status ("Invalid or unreadable archive.", "");
            break;
        
        }
        
        path[prefix + length] = '\0';
        
        if (type == 1) {
        
            setup_install_status ("Creating: ", path + prefix);
            
            if (vfs_mkdir (path, 0755)) {
            
                setup_install_status ("Failed to create directory: ", path + prefix);
                break;
            
            }
            
            archive_update_progress (&reader);
            continue;
        
        }
        
        if (archive_read (&reader, header, 4)) {
        
            setup_install_status ("Invalid or unreadable archive.", "");
            break;
        
        }
        
        size = (uint32_t) array_to_int (header, 4);
        setup_install_status ("Copying: ", path + prefix);
        
        if (!(file = vfs_open_flags (path, VFS_O_WRONLY | VFS_O_CREAT | VFS_O_EXCL, &error))) {
        
            setup_install_status ("Failed to create file: ", path + prefix);
            break;
        
        }
        
        error = archive_extract_file (&reader, file, input, output, size);
        vfs_close (file);
        
        if (error) {
        
            setup_install_status ("Failed to extract: ", path + prefix);
            
            if (vfs_remove (path, 0)) {
                setup_install_status ("Failed to remove incomplete: ", path + prefix);
            }
            
            break;
        
        }
        
        archive_update_progress (&reader);
    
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
    
    uint32_t start_sector, total_sectors;
    int partition, failed;
    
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
    } else if (!show_welcome ()) {
        kprintf ("Installation cancelled.\n");
    } else if ((target = select_partition (&partition, &start_sector, &total_sectors))) {
    
        failed = 1;
        
        setup_install_screen ();
        setup_install_status ("Formatting FAT32 partition...", "");
        
        if (format_fat32 (target, partition, start_sector, total_sectors)) {
            setup_install_status ("Failed to format FAT32 partition.", "");
        } else {
        
            setup_install_status ("Mounting FAT32 partition...", "");
            
            if (mount_fat32 (target, start_sector, "/target")) {
                setup_install_status ("Failed to mount FAT32 partition.", "");
            } else {
            
                setup_install_status ("Reading installation archive...", "");
                
                if (!extract_archive ("/base.chz", "/target")) {
                
                    failed = 0;
                    
                    console_clear ();
                    console_puts ("\x1B[?25h");
                    
                    setup_install_complete (setup_activate_partition (target, partition, start_sector, total_sectors));
                
                }
            
            }
        
        }
        
        if (failed) {
            setup_install_failed ();
        }
    
    } else {
        kprintf ("Installation cancelled.\n");
    }
    
    for (;;) {
    
#if     defined (__AMD64__)
        __asm__ __volatile__ ("pause");
#else
        __asm__ __volatile__ ("hlt");
#endif
    
    }

}
