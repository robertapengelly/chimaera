/******************************************************************************
 * @file            mouse.c
 *****************************************************************************/
#include    <corazon/hid/mouse.h>
#include    <corazon/tasking/irq.h>
#include    <corazon/acpi.h>
#include    <corazon/console.h>
#include    <corazon/regs.h>
#include    <corazon/timer.h>

#include    <stdint.h>

enum { RESET_IDLE, RESET_BAT, RESET_ID, RESET_DONE, RESET_ERROR };
enum { NORMAL, WHEEL, WHEELS_BUTTON };

int32_t mouse_x = 0;
int32_t mouse_y = 0;

int32_t mouse_zv = 0;
int32_t mouse_zh = 0;

mouse_button_t mouse_buttons = 0;

static int mouse_ioapic_routed = 0;
static int mouse_enabled = 0;

static volatile uint32_t mouse_irq_counter = 0;
static volatile int mouse_reset_state = RESET_IDLE;

static volatile uint8_t mouse_reply = 0;
static volatile uint8_t mouse_pending = 0;

static uint8_t mouse_packet[3];
static size_t mouse_packet_index = 0;

extern int vbox_do_mouse (uint16_t *x, uint16_t *y);
extern void console_mouse_move_absolute (uint32_t x, uint32_t y);

static uint8_t inportb (uint16_t port) {

    uint8_t ret;
    
    __asm__ __volatile__ (
        "inb %1, %0"
        : "=a" (ret)
        : "d" (port)
    );
    
    return ret;

}

static void outportb (uint16_t port, uint8_t data) {

    __asm__ __volatile__ (
        "outb %0, %1"
        :
        : "a" (data), "Nd" (port)
    );

}

static uintptr_t save_interrupts (void) {

    uintptr_t flags;
    
#if     defined (__AMD64__)
    __asm__ __volatile__ ("pushfq");
#else
    __asm__ __volatile__ ("pushfd");
#endif
    
    __asm__ __volatile__ ("pop %0" : "=r" (flags) : : "memory");
    return flags;

}

static void restore_interrupts (uintptr_t flags) {

    __asm__ __volatile__ ("push %0" : : "r" (flags) : "memory");

#if     defined (__AMD64__)
    __asm__ __volatile__ ("popfq");
#else
    __asm__ __volatile__ ("popfd");
#endif

}

static int mouse_wait (uint8_t type) {

    uint64_t time_end = get_uptime_milliseconds () + 300;
    
    uint8_t status;
    uint32_t i;
    
    for (i = 0; i < 65536 && get_uptime_milliseconds () < time_end; i++) {
    
        status = inportb (0x64);
        
        if (type == 0 ? (status & 1) : !(status & 2)) {
            return 1;
        }
    
    }
    
    return 0;

}

static int mouse_controller_write (uint16_t port, uint8_t data) {

    if (!mouse_wait (1)) {
        return 0;
    }
    
    outportb (port, data);
    return 1;

}

static int mouse_handler (struct regs *r) {

    uint8_t data, status;
    size_t i;
    
    uint32_t buttons, pressed, width, height;
    uint32_t pixel_x, pixel_y;
    
    uint16_t absolute_x, absolute_y;
    int32_t x, y;
    
    (void) r;
    
    for (i = 0; i < 32; i++) {
    
        status = inportb (0x64);
        
        if ((status & 0x21) != 0x21) {
            break;
        }
        
        data = inportb (0x60);
        
        if (status & 0xC0) {
        
            mouse_packet_index = 0;
            
            if (mouse_reset_state == RESET_BAT || mouse_reset_state == RESET_ID) {
                mouse_reset_state = RESET_ERROR;
            }
            
            continue;
        
        }
        
        if (mouse_pending && (data == 0xFA || data == 0xFE || data == 0xFC || data == 0xFD)) {
        
            if (mouse_pending == 0xF4 && data == 0xFA) {
                mouse_enabled = 1;
            } else if (mouse_pending == 0xFF && data == 0xFA) {
                mouse_reset_state = RESET_BAT;
            }
            
            mouse_reply = data;
            mouse_pending = 0;
            mouse_irq_counter++;
            
            continue;
        
        }
        
        if (mouse_reset_state == RESET_BAT) {
        
            mouse_reset_state = data == 0xAA ? RESET_ID : RESET_ERROR;
            continue;
        
        }
        
        if (mouse_reset_state == RESET_ID) {
        
            mouse_reset_state = data == 0x00 ? RESET_DONE : RESET_ERROR;
            continue;
        
        }
        
        if (!mouse_enabled || (!mouse_packet_index && !(data & 8))) {
            continue;
        }
        
        mouse_packet[mouse_packet_index++] = data;
        
        if (mouse_packet_index < sizeof (mouse_packet)) {
            continue;
        }
        
        mouse_packet_index = 0;
        buttons = 0;
        
        if (mouse_packet[0] & 1) {
            buttons |= BUTTON_LEFT;
        }
        
        if (mouse_packet[0] & 2) {
            buttons |= BUTTON_RIGHT;
        }
        
        if (mouse_packet[0] & 4) {
            buttons |= BUTTON_MIDDLE;
        }
        
        pressed = buttons & ~(uint32_t) mouse_buttons;
        mouse_buttons = (mouse_button_t) buttons;
        
        x = (int32_t) mouse_packet[1] - ((mouse_packet[0] & 0x10) ? 256 : 0);
        y = (int32_t) mouse_packet[2] - ((mouse_packet[0] & 0x20) ? 256 : 0);
        
        if (mouse_packet[0] & 0x40) {
            x = 0;
        }
        
        if (mouse_packet[0] & 0x80) {
            y = 0;
        }
        
        if (vbox_do_mouse (&absolute_x, &absolute_y) == 1) {
        
            width = console_get_pixel_width ();
            height = console_get_pixel_height ();
            
            if (width && height) {
            
                pixel_x = ((uint64_t) absolute_x * (width - 1)) / 0xFFFFU;
                pixel_y = ((uint64_t) absolute_y * (height - 1)) / 0xFFFFU;
                
                mouse_x = (int32_t) pixel_x;
                mouse_y = (int32_t) pixel_y;
                
                console_mouse_move_absolute (pixel_x, pixel_y);
            
            }
        
        } else {
        
            mouse_x = (int32_t) ((uint32_t) mouse_x + (uint32_t) x);
            mouse_y = (int32_t) ((uint32_t) mouse_y - (uint32_t) y);
            
            if (x || y) {
                console_mouse_move (x, -y);
            }
        
        }
        
        if (pressed) {
            console_mouse_click (pressed);
        }
    
    }
    
    irq_ack ();
    
    if (mouse_ioapic_routed) {
        acpi_lapic_ack ();
    }
    
    return 1;

}

static int mouse_wait_irq (uint32_t previous, uint32_t timeout) {

    uint64_t deadline = get_uptime_milliseconds () + timeout;
    
    while (mouse_irq_counter == previous) {
    
        if (get_uptime_milliseconds () >= deadline) {
            return 0;
        }
        
        __asm__ __volatile__ ("sti");
        __asm__ __volatile__ ("hlt");
        __asm__ __volatile__ ("cli");
    
    }
    
    return 1;

}

static int mouse_write (uint8_t data) {

    uint32_t previous;
    size_t i;
    
    for (i = 0; i < 3; i++) {
    
        previous = mouse_irq_counter;
        mouse_pending = data;
        
        if (!mouse_controller_write (0x64, 0xD4) || !mouse_controller_write (0x60, data) || !mouse_wait_irq (previous, 300)) {
        
            mouse_pending = 0;
            return 0;
        
        }
        
        if (mouse_reply == 0xFA) {
            return 1;
        }
        
        if (mouse_reply != 0xFE) {
            break;
        }
    
    }
    
    return 0;

}

static int mouse_reset (void) {

    uint64_t deadline;
    int ret;
    
    mouse_reset_state = RESET_IDLE;
    
    if (!mouse_write (0xFF)) {
        return 0;
    }
    
    deadline = get_uptime_milliseconds () + 4000;
    
    while (mouse_reset_state == RESET_BAT || mouse_reset_state == RESET_ID) {
    
        if (get_uptime_milliseconds () >= deadline) {
            break;
        }
        
        __asm__ __volatile__ ("sti");
        __asm__ __volatile__ ("hlt");
        __asm__ __volatile__ ("cli");
    
    }
    
    ret = mouse_reset_state == RESET_DONE;
    
    mouse_reset_state = RESET_IDLE;
    return ret;

}

void mouse_install (void) {

    uintptr_t flags = save_interrupts ();
    
    uint8_t status;
    size_t i;
    
    __asm__ __volatile__ ("cli");
    
    if (!mouse_controller_write (0x64, 0xAD)) {
        goto done;
    }
    
    if (!mouse_controller_write (0x64, 0xA7)) {
        goto enable_keyboard;
    }
    
    for (i = 0; i < 256 && (inportb (0x64) & 1); i++) {
        inportb (0x60);
    }
    
    if (inportb (0x64) & 1) {
        goto enable_keyboard;
    }
    
    if (!mouse_controller_write (0x64, 0x20) || !mouse_wait (0)) {
        goto disable_mouse;
    }
    
    status = inportb (0x60) | (1U << 1);
    
    if (!mouse_controller_write (0x64, 0x60) || !mouse_controller_write (0x60, status)) {
        goto disable_mouse;
    }
    
    /* Setup the mouse handler. */
    irq_install_handler (12, mouse_handler, "mouse");
    
#if     defined (__AMD64__)
    mouse_ioapic_routed = acpi_route_legacy_irq (12);
#endif
    
    if (!mouse_ioapic_routed) {
    
        outportb (0x21, (uint8_t) (inportb (0x21) & ~(1U << 2)));
        outportb (0xA1, (uint8_t) (inportb (0xA1) & ~(1U << 4)));
    
    }
    
    /* Enable the auxiliary mouse device. */
    if (!mouse_controller_write (0x64, 0xA8)) {
        goto disable_mouse;
    }
    
    /* Tell the mouse to use default settings. */
    if (!mouse_write (0xF5) || !mouse_reset ()) {
        goto disable_mouse;
    }
    
    /* Enable the mouse. */
    if (!mouse_write (0xF4)) {
        goto disable_mouse;
    }
    
    goto enable_keyboard;
    
disable_mouse:
    
    mouse_enabled = 0;
    mouse_controller_write (0x64, 0xA7);
    
enable_keyboard:
    
    mouse_controller_write (0x64, 0xAE);
    
done:
    
    restore_interrupts (flags);

}
