#ifndef KEYSCAN_H
#define KEYSCAN_H

#include <stdint.h>

typedef enum {
    KEY_NONE = 0,
    KEY_F1,
    KEY_MENU,
    KEY_DFST,
    KEY_SS_CONT,
    KEY_F2,
    KEY_F3,
    KEY_ALARM,
    KEY_F4,
    KEY_DOWN,
    KEY_EQUAL,
    KEY_UP
} keycode_t;

void keyscan_init(void);
keycode_t keyscan_poll(void);
const char *keyscan_get_key_name(keycode_t key);
void keyscan_get_coords(keycode_t key, int *col, int *row);

#endif /* KEYSCAN_H */
