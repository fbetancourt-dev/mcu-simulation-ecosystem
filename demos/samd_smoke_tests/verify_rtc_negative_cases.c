/*
 * verify_rtc_negative_cases.c - RTC Negative Controls Bare-Metal Test
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define DSU_DID          (*(volatile uint32_t *)0x41002018)
#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define RTC_BASE         0x40001400ULL
#define RTC_CTRL         (*(volatile uint16_t *)(RTC_BASE + 0x00))
#define RTC_MODE0_COUNT  (*(volatile uint32_t *)(RTC_BASE + 0x10))
#define RTC_INTFLAG      (*(volatile uint8_t  *)(RTC_BASE + 0x08))
#define RTC_STATUS       (*(volatile uint8_t  *)(RTC_BASE + 0x0A))

#ifndef CASE_ID
#define CASE_ID 1
#endif

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void put_hex(uint32_t val)
{
    const char hex[] = "0123456789ABCDEF";
    for (int i = 7; i >= 0; i--) {
        char ch = hex[(val >> (i * 4)) & 0xF];
        SERCOM0_DATA = (uint32_t)ch;
    }
}

static volatile uint32_t hardfault_triggered = 0;

void HardFault_Handler(void)
{
    hardfault_triggered = 1;
    puts_uart("[FATAL] HardFault triggered!\r\n");
    while (1);
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1);
    SERCOM0_CTRLB = (1 << 16);

    puts_uart("\r\n=== RTC NEGATIVE CONTROL CASE ===\r\n");

#if CASE_ID == 1
    /* NC-CASE-1: Enable-Protection on CTRL.MODE and PRESCALER */
    puts_uart("[NC-CASE-1] Testing Enable-Protection write lockout on CTRL...\r\n");
    RTC_CTRL = (0 << 2) | (0 << 8) | (1 << 1); /* MODE0, DIV1, ENABLE=1 */
    uint16_t initial = RTC_CTRL;

    /* Attempt illegal mutation of MODE (to 2) and PRESCALER (to 5) */
    RTC_CTRL = (2 << 2) | (5 << 8) | (1 << 1);
    uint16_t after = RTC_CTRL;

    if (after == initial && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-1: Mutation discarded cleanly without HardFault\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-1: Mutation accepted or HardFault triggered\r\n");
    }

#elif CASE_ID == 2
    /* NC-CASE-2: Write-Synchronized COUNT while ENABLE=1 per DS60001504 §18.8.4 */
    puts_uart("[NC-CASE-2] Verifying Write-Synchronized COUNT while ENABLE=1...\r\n");
    RTC_CTRL = (0 << 2) | (1 << 1); /* ENABLE=1 */
    while (RTC_STATUS & 0x80); /* Wait for ENABLE synchronization */

    RTC_INTFLAG = 0x40; /* Clear SYNCRDY */
    RTC_MODE0_COUNT = 0x12345678; /* Must be accepted and synchronized */
    while (RTC_STATUS & 0x80); /* Wait for COUNT write-synchronization to complete */

    uint32_t c = RTC_MODE0_COUNT;
    uint8_t iflag = RTC_INTFLAG;
    puts_uart("DEBUG: c=0x");
    put_hex(c);
    puts_uart(" iflag=0x");
    put_hex(iflag);
    puts_uart("\r\n");
    if (c >= 0x12345678 && (iflag & 0x40) != 0 && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-2: Write-Synchronized COUNT accepted and SYNCRDY asserted\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-2: COUNT write discarded or SYNCRDY missing\r\n");
    }
#elif CASE_ID == 3
    /* NC-CASE-3: SYNCBUSY immediate determinism */
    puts_uart("[NC-CASE-3] Verifying STATUS.SYNCBUSY deterministic clearing...\r\n");
    RTC_CTRL = (0 << 2) | (1 << 1);
    while (RTC_STATUS & 0x80);
    RTC_INTFLAG = 0x40; /* Clear SYNCRDY */
    RTC_MODE0_COUNT = 0x55AA55AA; /* Normal write synchronization */
    uint8_t s_imm = RTC_STATUS;
    while (RTC_STATUS & 0x80); /* Wait for sync completion */
    uint8_t s_cleared = RTC_STATUS;
    uint8_t iflag = RTC_INTFLAG;

    if ((s_imm & 0x80) != 0 && (s_cleared & 0x80) == 0 && (iflag & 0x40) != 0) {
        puts_uart("[PASS] NC-CASE-3: SYNCBUSY is 0 and SYNCRDY asserted deterministically\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-3: SYNCBUSY locked or SYNCRDY missing\r\n");
    }
#endif

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
    0,
    HardFault_Handler
};
