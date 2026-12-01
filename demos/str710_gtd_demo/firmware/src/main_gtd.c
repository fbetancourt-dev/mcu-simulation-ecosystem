/**
 * @file main_gtd.c
 * @brief GTD 1.5 Graphic LCD (UC1608 240x128) & 3x4 Matrix Keypad Demo
 * 
 * Hardware Target: STMicroelectronics STR710 (STR710FZ2 / STR710RZ, ARM7TDMI @ 66MHz)
 * 
 * Peripheral Mapping:
 * - Graphic LCD: UC1608 (240x128 monochrome) on IOPORT0:
 *     - D0..D7: P0.0..P0.7 (8-bit Parallel Bus)
 *     - Control: P0.8=CS, P0.9=CD(RS), P0.10=WR, P0.11=RD, P0.12=RESET
 * - Matrix Keypad (3 cols x 4 rows):
 *     - Columns (Out): P1.0, P1.1, P1.2
 *     - Rows (In):     P1.3, P1.4, P1.5, P1.6
 * - Diagnostic LEDs on IOPORT2:
 *     - P2.0: Heartbeat LED
 *     - P2.1: Keypad Activity LED
 * - UART0 @ 0xC0004000 (115200 8N1) for Live Serial Telemetry
 */

#include "gpio_str710.h"
#include "uc1608.h"
#include "keyscan.h"
#include <stdint.h>
#include <stdbool.h>

/* --- UART0 Registers --- */
#define UART0_TxBUFR   (*(volatile uint16_t *)0xC0004004)
#define UART0_CR       (*(volatile uint16_t *)0xC000400C)
#define UART0_SR       (*(volatile uint16_t *)0xC0004014)

static void uart0_init(void)
{
    /* Enable UART0: Run = 1, RxEnable = 1 */
    UART0_CR = (1U << 7) | (1U << 8);
}

static void uart0_putc(char c)
{
    while (!(UART0_SR & (1U << 1))) {}
    UART0_TxBUFR = (uint16_t)c;
}

static void uart0_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') uart0_putc('\r');
        uart0_putc(*s++);
    }
}

/* --- Interrupt Handler called by startup.s --- */
void str71x_irq_handler(void)
{
    /* Clear UART0 interrupt bit in EIC Interrupt Pending Register (Channel 9) */
    volatile uint32_t *eic_ipr = (volatile uint32_t *)0xFFFFF840;
    *eic_ipr = (1U << 9);
}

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

static void draw_all_buttons(keycode_t active_key)
{
    int ak_col = -1, ak_row = -1;
    if (active_key != KEY_NONE) {
        keyscan_get_coords(active_key, &ak_col, &ak_row);
    }

    for (int col = 0; col < 3; col++) {
        for (int row = 0; row < 4; row++) {
            int is_active = (col == ak_col && row == ak_row) ? 1 : 0;
            draw_button(col, row, is_active);
        }
    }
}

static void draw_status_box(keycode_t active_key)
{
    int panel_x = 172;
    int panel_y = 26;

    /* Clear dynamic text fields */
    uc1608_fill_rect(panel_x + 4, panel_y + 28, 56, 9, LCD_COLOR_WHITE);
    uc1608_fill_rect(panel_x + 4, panel_y + 64, 56, 9, LCD_COLOR_WHITE);

    uc1608_draw_string(panel_x + 4, panel_y + 16, "PRESSED:", LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    const char *kname = keyscan_get_key_name(active_key);
    uc1608_draw_string(panel_x + 8, panel_y + 28, kname, LCD_COLOR_BLACK, LCD_COLOR_WHITE);

    uc1608_draw_string(panel_x + 4, panel_y + 48, "CPU: 66MHz", LCD_COLOR_BLACK, LCD_COLOR_WHITE);

    if (active_key != KEY_NONE) {
        uc1608_draw_string(panel_x + 4, panel_y + 64, "ACT: HIGH", LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    } else {
        uc1608_draw_string(panel_x + 4, panel_y + 64, "ACT: IDLE", LCD_COLOR_BLACK, LCD_COLOR_WHITE);
    }
}

static void draw_initial_ui(void)
{
    uc1608_clear(LCD_COLOR_WHITE);

    /* 1. Header Banner */
    uc1608_fill_rect(0, 0, UC1608_WIDTH, 14, LCD_COLOR_BLACK);
    uc1608_draw_string(14, 3, "GTD 1.5 - ST STR710RZ (ARM7TDMI)", LCD_COLOR_WHITE, LCD_COLOR_BLACK);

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
    uc1608_draw_string(4, 119, "UC1608 240x128 | 8-BIT BUS | ARMv4T CORE | 66MHz", LCD_COLOR_BLACK, LCD_COLOR_WHITE);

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
            keyscan_get_coords(currently_active_key, &col, &row);
            if (col >= 0 && row >= 0) {
                draw_button(col, row, 0);
            }
        }
        /* 2. Activate newly pressed button */
        if (active_key != KEY_NONE) {
            keyscan_get_coords(active_key, &col, &row);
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
    uart0_init();

    uart0_puts("\n======================================================\n");
    uart0_puts("  GTD 1.5 - STMicroelectronics STR710 (ARM7TDMI)\n");
    uart0_puts("  Graphic LCD (UC1608 240x128) & 3x4 Keypad Demo\n");
    uart0_puts("======================================================\n");

    /* 2. Initialize graphic LCD controller */
    uart0_puts("[INIT] Initializing UC1608 LCD on IOPORT0...\n");
    uc1608_init();

    /* 3. Initialize matrix keypad scanner */
    uart0_puts("[INIT] Initializing 3x4 Matrix Keypad on IOPORT1...\n");
    keyscan_init();

    /* 4. Draw initial idle screen */
    uart0_puts("[INIT] Rendering GTD initial screen...\n");
    draw_initial_ui();
    uart0_puts("[READY] System idle. Awaiting keypad inputs.\n");

    keycode_t last_key = KEY_NONE;
    uint32_t loop_counter = 0;

    /* 5. Pure Event-Driven Main Loop */
    while (1) {
        /* Poll matrix keypad */
        keycode_t key = keyscan_poll();

        /* Detect press OR release */
        if (key != last_key) {
            last_key = key;

            if (key != KEY_NONE) {
                led_activity_set(true);
                uart0_puts("[KEY EVENT] Pressed: ");
                uart0_puts(keyscan_get_key_name(key));
                uart0_puts("\n");
            } else {
                led_activity_set(false);
                uart0_puts("[KEY EVENT] Released.\n");
            }

            /* Update screen regions for this event and flush */
            update_ui_event(last_key);
        }

        /* Periodic heartbeat toggle */
        if (++loop_counter >= 1000) {
            loop_counter = 0;
            led_heartbeat_toggle();
        }

        /* Short delay between scan sweeps */
        for (volatile int d = 0; d < 50; d++) {
            __asm__ volatile ("nop");
        }
    }

    return 0;
}
