/******************************************************************************
 * @file            acpi.c
 *****************************************************************************/
#include    <corazon/tasking/irq.h>
#include    <corazon/utils/list.h>
#include    <corazon/utils/misc.h>
#include    <corazon/acpi.h>
#include    <corazon/mmu.h>
#include    <corazon/regs.h>
#include    <corazon/timer.h>

#include    <stdint.h>
#include    <stdio.h>
#include    <string.h>

#define     EBDA_BEGIN                  ((uint8_t *) 0x0009FC00)
#define     EBDA_END                    ((uint8_t *) 0x000A0000)

#define     BIOS_BEGIN                  ((uint8_t *) 0x000E0000)
#define     BIOS_END                    ((uint8_t *) 0x00100000)

#define     ACPI_RSDP_SIG_LEN           8
#define     ACPI_RSDP_V1_LEN            20

const char *const fadtPath = "/fadt";

uint8_t *lapic_final = 0;
#define     lapic_addr                  lapic_final

#if     defined (__AMD64__)
static int x2apic_enabled = 0;
#endif

static void lapic_write (uint32_t reg, uint32_t value) {

#if     defined (__AMD64__)
    
    if (x2apic_enabled) {
    
        uint32_t msr = 0x800 + (reg >> 4);
        
        __asm__ __volatile__ (
            "wrmsr"
            :
            : "c" (msr), "a" (value), "d" ((uint32_t) 0)
        );
        
        return;
    
    }

#endif
    
    *(uint32_t *) (lapic_addr + reg) = value;
    __asm__ __volatile__ ("" : : : "memory");

}

void acpi_lapic_ack (void) {
    lapic_write (0x0B0, 0);
}

static uint32_t lapic_read (uint32_t reg) {

#if     defined (__AMD64__)
    if (x2apic_enabled) {
    
        uint32_t lo, hi;
        uint32_t msr = 0x800 + (reg >> 4);
        
        __asm__ __volatile__ (
            "rdmsr"
            : "=a" (lo), "=d" (hi)
            : "c" (msr)
        );
        
        return lo;
    
    }

#endif
    
    return *(uint32_t *) (lapic_addr + reg);

}

static int acpi_phys_address_usable (uint64_t paddr) {

    /**
     * A normal i386 uintptr_t cannot describe a physical address above 4 GiB.
     * AMD64 accepts the full address.
     */
    if (sizeof (uintptr_t) == 4 && paddr > 0xFFFFFFFFULL) {
        return 0;
    }
    
    return 1;

}

static void *acpi_try_alloc (uint64_t paddr) {

    if (!acpi_phys_address_usable (paddr)) {
        return 0;
    }
    
    return (void *) align_down ((uintptr_t) paddr, PAGE_SIZE);;

}

static int acpi_checksum (const void *ptr, size_t len) {

    const uint8_t *p = ptr;
    uint8_t sum = 0;

    while (len--) {
        sum += *p++;
    }

    return sum == 0;

}

#define     MADT_LOCAL_APIC                                 0
#define     MADT_IO_APIC                                    1
#define     MADT_INTERRUPT_SOURCE_OVERRIDE                  2
#define     MADT_NMI                                        3
#define     MADT_LOCAL_APIC_NMI                             4
#define     MADT_LOCAL_APIC_ADDRESS_OVERRIDE                5
#define     MADT_LOCAL_X2APIC                               9
#define     MADT_LOCAL_X2APIC_NMI                           10

#define     MADT_FLAGS_PCAT_COMPAT      1                   /* System has usual dual PIC set up as well */

__attribute__((packed)) typedef struct {

    acpi_header_t header;
    
    uint32_t local_apic_addr;
    uint32_t flags;

} madt_table_t;

__attribute__((packed)) typedef struct {

    uint8_t type;
    uint8_t length;

} madt_table_entry_header_t;

#define     MADT_ENTRY_LOCAL_APIC_FLAGS_ENABLED             (1 << 0)
#define     MADT_ENTRY_LOCAL_APIC_FLAGS_ONLINE_CAPABLE      (1 << 1)

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint8_t processor_id;
    uint8_t id;
    
    uint32_t flags;

} madt_entry_local_apic_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint8_t id;
    uint8_t reserved_;
    
    uint32_t addr;
    uint32_t interrupt_base;            /* Global int num at wich IO apic's interrupts will begin being mapped */

} madt_entry_io_apic_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint8_t bus;                        /* Will always be 0 (ISA) */
    uint8_t picirq;                     /* Bus relative interrupt (e.g. no + 32) */
    
    uint32_t apicirq;                   /* Int no when mapped on IO-APIC */
    uint16_t flags;

} madt_entry_int_override_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint16_t flags;                     /* See madt.h */
    uint32_t intno;                     /* Interrupt that will fire */

} madt_entry_nmi_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    uint8_t processor_id;               /* 0xFF = all Processors on the System */
    
    uint16_t flags;
    uint8_t lint_pin;                   /* LINT pin of local apic NMI is connected to */

} madt_entry_lapic_nmi_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint16_t reserved_;
    uint64_t addr;

} madt_entry_lapic_addr_override_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint16_t reserved_;
    uint32_t id;
    uint32_t flags;
    uint32_t processor_id;

} madt_entry_local_x2apic_t;

__attribute__((packed)) typedef struct {

    madt_table_entry_header_t header;
    
    uint16_t flags;
    uint32_t processor_id;
    uint8_t lint_pin;
    uint8_t reserved_[3];

} madt_entry_local_x2apic_nmi_t;

#define     IOAPIC_MAX                  16

typedef struct {

    volatile uint32_t *addr;
    
    uint32_t interrupt_base;
    uint32_t interrupt_count;

} ioapic_t;

static ioapic_t ioapics[IOAPIC_MAX];
static unsigned ioapic_count = 0;

static uint32_t ioapic_read (ioapic_t *ioapic, uint8_t reg) {

    ioapic->addr[0] = reg;
    return ioapic->addr[4];

}

static void ioapic_write (ioapic_t *ioapic, uint8_t reg, uint32_t value) {

    ioapic->addr[0] = reg;
    ioapic->addr[4] = value;

}

static int ioapic_route (uint32_t gsi, uint8_t vector, uint8_t lapic_id, uint16_t flags) {

    ioapic_t *ioapic = 0;
    
    uint32_t entry, high;
    uint32_t low = vector;
    
    unsigned i;
    
    for (i = 0; i < ioapic_count; ++i) {
    
        if (gsi >= ioapics[i].interrupt_base && gsi < ioapics[i].interrupt_base + ioapics[i].interrupt_count) {
        
            ioapic = &ioapics[i];
            break;
        
        }
    
    }
    
    if (!ioapic) {
        return 0;
    }
    
    entry = gsi - ioapic->interrupt_base;
    
    /**
     * MADT polarity:
     *     0 = conforming
     *     1 = active high
     *     3 = active low
     */
    if ((flags & 3) == 3) {
        low |= (1 << 13);
    }
    
    /**
     * MADT trigger mode:
     *     0 = conforming
     *     1 = edge
     *     3 = level
     */
    if (((flags >> 2) & 3) == 3) {
        low |= (1 << 15);
    }
    
    high = ((uint32_t) lapic_id) << 24;
    
    ioapic_write (ioapic, (uint8_t) (0x10 + (entry * 2) + 1), high);
    ioapic_write (ioapic, (uint8_t) (0x10 + (entry * 2)), low);
    
    return 1;

}

static void ioapic_route_nmi (uint32_t gsi, uint16_t flags) {

    ioapic_t *ioapic = 0;
    
    uint32_t entry, high;
    uint32_t low = (4 << 8);
    
    unsigned i;
    
    for (i = 0; i < ioapic_count; ++i) {
    
        if (gsi >= ioapics[i].interrupt_base && gsi < ioapics[i].interrupt_base + ioapics[i].interrupt_count) {
        
            ioapic = &ioapics[i];
            break;
        
        }
    
    }
    
    if (!ioapic) {
        return;
    }
    
    entry = gsi - ioapic->interrupt_base;
    
    if ((flags & 3) == 3) {
        low |= (1 << 13);
    }
    
    if (((flags >> 2) & 3) == 3) {
        low |= (1 << 15);
    }
    
    high = 0;
    
    ioapic_write (ioapic, (uint8_t) (0x10 + (entry * 2) + 1), high);
    ioapic_write (ioapic, (uint8_t) (0x10 + (entry * 2)), low);

}

#if     defined (__AMD64__)
extern uint64_t read_tsc (void);

static void lapic_timer_initialize (int is_compatible) {

    uint64_t before, after;
    uint64_t us;
    uint64_t target;
    
    /* Calibrate the TSC against PIT channel 2. */
    extern uint64_t tsc_mhz;
    
    if (!tsc_mhz) {
        return;
    }
    
    /**
     * Enable the local APIC.
     *
     * Vector 0x27 is used for the spurious interrupt.
     */
    lapic_write (0x0F0, 0x127);
    
    /* Set the LAPIC timer vector to 123 and divide by 4. */
    lapic_write (0x320, 0x7B);
    lapic_write (0x3E0, 1);
    
    /* Measure one million LAPIC timer ticks against the TSC. */
    before = read_tsc ();
    
    lapic_write (0x380, 1000000);
    
    while (lapic_read (0x390)) {
    
        if (read_tsc () - before >= tsc_mhz * 1000000ULL) {
        
            lapic_write (0x320, 0x7B | 0x10000);
            return;
        
        }
        
        __asm__ __volatile__ ("pause");
    
    }
    
    after = read_tsc ();
    
    /* Convert the TSC difference to microseconds. */
    us = (after - before) / tsc_mhz;
    
    if (!us) {
        return;
    }
    
    target = 1000000000ULL / us;
    
    /* Vector 123, periodic mode. */
    lapic_write (0x3E0, 1);
    lapic_write (0x320, 0x7B | 0x20000);
    lapic_write (0x380, (uint32_t) target);
    
    if (is_compatible) {
    
        __asm__ __volatile__ (
            "outb %0, %1"
            :
            : "a" ((uint8_t) 0xFF), "Nd" ((uint16_t) 0x21)
        );
        
        __asm__ __volatile__ (
            "outb %0, %1"
            :
            : "a" ((uint8_t) 0xFF), "Nd" ((uint16_t) 0xA1)
        );
    
    }

}
#endif

static uint32_t acpi_processor_id = 0xFFFFFFFF;
static uint32_t local_apic_id = 0;

static void parse_lapic_entry (madt_entry_local_apic_t *entry) {

    if (!(entry->flags & (MADT_ENTRY_LOCAL_APIC_FLAGS_ENABLED | MADT_ENTRY_LOCAL_APIC_FLAGS_ONLINE_CAPABLE))) {
        return;
    }
    
    if (local_apic_id == entry->id) {
        acpi_processor_id = entry->processor_id;
    }

}

static void parse_x2apic_entry (madt_entry_local_x2apic_t *entry) {

    if (!(entry->flags & (MADT_ENTRY_LOCAL_APIC_FLAGS_ENABLED | MADT_ENTRY_LOCAL_APIC_FLAGS_ONLINE_CAPABLE))) {
        return;
    }
    
    if (local_apic_id == entry->id) {
        acpi_processor_id = entry->processor_id;
    }

}

static void parse_x2apic_nmi_entry (madt_entry_local_x2apic_nmi_t *entry) {

    if (lapic_addr && (entry->processor_id == 0xFFFFFFFF || entry->processor_id == acpi_processor_id)) {
    
        uint32_t value = (4 << 8);
        
        if ((entry->flags & 3) == 3) {
            value |= (1 << 13);
        }
        
        if (((entry->flags >> 2) & 3) == 3) {
            value |= (1 << 15);
        }
        
        if (entry->lint_pin == 0) {
            lapic_write (0x350, value);
        } else if (entry->lint_pin == 1) {
            lapic_write (0x360, value);
        }
    
    }

}

static void parse_io_acpi_entry (madt_entry_io_apic_t *entry) {

    if (ioapic_count < IOAPIC_MAX) {
    
        ioapic_t *ioapic = &ioapics[ioapic_count++];
        
        ioapic->addr = (volatile uint32_t *) (uintptr_t) entry->addr;
        ioapic->interrupt_base = entry->interrupt_base;
        ioapic->interrupt_count = ((ioapic_read (ioapic, 1) >> 16) & 0xFF) + 1;
    
    }

}

static uint32_t isa_irq_gsi[16];
static uint16_t isa_irq_flags[16];

static void parse_int_override_entry (madt_entry_int_override_t *entry) {

    if (entry->bus == 0 && entry->picirq < 16) {
    
        isa_irq_gsi[entry->picirq] = entry->apicirq;
        isa_irq_flags[entry->picirq] = entry->flags;
    
    }

}

int acpi_route_legacy_irq (uint8_t irq) {

    if (irq >= 16 || !lapic_addr || !ioapic_count) {
        return 0;
    }
    
    return ioapic_route (isa_irq_gsi[irq], 32 + irq, (uint8_t) local_apic_id, isa_irq_flags[irq]);

}

static void parse_nmi_entry (madt_entry_nmi_t *entry) {

    if (ioapic_count) {
        ioapic_route_nmi (entry->intno, entry->flags);
    }

}

static void parse_lapic_nmi_entry (madt_entry_lapic_nmi_t *entry) {

    if (lapic_addr && (entry->processor_id == 0xFF || entry->processor_id == acpi_processor_id)) {
    
        uint32_t value = (4 << 8);
        
        if ((entry->flags & 3) == 3) {
            value |= (1 << 13);
        }
        
        if (((entry->flags >> 2) & 3) == 3) {
            value |= (1 << 15);
        }
        
        if (entry->lint_pin == 0) {
            lapic_write (0x350, value);
        } else if (entry->lint_pin == 1) {
            lapic_write (0x360, value);
        }
    
    }

}

extern int cpu_has_apic (void);

static void acpi_parser_madt (acpi_header_t *table) {

    int64_t local_addr;

#if     defined (__AMD64__)
    int64_t is_compatible;
#endif
    
    uint8_t *it;
    unsigned isa_irq;
    
    madt_table_t *tbl;
    
    for (isa_irq = 0; isa_irq < 16; isa_irq++) {
    
        isa_irq_gsi[isa_irq] = isa_irq;
        isa_irq_flags[isa_irq] = 0;
    
    }
    
    tbl = (void *) table;
    local_addr = tbl->local_apic_addr;
    
    for (it = (uint8_t *) table + sizeof (madt_table_t); it + sizeof (madt_table_entry_header_t) <= (uint8_t *) table + table->len; it += ((madt_table_entry_header_t *) it)->length) {
    
        madt_table_entry_header_t *header = (madt_table_entry_header_t *) it;
        
        if (header->length < sizeof (madt_table_entry_header_t) || it + header->length > (uint8_t *) table + table->len) {
            break;
        }
        
        if (header->type == MADT_LOCAL_APIC_ADDRESS_OVERRIDE && header->length >= sizeof (madt_entry_lapic_addr_override_t)) {
        
            local_addr = ((madt_entry_lapic_addr_override_t *) it)->addr;
            break;
        
        }
    
    }
    
    lapic_addr = (volatile uint8_t *) (uintptr_t) local_addr;
    
#if     defined (__AMD64__)
    {
    
        uint32_t eax, ebx, ecx, edx;
        uint64_t apic_base;
        
        eax = 1;
        
        __asm__ __volatile__ (
            "cpuid"
            : "+a" (eax), "=b" (ebx), "=c" (ecx), "=d" (edx)
        );
        
        if (ecx & (1 << 21)) {
        
            uint32_t lo, hi;
            
            __asm__ __volatile__ (
                "rdmsr"
                : "=a" (lo), "=d" (hi)
                : "c" ((uint32_t) 0x1B)
            );
            
            apic_base = ((uint64_t) hi << 32) | lo;
            x2apic_enabled = (apic_base & (1 << 10)) != 0;
            
            if (x2apic_enabled) {
            
                __asm__ __volatile__ (
                    "rdmsr"
                    : "=a" (lo), "=d" (hi)
                    : "c" ((uint32_t) 0x802)
                );
                
                local_apic_id = lo;
            
            } else {
                local_apic_id = lapic_read (0x020) >> 24;
            }
        
        } else {
            local_apic_id = lapic_read (0x020) >> 24;
        }
    
    }
#else
    local_apic_id = lapic_read (0x020) >> 24;
    
    if (cpu_has_apic ()) {
    
        /**
         * Enable the local APIC.
         *
         * Vector 0x27 is used for the spurious interrupt.
         */
        lapic_write (0x0F0, 0x127);
    
    }
#endif
    
    it = (uint8_t *) table + sizeof (madt_table_t);
    
    for (; it + sizeof (madt_table_entry_header_t) <= (uint8_t *) table + table->len; it += ((madt_table_entry_header_t *) it)->length) {
    
        madt_table_entry_header_t *header = (madt_table_entry_header_t *) it;
        
        if (header->length < sizeof (madt_table_entry_header_t) || it + header->length > (uint8_t *) table + table->len) {
            break;
        }
        
        switch (header->type) {
        
            case MADT_LOCAL_APIC:
            
                if (header->length < sizeof (madt_entry_local_apic_t)) {
                    break;
                }
                
                parse_lapic_entry ((madt_entry_local_apic_t *) it);
                break;
            
            case MADT_IO_APIC:
            
                if (header->length < sizeof (madt_entry_io_apic_t)) {
                    break;
                }
                
                parse_io_acpi_entry ((madt_entry_io_apic_t *) it);
                break;
            
            case MADT_INTERRUPT_SOURCE_OVERRIDE:
            
                if (header->length < sizeof (madt_entry_int_override_t)) {
                    break;
                }
                
                parse_int_override_entry ((madt_entry_int_override_t *) it);
                break;
            
            case MADT_NMI:
            
                if (header->length < sizeof (madt_entry_nmi_t)) {
                    break;
                }
                
                parse_nmi_entry ((madt_entry_nmi_t *) it);
                break;
            
            case MADT_LOCAL_APIC_NMI:
            
                if (header->length < sizeof (madt_entry_lapic_nmi_t)) {
                    break;
                }
                
                parse_lapic_nmi_entry ((madt_entry_lapic_nmi_t *) it);
                break;
            
            case MADT_LOCAL_X2APIC:
            
                if (header->length < sizeof (madt_entry_local_x2apic_t)) {
                    break;
                }
                
                parse_x2apic_entry ((madt_entry_local_x2apic_t *) it);
                break;
            
            case MADT_LOCAL_X2APIC_NMI:
            
                if (header->length < sizeof (madt_entry_local_x2apic_nmi_t)) {
                    break;
                }
                
                parse_x2apic_nmi_entry ((madt_entry_local_x2apic_nmi_t *) it);
                break;
        
        }
    
    }
    
#if     defined (__AMD64__)
    is_compatible = (tbl->flags & MADT_FLAGS_PCAT_COMPAT) ? 1 : 0;
    
    if (local_addr) {
        lapic_timer_initialize (is_compatible);
    }
#endif

}

acpi_parser_t acpi_base_parsers[] = {

    { "APIC",   &acpi_parser_madt },
    { "",       0                 }

};

static const char *ACPI_RSDP_SIG = "RSD PTR ";

/**
 * ACPI defines the RSDT address as a 32-bit physical address even on AMD64.
 * Do not use void  *here or the structure layout changes between i386/AMD64.
 */
__attribute__((packed)) typedef struct {

    char sig[ACPI_RSDP_SIG_LEN];
    
    uint8_t checksum;
    char oem_id[ACPI_OEMID_LEN];
    
    uint8_t rev;
    uint32_t root_system_table;
    
    uint32_t length;
    uint64_t extended_root_system_table_addr;
    
    uint8_t checksum_ex;
    uint8_t reserved[3];

} acpi_rsdp_t;

static acpi_rsdp_t *find_root_system_descriptor_pointer (void *itbeg, void *itend) {

    uint8_t *it;
    
    for (it = (uint8_t *) itbeg; it < (uint8_t *) itend; it += 16) {
    
        acpi_rsdp_t *rsdp = (acpi_rsdp_t *) it;
        
        if (memcmp (rsdp->sig, ACPI_RSDP_SIG, ACPI_RSDP_SIG_LEN) != 0) {
            continue;
        }
        
        if (!acpi_checksum (rsdp, ACPI_RSDP_V1_LEN)) {
            continue;
        }
        
        if (rsdp->rev >= 2) {
        
            if (rsdp->length < sizeof (acpi_rsdp_t)) {
                continue;
            }
            
            if (!acpi_checksum (rsdp, rsdp->length)) {
                continue;
            }
        
        }
        
        return rsdp;
    
    }
    
    return 0;

}

/**
 * Legacy BIOS discovery.
 *
 * The word at 0x40E is an EBDA segment, so convert segment:0 to a physical
 * address by shifting left four bits.
 *
 * For EFI boot, the boot loader should pass the RSDP obtained from the EFI
 * configuration table instead of relying on this legacy scan.
 */
static acpi_rsdp_t *get_root_system_descriptor_pointer (void) {

    uintptr_t ebda_addr = ((uintptr_t) (*(uint16_t *) 0x40E)) << 4;
    acpi_rsdp_t *ret;
    
    if (ebda_addr) {
    
        ret = find_root_system_descriptor_pointer ((void *) ebda_addr, (void *) (ebda_addr + 1024));
        
        if (ret) {
            return ret;
        }
    
    }
    
    ret = find_root_system_descriptor_pointer (BIOS_BEGIN, BIOS_END);
    
    if (ret) {
        return ret;
    }
    
    /* Keep the original fixed EBDA-area fallback as a last resort. */
    return find_root_system_descriptor_pointer (EBDA_BEGIN, EBDA_END);

}

const char ACPI_TABSIG_RSDT[ACPI_TABLE_SIG_LEN] = "RSDT";
const char ACPI_TABSIG_XSDT[ACPI_TABLE_SIG_LEN] = "XSDT";

__attribute__((packed)) typedef struct {
    acpi_header_t header;
} acpi_rsdt_t;

__attribute__((packed)) typedef struct {
    acpi_header_t header;
} acpi_xsdt_t;

__attribute__((packed)) typedef struct {

    char *signature;
    
    /**
     * Physical address, not a directly dereferenceable C pointer.
     * uint64_t is used so XSDT entries are representable on both builds.
     */
    uint64_t begin;
    uint32_t len;

} acpi_table_t;

static acpi_table_t *acpi_analyze_table (uint64_t paddr) {

    uintptr_t addr;
    uintptr_t offset;
    
    acpi_header_t *header;
    acpi_table_t *entry;
    
    uint8_t *mapped;
    
    if (!acpi_phys_address_usable (paddr)) {
        return 0;
    }
    
    addr = (uintptr_t) paddr;
    offset = addr & (PAGE_SIZE - 1);
    
    if (!(mapped = acpi_try_alloc (paddr))) {
        return 0;
    }
    
    header = (acpi_header_t *) (mapped + offset);
    entry = kmalloc (sizeof (acpi_table_t));
    
    entry->begin = paddr;
    entry->len = header->len;
    
    entry->signature = kmalloc (ACPI_TABLE_SIG_LEN + 1);
    
    memcpy (entry->signature, &header->signature, ACPI_TABLE_SIG_LEN);
    entry->signature[ACPI_TABLE_SIG_LEN] = '\0';
    
    return entry;

}

static void acpi_parse_root_table (uint64_t paddr, int xsdt, list_t *list) {

    uintptr_t addr;
    uintptr_t offset;
    
    uint32_t headerPages;
    uint32_t pages;
    
    uint32_t entrySize;
    uint32_t entries;
    
    uint32_t i;
    
    uint8_t *mapped;
    acpi_header_t *header;
    
    if (!acpi_phys_address_usable (paddr)) {
        return;
    }
    
    addr = (uintptr_t) paddr;
    
    offset = addr & (PAGE_SIZE - 1);
    headerPages = (uint32_t) (align_up (offset + sizeof (acpi_header_t), PAGE_SIZE) / PAGE_SIZE);
    
    if (!(mapped = acpi_try_alloc (paddr))) {
        return;
    }
    
    header = (acpi_header_t *) (mapped + offset);
    
    if (xsdt) {
    
        if (memcmp (header->signature, ACPI_TABSIG_XSDT, ACPI_TABLE_SIG_LEN) != 0) {
            return;
        }
    
    } else {
    
        if (memcmp (header->signature, ACPI_TABSIG_RSDT, ACPI_TABLE_SIG_LEN) != 0) {
            return;
        }
    
    }
    
    if (header->len < sizeof (acpi_header_t)) {
        return;
    }
    
    pages = (uint32_t) (align_up (offset + header->len, PAGE_SIZE) / PAGE_SIZE);
    
    if (pages != headerPages) {
    
        if (!(mapped = acpi_try_alloc (paddr))) {
            return;
        }
        
        header = (acpi_header_t *) (mapped + offset);
    
    }
    
    if (!acpi_checksum (header, header->len)) {
        return;
    }
    
    entrySize = xsdt ? sizeof (uint64_t) : sizeof (uint32_t);
    entries = (header->len - sizeof (acpi_header_t)) / entrySize;
    
    for (i = 0; i < entries; ++i) {
    
        uint8_t *entryPtr = (uint8_t *) header + sizeof (acpi_header_t) + i  *entrySize;
        uint64_t tableAddr;
        
        if (xsdt) {
        
            /**
             * ACPI tables are packed. memcpy avoids an unaligned uint64_t
             * dereference on the XSDT entry.
             */
            memcpy (&tableAddr, entryPtr, sizeof (tableAddr));
        
        } else {
        
            uint32_t tableAddr32;
            memcpy (&tableAddr32, entryPtr, sizeof (tableAddr32));
            
            tableAddr = tableAddr32;
        
        }
        
        if (tableAddr != 0 && acpi_phys_address_usable (tableAddr)) {
        
            acpi_table_t *entry = acpi_analyze_table (tableAddr);
            if (entry) { list_append (list, entry); }
        
        }
    
    }

}

/* Preserve the original externally visible RSDT parser. */
void acpi_parse_rsdt (acpi_rsdt_t *tbl, list_t *list) {
    acpi_parse_root_table ((uint64_t) (uintptr_t) tbl, 0, list);
}

static acpi_rsdp_t rdsp_data = { 0 };
static acpi_rsdp_t *rdsp = 0;

static list_t tables = { 0 };
static list_t parsers = { 0 };

int acpi_available (void) {

    if (!rdsp) {
        rdsp = get_root_system_descriptor_pointer ();
    }
    
    return rdsp != 0;

}

/**
 * This is useful for EFI or another boot protocol which already discovered
 * the RSDP. The pointer supplied here must be mapped and accessible.
 */
void acpi_set_rsdp (void *ptr) {

    memcpy (&rdsp_data, ptr, sizeof (rdsp_data));
    rdsp = &rdsp_data;

}

static void acpi_parse_root (list_t *list) {

    /**
     * ACPI 2.0+ prefers XSDT. On i386, use it only if the XSDT itself is
     * addressable; otherwise fall back to the 32-bit RSDT.
     */
    if (rdsp->rev >= 2 && rdsp->extended_root_system_table_addr != 0 && acpi_phys_address_usable (rdsp->extended_root_system_table_addr)) {
    
        acpi_parse_root_table (rdsp->extended_root_system_table_addr, 1, list);
        return;
    
    }
    
    if (rdsp->root_system_table != 0) {
        acpi_parse_root_table (rdsp->root_system_table, 0, list);
    }

}

void acpi_install (void) {

    acpi_parser_t *it;
    
    for (it = acpi_base_parsers; it->parser != 0; ++it) {
        list_append (&parsers, it);
    }
    
    if (!rdsp) {
        rdsp = get_root_system_descriptor_pointer ();
    }
    
    if (rdsp) {
        acpi_parse_root (&tables);
    }
    
    acpi_reparse ();

}

int acpi_register_parser (const char *signature, void (*parser) (acpi_header_t *table)) {

    acpi_parser_t entry = {signature, parser};
    
    acpi_parser_t *lstentry;
    list_node_t *it;
    
    /* Avoid double-registering the same parser */
    for (it = parsers.head; it; it = it->next) {
    
        if (memcmp (it->value, &entry, sizeof (acpi_parser_t)) == 0) {
            return 0;
        }
    
    }
    
    lstentry = kmalloc (sizeof (acpi_parser_t));
    memcpy (lstentry, &entry, sizeof (acpi_parser_t));
    
    list_append (&parsers, lstentry);
    return 1;

}

int acpi_unregister_parser (const char *signature, void (*parser) (acpi_header_t *)) {

    acpi_parser_t entry = {signature, parser};
    list_node_t *it;
    
    for (it = parsers.head; it; it = it->next) {
    
        if (memcmp(it->value, &entry, sizeof (acpi_parser_t)) == 0) {
        
            kfree (it->value);
            
            list_remove (&parsers, it);
            return 1;
        
        }
    
    }
    
    return 0;

}

void acpi_reload (void) {

    list_node_t *it;
    
    for (it = tables.head; it != 0; it = it->next) {
    
        acpi_table_t *tbl = it->value;
        
        kfree (tbl->signature);
        kfree (tbl);
    
    }
    
    list_destruct (&tables);
    list_construct (&tables);
    
    if (rdsp != 0) {
        acpi_parse_root (&tables);
    }
    
    acpi_reparse ();

}

static void pass_to_parser (acpi_table_t *table) {

    uintptr_t addr;
    uintptr_t offset;
    
    list_node_t *it;
    acpi_header_t *hdr;
    
    uint8_t *mapped;
    
    if (!acpi_phys_address_usable (table->begin)) {
        return;
    }
    
    addr = (uintptr_t) table->begin;
    offset = addr & (PAGE_SIZE - 1);
    
    if (!(mapped = acpi_try_alloc (table->begin))) {
        return;
    }
    
    hdr = (acpi_header_t *) (mapped + offset);
    
    for (it = parsers.head; it; it = it->next) {
    
        acpi_parser_t *parser = it->value;
        
        if (strcmp (table->signature, parser->signature) == 0) {
            parser->parser (hdr);
        }
    
    }

}

void acpi_reparse (void) {

    list_node_t *it;
    
    for (it = tables.head; it != 0; it = it->next) {
        pass_to_parser (it->value);
    }

}

void acpi_parse_specific (const char *signtature) {

    list_node_t *it;
    
    for (it = tables.head; it != 0; it = it->next) {
    
        acpi_table_t *table = it->value;
        
        if (strcmp (table->signature, signtature) == 0) {
            pass_to_parser (table);
        }
    
    }

}
