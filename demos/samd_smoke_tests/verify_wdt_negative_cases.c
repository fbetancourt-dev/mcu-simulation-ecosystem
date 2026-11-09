/*
 * ATSAMD20 WDT Negative Controls & Reset Behavior Suite
 *
 * Exercises isolated reset causes under QEMU with -no-reboot:
 * - Case 1: Window violation reset (CLEAR before open window)
 * - Case 2: Invalid CLEAR key reset (0x55 != 0xA5)
 * - Case 3: Watchdog timeout reset (unfed timer expires)
 * - Case 4: Periodic refresh survival (timer continuously fed before timeout)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#ifndef CASE_ID
#define CASE_ID 1
#endif

/* SERCOM0 UART */
#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

/* SysTick */
#define SYST_CSR         (*(volatile uint32_t *)0xE000E010)
#define SYST_RVR         (*(volatile uint32_t *)0xE000E014)
#define SYST_CVR         (*(volatile uint32_t *)0xE000E018)

/* WDT Registers (Base: 0x40001000) */
#define WDT_CTRL         (*(volatile uint8_t  *)0x40001000)
#define WDT_CONFIG       (*(volatile uint8_t  *)0x40001001)
#define WDT_EWCTRL       (*(volatile uint8_t  *)0x40001002)
#define WDT_CLEAR        (*(volatile uint8_t  *)0x40001008)

#define WDT_CLEAR_KEY    0xA5

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void systick_init(void)
{
    SYST_CSR = 0;
    SYST_RVR = 0x00FFFFFF;
    SYST_CVR = 0;
    SYST_CSR = 5; /* ENABLE=1, CLKSOURCE=1 (CPU @ 48 MHz) */
}

static void systick_delay_ms(uint32_t ms)
{
    while (ms--) {
        uint32_t target = 48000;
        uint32_t elapsed = 0;
        uint32_t last = SYST_CVR;
        while (elapsed < target) {
            uint32_t cur = SYST_CVR;
            if (cur <= last) {
                elapsed += (last - cur);
            } else {
                elapsed += (last + (0x00FFFFFF - cur));
            }
            last = cur;
        }
    }
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */
    systick_init();

#if (CASE_ID == 1)
    puts_uart("[NC-CASE-1] Testing Window Violation: CLEAR before window opens...\r\n");
    /* WINDOW = 4 (128 cycles ~125 ms), PER = 5 (256 cycles ~250 ms) */
    WDT_CONFIG = (0x4 << 4) | (0x5);
    WDT_CTRL = 0x06; /* ENABLE=1, WEN=1 */

    /* Wait only 10 ms (well inside closed window 0..125 ms) */
    systick_delay_ms(10);

    /* Attempt illegal refresh during closed window -> MUST trigger immediate system reset! */
    puts_uart("[NC-CASE-1] Triggering CLEAR during closed window...\r\n");
    WDT_CLEAR = WDT_CLEAR_KEY;

    /* If we reach here, window violation failed to trigger reset! */
    puts_uart("[FAIL] NC-CASE-1: Window violation did not reset system!\r\n");
    while (1) { }

#elif (CASE_ID == 2)
    puts_uart("[NC-CASE-2] Testing Invalid CLEAR Key: writing 0x55 != 0xA5...\r\n");
    WDT_CONFIG = 0x05; /* PER = 256 cycles ~250 ms */
    WDT_CTRL = 0x02;   /* ENABLE=1 */

    /* Write illegal key -> MUST trigger immediate system reset! */
    puts_uart("[NC-CASE-2] Writing invalid key 0x55 to CLEAR...\r\n");
    WDT_CLEAR = 0x55;

    /* If we reach here, invalid key failed to trigger reset! */
    puts_uart("[FAIL] NC-CASE-2: Invalid key did not reset system!\r\n");
    while (1) { }

#elif (CASE_ID == 3)
    puts_uart("[NC-CASE-3] Testing Timeout Expiration: unfed timer expires...\r\n");
    WDT_CONFIG = 0x02; /* PER = 32 cycles ~31.25 ms */
    WDT_CTRL = 0x02;   /* ENABLE=1 */

    puts_uart("[NC-CASE-3] Timer armed with 31 ms timeout, sleeping without feeding...\r\n");
    /* Wait 50 ms without feeding -> MUST trigger timeout reset! */
    systick_delay_ms(50);

    /* If we reach here, timeout failed to reset system! */
    puts_uart("[FAIL] NC-CASE-3: Timeout expiration did not reset system!\r\n");
    while (1) { }

#elif (CASE_ID == 4)
    puts_uart("[NC-CASE-4] Testing Periodic Feed Survival: feeding every 15 ms on a 31 ms timeout...\r\n");
    WDT_CONFIG = 0x02; /* PER = 32 cycles ~31.25 ms */
    WDT_CTRL = 0x02;   /* ENABLE=1 */

    /* Feed 5 times every 15 ms (total 75 ms survival, well past single 31 ms timeout) */
    for (int i = 0; i < 5; i++) {
        systick_delay_ms(15);
        WDT_CLEAR = WDT_CLEAR_KEY;
    }

    WDT_CTRL = 0x00; /* Disable */
    puts_uart("[PASS] NC-CASE-4: Periodic Feed Survival Verified (75 ms elapsed without reset) OK\r\n");
    while (1) {
        __asm__ volatile("wfi");
    }

#endif
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler
};
