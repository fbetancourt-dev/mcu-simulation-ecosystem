/*
 * Microchip ATSAMD20E18A - GCLK v1 & TC0 Verification + Negative Control NC-31
 * Tests:
 * 1. GCLK v1 indirect configuration (GENCTRL, GENDIV, CLKCTRL)
 * 2. TC0 16-bit match compare operation & INTFLAG W1C
 * 3. NC-31: Clock-gating lockout (COUNT frozen when GCLK channel disabled)
 */
#include <stdint.h>

#define SERCOM0_CTRLA (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA  (*(volatile uint32_t *)(0x42000818))

#define GCLK_STATUS   (*(volatile uint8_t  *)(0x40000C01))
#define GCLK_CLKCTRL  (*(volatile uint16_t *)(0x40000C02))
#define GCLK_GENCTRL  (*(volatile uint32_t *)(0x40000C04))
#define GCLK_GENDIV   (*(volatile uint32_t *)(0x40000C08))

#define TC0_CTRLA     (*(volatile uint16_t *)(0x42002000))
#define TC0_READREQ   (*(volatile uint16_t *)(0x42002002))
#define TC0_INTENSET  (*(volatile uint8_t  *)(0x4200200D))
#define TC0_INTFLAG   (*(volatile uint8_t  *)(0x4200200E))
#define TC0_COUNT     (*(volatile uint16_t *)(0x42002010))
#define TC0_CC0       (*(volatile uint16_t *)(0x42002018))

void puts_uart(const char *s) {
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    /* 1. Init UART */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    /* 2. Configure GCLK v1: GEN0 = 48MHz (ID 0, GENEN), Channel 20 (TC0/TC1) */
    GCLK_GENCTRL = (1 << 16) | 0; /* GENEN | ID 0 */
    while (GCLK_STATUS & (1 << 7)); /* Wait for SYNCBUSY */

    GCLK_CLKCTRL = (1 << 14) | (0 << 8) | 20; /* CLKEN | GEN 0 | Channel 20 (TC0) */

    /* 3. Configure TC0: MFRQ (wavegen 1 in bits 6:5), CC0 = 50, Prescaler DIV1 */
    TC0_CTRLA = (1 << 0); /* SWRST */
    TC0_CTRLA = (1 << 5); /* MFRQ mode */
    TC0_CC0 = 50;
    TC0_INTENSET = (1 << 4) | (1 << 0); /* MC0 and OVF interrupts */
    TC0_CTRLA |= (1 << 1); /* ENABLE */

    /* Small spin loop to let timer tick */
    for (volatile int i = 0; i < 2000; i++) { __asm__ volatile("nop"); }

    TC0_READREQ = (1 << 14) | 0x10; /* Synchronize COUNT read */
    uint8_t flags = TC0_INTFLAG;

    if (flags & (1 << 4)) { /* MC0 flag asserted */
        /* Disable timer briefly to avoid immediate retrigger during W1C check */
        TC0_CTRLA &= ~(1 << 1);
        /* W1C to clear */
        TC0_INTFLAG = (1 << 4);
        if (!(TC0_INTFLAG & (1 << 4))) {
            puts_uart("\r\n[PASS] ATSAMD20 GCLK v1 & TC0 MFRQ Interrupt & W1C Verified OK!\r\n");
        } else {
            puts_uart("\r\n[FAIL] ATSAMD20 TC0 INTFLAG W1C did not clear!\r\n");
        }
    } else {
        puts_uart("\r\n[FAIL] ATSAMD20 TC0 MC0 flag not set!\r\n");
    }

    /* 4. Negative Control NC-31: Disable GCLK channel, ensure timer halts */
    GCLK_CLKCTRL = (0 << 14) | 20; /* CLKEN = 0 */
    TC0_CTRLA &= ~(1 << 1); /* Disable */
    TC0_COUNT = 0x1234;
    TC0_CTRLA |= (1 << 1); /* Attempt to run without GCLK */

    for (volatile int i = 0; i < 2000; i++) { __asm__ volatile("nop"); }
    TC0_READREQ = (1 << 14) | 0x10;
    if (TC0_COUNT == 0x1234) {
        puts_uart("[PASS] NC-31 (ATSAMD20 GCLK Gating Lockout): Timer halted when clock disabled!\r\n");
    } else {
        puts_uart("[FAIL] NC-31 Failed: Timer progressed without GCLK!\r\n");
    }

    while (1) { __asm__ volatile("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
