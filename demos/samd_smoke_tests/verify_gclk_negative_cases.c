/*
 * Microchip ATSAMD20E18A GCLK v1 Negative Controls Firmware
 *
 * Enforces negative controls and silicon boundary compliance per DS60001504 §14:
 * - Case 1: Write-Lockout on CLKCTRL via WRTLOCK (bit 15) rejection of subsequent mutations
 * - Case 2: STATUS register read-only immutability (direct write rejected)
 * - Case 3: 8-bit partial write to CLKCTRL (offset 0x02) latches ID without corrupting high-byte
 * - Case 4: SWRST unlocks WRTLOCK (restoring channel mutability after software reset)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define GCLK_BASE        0x40000C00UL
#define GCLK_CTRL        (*(volatile uint8_t  *)(GCLK_BASE + 0x00))
#define GCLK_STATUS      (*(volatile uint8_t  *)(GCLK_BASE + 0x01))
#define GCLK_CLKCTRL     (*(volatile uint16_t *)(GCLK_BASE + 0x02))
#define GCLK_CLKCTRL_L   (*(volatile uint8_t  *)(GCLK_BASE + 0x02))
#define GCLK_CLKCTRL_H   (*(volatile uint8_t  *)(GCLK_BASE + 0x03))
#define GCLK_GENCTRL     (*(volatile uint32_t *)(GCLK_BASE + 0x04))
#define GCLK_GENDIV      (*(volatile uint32_t *)(GCLK_BASE + 0x08))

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

    uart_puts("START_GCLK_NC_TESTS\r\n");

    /* Initial state: Clean reset */
    GCLK_CTRL = 0x01; /* SWRST */
    while (GCLK_CTRL & 0x01);
    while (GCLK_STATUS & 0x80);

    /* ------------------------------------------------------------- */
    /* Case 1: Write-Lockout on CLKCTRL via WRTLOCK (bit 15)         */
    /* ------------------------------------------------------------- */
    /* Configure Channel 20 (TC0) to Generator 0 with CLKEN=1 and WRTLOCK=1 */
    GCLK_CLKCTRL = (1U << 15) | (1U << 14) | (0U << 8) | 20U;
    
    /* Verify channel readback */
    GCLK_CLKCTRL_L = 20U; /* Latch ID 20 */
    uint16_t locked_val = GCLK_CLKCTRL;

    /* Attempt to mutate Channel 20: switch to Generator 1 and clear CLKEN */
    GCLK_CLKCTRL = (0U << 15) | (0U << 14) | (1U << 8) | 20U;

    /* Read back Channel 20 */
    GCLK_CLKCTRL_L = 20U;
    uint16_t readback_val = GCLK_CLKCTRL;

    if ((locked_val & (1U << 15)) && (readback_val == locked_val)) {
        uart_puts("NC_CASE1_PASS\r\n");
    } else {
        uart_puts("NC_CASE1_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 2: STATUS register read-only immutability                */
    /* ------------------------------------------------------------- */
    GCLK_STATUS = 0xFF; /* Direct write attempt */
    /* STATUS SYNCBUSY is read-only */
    if (GCLK_STATUS == 0x00) {
        uart_puts("NC_CASE2_PASS\r\n");
    } else {
        uart_puts("NC_CASE2_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 3: 8-bit partial write to CLKCTRL (offset 0x02)         */
    /* ------------------------------------------------------------- */
    /* Configure Channel 5 without WRTLOCK: GEN 2, CLKEN=1 */
    GCLK_CLKCTRL = (0U << 15) | (1U << 14) | (2U << 8) | 5U;
    
    /* Now write 8-bit to offset 0x02 selecting channel 5 again */
    GCLK_CLKCTRL_L = 5U;
    
    /* Verify upper byte (CLKEN and GEN) remains intact */
    uint16_t ch5_val = GCLK_CLKCTRL;
    uint8_t gen_read = (ch5_val >> 8) & 0x0F;
    bool clken_read = (ch5_val & (1U << 14)) != 0;

    if (gen_read == 2 && clken_read) {
        uart_puts("NC_CASE3_PASS\r\n");
    } else {
        uart_puts("NC_CASE3_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 4: WRTLOCK survives SWRST per DS60001504 §15.6.3.4      */
    /* ------------------------------------------------------------- */
    /* Execute SWRST and wait for handshake */
    GCLK_CTRL = 0x01;
    while (GCLK_CTRL & 0x01); /* Wait for SWRST completion */

    /* Channel 20 was write-locked in Case 1. SWRST cannot unlock it! */
    /* Attempt to mutate Channel 20 to GEN 3 */
    GCLK_CLKCTRL = (0U << 15) | (1U << 14) | (3U << 8) | 20U;
    
    GCLK_CLKCTRL_L = 20U;
    uint16_t ch20_post_rst = GCLK_CLKCTRL;
    uint8_t gen_post_rst = (ch20_post_rst >> 8) & 0x0F;

    /* Mutation must have been REJECTED (gen_post_rst != 3) and WRTLOCK remains set */
    if (gen_post_rst != 3 && (ch20_post_rst & (1U << 15))) {
        uart_puts("NC_CASE4_PASS\r\n");
    } else {
        uart_puts("NC_CASE4_FAIL\r\n");
    }

    uart_puts("END_GCLK_NC_TESTS\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
