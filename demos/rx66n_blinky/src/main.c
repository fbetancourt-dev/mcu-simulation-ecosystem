/**
 * @file main.c
 * @brief Blinky demo for Renesas RX66N (RXv3 core)
 * 
 * Hardware Target: Renesas Target Board for RX66N (RTK5RX66N0C00000BJ)
 * LEDs:
 *   - LED0: Port P32 (MCU Pin 18)
 *   - LED1: Port P33 (MCU Pin 17)
 * 
 * Memory-mapped I/O registers:
 *   - PORT3.PDR  (Port Direction Register)   : 0x0008C003
 *   - PORT3.PODR (Port Output Data Register) : 0x0008C023
 */

#include <stdint.h>

#define PORT3_PDR   (*(volatile uint8_t *)0x0008C003)
#define PORT3_PODR  (*(volatile uint8_t *)0x0008C023)

/* Bit masks for P32 and P33 */
#define PIN_LED0    (1U << 2)  /* P32 */
#define PIN_LED1    (1U << 3)  /* P33 */

/**
 * @brief Software delay loop
 * @param count Number of iterations
 */
static void delay(volatile uint32_t count)
{
    while (count > 0) {
        __asm__ volatile ("nop");
        count--;
    }
}

int main(void)
{
    /* Set P32 and P33 as output pins */
    PORT3_PDR |= (PIN_LED0 | PIN_LED1);

    /* Initial state: LED0 ON, LED1 OFF */
    PORT3_PODR |= PIN_LED0;
    PORT3_PODR &= ~PIN_LED1;

    while (1) {
        /* Toggle P32 and P33 */
        PORT3_PODR ^= (PIN_LED0 | PIN_LED1);

        /* Delay (~500ms at 120 MHz ICLK) */
        delay(3000000UL);
    }

    return 0;
}
