/**
 * @file gpio_str710.c
 * @brief GPIO driver implementation for STMicroelectronics STR710 (ARM7TDMI)
 */

#include "gpio_str710.h"

static void delay_cycles(volatile uint32_t count)
{
    while (count--) {
        __asm__ volatile("nop");
    }
}

void gpio_init(void)
{
    /* Ensure APB2 clocks for IOPORT0, IOPORT1, IOPORT2 are enabled */
    /* Bit 3 = IOPORT0, Bit 4 = IOPORT1, Bit 5 = IOPORT2 (0 = Clock Enabled) */
    APB2_CKDIS &= ~((1U << 3) | (1U << 4) | (1U << 5));

    /* 1. Configure IOPORT0 for LCD (P0.0..P0.7 data, P0.8..P0.12 control) */
    /* Push-Pull Output: PC2=1, PC1=0, PC0=1 */
    uint32_t lcd_mask = LCD_DATA_MASK | LCD_CTRL_MASK;
    IOPORT0_PC0 |= lcd_mask;
    IOPORT0_PC1 &= ~lcd_mask;
    IOPORT0_PC2 |= lcd_mask;

    /* Set default idle states: CS=1, CD=1, WR=1, RD=1, RESET=1, Data=0 */
    IOPORT0_PD = LCD_CTRL_MASK;

    /* 2. Configure IOPORT1 for Matrix Keypad */
    /* Columns P1.0..P1.2: Push-Pull Output (PC2=1, PC1=0, PC0=1), Idle High */
    IOPORT1_PC0 |= KEY_ALL_COLS;
    IOPORT1_PC1 &= ~KEY_ALL_COLS;
    IOPORT1_PC2 |= KEY_ALL_COLS;
    IOPORT1_PD |= KEY_ALL_COLS;

    /* Rows P1.3..P1.6: Input with Pull-Up (PC2=0, PC1=1, PC0=1) */
    IOPORT1_PC0 |= KEY_ALL_ROWS;
    IOPORT1_PC1 |= KEY_ALL_ROWS;
    IOPORT1_PC2 &= ~KEY_ALL_ROWS;

    /* 3. Configure IOPORT2 for Diagnostic LEDs (P2.0, P2.1) */
    /* Push-Pull Output: PC2=1, PC1=0, PC0=1 */
    uint32_t led_mask = LED_HEARTBEAT | LED_ACTIVITY;
    IOPORT2_PC0 |= led_mask;
    IOPORT2_PC1 &= ~led_mask;
    IOPORT2_PC2 |= led_mask;
    IOPORT2_PD &= ~led_mask; /* LEDs off initially */
}

void lcd_hardware_reset(void)
{
    /* Pulse RESET line low */
    IOPORT0_PD &= ~LCD_PIN_RESET;
    delay_cycles(2000);
    IOPORT0_PD |= LCD_PIN_RESET;
    delay_cycles(2000);
}

void lcd_write_cmd(uint8_t cmd)
{
    /* 1. CD = 0 (Command), RD = 1, CS = 0 */
    uint32_t val = IOPORT0_PD;
    val &= ~(LCD_PIN_CD | LCD_PIN_CS | LCD_DATA_MASK);
    val |= (LCD_PIN_RD | LCD_PIN_WR | LCD_PIN_RESET);
    val |= (uint32_t)cmd;
    IOPORT0_PD = val;

    /* 2. Pulse WR low */
    IOPORT0_PD = val & ~LCD_PIN_WR;
    delay_cycles(2);
    IOPORT0_PD = val;

    /* 3. Deselect CS = 1, CD = 1 */
    IOPORT0_PD |= (LCD_PIN_CS | LCD_PIN_CD);
}

void lcd_write_data(uint8_t data)
{
    /* 1. CD = 1 (Data), RD = 1, CS = 0 */
    uint32_t val = IOPORT0_PD;
    val &= ~(LCD_PIN_CS | LCD_DATA_MASK);
    val |= (LCD_PIN_CD | LCD_PIN_RD | LCD_PIN_WR | LCD_PIN_RESET);
    val |= (uint32_t)data;
    IOPORT0_PD = val;

    /* 2. Pulse WR low */
    IOPORT0_PD = val & ~LCD_PIN_WR;
    delay_cycles(2);
    IOPORT0_PD = val;

    /* 3. Deselect CS = 1 */
    IOPORT0_PD |= LCD_PIN_CS;
}

void keypad_set_col(int col, bool active)
{
    /* Active Low: when active is true, pull column to 0; when false, pull to 1 */
    if (col == 0) {
        if (active) IOPORT1_PD &= ~KEY_COL0; else IOPORT1_PD |= KEY_COL0;
    } else if (col == 1) {
        if (active) IOPORT1_PD &= ~KEY_COL1; else IOPORT1_PD |= KEY_COL1;
    } else if (col == 2) {
        if (active) IOPORT1_PD &= ~KEY_COL2; else IOPORT1_PD |= KEY_COL2;
    }
}

uint8_t keypad_read_rows(void)
{
    /* Read rows P1.3..P1.6, shift to bits 0..3 */
    uint32_t port = IOPORT1_PD;
    uint8_t rows = (uint8_t)((port >> 3) & 0x0F);
    return rows;
}

void led_heartbeat_toggle(void)
{
    IOPORT2_PD ^= LED_HEARTBEAT;
}

void led_activity_set(bool on)
{
    if (on) {
        IOPORT2_PD |= LED_ACTIVITY;
    } else {
        IOPORT2_PD &= ~LED_ACTIVITY;
    }
}
