/******************************************************************************
 * @file            input.c
 *****************************************************************************/
#include    <corazon/hid/kbd.h>
#include    <corazon/video/disp.h>
#include    <sys/ioctl.h>

#include    <fcntl.h>
#include    <stdlib.h>
#include    <string.h>
#include    <zaslon.h>

static const uint32_t keyboard_keys[ZASLON_KEY_LAST] = {

    __KEY_INVALID, KEY_A,         KEY_B,         KEY_C,         KEY_D,         KEY_E,
    KEY_F,         KEY_G,         KEY_H,         KEY_I,         KEY_J,         KEY_K,
    KEY_L,         KEY_M,         KEY_N,         KEY_O,         KEY_P,         KEY_Q,
    KEY_R,         KEY_S,         KEY_T,         KEY_U,         KEY_V,         KEY_W,
    KEY_X,         KEY_Y,         KEY_Z,         KEY_0,         KEY_1,         KEY_2,
    KEY_3,         KEY_4,         KEY_5,         KEY_6,         KEY_7,         KEY_8,
    KEY_9,         KEY_ACC,       KEY_MINUS,     KEY_EQUAL,     KEY_BACKSL,    KEY_BACK,
    KEY_SPACE,     KEY_CAPS,      KEY_TAB,       KEY_OSQBRA,    KEY_CSQBRA,    KEY_LSHIFT,
    KEY_LCTRL,     KEY_LGUI,      KEY_LALT,      KEY_RSHIFT,    KEY_RCTRL,     KEY_RGUI,
    KEY_ALTGR,     KEY_MENU,      KEY_ENTER,     KEY_ESC,       KEY_F1,        KEY_F2,
    KEY_F3,        KEY_F4,        KEY_F5,        KEY_F6,        KEY_F7,        KEY_F8,
    KEY_F9,        KEY_F10,       KEY_F11,       KEY_F12,       KEY_PRINT,     KEY_SCROLL,
    KEY_PAUSE,     KEY_NUM,       KEY_INS,       KEY_DEL,       KEY_HOME,      KEY_PGUP,
    KEY_END,       KEY_PGDWN,     KEY_ARRU,      KEY_ARRL,      KEY_ARRD,      KEY_ARRR,
    KEY_KPSLASH,   KEY_KPMULT,    KEY_KPMIN,     KEY_KPPLUS,    KEY_KPEN,      KEY_KPDOT,
    KEY_KP0,       KEY_KP1,       KEY_KP2,       KEY_KP3,       KEY_KP4,       KEY_KP5,
    KEY_KP6,       KEY_KP7,       KEY_KP8,       KEY_KP9,       KEY_SEMI,      KEY_APPOS,
    KEY_COMMA,     KEY_DOT,       KEY_SLASH

};

int zaslon_open_input (void) {
    return open ("/dev/kbd", O_RDONLY);
}

int zaslon_register_shortcut (int fd, uint32_t key, uint32_t modifiers, const char *sequence) {

    keyboard_shortcut_t shortcut = { 0 };
    size_t size = sequence ? strlen (sequence) : 0;
    
    if (!key || key >= (uint32_t) ZASLON_KEY_LAST || size > sizeof (shortcut.sequence) ||
        (modifiers & ~(ZASLON_MOD_SHIFT | ZASLON_MOD_CTRL | ZASLON_MOD_ALT | ZASLON_MOD_GUI | ZASLON_MOD_ALTGR))) {
        return -1;
    }
    
    shortcut.key = keyboard_keys[key];
    
    if (modifiers & ZASLON_MOD_SHIFT) {
        shortcut.modifiers |= KEY_MOD_SHIFT;
    }
    
    if (modifiers & ZASLON_MOD_CTRL) {
        shortcut.modifiers |= KEY_MOD_CTRL;
    }
    
    if (modifiers & ZASLON_MOD_ALT) {
        shortcut.modifiers |= KEY_MOD_ALT;
    }
    
    if (modifiers & ZASLON_MOD_GUI) {
        shortcut.modifiers |= KEY_MOD_GUI;
    }
    
    if (modifiers & ZASLON_MOD_ALTGR) {
        shortcut.modifiers |= KEY_MOD_ALTGR;
    }
    
    shortcut.size = (uint32_t) size;
    
    if (size) {
        memcpy (shortcut.sequence, sequence, size);
    }
    
    return ioctl (fd, KEYBOARD_SHORTCUT, &shortcut);

}

struct zaslon_click_handler {

    uint32_t x, y, width, height, buttons, event;
    
    int (*handler) (void *);
    void *context;
    
    struct zaslon_click_handler *next;

};

static struct zaslon_click_handler *click_handlers = 0;
static uint32_t click_event = 0;

static struct zaslon_click_handler **find_click_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t buttons) {

    struct zaslon_click_handler **link;
    
    for (link = &click_handlers; *link; link = &(*link)->next) {
    
        if ((*link)->x == x && (*link)->y == y && (*link)->width == width && (*link)->height == height && (*link)->buttons == buttons) {
            break;
        }
    
    }
    
    return link;

}

static void remove_click_handler (struct zaslon_click_handler **link) {

    struct zaslon_click_handler *entry = *link;
    
    if (entry) {
    
        *link = entry->next;
        free (entry);
    
    }

}

void zaslon_discard_click_handlers (void) {

    while (click_handlers) {
        remove_click_handler (&click_handlers);
    }

}

int zaslon_register_click (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t buttons, const char *sequence) {

    uintptr_t data[6] = { ZASLON_REGISTER_CLICK, x, y, width, height, buttons };
    
    size_t size = sequence ? strlen (sequence) : 0;
    int ret;
    
    if (!buttons || (buttons & ~(ZASLON_BUTTON_LEFT | ZASLON_BUTTON_MIDDLE | ZASLON_BUTTON_RIGHT)) || size > KEYBOARD_SEQUENCE_MAX) {
        return -1;
    }
    
    if (!(ret = zaslon_request_data (data, 6, sequence, size))) {
        remove_click_handler (find_click_handler (x, y, width, height, buttons));
    }
    
    return ret;

}

static int register_mouse_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t buttons, int (*handler) (void *), void *context) {

    uintptr_t data[7] = { ZASLON_REGISTER_CLICK, x, y, width, height, buttons, 0 };
    struct zaslon_click_handler *entry = 0, **link;
    
    int ret;
    
    if (handler) {
    
        if (click_event == UINT32_MAX || !(entry = malloc (sizeof (*entry)))) {
            return -1;
        }
        
        entry->x = x;
        entry->y = y;
        entry->width = width;
        entry->height = height;
        entry->buttons = buttons;
        
        entry->event = ++click_event;
        entry->handler = handler;
        entry->context = context;
        
        data[6] = entry->event;
    
    }
    
    if ((ret = zaslon_request_data (data, 7, 0, 0))) {
    
        free (entry);
        return ret;
    
    }
    
    link = find_click_handler (x, y, width, height, buttons);
    remove_click_handler (link);
    
    if (entry) {
    
        entry->next = *link;
        *link = entry;
    
    }
    
    return 0;

}

int zaslon_register_click_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t buttons, int (*handler) (void *), void *context) {

    if (!buttons || (buttons & ~(ZASLON_BUTTON_LEFT | ZASLON_BUTTON_MIDDLE | ZASLON_BUTTON_RIGHT))) {
        return -1;
    }
    
    return register_mouse_handler (x, y, width, height, buttons, handler, context);

}

int zaslon_register_mouse_enter_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, int (*handler) (void *), void *context) {
    return register_mouse_handler (x, y, width, height, DISPLAY_MOUSE_ENTER, handler, context);
}

int zaslon_register_mouse_leave_handler (uint32_t x, uint32_t y, uint32_t width, uint32_t height, int (*handler) (void *), void *context) {
    return register_mouse_handler (x, y, width, height, DISPLAY_MOUSE_LEAVE, handler, context);
}

int zaslon_dispatch_click (int fd, int *result) {

    struct zaslon_click_handler *entry;
    
    uint32_t event;
    int ret;
    
    for (;;) {
    
        if (ioctl (fd, KEYBOARD_GET_CLICK, &event)) {
            return -1;
        }
        
        if (!event) {
            return 0;
        }
        
        for (entry = click_handlers; entry; entry = entry->next) {
        
            if (entry->event == event) {
            
                ret = entry->handler (entry->context);
                
                if (result) {
                    *result = ret;
                }
                
                return 1;
            
            }
        
        }
    
    }

}

int zaslon_grab_input (int grab) {

    uintptr_t data[2] = { ZASLON_GRAB_INPUT, 0 };
    data[1] = grab != 0;
    
    return zaslon_request (data, 2, 0);

}

int zaslon_child_exited (uint32_t pid) {

    uintptr_t data[2] = { ZASLON_CHILD_EXITED, 0 };
    data[1] = pid;
    
    return zaslon_request (data, 2, 0);

}
