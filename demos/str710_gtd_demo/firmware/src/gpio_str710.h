/**
 * @file gpio_str710.h
 * @brief GPIO Hardware Abstraction Layer for STMicroelectronics STR710 (ARM7TDMI)
 * 
 * Hardware Mapping for GTD Demo:
 * - Graphic LCD (UC1608 240x128):
 *     - Data Bus D0..D7: IOPORT0 P0.0..P0.7
 *     - LCD_CS:         IOPORT0 P0.8
 *     - LCD_CD (RS):     IOPORT0 P0.9
 *     - LCD_WR:         IOPORT0 P0.10
 *     - LCD_RD:         IOPORT0 P0.11
 *     - LCD_RESET:      IOPORT0 P0.12
 * 
 * - Matrix Keypad (3 Columns x 4 Rows):
 *     - Columns (Out):   IOPORT1 P1.0, P1.1, P1.2
 *     - Rows (In):       IOPORT1 P1.3, P1.4, P1.5, P1.6
 * 
 * - Diagnostic LEDs:
 *     - LED0 (Heartbeat): IOPORT2 P2.0
 *     - LED1 (Activity):  IOPORT2 P2.1
 */

#ifndef GPIO_STR710_H
#define GPIO_STR710_H

#include <stdint.h>
#include <stdbool.h>

/* --- IOPORT Registers Base Addresses @ APB2 --- */
#define IOPORT0_BASE    0xE0003000
#define IOPORT1_BASE    0xE0004000
#define IOPORT2_BASE    0xE0005000

#define IOPORT0_PC0     (*(volatile uint32_t *)(IOPORT0_BASE + 0x00))
#define IOPORT0_PC1     (*(volatile uint32_t *)(IOPORT0_BASE + 0x04))
#define IOPORT0_PC2     (*(volatile uint32_t *)(IOPORT0_BASE + 0x08))
#define IOPORT0_PD      (*(volatile uint32_t *)(IOPORT0_BASE + 0x0C))

#define IOPORT1_PC0     (*(volatile uint32_t *)(IOPORT1_BASE + 0x00))
#define IOPORT1_PC1     (*(volatile uint32_t *)(IOPORT1_BASE + 0x04))
#define IOPORT1_PC2     (*(volatile uint32_t *)(IOPORT1_BASE + 0x08))
#define IOPORT1_PD      (*(volatile uint32_t *)(IOPORT1_BASE + 0x0C))

#define IOPORT2_PC0     (*(volatile uint32_t *)(IOPORT2_BASE + 0x00))
#define IOPORT2_PC1     (*(volatile uint32_t *)(IOPORT2_BASE + 0x04))
#define IOPORT2_PC2     (*(volatile uint32_t *)(IOPORT2_BASE + 0x08))
#define IOPORT2_PD      (*(volatile uint32_t *)(IOPORT2_BASE + 0x0C))

/* --- APB2 Clock Control --- */
#define APB2_CKDIS      (*(volatile uint32_t *)0xE0000010)

/* --- LCD Pin Definitions on IOPORT0 --- */
#define LCD_DATA_MASK   0x00FFU
#define LCD_PIN_CS      (1U << 8)
#define LCD_PIN_CD      (1U << 9)
#define LCD_PIN_WR      (1U << 10)
#define LCD_PIN_RD      (1U << 11)
#define LCD_PIN_RESET   (1U << 12)
#define LCD_CTRL_MASK   (LCD_PIN_CS | LCD_PIN_CD | LCD_PIN_WR | LCD_PIN_RD | LCD_PIN_RESET)

/* --- Keypad Pin Definitions on IOPORT1 --- */
#define KEY_COL0        (1U << 0)
#define KEY_COL1        (1U << 1)
#define KEY_COL2        (1U << 2)
#define KEY_ALL_COLS    (KEY_COL0 | KEY_COL1 | KEY_COL2)

#define KEY_ROW0        (1U << 3)
#define KEY_ROW1        (1U << 4)
#define KEY_ROW2        (1U << 5)
#define KEY_ROW3        (1U << 6)
#define KEY_ALL_ROWS    (KEY_ROW0 | KEY_ROW1 | KEY_ROW2 | KEY_ROW3)

/* --- Status LEDs on IOPORT2 --- */
#define LED_HEARTBEAT   (1U << 0)
#define LED_ACTIVITY    (1U << 1)

void gpio_init(void);

/* Low-level LCD bus write functions */
void lcd_write_cmd(uint8_t cmd);
void lcd_write_data(uint8_t data);
void lcd_hardware_reset(void);

/* Keypad row scanning functions */
void keypad_set_col(int col, bool active);
uint8_t keypad_read_rows(void);

/* LED helper functions */
void led_heartbeat_toggle(void);
void led_activity_set(bool on);

#endif /* GPIO_STR710_H */
