/*
 * Microchip ATSAMD51P19A - GCLK v2 & TC0 Verification + Negative Control NC-31
 * Tests:
 * 1. GCLK v2 flat array configuration (GENCTRL[0], PCHCTRL[9] for TC0)
 * 2. TC0 16-bit match compare operation & INTFLAG W1C
 * 3. NC-31: Clock-gating lockout (COUNT frozen when GCLK channel disabled)
 */
#include <stdint.h>

#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

#define GCLK_SYNCBUSY (*(volatile uint32_t *)(0x40001C04))
#define GCLK_GENCTRL0 (*(volatile uint32_t *)(0x40001C20))
#define GCLK_PCHCTRL9 (*(volatile uint32_t *)(0x40001C80 + (9 * 4))) /* TC0/TC1 channel 9 */

#define TC0_CTRLA     (*(volatile uint32_t *)(0x40003800))
#define TC0_CTRLBSET  (*(volatile uint8_t  *)(0x40003805))
#define TC0_INTENSET  (*(volatile uint8_t  *)(0x40003809))
#define TC0_INTFLAG   (*(volatile uint8_t  *)(0x4000380A))
#define TC0_SYNCBUSY  (*(volatile uint32_t *)(0x40003810))
#define TC0_COUNT     (*(volatile uint16_t *)(0x40003814))
#define TC0_CC0       (*(volatile uint16_t *)(0x4000381C))

void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    /* 1. Init UART */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    /* 2. Configure GCLK v2: GEN0 = 120MHz (GENEN bit 8), PCHCTRL9 (TC0/TC1) */
    GCLK_GENCTRL0 = (1 << 8) | (1 << 16); /* GENEN | DIV 1 */
    GCLK_PCHCTRL9 = (1 << 6) | 0; /* CHEN (bit 6) | GEN 0 */

    /* 3. Configure TC0: CC0 = 50, Prescaler DIV1024 (bits 10:8 = 7) */
    TC0_CTRLA = (1 << 0); /* SWRST */
    TC0_CC0 = 50;
    TC0_INTENSET = (1 << 4) | (1 << 0); /* MC0 and OVF */
    TC0_CTRLA |= (1 << 1); /* ENABLE */

    for (volatile int i = 0; i < 2000; i++) { __asm__ volatile("nop"); }

    /* Trigger READSYNC CMD (bits 6:5 = 0x2) */
    TC0_CTRLBSET = (2 << 5);
    uint8_t flags = TC0_INTFLAG;

    if (flags & (1 << 4)) { /* MC0 flag asserted */
        /* Disable timer briefly to avoid immediate retrigger during W1C check */
        TC0_CTRLA &= ~(1 << 1);
        TC0_INTFLAG = (1 << 4);
        if (!(TC0_INTFLAG & (1 << 4))) {
            puts_uart("\r\n[PASS] ATSAMD51 GCLK v2 & TC0 Match Compare & W1C Verified OK!\r\n");
        } else {
            puts_uart("\r\n[FAIL] ATSAMD51 TC0 INTFLAG W1C did not clear!\r\n");
        }
    } else {
        puts_uart("\r\n[FAIL] ATSAMD51 TC0 MC0 flag not set!\r\n");
    }

    /* 4. Negative Control NC-31: Disable GCLK channel 9, ensure timer halts */
    GCLK_PCHCTRL9 = 0; /* CHEN = 0 */
    TC0_CTRLA &= ~(1 << 1); /* Disable */
    TC0_COUNT = 0x5678;
    TC0_CTRLA |= (1 << 1); /* Attempt to run without GCLK */

    for (volatile int i = 0; i < 2000; i++) { __asm__ volatile("nop"); }
    TC0_CTRLBSET = (2 << 5);
    if (TC0_COUNT == 0x5678) {
        puts_uart("[PASS] NC-31 (ATSAMD51 GCLK Gating Lockout): Timer halted when clock disabled!\r\n");
    } else {
        puts_uart("[FAIL] NC-31 Failed: Timer progressed without GCLK!\r\n");
    }

    while (1) { __asm__ volatile("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000,
    Reset_Handler,
};
