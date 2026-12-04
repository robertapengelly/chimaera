/******************************************************************************
 * @file            kbd.h
 *****************************************************************************/
#ifndef     _KBD_H
#define     _KBD_H

#include    <stdint.h>

#define     KEY_MOD_SHIFT               0x01U
#define     KEY_MOD_CTRL                0x02U
#define     KEY_MOD_ALT                 0x04U
#define     KEY_MOD_GUI                 0x08U
#define     KEY_MOD_ALTGR               0x10U

#define     KEYBOARD_SHORTCUT           0x4B00
#define     KEYBOARD_GET_CLICK          0x4B01

#define     KEYBOARD_SEQUENCE_MAX       16

typedef struct {

    uint32_t key, modifiers, size;
    char sequence[KEYBOARD_SEQUENCE_MAX];

} keyboard_shortcut_t;

typedef enum {

    __KEY_INVALID,
    KEY_A,
    KEY_B,
    KEY_C,
    KEY_D,
    KEY_E,
    KEY_F,
    KEY_G,
    KEY_H,
    KEY_I,
    KEY_J,
    KEY_K,
    KEY_L,
    KEY_M,
    KEY_N,
    KEY_O,
    KEY_P,
    KEY_Q,
    KEY_R,
    KEY_S,
    KEY_T,
    KEY_U,
    KEY_V,
    KEY_W,
    KEY_X,
    KEY_Y,
    KEY_Z,
    KEY_0,
    KEY_1,
    KEY_2,
    KEY_3,
    KEY_4,
    KEY_5,
    KEY_6,
    KEY_7,
    KEY_8,
    KEY_9,
    KEY_ACC,
    KEY_MINUS,
    KEY_EQUAL,
    KEY_BACKSL,
    KEY_BACK,
    KEY_SPACE,
    KEY_CAPS,
    KEY_TAB,
    KEY_OSQBRA,
    KEY_CSQBRA,
    KEY_LSHIFT,
    KEY_LCTRL,
    KEY_LGUI,
    KEY_LALT,
    KEY_RSHIFT,
    KEY_RCTRL,
    KEY_RGUI,
    KEY_ALTGR,
    KEY_MENU,
    KEY_ENTER,
    KEY_ESC,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_F9,
    KEY_F10,
    KEY_F11,
    KEY_F12,
    KEY_PRINT,
    KEY_SCROLL,
    KEY_PAUSE,
    KEY_NUM,
    KEY_INS,
    KEY_DEL,
    KEY_HOME,
    KEY_PGUP,
    KEY_END,
    KEY_PGDWN,
    KEY_ARRU,
    KEY_ARRL,
    KEY_ARRD,
    KEY_ARRR,
    KEY_KPSLASH,
    KEY_KPMULT,
    KEY_KPMIN,
    KEY_KPPLUS,
    KEY_KPEN,
    KEY_KPDOT,
    KEY_KP0,
    KEY_KP1,
    KEY_KP2,
    KEY_KP3,
    KEY_KP4,
    KEY_KP5,
    KEY_KP6,
    KEY_KP7,
    KEY_KP8,
    KEY_KP9,
    KEY_SEMI,
    KEY_APPOS,
    KEY_COMMA,
    KEY_DOT,
    KEY_SLASH,
    __KEY_LAST

} key_t;

void kbd_install (void);

#endif      /* _KBD_H */
