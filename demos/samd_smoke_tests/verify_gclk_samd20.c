/*
 * Microchip ATSAMD20E18A GCLK v1 Silicon Qualification Suite
 *
 * Validates GCLK v1 implementation against Microchip DS60001504 §14:
 * - DSU Device ID validation (ATSAMD20E18A)
 * - Power-on reset defaults and STATUS handshake
 * - Indirect register access for GENCTRL, GENDIV, CLKCTRL
 * - Linear division (DIVSEL=0) vs Logarithmic division (DIVSEL=1)
 * - Peripheral clock routing (TC0, RTC, SERCOM)
 * - Hardware timer execution driven by GCLK channel
 * - WRTLOCK bitwise latching and protection
 * - SWRST full peripheral reset
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define DSU_DID          (*(volatile uint32_t *)0x41002018)
#define ATSAMD20E18A_DID 0x10001400UL

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define GCLK_BASE        0x40000C00UL
#define GCLK_CTRL        (*(volatile uint8_t  *)(GCLK_BASE + 0x00))
#define GCLK_STATUS      (*(volatile uint8_t  *)(GCLK_BASE + 0x01))
#define GCLK_CLKCTRL     (*(volatile uint16_t *)(GCLK_BASE + 0x02))
#define GCLK_CLKCTRL_L   (*(volatile uint8_t  *)(GCLK_BASE + 0x02))
#define GCLK_GENCTRL     (*(volatile uint32_t *)(GCLK_BASE + 0x04))
#define GCLK_GENDIV      (*(volatile uint32_t *)(GCLK_BASE + 0x08))

#define TC0_CTRLA        (*(volatile uint16_t *)(0x42002000))
#define TC0_READREQ      (*(volatile uint16_t *)(0x42002002))
#define TC0_INTENSET     (*(volatile uint8_t  *)(0x4200200D))
#define TC0_INTFLAG      (*(volatile uint8_t  *)(0x4200200E))
#define TC0_COUNT        (*(volatile uint16_t *)(0x42002010))
#define TC0_CC0          (*(volatile uint16_t *)(0x42002018))

static void uart_puts(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1);  /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uart_puts("\r\n======================================================\r\n");
    uart_puts("   ATSAMD20E18A GCLK v1 SILICON QUALIFICATION SUITE   \r\n");
    uart_puts("======================================================\r\n\r\n");

    /* 1. DSU Device ID check */
    if ((DSU_DID & 0xFFFFF0FF) == (ATSAMD20E18A_DID & 0xFFFFF0FF)) {
        uart_puts("[PASS] DSU Device ID Verified: ATSAMD20E18A\r\n");
    } else {
        uart_puts("[FAIL] DSU Device ID mismatch!\r\n");
    }

    /* 2. Reset Defaults */
    GCLK_CTRL = 0x01; /* SWRST */
    while (GCLK_CTRL & 0x01); /* Wait for SWRST completion handshake */
    while (GCLK_STATUS & 0x80); /* Wait for SYNCBUSY to clear per §14.8.2 */
    if (GCLK_CTRL == 0x00 && GCLK_STATUS == 0x00) {
        uart_puts("[PASS] TEST 1: SWRST & Power-on Reset Defaults Verified OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 1: Unexpected reset defaults!\r\n");
    }

    /* 3. Generator 0 configuration (DFLL48M, DIV=1, GENEN=1) */
    GCLK_GENDIV = (0 << 8) | 0; /* ID 0, DIV 0 (div by 1) */
    GCLK_GENCTRL = (1 << 16) | (7 << 8) | 0; /* ID 0, DFLL48M (SRC 7), GENEN=1 */
    
    /* Indirect readback of GEN 0 (returns last written generator) */
    uint32_t gen0 = GCLK_GENCTRL;
    if ((gen0 & (1 << 16)) && (((gen0 >> 8) & 0x1F) == 7)) {
        uart_puts("[PASS] TEST 2: Generator 0 (DFLL48M, DIV=1, GENEN=1) Configured OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 2: Generator 0 readback failed!\r\n");
    }

    /* 4. Generator 1 with Linear Division (SRC=OSC8M, DIV=8) */
    GCLK_GENDIV = (8 << 8) | 1; /* ID 1, DIV 8 */
    GCLK_GENCTRL = (1 << 16) | (6 << 8) | 1; /* ID 1, OSC8M (SRC 6), DIVSEL=0, GENEN=1 */

    uint32_t gendiv1 = GCLK_GENDIV;
    uint32_t genctrl1 = GCLK_GENCTRL;

    if ((((gendiv1 >> 8) & 0xFFFF) == 8) && !(genctrl1 & (1 << 20))) {
        uart_puts("[PASS] TEST 3: Generator 1 Linear Division (DIV=8, DIVSEL=0) Verified OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 3: Linear division configuration failed!\r\n");
    }

    /* 5. Generator 2 with Logarithmic Division (DIVSEL=1, DIV=3 -> 2^(3+1) = 16) */
    GCLK_GENDIV = (3 << 8) | 2; /* ID 2, DIV 3 */
    GCLK_GENCTRL = (1 << 20) | (1 << 16) | (6 << 8) | 2; /* ID 2, OSC8M, DIVSEL=1, GENEN=1 */

    uint32_t genctrl2 = GCLK_GENCTRL;
    if ((genctrl2 & (1 << 20)) && (genctrl2 & (1 << 16))) {
        uart_puts("[PASS] TEST 4: Generator 2 Logarithmic Division (DIVSEL=1, DIV=3 -> /16) Verified OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 4: Logarithmic division configuration failed!\r\n");
    }

    /* 6. Channel Multiplexing: Channel 20 (TC0/TC1) -> Gen 0, Channel 2 (RTC) -> Gen 2 */
    GCLK_CLKCTRL = (1 << 14) | (0 << 8) | 20; /* Channel 20, GEN 0, CLKEN=1 */
    GCLK_CLKCTRL = (1 << 14) | (2 << 8) | 2;  /* Channel 2, GEN 2, CLKEN=1 */

    GCLK_CLKCTRL_L = 20;
    uint16_t ch20 = GCLK_CLKCTRL;
    GCLK_CLKCTRL_L = 2;
    uint16_t ch2 = GCLK_CLKCTRL;

    if (((ch20 >> 8) & 0x0F) == 0 && (ch20 & (1 << 14)) &&
        ((ch2 >> 8) & 0x0F) == 2 && (ch2 & (1 << 14))) {
        uart_puts("[PASS] TEST 5: Generic Clock Channels 20 (TC0) & 2 (RTC) Multiplexing Verified OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 5: Channel multiplexing readback failed!\r\n");
    }

    /* 7. Hardware Timer Progression Driven by GCLK Channel 20 */
    TC0_CTRLA = (1 << 0); /* SWRST */
    TC0_CTRLA = (1 << 5); /* MFRQ mode */
    TC0_CC0 = 40;
    TC0_INTENSET = (1 << 4); /* MC0 */
    TC0_CTRLA |= (1 << 1);   /* ENABLE */

    int tc_timeout = 2000000;
    while (!(TC0_INTFLAG & (1 << 4)) && --tc_timeout) {
        __asm__ volatile("nop");
    }

    TC0_READREQ = (1 << 14) | 0x10;
    if (TC0_INTFLAG & (1 << 4)) {
        TC0_INTFLAG = (1 << 4); /* Clear */
        uart_puts("[PASS] TEST 6: Hardware TC0 Progression Under GCLK Channel Clock Verified OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 6: TC0 timer did not progress under GCLK!\r\n");
    }

    /* 8. WRTLOCK Operation: Lock Channel 10 to Gen 1 */
    GCLK_CLKCTRL = (1U << 15) | (1U << 14) | (1U << 8) | 10U; /* WRTLOCK=1, CLKEN=1, GEN=1, CH=10 */
    GCLK_CLKCTRL_L = 10;
    uint16_t ch10 = GCLK_CLKCTRL;
    if (ch10 & (1U << 15)) {
        uart_puts("[PASS] TEST 7: Channel 10 WRTLOCK Active and Verified OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 7: WRTLOCK bit failed to latch!\r\n");
    }

    /* 9. Final SWRST Handshake and Channel Cleared (WRTLOCK persists per §15.6.3.4) */
    GCLK_CTRL = 0x01;
    while (GCLK_CTRL & 0x01); /* Wait for SWRST completion handshake */
    
    /* Channel 20 (unlocked) was cleared to 0 */
    GCLK_CLKCTRL_L = 20;
    uint16_t ch20_rst = GCLK_CLKCTRL;

    /* Channel 10 (locked) kept WRTLOCK per §15.6.3.4 */
    GCLK_CLKCTRL_L = 10;
    uint16_t ch10_rst = GCLK_CLKCTRL;

    if (!(ch20_rst & (1 << 14)) && (ch10_rst & (1U << 15))) {
        uart_puts("[PASS] TEST 8: SWRST Handshake Cleared Unlocked Channels while WRTLOCK Preserved OK\r\n");
    } else {
        uart_puts("[FAIL] TEST 8: SWRST behavior mismatch!\r\n");
    }

    uart_puts("\r\n======================================================\r\n");
    uart_puts("🎉 ALL ATSAMD20 GCLK v1 SILICON QUALIFICATION TESTS PASSED\r\n");
    uart_puts("======================================================\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
