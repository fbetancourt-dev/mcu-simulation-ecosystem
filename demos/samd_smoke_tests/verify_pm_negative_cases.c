/*
 * verify_pm_negative_cases.c - PM Negative Controls Bare-Metal Test
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define PM_BASE          0x40000400ULL
#define PM_CTRL          (*(volatile uint8_t  *)(PM_BASE + 0x00))
#define PM_SLEEP         (*(volatile uint8_t  *)(PM_BASE + 0x01))
#define PM_CPUSEL        (*(volatile uint8_t  *)(PM_BASE + 0x08))
#define PM_APBASEL       (*(volatile uint8_t  *)(PM_BASE + 0x09))
#define PM_APBBSEL       (*(volatile uint8_t  *)(PM_BASE + 0x0A))
#define PM_APBCSEL       (*(volatile uint8_t  *)(PM_BASE + 0x0B))
#define PM_AHBMASK       (*(volatile uint32_t *)(PM_BASE + 0x14))
#define PM_APBAMASK      (*(volatile uint32_t *)(PM_BASE + 0x18))
#define PM_APBBMASK      (*(volatile uint32_t *)(PM_BASE + 0x1C))
#define PM_APBCMASK      (*(volatile uint32_t *)(PM_BASE + 0x20))
#define PM_INTENCLR      (*(volatile uint8_t  *)(PM_BASE + 0x34))
#define PM_INTENSET      (*(volatile uint8_t  *)(PM_BASE + 0x35))
#define PM_INTFLAG       (*(volatile uint8_t  *)(PM_BASE + 0x36))
#define PM_RCAUSE        (*(volatile uint8_t  *)(PM_BASE + 0x38))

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

    puts_uart("\r\n=== PM NEGATIVE CONTROL CASE ===\r\n");

#if CASE_ID == 1
    /* NC-CASE-1: Out-of-bounds prescaler reserved bits masking */
    puts_uart("[NC-CASE-1] Testing prescaler reserved bits clipping (DS60001504 §16.8.2-16.8.5)...\r\n");
    
    /* CPUSEL: valid [2:0], bits [7:3] reserved. Write 0xFB (0b11111011 -> DIV8, with reserved bits set) */
    PM_CPUSEL = 0xFB;
    uint8_t cpusel = PM_CPUSEL;
    
    /* APBASEL: valid [2:0]. Write 0xFA (0b11111010 -> DIV4, reserved bits set) */
    PM_APBASEL = 0xFA;
    uint8_t apbasel = PM_APBASEL;

    /* APBBSEL: valid [2:0]. Write 0xF9 (0b11111001 -> DIV2, reserved bits set) */
    PM_APBBSEL = 0xF9;
    uint8_t apbbsel = PM_APBBSEL;

    /* APBCSEL: valid [2:0]. Write 0xF8 (0b11111000 -> DIV1, reserved bits set) */
    PM_APBCSEL = 0xF8;
    uint8_t apbcsel = PM_APBCSEL;

    if (cpusel == 0x03 && apbasel == 0x02 && apbbsel == 0x01 && apbcsel == 0x00 && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-1: Out-of-bounds prescaler reserved bits clipped cleanly\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-1: Reserved bits preserved or unexpected values\r\n");
    }

#elif CASE_ID == 2
    /* NC-CASE-2: RCAUSE read-only immutability (DS60001504 §16.8.12) */
    puts_uart("[NC-CASE-2] Testing RCAUSE read-only immutability...\r\n");
    uint8_t initial_rcause = PM_RCAUSE;

    /* Attempt illegal overwrites */
    PM_RCAUSE = 0x00;
    uint8_t after_zero = PM_RCAUSE;

    PM_RCAUSE = 0xFF;
    uint8_t after_ff = PM_RCAUSE;

    PM_RCAUSE = 0x40; /* SYST */
    uint8_t after_syst = PM_RCAUSE;

    if (initial_rcause == 0x01 && after_zero == 0x01 && after_ff == 0x01 && after_syst == 0x01 && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-2: RCAUSE is strictly read-only and write attempts are ignored\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-2: RCAUSE mutated or unexpected reset value\r\n");
    }

#elif CASE_ID == 3
    /* NC-CASE-3: W1C semantics on INTFLAG.CKRDY */
    puts_uart("[NC-CASE-3] Testing W1C semantics on INTFLAG (DS60001504 §16.8.9)...\r\n");
    
    /* Cause CKRDY by changing CPUSEL and waiting for stabilization */
    PM_CPUSEL = 0x01;
    while (!(PM_INTFLAG & 0x01));
    uint8_t flag_set = PM_INTFLAG & 0x01;

    /* Write 0: Must NOT clear the flag */
    PM_INTFLAG = 0x00;
    uint8_t flag_after_w0 = PM_INTFLAG & 0x01;

    /* Write 1: Must clear the flag */
    PM_INTFLAG = 0x01;
    uint8_t flag_after_w1 = PM_INTFLAG & 0x01;

    if (flag_set == 1 && flag_after_w0 == 1 && flag_after_w1 == 0 && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-3: INTFLAG adheres strictly to W1C semantics (0 preserves, 1 clears)\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-3: W1C semantics violated\r\n");
    }

#elif CASE_ID == 4
    /* NC-CASE-4: Mask registers reserved bit clipping (DS60001504 §16.8) */
    puts_uart("[NC-CASE-4] Testing mask registers reserved bit clipping against 0xFFFFFFFF writes...\r\n");

    PM_AHBMASK  = 0xFFFFFFFF;
    PM_APBAMASK = 0xFFFFFFFF;
    PM_APBBMASK = 0xFFFFFFFF;
    PM_APBCMASK = 0xFFFFFFFF;

    uint32_t ahb = PM_AHBMASK;
    uint32_t apba = PM_APBAMASK;
    uint32_t apbb = PM_APBBMASK;
    uint32_t apbc = PM_APBCMASK;

    if (ahb == 0x7F && apba == 0x7F && apbb == 0x0F && apbc == 0x00073FFD && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-4: All reserved bits in mask registers clipped cleanly\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-4: Reserved bits leaked into mask registers\r\n");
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
