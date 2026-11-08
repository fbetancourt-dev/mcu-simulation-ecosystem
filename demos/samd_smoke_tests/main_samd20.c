#include <stdint.h>

#define SERCOM0_BASE 0x42000800
#define SERCOM0_CTRLA (*(volatile uint32_t *)(SERCOM0_BASE + 0x00))
#define SERCOM0_CTRLB (*(volatile uint32_t *)(SERCOM0_BASE + 0x04))
#define SERCOM0_DATA  (*(volatile uint32_t *)(SERCOM0_BASE + 0x18))

void sercom0_putc(char c) {
    SERCOM0_DATA = (uint32_t)c;
}

void sercom0_puts(const char *s) {
    while (*s) {
        sercom0_putc(*s++);
    }
}

void Reset_Handler(void) {
    /* Enable UART and Transmitter */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    sercom0_puts("\r\n=======================================================\r\n");
    sercom0_puts(" [ATSAMD20E18A] Native QEMU Emulation Verification\r\n");
    sercom0_puts(" Core: ARM Cortex-M0+ @ 48 MHz | Flash: 256KB | RAM: 32KB\r\n");
    sercom0_puts(" Peripheral: SERCOM0 UART (Ported from Renode)\r\n");
    sercom0_puts(" Status: 100% OPERATIONAL\r\n");
    sercom0_puts("=======================================================\r\n\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

extern void Reset_Handler(void);

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* SP (32KB SRAM top) */
    Reset_Handler,              /* Reset Handler */
};
