/**
 * @file main.c
 * @brief GTD 1.5 Graphic LCD (UC1608 240x128) & 3x4 Matrix Keypad Demo
 * 
 * Hardware Target: Renesas RX66N (RXv3 core)
 * - Graphic LCD: UC1608 (240x128 monochrome) on 8-bit parallel bus (PG0-PG7 / D24-D31)
 * - LCD Control: PORTA (PA0=CS, PA1=CD, PA2=WR, PA3=RD, PA4=RESET)
 * - Matrix Keypad: Columns on PORTB (PB2, PB3, PB4), Rows on PORTC (PC0, PC1, PC2, PC5)
 * - Status LEDs: PORT3 (P32=LED0, P33=LED1)
 */

#include "gpio_rx66n.h"
#include "uc1608.h"
#include "keyscan.h"
/* Grid coordinates for on-screen buttons (3 cols x 4 rows) */
#define BTN_W       48
#define BTN_H       18
#define BTN_START_X 10
#define BTN_START_Y 26
#define BTN_GAP_X   6
#define BTN_GAP_Y   4

static const char *grid_labels[3][4] = {
    { "F1",   "MENU",  "DFST",  "SS/C" },
    { "F2",   "F3",    "ALARM", "F4"   },
    { "DOWN", "EQUAL", "UP",    "----" }
};

/* Lightweight uint32 to string converter */

static void draw_button(int col, int row, int is_active)
{
    int bx = BTN_START_X + col * (BTN_W + BTN_GAP_X);
    int by = BTN_START_Y + row * (BTN_H + BTN_GAP_Y);

    if (is_active) {
        /* Inverted button box when pressed */
        uc1608_fill_rect(bx, by, BTN_W, BTN_H, LCD_COLOR_BLACK);
        uc1608_draw_string(bx + 6, by + 5, grid_labels[col][row], LCD_COLOR_WHITE, LCD_COLOR_BLACK);
    } else {
        /* Normal button box */
        uc1608_fill_rect(bx, by, BTN_W, BTN_H, LCD_COLOR_WHITE);
        uc1608_draw_rect(bx, by, BTN_W, BTN_H, LCD_COLOR_BLACK);
        uc1608_draw_string(bx + 6, by + 5, grid_labels[col][row], LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    }
}

static void get_key_coords(keycode_t k, int *out_col, int *out_row)
{
    *out_col = -1;
    *out_row = -1;
    switch (k) {
    case KEY_F1:      *out_col = 0; *out_row = 0; break;
    case KEY_MENU:    *out_col = 0; *out_row = 1; break;
    case KEY_DFST:    *out_col = 0; *out_row = 2; break;
    case KEY_SS_CONT: *out_col = 0; *out_row = 3; break;

    case KEY_F2:      *out_col = 1; *out_row = 0; break;
    case KEY_F3:      *out_col = 1; *out_row = 1; break;
    case KEY_ALARM:   *out_col = 1; *out_row = 2; break;
    case KEY_F4:      *out_col = 1; *out_row = 3; break;

    case KEY_DOWN:    *out_col = 2; *out_row = 0; break;
    case KEY_EQUAL:   *out_col = 2; *out_row = 1; break;
    case KEY_UP:      *out_col = 2; *out_row = 2; break;
    default:          break;
    }
}

static void draw_all_buttons(keycode_t active_key)
{
    for (int col = 0; col < 3; col++) {
        for (int row = 0; row < 4; row++) {
            int is_active = 0;
            if (active_key != KEY_NONE) {
                int ak_col, ak_row;
                get_key_coords(active_key, &ak_col, &ak_row);
                if (ak_col == col && ak_row == row) is_active = 1;
            }
            draw_button(col, row, is_active);
        }
    }
}

static void draw_status_box(keycode_t active_key)
{
    int panel_x = 172;
    int panel_y = 26;

    /* Clear only the 2 dynamic text fields (instant, zero overhead) */
    uc1608_fill_rect(panel_x + 4, panel_y + 28, 56, 9, LCD_COLOR_WHITE);
    uc1608_fill_rect(panel_x + 4, panel_y + 64, 56, 9, LCD_COLOR_WHITE);

    uc1608_draw_string(panel_x + 4, panel_y + 16, "PRESSED:", LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    const char *kname = keyscan_get_key_name(active_key);
    uc1608_draw_string(panel_x + 8, panel_y + 28, kname, LCD_COLOR_BLACK, LCD_COLOR_WHITE);

    uc1608_draw_string(panel_x + 4, panel_y + 48, "MODE: EVT", LCD_COLOR_BLACK, LCD_COLOR_WHITE);

    uint8_t p3 = PORT3_PODR;
    if (p3 & (1U << 2)) {
        uc1608_draw_string(panel_x + 4, panel_y + 64, "P32: ON ", LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    } else {
        uc1608_draw_string(panel_x + 4, panel_y + 64, "P32: OFF", LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    }
}

static void draw_initial_ui(void)
{
    uc1608_clear(LCD_COLOR_WHITE);

    /* 1. Header Banner */
    uc1608_fill_rect(0, 0, UC1608_WIDTH, 14, LCD_COLOR_BLACK);
    uc1608_draw_string(24, 3, "GTD 1.5 - RENESAS RX66N SYSTEM", LCD_COLOR_WHITE, LCD_COLOR_BLACK);

    /* 2. Keypad Matrix Grid */
    draw_all_buttons(KEY_NONE);

    /* 3. Status Box Chrome */
    int panel_x = 172;
    int panel_y = 26;
    int panel_w = 64;
    int panel_h = 84;

    uc1608_draw_rect(panel_x, panel_y, panel_w, panel_h, LCD_COLOR_BLACK);
    uc1608_fill_rect(panel_x + 1, panel_y + 1, panel_w - 2, 10, LCD_COLOR_BLACK);
    uc1608_draw_string(panel_x + 8, panel_y + 2, "KEYPAD", LCD_COLOR_WHITE, LCD_COLOR_BLACK);
    uc1608_fill_rect(panel_x + 1, panel_y + 12, panel_w - 2, panel_h - 13, LCD_COLOR_WHITE);

    draw_status_box(KEY_NONE);

    /* 4. Bottom Footer Status Bar */
    uc1608_draw_hline(0, 116, UC1608_WIDTH, LCD_COLOR_BLACK);
    uc1608_draw_string(6, 119, "UC1608 240x128 | 8-BIT BUS | RXv3 CORE | 120MHz", LCD_COLOR_BLACK, LCD_COLOR_WHITE);

    /* Full initial flush */
    uc1608_flush();
}

static keycode_t currently_active_key = KEY_NONE;

static void update_ui_event(keycode_t active_key)
{
    if (active_key != currently_active_key) {
        int col, row;
        /* 1. Deactivate previously pressed button */
        if (currently_active_key != KEY_NONE) {
            get_key_coords(currently_active_key, &col, &row);
            if (col >= 0 && row >= 0) {
                draw_button(col, row, 0);
            }
        }
        /* 2. Activate newly pressed button */
        if (active_key != KEY_NONE) {
            get_key_coords(active_key, &col, &row);
            if (col >= 0 && row >= 0) {
                draw_button(col, row, 1);
            }
        }
        currently_active_key = active_key;
    }

    draw_status_box(active_key);
    uc1608_flush();
}

int main(void)
{
    /* 1. Initialize hardware peripherals and I/O pins */
    gpio_init();

    /* 2. Initialize graphic LCD controller */
    uc1608_init();

    /* 3. Initialize matrix keypad scanner */
    keyscan_init();

    /* 4. Draw initial idle screen */
    draw_initial_ui();

    keycode_t last_key = KEY_NONE;

    /* 5. Pure Event-Driven Main Loop */
    while (1) {
        /* Poll matrix keypad */
        keycode_t key = keyscan_poll();

        /* Detect press OR release */
        if (key != last_key) {
            last_key = key;

            /* Toggle User LEDs on Port 3 immediately on key press */
            if (key != KEY_NONE) {
                PORT3_PODR ^= (1U << 2) | (1U << 3);
            }

            /* Update screen regions for this event and flush */
            update_ui_event(last_key);
        }

        /* Short delay between scan sweeps */
        for (volatile int d = 0; d < 100; d++) {
            __asm__ volatile ("nop");
        }
    }

    return 0;
}

