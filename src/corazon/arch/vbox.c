/******************************************************************************
 * @file            vbox.c
 *****************************************************************************/
#include    <corazon/mmu.h>

#include    <errno.h>
#include    <stddef.h>
#include    <stdint.h>

#define     VBOX_VENDOR_ID              0x80EE
#define     VBOX_DEVICE_ID              0xCAFE

#define     PCI_CONFIG_ADDRESS          0xCF8
#define     PCI_CONFIG_DATA             0xCFC
#define     PCI_CONFIG_ENABLE           0x80000000U

#define     PCI_COMMAND                 0x04
#define     PCI_CLASS                   0x0A
#define     PCI_HEADER_TYPE             0x0E
#define     PCI_BAR0                    0x10

static uint32_t inportl (uint16_t port) {

    uint32_t ret;
    
    __asm__ __volatile__ (
        "inl %1, %0"
        : "=a" (ret)
        : "Nd" (port)
    );
    
    return ret;

}

static void outportl (uint16_t port, uint32_t data) {

    __asm__ __volatile__ (
        "outl %0, %1"
        :
        : "a" (data), "Nd" (port)
        : "memory"
    );

}

static uint32_t pci_read_field (uint32_t device, uint8_t field, size_t size) {

    uint32_t address, value;
    
    address = inportl (PCI_CONFIG_ADDRESS);
    outportl (PCI_CONFIG_ADDRESS, device | (field & 0xFC));
    
    value = inportl (PCI_CONFIG_DATA);
    outportl (PCI_CONFIG_ADDRESS, address);
    
    value >>= (field & 3) * 8;
    
    if (size == 1) {
        return value & 0xFF;
    }
    
    if (size == 2) {
        return value & 0xFFFF;
    }
    
    return value;

}

static void pci_scan (int (*callback) (uint32_t, uint16_t, uint16_t, void *), int type, void *extra) {

    uint32_t address, bus, slot, function, device, id;
    uint32_t functions;
    
    address = inportl (PCI_CONFIG_ADDRESS);
    outportl (PCI_CONFIG_ADDRESS, PCI_CONFIG_ENABLE);
    
    id = inportl (PCI_CONFIG_ADDRESS);
    outportl (PCI_CONFIG_ADDRESS, address);
    
    if (id != PCI_CONFIG_ENABLE) {
        return;
    }
    
    for (bus = 0; bus < 256; bus++) {
    
        for (slot = 0; slot < 32; slot++) {
        
            device = PCI_CONFIG_ENABLE | (bus << 16) | (slot << 11);
            id = pci_read_field (device, 0, 4);
            
            if ((id & 0xFFFF) == 0xFFFF) {
                continue;
            }
            
            functions = (pci_read_field (device, PCI_HEADER_TYPE, 1) & 0x80) ? 8 : 1;
            
            for (function = 0; function < functions; function++) {
            
                device = PCI_CONFIG_ENABLE | (bus << 16) | (slot << 11) | (function << 8);
                id = pci_read_field (device, 0, 4);
                
                if ((id & 0xFFFF) == 0xFFFF) {
                    continue;
                }
                
                if (type != -1 && pci_read_field (device, PCI_CLASS, 2) != (uint32_t) type) {
                    continue;
                }
                
                if (callback (device, (uint16_t) id, (uint16_t) (id >> 16), extra)) {
                    return;
                }
            
            }
        
        }
    
    }

}

static int vbox_scan_pci (uint32_t device, uint16_t v, uint16_t d, void *extra) {

    if (v == VBOX_VENDOR_ID && d == VBOX_DEVICE_ID) {
    
        *((uint32_t *) extra) = device;
        return 1;
    
    }
    
    return 0;

}

#define     VMM_ReportGuestInfo                             50
#define     VMM_GetDisplayChangeRequest                     51
#define     VMM_ReportGuestCapabilities                     55

#define     VMM_GetMouseState                               1
#define     VMM_SetMouseState                               2

#define     VBOX_REQUEST_HEADER_VERSION                     0x10001
#define     VMMDEV_VERSION                                  0x00010003

#define     VMMCAP_Graphics                                 (1U << 2)
#define     VMM_Event_DisplayChange                         (1U << 2)

#define     VBOX_DISPLAY_PACKET_OFFSET                      0x40

struct vbox_header {

    uint32_t size;
    uint32_t version;
    uint32_t requestType;
    
    int32_t  rc;
    
    uint32_t reserved1;
    uint32_t reserved2;

};

struct vbox_guest_info {

    struct vbox_header header;
    
    uint32_t version;
    uint32_t ostype;

};

struct vbox_guest_caps {

    struct vbox_header header;
    uint32_t caps;

};

struct vbox_display_change {

    struct vbox_header header;
    
    uint32_t xres;
    uint32_t yres;
    uint32_t bpp;
    uint32_t eventack;

};

struct vbox_mouse {

    struct vbox_header header;
    uint32_t features;
    
    int32_t x;
    int32_t y;

};

static volatile struct vbox_mouse *vbox_mg;
static uint32_t vbox_phys;

static uint32_t vbox_device = 0;
static uint32_t vbox_port = 0x0;

static volatile struct vbox_display_change *vbox_disp;

static uint32_t vbox_last_width, vbox_last_height;
static int vbox_graphics = 0;

#define     VBOX_MOUSE_HOST_ABSOLUTE                        (1 << 1)
#define     VBOX_MOUSE_ON                                   (1 << 0)

static void * kvmalloc_p (size_t size, uint32_t *outphys) {

    void *buffer = mmu_allocate_dma_buffer (size);
    
    if (!buffer) {
        return 0;
    }
    
    *outphys = (uint32_t) (uintptr_t) buffer;
    return buffer;

}

void vbox_install (void) {

    volatile struct vbox_guest_info * packet;
    volatile struct vbox_mouse * mouse;
    
    uintptr_t t;
    
    pci_scan (vbox_scan_pci, -1, &vbox_device);
    if (!vbox_device) return;
    
    t = pci_read_field (vbox_device, PCI_BAR0, 4);
    if (!(t & 1) || !(t & 0xFFFFFFFC) || (t & 0xFFFFFFFC) > 0xFFFC) return;
    
    vbox_port = (t & 0xFFFFFFFC);
    if (!(pci_read_field (vbox_device, PCI_COMMAND, 2) & 1)) return;
    
    packet = kvmalloc_p (0x1000, &vbox_phys);
    if (!packet) return;
    
    packet->header.size = sizeof (struct vbox_guest_info);
    
    packet->header.version = VBOX_REQUEST_HEADER_VERSION;
    packet->header.requestType = VMM_ReportGuestInfo;
    
    packet->header.rc = -1;
    
    packet->header.reserved1 = 0;
    packet->header.reserved2 = 0;
    
    packet->version = VMMDEV_VERSION;
    packet->ostype = sizeof (uintptr_t) == 8 ? 0x00100 : 0;
    
    outportl (vbox_port, vbox_phys);
    if (packet->header.rc < 0) return;
    
    vbox_disp = (volatile struct vbox_display_change *) ((uintptr_t) packet + VBOX_DISPLAY_PACKET_OFFSET);
    mouse = (volatile struct vbox_mouse *) packet;
    
    mouse->header.size = sizeof(struct vbox_mouse);
    mouse->header.version = VBOX_REQUEST_HEADER_VERSION;
    mouse->header.requestType = VMM_SetMouseState;
    
    mouse->header.rc = -1;
    
    mouse->header.reserved1 = 0;
    mouse->header.reserved2 = 0;
    
    mouse->features = VBOX_MOUSE_ON;
    
    mouse->x = 0;
    mouse->y = 0;
    
    outportl (vbox_port, vbox_phys);
    if (mouse->header.rc < 0) return;
    
    mouse->header.requestType = VMM_GetMouseState;
    vbox_mg = mouse;

}

int vbox_do_mouse (uint16_t * x, uint16_t * y) {

    if (!vbox_mg) {
        return -ENODEV;
    }
    
    if (!x || !y) {
        return -EINVAL;
    }
    
    vbox_mg->header.rc = -1;
    outportl (vbox_port, vbox_phys);
    
    if (vbox_mg->header.rc < 0) {
        return -EIO;
    }
    
    if (!(vbox_mg->features & VBOX_MOUSE_HOST_ABSOLUTE)) {
        return 0;
    }
    
    if (vbox_mg->x < 0 || vbox_mg->x > 65535 || vbox_mg->y < 0 || vbox_mg->y > 65535) {
        return -EIO;
    }
    
    *x = vbox_mg->x;
    *y = vbox_mg->y;
    
    return 1;

}

int vbox_do_modeset (uint32_t *width, uint32_t *height) {

    volatile struct vbox_guest_caps *caps;
    uint32_t phys = vbox_phys + VBOX_DISPLAY_PACKET_OFFSET;
    
    if (!vbox_disp) {
        return -ENODEV;
    }
    
    if (!width || !height) {
        return -EINVAL;
    }
    
    if (!vbox_graphics) {
    
        caps = (volatile struct vbox_guest_caps *) vbox_disp;
        
        caps->header.size = sizeof (struct vbox_guest_caps);
        caps->header.version = VBOX_REQUEST_HEADER_VERSION;
        caps->header.requestType = VMM_ReportGuestCapabilities;
        caps->header.rc = -1;
        caps->header.reserved1 = 0;
        caps->header.reserved2 = 0;
        caps->caps = VMMCAP_Graphics;
        
        outportl (vbox_port, phys);
        
        if (caps->header.rc < 0) {
            return -EIO;
        }
        
        vbox_graphics = 1;
    
    }
    
    vbox_disp->header.size = sizeof (struct vbox_display_change);
    vbox_disp->header.version = VBOX_REQUEST_HEADER_VERSION;
    vbox_disp->header.requestType = VMM_GetDisplayChangeRequest;
    vbox_disp->header.rc = -1;
    vbox_disp->header.reserved1 = 0;
    vbox_disp->header.reserved2 = 0;
    vbox_disp->xres = 0;
    vbox_disp->yres = 0;
    vbox_disp->bpp = 0;
    vbox_disp->eventack = VMM_Event_DisplayChange;
    
    outportl (vbox_port, phys);
    
    if (vbox_disp->header.rc < 0) {
        return -EIO;
    }
    
    if (vbox_disp->xres == vbox_last_width && vbox_disp->yres == vbox_last_height) {
        return -EAGAIN;
    }
    
    vbox_last_width = vbox_disp->xres;
    vbox_last_height = vbox_disp->yres;
    
    if (!vbox_last_width && !vbox_last_height) {
        return -EAGAIN;
    }
    
    *width = vbox_last_width;
    *height = vbox_last_height;
    
    return 0;

}
