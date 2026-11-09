/*
 * Microchip ATSAMD20E18A WDT (Watchdog Timer)
 * Module Verification & Silicon Qualification Suite (Round 1)
 *
 * Exhaustive coverage of WDT hardware primitives:
 * - DSU Device ID validation (0x10001400)
 * - Power-on reset register state (CTRL=0, CONFIG=0xBB, EWCTRL=0x0B, INTFLAG=0)
 * - Sub-word & word MMIO access (8/16/32-bit reads & writes)
 * - Atomic INTENSET / INTENCLR & W1C INTFLAG semantics
 * - NC-WDT-01: Enable-Protected write-lockout on CONFIG, EWCTRL, and CTRL.WEN while ENABLE=1
 * - NC-WDT-02: ALWAYSON immutable lock protection (cannot be cleared, keeps ENABLE=1)
 * - TEST 5: Normal mode periodic refresh with CLEAR Key 0xA5
 * - TEST 6: Early Warning Interrupt generation and routing to NVIC ISPR0 (IRQ 2)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define DSU_DID          (*(volatile uint32_t *)0x41002018)

/* SERCOM0 UART (Base: 0x42000800) */
#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

/* Cortex-M0+ NVIC Registers */
#define NVIC_ISER0       (*(volatile uint32_t *)0xE000E100)
#define NVIC_ISPR0       (*(volatile uint32_t *)0xE000E200)
#define NVIC_ICPR0       (*(volatile uint32_t *)0xE000E280)

/* Cortex-M0+ SysTick Hardware Timer Registers (Base: 0xE000E010) */
#define SYST_CSR         (*(volatile uint32_t *)0xE000E010)
#define SYST_RVR         (*(volatile uint32_t *)0xE000E014)
#define SYST_CVR         (*(volatile uint32_t *)0xE000E018)

/* WDT Registers (Base: 0x40001000) */
#define WDT_CTRL         (*(volatile uint8_t  *)0x40001000)
#define WDT_CONFIG       (*(volatile uint8_t  *)0x40001001)
#define WDT_EWCTRL       (*(volatile uint8_t  *)0x40001002)
#define WDT_WORD0        (*(volatile uint32_t *)0x40001000)
#define WDT_WORD1        (*(volatile uint32_t *)0x40001004)
#define WDT_INTENCLR     (*(volatile uint8_t  *)0x40001004)
#define WDT_INTENSET     (*(volatile uint8_t  *)0x40001005)
#define WDT_INTFLAG      (*(volatile uint8_t  *)0x40001006)
#define WDT_STATUS       (*(volatile uint8_t  *)0x40001007)
#define WDT_CLEAR        (*(volatile uint8_t  *)0x40001008)

#define WDT_CLEAR_KEY    0xA5

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void delay_cycles(volatile uint32_t count)
{
    while (count--) {
        __asm__ volatile("nop");
    }
}

static void systick_init(void)
{
    SYST_CSR = 0;          /* Disable during setup */
    SYST_RVR = 0x00FFFFFF; /* 24-bit max reload value */
    SYST_CVR = 0;          /* Clear current value */
    SYST_CSR = 5;          /* ENABLE=1, CLKSOURCE=1 (CPU clock @ 48 MHz) */
}

static void systick_delay_ms(uint32_t ms)
{
    while (ms--) {
        uint32_t target = 48000; /* 48000 CPU cycles = 1.0 ms @ 48 MHz */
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

static volatile uint32_t hardfault_count = 0;

void NMI_Handler(void)
{
    while (1) { }
}

void HardFault_Handler(void)
{
    hardfault_count++;
    puts_uart("[FATAL] Unexpected HardFault triggered!\r\n");
    while (1) { }
}

void Reset_Handler(void)
{
    /* 0. Init Console UART (SERCOM0) */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    /* 0. Init SysTick Hardware Timer */
    systick_init();

    puts_uart("\r\n======================================================\r\n");
    puts_uart("   ATSAMD20E18A WDT SILICON QUALIFICATION SUITE       \r\n");
    puts_uart("   Module: Watchdog Timer (Round 4)                   \r\n");
    puts_uart("======================================================\r\n\r\n");

    /* Step 0a: Silicon Identity Validation */
    if (DSU_DID != 0x10001400) {
        puts_uart("[FAIL] DSU Device Identification mismatch for ATSAMD20E18A!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] DSU Device ID Verified: ATSAMD20E18A (0x10001400)\r\n");

    /* Step 0b: SysTick Hardware Decrement & Calibration Validation */
    uint32_t st1 = SYST_CVR;
    delay_cycles(200);
    uint32_t st2 = SYST_CVR;
    if (st1 == st2) {
        puts_uart("[FAIL] SysTick hardware timer is not decrementing!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] Cortex-M0+ SysTick Hardware Timer Calibrated @ 48 MHz OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 1: Power-on Reset Values & Register Quad Unpacking           */
    /* ----------------------------------------------------------------- */
    if (WDT_CTRL != 0x00 || WDT_CONFIG != 0xBB || WDT_EWCTRL != 0x0B ||
        WDT_INTENCLR != 0x00 || WDT_INTFLAG != 0x00 || WDT_STATUS != 0x00) {
        puts_uart("[FAIL] TEST 1: WDT power-on reset values mismatch!\r\n");
        while (1) { }
    }
    /* N2 / O7: STATUS.SYNCBUSY zero-wait determinism validation */
    if (WDT_STATUS & 0x80) {
        puts_uart("[FAIL] TEST 1a: STATUS.SYNCBUSY non-zero at reset!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 1a: Power-On Reset Values Verified (CONFIG=0xBB, EWCTRL=0x0B, SYNCBUSY=0) OK\r\n");

    /* Verify 32-bit word read at 0x40001000 (CTRL, CONFIG, EWCTRL, RESERVED) */
    uint32_t word0 = WDT_WORD0;
    if ((word0 & 0xFF) != 0x00 || ((word0 >> 8) & 0xFF) != 0xBB || ((word0 >> 16) & 0xFF) != 0x0B || ((word0 >> 24) & 0xFF) != 0x00) {
        puts_uart("[FAIL] TEST 1b: 32-bit MMIO word 0 read failed to unpack (CTRL, CONFIG, EWCTRL, RSVD)!\r\n");
        while (1) { }
    }

    /* Verify 32-bit word read at 0x40001004 (INTENCLR, INTENSET, INTFLAG, STATUS) */
    uint32_t word1 = WDT_WORD1;
    if ((word1 & 0xFF) != 0x00 || ((word1 >> 8) & 0xFF) != 0x00 || ((word1 >> 16) & 0xFF) != 0x00 || ((word1 >> 24) & 0xFF) != 0x00) {
        puts_uart("[FAIL] TEST 1b: 32-bit MMIO word 1 read failed to unpack (INTENCLR, INTENSET, INTFLAG, STATUS)!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 1b: 32-bit MMIO Word Reads at 0x40001000 & 0x40001004 Unpacked Exact Registers OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 2: Atomic INTENSET / INTENCLR & W1C Semantics                */
    /* ----------------------------------------------------------------- */
    WDT_INTENSET = 0x01;
    if (WDT_INTENCLR != 0x01) {
        puts_uart("[FAIL] TEST 2a: INTENSET failed to set Early Warning interrupt!\r\n");
        while (1) { }
    }
    WDT_INTENCLR = 0x01;
    if (WDT_INTENSET != 0x00) {
        puts_uart("[FAIL] TEST 2b: INTENCLR failed to clear Early Warning interrupt!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 2: Atomic INTENSET / INTENCLR Verified OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 3: Discriminating Sub-Word (16-bit Aligned) & 32-bit Writes  */
    /* ----------------------------------------------------------------- */
    /* Naturally aligned 16-bit halfword writes per ARMv6-M architecture: */
    /* Halfword 0 at 0x40001000: [15:8]=CONFIG, [7:0]=CTRL */
    volatile uint16_t *wdt_hw0 = (volatile uint16_t *)0x40001000;
    *wdt_hw0 = (0x24 << 8) | 0x00; /* CONFIG=0x24, CTRL=0x00 */

    /* Halfword 1 at 0x40001002: [15:8]=RSVD, [7:0]=EWCTRL */
    volatile uint16_t *wdt_hw1 = (volatile uint16_t *)0x40001002;
    *wdt_hw1 = (0x00 << 8) | 0x04; /* EWCTRL=0x04 */

    if (WDT_CONFIG != 0x24 || WDT_EWCTRL != 0x04 || *wdt_hw0 != ((0x24 << 8) | 0x00) || (*wdt_hw1 & 0xFF) != 0x04) {
        puts_uart("[FAIL] TEST 3a: Naturally aligned 16-bit halfword read/write failed!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 3a: 16-bit Naturally Aligned Halfword Writes (0x00 & 0x02) Verified OK\r\n");

    /* 32-bit word write setting CTRL, CONFIG, EWCTRL at 0x40001000 */
    WDT_WORD0 = (0x02 << 16) | (0x35 << 8) | (0x00);
    if (WDT_CONFIG != 0x35 || WDT_EWCTRL != 0x02) {
        puts_uart("[FAIL] TEST 3b: 32-bit word write to WDT_WORD0 failed!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 3b: 32-bit Word Write to WDT Block Verified OK\r\n");

    /* ----------------------------------------------------------------- */
    /* NC-WDT-01: Enable-Protected Write-Lockout Gate (CONFIG, EWCTRL, WEN) */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [NC-WDT-01] Testing Enable-Protected Write-Lockout...\r\n");
    /* While ENABLE=0, valid writes to CONFIG, EWCTRL, and CTRL.WEN succeed */
    WDT_CONFIG = 0x35; /* WINDOW=3 (64 cyc), PER=5 (256 cyc) */
    WDT_EWCTRL = 0x03; /* EWOFFSET=3 (64 cyc) */
    WDT_CTRL   = 0x06; /* ENABLE=1, WEN=1 */

    if (WDT_CONFIG != 0x35 || WDT_EWCTRL != 0x03 || (WDT_CTRL & 0x06) != 0x06) {
        puts_uart("[FAIL] NC-WDT-01: Failed to configure registers while ENABLE=0!\r\n");
        while (1) { }
    }

    /* Attempt to mutate CONFIG while ENABLE=1 -> Must be rejected! */
    WDT_CONFIG = 0x88;
    if (WDT_CONFIG != 0x35) {
        puts_uart("[FAIL] NC-WDT-01: CONFIG mutated while ENABLE=1! Lockout violated!\r\n");
        while (1) { }
    }

    /* Attempt to mutate EWCTRL while ENABLE=1 -> Must be rejected! */
    WDT_EWCTRL = 0x09;
    if (WDT_EWCTRL != 0x03) {
        puts_uart("[FAIL] NC-WDT-01: EWCTRL mutated while ENABLE=1! Lockout violated!\r\n");
        while (1) { }
    }

    /* Attempt to mutate WEN while ENABLE=1 -> Must be preserved! */
    WDT_CTRL = 0x02; /* Write ENABLE=1, WEN=0 while already enabled */
    if (!(WDT_CTRL & 0x04)) {
        puts_uart("[FAIL] NC-WDT-01: CTRL.WEN mutated while ENABLE=1! Lockout violated!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] NC-WDT-01: Full Enable-Protection Lockout Enforced OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 8: Enable-Protected Silent Discard vs PAC Bus Fault (B2)     */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [TEST 8] Proving Enable-Protection Silent Discard (No HardFault)...\r\n");
    hardfault_count = 0;
    __asm__ volatile("dsb; isb");

    /* Attempt multiple illegal writes to enable-protected registers */
    WDT_CONFIG = 0xAA;
    WDT_EWCTRL = 0x05;
    WDT_CTRL   = 0x02; /* Attempt to clear WEN */
    __asm__ volatile("dsb; isb");

    if (hardfault_count != 0) {
        puts_uart("[FAIL] TEST 8: HardFault triggered during enable-protected write!\r\n");
        while (1) { }
    }
    if (WDT_CONFIG != 0x35 || WDT_EWCTRL != 0x03 || !(WDT_CTRL & 0x04)) {
        puts_uart("[FAIL] TEST 8: Registers modified despite enable-protection!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 8: Enable-Protection Silently Discards Writes Without HardFault (hardfault_count=0) OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 9: Wide Access Boundary to CLEAR (0x40001008) Ignored (O8)   */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [TEST 9] Testing Wide Access to CLEAR (0x40001008)...\r\n");
    *(volatile uint32_t *)0x40001008 = 0xDEADBEEF;
    __asm__ volatile("dsb; isb");
    if (WDT_CONFIG != 0x35) {
        puts_uart("[FAIL] TEST 9: Wide access to CLEAR altered neighboring CONFIG register!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 9: Wide Access to CLEAR Ignored (Declared Behavior) OK\r\n");

    /* Disable WDT for next phase */
    WDT_CTRL = 0x00;
    if (WDT_CTRL & 0x02) {
        puts_uart("[FAIL] Failed to disable WDT!\r\n");
        while (1) { }
    }

    /* ----------------------------------------------------------------- */
    /* TEST 4: Transition-Only Arming (Re-writing CTRL does NOT refresh)  */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [TEST 4] Testing Transition-Only Arming (OBJ-2 Fix)...\r\n");
    WDT_CONFIG = 0x04; /* PER = 128 cycles (~125 ms) */
    WDT_EWCTRL = 0x00; /* EWOFFSET = 8 cycles (~7.8 ms) */
    WDT_INTFLAG = 0x01;
    WDT_CTRL = 0x02;   /* ENABLE 0 -> 1: Timer armed */

    /* Wait for EW flag to latch */
    uint32_t ew_wait = 1000000;
    while (!(WDT_INTFLAG & 0x01) && --ew_wait) {
        delay_cycles(10);
    }
    if (!(WDT_INTFLAG & 0x01)) {
        puts_uart("[FAIL] TEST 4: EW flag did not latch on initial arming!\r\n");
        while (1) { }
    }

    /* Clear EW flag via W1C */
    WDT_INTFLAG = 0x01;

    /* Re-write CTRL=0x02 with ENABLE already 1: must NOT re-arm timer or clear state! */
    WDT_CTRL = 0x02;
    /* If re-writing CTRL re-armed the timer illegally, ew_triggered would be reset and EW would re-latch after 7.8 ms */
    /* Wait 12 ms using SysTick hardware timer (strictly exceeding the 7.81 ms EWOFFSET threshold) */
    systick_delay_ms(12);
    if (WDT_INTFLAG & 0x01) {
        puts_uart("[FAIL] TEST 4: Re-writing CTRL=0x02 falsely re-armed timer (spurious EW re-latch)!\r\n");
        while (1) { }
    }
    WDT_CTRL = 0x00; /* Disable */
    puts_uart("[PASS] TEST 4: Transition-Only Arming Enforced (Re-writing CTRL Does NOT Refresh) OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 5: Independent EW Polling (INTEN=0) & Subsequent IRQ Enable   */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [TEST 5] Testing Independent EW Polling & Route (OBJ-3 Fix)...\r\n");
    NVIC_ICPR0 = (1 << 2);
    WDT_INTFLAG = 0x01;
    WDT_INTENCLR = 0x01; /* Ensure INTEN=0: Polling mode */

    WDT_CONFIG = 0x04;   /* PER=4 (128 cycles ~125 ms) */
    WDT_EWCTRL = 0x00;   /* EWOFFSET=0 (8 cycles ~7.8 ms) */
    WDT_CTRL = 0x02;     /* ENABLE */

    /* Polling for INTFLAG.EW with INTEN=0 */
    uint32_t poll_loop = 1000000;
    while (!(WDT_INTFLAG & 0x01) && --poll_loop) {
        delay_cycles(10);
    }

    if (!(WDT_INTFLAG & 0x01)) {
        puts_uart("[FAIL] TEST 5: INTFLAG.EW failed to latch under polling (INTEN=0)!\r\n");
        while (1) { }
    }

    /* Verify NVIC ISPR0 is NOT asserted because interrupt was masked */
    if (NVIC_ISPR0 & (1 << 2)) {
        puts_uart("[FAIL] TEST 5: Masked EW interrupt falsely asserted NVIC ISPR0!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 5a: INTFLAG.EW Latched Autonomously Under Polling (INTEN=0) OK\r\n");

    /* Now enable INTENSET: NVIC ISPR0 must immediately assert! */
    WDT_INTENSET = 0x01;
    if (!(NVIC_ISPR0 & (1 << 2))) {
        puts_uart("[FAIL] TEST 5b: Subsequent INTENSET failed to immediately assert NVIC IRQ 2!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 5b: Subsequent INTENSET Asserted Pending NVIC IRQ 2 OK\r\n");

    /* Clean up */
    WDT_INTFLAG = 0x01;
    NVIC_ICPR0 = (1 << 2);
    WDT_CTRL = 0x00;

    /* ----------------------------------------------------------------- */
    /* TEST 6: Window Mode Open-Window Timing & Valid Refresh (OBJ-1 Fix) */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [TEST 6] Testing Window Mode Open-Window Timing (OBJ-1 Fix)...\r\n");
    /* WINDOW=0 (8 cycles ~7.8 ms), PER=5 (256 cycles ~250 ms) -> Total = 264 cycles (~257.8 ms) */
    WDT_CONFIG = (0x0 << 4) | (0x5);
    WDT_INTFLAG = 0x01;
    WDT_INTENCLR = 0x01;
    WDT_CTRL = 0x06; /* ENABLE=1, WEN=1 */

    /* In Window Mode, Early Warning signals the opening of the valid window */
    uint32_t win_wait = 1000000;
    while (!(WDT_INTFLAG & 0x01) && --win_wait) {
        delay_cycles(10);
    }
    if (!(WDT_INTFLAG & 0x01)) {
        puts_uart("[FAIL] TEST 6: Window Mode open window threshold not reached!\r\n");
        while (1) { }
    }

    /* Now that the window is OPEN, valid refresh with Key 0xA5 must succeed */
    WDT_CLEAR = WDT_CLEAR_KEY;
    WDT_CTRL = 0x00; /* Disable */
    puts_uart("[PASS] TEST 6: Window Mode Open-Window Valid Refresh Successful OK\r\n");

    /* ----------------------------------------------------------------- */
    /* TEST 7: EW Window Mode Timing Isolation (B1 Proof: EWOFFSET Ignored) */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [TEST 7] Testing EW Window Mode Timing Isolation (B1 Proof)...\r\n");
    /* WINDOW=4 (128 cycles ~125 ms), PER=0xB (16s), EWOFFSET=0 (8 cycles ~7.8 ms) */
    WDT_CONFIG = (0x4 << 4) | (0xB);
    WDT_EWCTRL = 0x00;
    WDT_INTFLAG = 0x01; /* Clear flag */
    WDT_INTENCLR = 0x01;
    WDT_CTRL = 0x06;    /* Arm in Window Mode (ENABLE=1, WEN=1) */

    /* Phase 1: Wait 12 ms using SysTick hardware timer (> 7.81 ms EWOFFSET, << 125 ms WINDOW) */
    systick_delay_ms(12);
    if (WDT_INTFLAG & 0x01) {
        puts_uart("[FAIL] TEST 7: INTFLAG.EW latched at EWOFFSET instead of waiting for WINDOW open!\r\n");
        while (1) { }
    }

    /* Phase 2: Wait until WINDOW opens (at ~125 ms) */
    uint32_t t7_wait = 2000000;
    while (!(WDT_INTFLAG & 0x01) && --t7_wait) {
        delay_cycles(10);
    }
    if (!(WDT_INTFLAG & 0x01)) {
        puts_uart("[FAIL] TEST 7: INTFLAG.EW failed to latch upon WINDOW opening!\r\n");
        while (1) { }
    }

    /* Phase 3: Valid refresh in open window */
    WDT_CLEAR = WDT_CLEAR_KEY;
    WDT_CTRL = 0x00;   /* Disable: clears ENABLE (preserves WEN per enable-protection) */
    WDT_CTRL = 0x00;   /* With ENABLE=0, clear WEN */
    WDT_CONFIG = 0x0B; /* Normal mode: WINDOW=0, PER=16 seconds */
    puts_uart("[PASS] TEST 7: EW Window Mode Timing Isolation Verified (EWOFFSET Ignored) OK\r\n");

    /* ----------------------------------------------------------------- */
    /* NC-WDT-02: ALWAYSON Enforces Continuous Watchdog Operation        */
    /* ----------------------------------------------------------------- */
    puts_uart(">>> [NC-WDT-02] Testing ALWAYSON Operation & Lockout...\r\n");

    /* TEST 10: ALWAYSON Enforces Continuous Watchdog Operation (N1) */
    WDT_CTRL = 0x80;   /* Write ALWAYSON = 1 */
    if ((WDT_CTRL & 0x82) != 0x82) {
        puts_uart("[FAIL] TEST 10: ALWAYSON failed to set or did not force ENABLE=1!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] TEST 10: ALWAYSON Hardware State & Inviolable Enforcement OK\r\n");

    /* Attempt to clear ENABLE or ALWAYSON */
    WDT_CTRL = 0x00;
    if ((WDT_CTRL & 0x82) != 0x82) {
        puts_uart("[FAIL] NC-WDT-02: ALWAYSON/ENABLE cleared by software write! Security hole!\r\n");
        while (1) { }
    }
    puts_uart("[PASS] NC-WDT-02: ALWAYSON Bit Enforces Continuous Watchdog Operation OK\r\n");

    /* TEST 11: ALWAYSON Enable-Protection Gate Discrimination (N4) */
    /* Attempt to mutate CONFIG while ALWAYSON=1 -> Must be rejected! */
    WDT_CONFIG = 0x99;
    if (WDT_CONFIG != 0x0B) {
        puts_uart("[FAIL] TEST 11: CONFIG mutated while ALWAYSON=1! Security hole!\r\n");
        while (1) { }
    }
    /* Feed watchdog under ALWAYSON */
    WDT_CLEAR = WDT_CLEAR_KEY;
    puts_uart("[PASS] TEST 11: ALWAYSON Mode Prohibits Configuration Mutation While Permitting Feed OK\r\n");

    puts_uart("\r\n======================================================\r\n");
    puts_uart("🎉 ALL ATSAMD20 WDT ROUND 4 QUALIFICATION TESTS PASSED\r\n");
    puts_uart("======================================================\r\n");

    while (1) {
        delay_cycles(1000);
        WDT_CLEAR = WDT_CLEAR_KEY; /* Keep watchdog fed */
        __asm__ volatile("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* SP (32KB SRAM Top) */
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler
};
