#include "keyscan.h"
#include "gpio_str710.h"

/* Matrix mapping: [Column 0..2][Row 0..3] */
static const keycode_t key_matrix[3][4] = {
    /* Col 0 (P1.0) */
    { KEY_F1,   KEY_MENU,  KEY_DFST,  KEY_SS_CONT },
    /* Col 1 (P1.1) */
    { KEY_F2,   KEY_F3,    KEY_ALARM, KEY_F4 },
    /* Col 2 (P1.2) */
    { KEY_DOWN, KEY_EQUAL, KEY_UP,    KEY_NONE }
};

static const char *key_names[] = {
    "NONE",
    "F1",
    "MENU",
    "DFST",
    "SS/CONT",
    "F2",
    "F3",
    "ALARM",
    "F4",
    "DOWN",
    "EQUAL",
    "UP"
};

void keyscan_init(void)
{
    /* Pins configured in gpio_init() */
}

const char *keyscan_get_key_name(keycode_t key)
{
    if ((unsigned int)key < 12) {
        return key_names[key];
    }
    return "UNKNOWN";
}

void keyscan_get_coords(keycode_t key, int *out_col, int *out_row)
{
    *out_col = -1;
    *out_row = -1;
    for (int c = 0; c < 3; c++) {
        for (int r = 0; r < 4; r++) {
            if (key_matrix[c][r] == key) {
                *out_col = c;
                *out_row = r;
                return;
            }
        }
    }
}

static void delay_settle(void)
{
    for (volatile int i = 0; i < 100; i++) {
        __asm__ volatile ("nop");
    }
}

keycode_t keyscan_poll(void)
{
    keycode_t detected = KEY_NONE;

    /* Scan each column by pulling it LOW while others remain HIGH */
    for (int col = 0; col < 3; col++) {
        keypad_set_col(0, (col == 0));
        keypad_set_col(1, (col == 1));
        keypad_set_col(2, (col == 2));

        delay_settle();

        /* Read rows (P1.3..P1.6 mapped to bits 0..3) */
        /* Active LOW: pressed button pulls row to 0 */
        uint8_t row_bits = keypad_read_rows();

        for (int row = 0; row < 4; row++) {
            if ((row_bits & (1U << row)) == 0) {
                detected = key_matrix[col][row];
                break;
            }
        }

        if (detected != KEY_NONE) {
            break;
        }
    }

    /* Restore all columns to HIGH (Idle) */
    keypad_set_col(0, false);
    keypad_set_col(1, false);
    keypad_set_col(2, false);

    return detected;
}
