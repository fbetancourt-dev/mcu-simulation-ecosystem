/*
 * verify_sysctrl_negative_cases.c - SYSCTRL Negative Controls Bare-Metal Test
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define NVIC_ISER0       (*(volatile uint32_t *)0xE000E100)
#define NVIC_ICER0       (*(volatile uint32_t *)0xE000E180)
#define NVIC_ICPR0       (*(volatile uint32_t *)0xE000E280)

/* SYSCTRL Registers (Base: 0x40000800) */
#define SYSCTRL_BASE     0x40000800ULL
#define SYSCTRL_INTENCLR (*(volatile uint32_t *)(SYSCTRL_BASE + 0x00))
#define SYSCTRL_INTENSET (*(volatile uint32_t *)(SYSCTRL_BASE + 0x04))
#define SYSCTRL_INTFLAG  (*(volatile uint32_t *)(SYSCTRL_BASE + 0x08))
#define SYSCTRL_PCLKSR   (*(volatile uint32_t *)(SYSCTRL_BASE + 0x0C))
#define SYSCTRL_XOSC     (*(volatile uint16_t *)(SYSCTRL_BASE + 0x10))
#define SYSCTRL_XOSC32K  (*(volatile uint16_t *)(SYSCTRL_BASE + 0x14))
#define SYSCTRL_OSC32K   (*(volatile uint32_t *)(SYSCTRL_BASE + 0x18))
#define SYSCTRL_OSCULP32K (*(volatile uint8_t  *)(SYSCTRL_BASE + 0x1C))
#define SYSCTRL_OSC8M    (*(volatile uint32_t *)(SYSCTRL_BASE + 0x20))
#define SYSCTRL_DFLLCTRL (*(volatile uint16_t *)(SYSCTRL_BASE + 0x24))
#define SYSCTRL_DFLLVAL  (*(volatile uint32_t *)(SYSCTRL_BASE + 0x28))
#define SYSCTRL_DFLLMUL  (*(volatile uint32_t *)(SYSCTRL_BASE + 0x2C))
#define SYSCTRL_DFLLSYNC (*(volatile uint8_t  *)(SYSCTRL_BASE + 0x30))
#define SYSCTRL_BOD33    (*(volatile uint32_t *)(SYSCTRL_BASE + 0x34))
#define SYSCTRL_VREG     (*(volatile uint16_t *)(SYSCTRL_BASE + 0x3C))
#define SYSCTRL_VREF     (*(volatile uint32_t *)(SYSCTRL_BASE + 0x40))

#define SYSCTRL_IRQ_BIT  (1 << 1)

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
static volatile uint32_t isr_invoked = 0;

void HardFault_Handler(void)
{
    hardfault_triggered = 1;
    puts_uart("[FATAL] HardFault triggered!\r\n");
    while (1);
}

void SYSCTRL_Handler(void)
{
    isr_invoked++;
    uint32_t f = SYSCTRL_INTFLAG;
    SYSCTRL_INTFLAG = f;
    NVIC_ICPR0 = SYSCTRL_IRQ_BIT;
}

static inline void delay_cycles(volatile uint32_t cycles)
{
    while (cycles--) {
        __asm__ volatile("nop");
    }
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1);
    SERCOM0_CTRLB = (1 << 16);

    puts_uart("\r\n=== SYSCTRL NEGATIVE CONTROL CASE ===\r\n");

#if CASE_ID == 1
    /* NC-CASE-1: PCLKSR read-only immutability (DS60001504 §17.8.4) */
    puts_uart("[NC-CASE-1] Testing PCLKSR read-only immutability...\r\n");
    uint32_t orig_pclksr = SYSCTRL_PCLKSR;

    /* Attempt illegal overwrites */
    SYSCTRL_PCLKSR = 0x00000000;
    uint32_t after_zero = SYSCTRL_PCLKSR;

    SYSCTRL_PCLKSR = 0xFFFFFFFF;
    uint32_t after_ones = SYSCTRL_PCLKSR;

    if (after_zero == orig_pclksr && after_ones == orig_pclksr && hardfault_triggered == 0) {
        puts_uart("[PASS] NC-CASE-1: PCLKSR is strictly read-only, preserved initial value: 0x");
        put_hex(orig_pclksr);
        puts_uart("\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-1: PCLKSR mutated by guest write: after_zero=0x");
        put_hex(after_zero);
        puts_uart(" after_ones=0x");
        put_hex(after_ones);
        puts_uart("\r\n");
    }

#elif CASE_ID == 2
    /* NC-CASE-2: Out-of-bounds reserved bits clipping (DS60001504 §17) */
    puts_uart("[NC-CASE-2] Testing reserved bits clipping in SYSCTRL registers...\r\n");

    /* OSCULP32K: valid mask 0x9F. Write 0xFF */
    SYSCTRL_OSCULP32K = 0xFF;
    uint8_t osculp = SYSCTRL_OSCULP32K;

    /* DFLLCTRL: valid mask 0x03DE. Write 0xFFFF */
    SYSCTRL_DFLLCTRL = 0xFFFF;
    uint16_t dfllctrl = SYSCTRL_DFLLCTRL;

    /* BOD33: valid mask 0x003FF35E. Write 0xFFFFFFFF */
    SYSCTRL_BOD33 = 0xFFFFFFFF;
    uint32_t bod33 = SYSCTRL_BOD33;

    /* VREG: valid mask 0x2040. Write 0xFFFF */
    SYSCTRL_VREG = 0xFFFF;
    uint16_t vreg = SYSCTRL_VREG;

    /* VREF: valid mask 0x07FF0006. Write 0xFFFFFFFF */
    SYSCTRL_VREF = 0xFFFFFFFF;
    uint32_t vref = SYSCTRL_VREF;

    bool osculp_ok = (osculp == 0x9F);
    bool dfll_ok   = (dfllctrl == 0x03DE);
    bool bod33_ok  = (bod33 == 0x003FF35E);
    bool vreg_ok   = (vreg == 0x2040);
    bool vref_ok   = (vref == 0x07FF0006);

    if (osculp_ok && dfll_ok && bod33_ok && vreg_ok && vref_ok) {
        puts_uart("[PASS] NC-CASE-2: Reserved bits correctly clipped on out-of-bounds writes\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-2: Reserved bits not clipped cleanly\r\n");
    }

#elif CASE_ID == 3
    /* NC-CASE-3: Strict W1C semantics in INTFLAG */
    puts_uart("[NC-CASE-3] Testing strict W1C semantics on INTFLAG...\r\n");

    /* Generate an interrupt flag by enabling OSC32K */
    SYSCTRL_OSC32K |= (1 << 1);
    while (!(SYSCTRL_PCLKSR & (1 << 2)));

    /* Ensure OSC32KRDY (bit 2) is asserted in INTFLAG */
    uint32_t flags = SYSCTRL_INTFLAG;
    if (!(flags & (1 << 2))) {
        puts_uart("[FAIL] NC-CASE-3: OSC32KRDY flag failed to assert\r\n");
    } else {
        /* Write 0 to bit 2: must NOT clear */
        SYSCTRL_INTFLAG = 0x00000000;
        if (!(SYSCTRL_INTFLAG & (1 << 2))) {
            puts_uart("[FAIL] NC-CASE-3: Zero-write erroneously cleared W1C bit\r\n");
        } else {
            /* Write 1 to bit 2: must clear */
            SYSCTRL_INTFLAG = (1 << 2);
            if (SYSCTRL_INTFLAG & (1 << 2)) {
                puts_uart("[FAIL] NC-CASE-3: One-write failed to clear W1C bit\r\n");
            } else {
                puts_uart("[PASS] NC-CASE-3: Strict W1C semantics verified (0-write preserves, 1-write clears)\r\n");
            }
        }
    }

#elif CASE_ID == 4
    /* NC-CASE-4: Disabled interrupts do not fire NVIC */
    puts_uart("[NC-CASE-4] Testing unenabled interrupts do not trigger NVIC...\r\n");
    isr_invoked = 0;

    /* Ensure INTENSET is completely cleared */
    SYSCTRL_INTENCLR = 0xFFFFFFFF;

    /* Enable NVIC IRQ 1 */
    NVIC_ISER0 = SYSCTRL_IRQ_BIT;

    /* Fire DFLL which asserts DFLLRDY in INTFLAG */
    SYSCTRL_DFLLCTRL |= (1 << 1);
    while (!(SYSCTRL_PCLKSR & (1 << 4)));

    /* Wait small window */
    delay_cycles(100);

    /* Clean up NVIC */
    NVIC_ICER0 = SYSCTRL_IRQ_BIT;

    if (isr_invoked == 0) {
        puts_uart("[PASS] NC-CASE-4: Flag asserted while masked did NOT trigger NVIC\r\n");
    } else {
        puts_uart("[FAIL] NC-CASE-4: Unmasked or stray interrupt fired unexpectedly!\r\n");
    }

#else
    puts_uart("[FAIL] Unknown CASE_ID\r\n");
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
    HardFault_Handler,
    0, 0, 0, 0, 0, 0, 0,
    0,
    0, 0,
    0,
    0,
    0,
    SYSCTRL_Handler,
};
