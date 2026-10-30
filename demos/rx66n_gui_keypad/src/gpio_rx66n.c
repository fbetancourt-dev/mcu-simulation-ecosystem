#include "gpio_rx66n.h"

void gpio_init(void)
{
    /* 1. LEDs on PORT3: P32, P33 outputs */
    PORT3_PDR |= (1U << 2) | (1U << 3);
    PORT3_PODR |= (1U << 2); /* LED0 ON */
    PORT3_PODR &= ~(1U << 3); /* LED1 OFF */

    /* 2. LCD Control on PORTA: PA0-PA4 outputs, inactive states (High) */
    PORTA_PODR |= (LCD_PIN_CS | LCD_PIN_CD | LCD_PIN_WR | LCD_PIN_RD | LCD_PIN_RESET);
    PORTA_PDR  |= (LCD_PIN_CS | LCD_PIN_CD | LCD_PIN_WR | LCD_PIN_RD | LCD_PIN_RESET);

    /* 3. LCD Data Bus on PORTG: PG0-PG7 outputs */
    PORTG_PODR = 0x00;
    PORTG_PDR  = 0xFF;

    /* 4. Keypad Columns on PORTB: PB2, PB3, PB4 outputs (Idle High) */
    PORTB_PODR |= KEY_ALL_COLS;
    PORTB_PDR  |= KEY_ALL_COLS;

    /* 5. Keypad Rows on PORTC: PC0, PC1, PC2, PC5 inputs with Pull-up enabled */
    PORTC_PDR &= ~KEY_ALL_ROWS;
    PORTC_PCR |= KEY_ALL_ROWS;
}
