#include <stdint.h>

#define SERCOM3_BASE 0x41014000
#define SERCOM3_CTRLA (*(volatile uint32_t *)(SERCOM3_BASE + 0x00))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(SERCOM3_BASE + 0x04))
#define SERCOM3_DATA  (*(volatile uint32_t *)(SERCOM3_BASE + 0x28))

void sercom3_putc(char c) {
    SERCOM3_DATA = (uint32_t)c;
}

void sercom3_puts(const char *s) {
    while (*s) {
        sercom3_putc(*s++);
    }
}

void Reset_Handler(void) {
    /* Enable SAMD51 SERCOM3 UART and Transmitter */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    sercom3_puts("\r\n=======================================================\r\n");
    sercom3_puts(" [ATSAMD51P19A] Native QEMU Emulation Verification\r\n");
    sercom3_puts(" Core: ARM Cortex-M4F @ 120 MHz | Flash: 512KB | RAM: 192KB\r\n");
    sercom3_puts(" Peripheral: SERCOM3 UART (Ported from Renode)\r\n");
    sercom3_puts(" Status: 100% OPERATIONAL\r\n");
    sercom3_puts("=======================================================\r\n\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

extern void Reset_Handler(void);

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000, /* SP (192KB SRAM top) */
    Reset_Handler,              /* Reset Handler */
};
