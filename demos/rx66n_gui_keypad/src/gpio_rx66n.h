#ifndef GPIO_RX66N_H
#define GPIO_RX66N_H

#include <stdint.h>

/* PORT3: User LEDs (P32, P33) */
#define PORT3_PDR   (*(volatile uint8_t *)0x0008C003)
#define PORT3_PODR  (*(volatile uint8_t *)0x0008C023)
#define PORT3_PIDR  (*(volatile uint8_t *)0x0008C043)

/* PORTA: LCD Control Pins (CS=PA0, CD/A0=PA1, WR=PA2, RD=PA3, RESET=PA4) */
#define PORTA_PDR   (*(volatile uint8_t *)0x0008C00A)
#define PORTA_PODR  (*(volatile uint8_t *)0x0008C02A)
#define PORTA_PIDR  (*(volatile uint8_t *)0x0008C04A)

/* PORTB: Keypad Matrix Columns (PB2, PB3, PB4) */
#define PORTB_PDR   (*(volatile uint8_t *)0x0008C00B)
#define PORTB_PODR  (*(volatile uint8_t *)0x0008C02B)
#define PORTB_PIDR  (*(volatile uint8_t *)0x0008C04B)
#define PORTB_PCR   (*(volatile uint8_t *)0x0008C0CB)

/* PORTC: Keypad Matrix Rows (PC0, PC1, PC2, PC5) */
#define PORTC_PDR   (*(volatile uint8_t *)0x0008C00C)
#define PORTC_PODR  (*(volatile uint8_t *)0x0008C02C)
#define PORTC_PIDR  (*(volatile uint8_t *)0x0008C04C)
#define PORTC_PCR   (*(volatile uint8_t *)0x0008C0CC)

/* PORTG: LCD 8-bit Data Bus (PG0-PG7 / D24-D31) */
#define PORTG_PDR   (*(volatile uint8_t *)0x0008C010)
#define PORTG_PODR  (*(volatile uint8_t *)0x0008C030)
#define PORTG_PIDR  (*(volatile uint8_t *)0x0008C050)

/* LCD Control Pin Masks on PORTA */
#define LCD_PIN_CS      (1U << 0) /* PA0: Chip Select (Active Low) */
#define LCD_PIN_CD      (1U << 1) /* PA1: Command(0) / Data(1) (A0) */
#define LCD_PIN_WR      (1U << 2) /* PA2: Write Strobe (Active Low) */
#define LCD_PIN_RD      (1U << 3) /* PA3: Read Strobe (Active Low) */
#define LCD_PIN_RESET   (1U << 4) /* PA4: Reset (Active Low) */

/* Keypad Column Masks on PORTB */
#define KEY_COL0_PIN    (1U << 2) /* PB2: Column 0 */
#define KEY_COL1_PIN    (1U << 3) /* PB3: Column 1 */
#define KEY_COL2_PIN    (1U << 4) /* PB4: Column 2 */
#define KEY_ALL_COLS    (KEY_COL0_PIN | KEY_COL1_PIN | KEY_COL2_PIN)

/* Keypad Row Masks on PORTC */
#define KEY_ROW0_PIN    (1U << 0) /* PC0: Row 0 */
#define KEY_ROW1_PIN    (1U << 1) /* PC1: Row 1 */
#define KEY_ROW2_PIN    (1U << 2) /* PC2: Row 2 */
#define KEY_ROW3_PIN    (1U << 5) /* PC5: Row 3 */
#define KEY_ALL_ROWS    (KEY_ROW0_PIN | KEY_ROW1_PIN | KEY_ROW2_PIN | KEY_ROW3_PIN)

void gpio_init(void);

#endif /* GPIO_RX66N_H */
