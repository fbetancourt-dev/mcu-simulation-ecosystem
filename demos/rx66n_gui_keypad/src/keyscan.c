#include "keyscan.h"
#include "gpio_rx66n.h"

/* 3 Columns on PB2, PB3, PB4 */
static const uint8_t col_masks[3] = {
    KEY_COL0_PIN, /* PB2 */
    KEY_COL1_PIN, /* PB3 */
    KEY_COL2_PIN  /* PB4 */
};

/* 4 Rows on PC0, PC1, PC2, PC5 */
static const uint8_t row_masks[4] = {
    KEY_ROW0_PIN, /* PC0 */
    KEY_ROW1_PIN, /* PC1 */
    KEY_ROW2_PIN, /* PC2 */
    KEY_ROW3_PIN  /* PC5 */
};

/* Matrix mapping: [Column 0..2][Row 0..3] */
static const keycode_t key_matrix[3][4] = {
    /* Col 0 (PB2) */
    { KEY_F1,   KEY_MENU,  KEY_DFST,  KEY_SS_CONT },
    /* Col 1 (PB3) */
    { KEY_F2,   KEY_F3,    KEY_ALARM, KEY_F4 },
    /* Col 2 (PB4) */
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

static keycode_t last_detected_key = KEY_NONE;

void keyscan_init(void)
{
    /* Handled in gpio_init: PB2..PB4 outputs (high), PC0,PC1,PC2,PC5 inputs with pull-up */
    last_detected_key = KEY_NONE;
}

const char *keyscan_get_key_name(keycode_t key)
{
    if ((int)key >= 0 && (int)key < 12) {
        return key_names[key];
    }
    return "UNKNOWN";
}

static void delay_settle(void)
{
    for (volatile int i = 0; i < 50; i++) {
        __asm__ volatile ("nop");
    }
}

keycode_t keyscan_poll(void)
{
    keycode_t detected = KEY_NONE;

    /* Scan each column by driving it LOW while others are HIGH */
    for (int col = 0; col < 3; col++) {
        /* Set all columns HIGH, then drive active column LOW */
        PORTB_PODR |= KEY_ALL_COLS;
        PORTB_PODR &= ~col_masks[col];

        delay_settle();

        /* Read rows on PORTC: Active LOW indicates pressed button */
        uint8_t row_inputs = PORTC_PIDR;

        for (int row = 0; row < 4; row++) {
            if ((row_inputs & row_masks[row]) == 0) {
                /* Row pin is LOW: key at (col, row) is pressed! */
                detected = key_matrix[col][row];
                break;
            }
        }

        if (detected != KEY_NONE) {
            break;
        }
    }

    /* Restore all columns to HIGH (Idle) */
    PORTB_PODR |= KEY_ALL_COLS;

    /* Return current live key status (KEY_NONE if no key is pressed) */
    last_detected_key = detected;
    return detected;
}
