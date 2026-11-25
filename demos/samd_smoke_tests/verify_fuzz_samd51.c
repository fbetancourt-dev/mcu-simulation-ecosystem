#include <stdint.h>
#include <stdbool.h>

#define SERCOM3_CTRLA   (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB   (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA    (*(volatile uint32_t *)(0x41014028))

#define SERCOM0_CTRLA   (*(volatile uint32_t *)(0x40003000))
#define SERCOM0_CTRLB   (*(volatile uint32_t *)(0x40003004))
#define SERCOM0_INTFLAG (*(volatile uint8_t  *)(0x40003018))
#define SERCOM0_STATUS  (*(volatile uint16_t *)(0x4000301A))
#define SERCOM0_DATA    (*(volatile uint32_t *)(0x40003028))

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    SERCOM3_CTRLA = (1U << 1);
    SERCOM3_CTRLB = (1U << 16);

    puts_uart("[FUZZ-HW] SAMD51/PIC32CX SERCOM0 Overrun & Recovery...\n");
    SERCOM0_CTRLA = (3U << 2) | (1U << 1); /* SPI Master, ENABLE=1 */
    SERCOM0_CTRLB = (1U << 17); /* RXEN=1 */

    if (SERCOM0_STATUS & (1U << 2)) {
        puts_uart("[FUZZ-HW] Pre-condition BUFOVF not clear [FAIL]\n");
        while (1) {}
    }

    SERCOM0_DATA = 0xA1U;
    SERCOM0_DATA = 0xA2U; /* Overrun without reading DATA */
    if (!(SERCOM0_STATUS & (1U << 2)) || !(SERCOM0_INTFLAG & (1U << 7))) {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX BUFOVF/ERROR did not latch [FAIL]\n");
        while (1) {}
    }
    puts_uart("[FUZZ-HW] SAMD51/PIC32CX STATUS.BUFOVF & INTFLAG.ERROR Latched [PASS]\n");

    (void)SERCOM0_DATA;
    SERCOM0_STATUS = (1U << 2);  /* W1C BUFOVF */
    SERCOM0_INTFLAG = (1U << 7); /* W1C ERROR */
    if (SERCOM0_STATUS & (1U << 2)) {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX BUFOVF did not clear [FAIL]\n");
        while (1) {}
    }

    SERCOM0_DATA = 0x5AU;
    uint32_t rx = SERCOM0_DATA;
    if ((rx & 0xFFU) == 0x5AU && !(SERCOM0_STATUS & (1U << 2))) {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX SERCOM0 Clean Recovery 0x5A [PASS]\n");
    } else {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX SERCOM0 Recovery [FAIL]\n");
    }
    while (1) { __asm__ volatile ("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000,
    Reset_Handler,
};
