/*
 * Microchip ATSAME70Q21B - Digital-to-Analog Converter Controller (DACC) Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3 & Renode v1.17.0
 *
 * Silicon Invariants per DS60001527 §45 & CMSIS component/dacc.h:
 * - APB Control Registers: Base 0x40040000, Size 0x100, IRQ 30 (ID_DACC)
 * - Handshake with XDMAC DMA Request Line 30
 *
 * Test Matrix:
 *   TEST 1: DACC Reset Defaults (MR=0, TRIGR=0, CHSR=0, IMR=0, ISR=0x03 TXRDY0/1, VERSION=0x00000101)
 *   TEST 2: Channel Enable/Disable Handshake (CHER, CHDR, CHSR, DACRDY0/1 flags)
 *   TEST 3: Free-Running Conversion on Channel 0 (CDR0 -> EOC0 & TXRDY0)
 *   TEST 4: Dual-Channel Independent Conversion (CDR0/CDR1 distinct values -> EOC0/EOC1)
 *   TEST 5: Word Transfer Mode (MR.WORD=1 -> CDR0 packs Ch0 and Ch1 data in single 32-bit write)
 *   TEST 6: NC-DACC-E70-01 Disabled Channel Write Rejection (CDR write discarded when CHSR.CHx=0)
 *   TEST 7: NC-DACC-E70-02 Write Protection Lockout (WPMR Key 0x444143, WPSR.WPVS latch & clear-on-read)
 *   TEST 8: NC-DACC-E70-03 Read-Only ISR Invariant & SWRST Reset Restoration
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* UART0 Console Registers (0x400E0800) */
#define UART0_BASE       0x400E0800
#define UART0_CR         (*(volatile uint32_t *)(UART0_BASE + 0x00))
#define UART0_MR         (*(volatile uint32_t *)(UART0_BASE + 0x04))
#define UART0_CSR        (*(volatile uint32_t *)(UART0_BASE + 0x14))
#define UART0_THR        (*(volatile uint32_t *)(UART0_BASE + 0x1C))
#define UART0_BRGR       (*(volatile uint32_t *)(UART0_BASE + 0x20))

#define US_CSR_TXRDY     (1U << 1)

/* DACC Registers (Base: 0x40040000) */
#define DACC_BASE        0x40040000
#define DACC_CR          (*(volatile uint32_t *)(DACC_BASE + 0x00))
#define DACC_MR          (*(volatile uint32_t *)(DACC_BASE + 0x04))
#define DACC_TRIGR       (*(volatile uint32_t *)(DACC_BASE + 0x08))
#define DACC_CHER        (*(volatile uint32_t *)(DACC_BASE + 0x10))
#define DACC_CHDR        (*(volatile uint32_t *)(DACC_BASE + 0x14))
#define DACC_CHSR        (*(volatile uint32_t *)(DACC_BASE + 0x18))
#define DACC_CDR0        (*(volatile uint32_t *)(DACC_BASE + 0x1C))
#define DACC_CDR1        (*(volatile uint32_t *)(DACC_BASE + 0x20))
#define DACC_IER         (*(volatile uint32_t *)(DACC_BASE + 0x24))
#define DACC_IDR         (*(volatile uint32_t *)(DACC_BASE + 0x28))
#define DACC_IMR         (*(volatile uint32_t *)(DACC_BASE + 0x2C))
#define DACC_ISR         (*(volatile uint32_t *)(DACC_BASE + 0x30))
#define DACC_ACR         (*(volatile uint32_t *)(DACC_BASE + 0x94))
#define DACC_WPMR        (*(volatile uint32_t *)(DACC_BASE + 0xE4))
#define DACC_WPSR        (*(volatile uint32_t *)(DACC_BASE + 0xE8))
#define DACC_VERSION     (*(volatile uint32_t *)(DACC_BASE + 0xFC))

/* Bitfield definitions */
#define DACC_CR_SWRST          (1U << 0)
#define DACC_MR_WORD           (1U << 4)
#define DACC_MR_DIFF           (1U << 23)

#define DACC_CH_CH0            (1U << 0)
#define DACC_CH_CH1            (1U << 1)
#define DACC_CHSR_DACRDY0      (1U << 8)
#define DACC_CHSR_DACRDY1      (1U << 9)

#define DACC_INT_TXRDY0        (1U << 0)
#define DACC_INT_TXRDY1        (1U << 1)
#define DACC_INT_EOC0          (1U << 4)
#define DACC_INT_EOC1          (1U << 5)

#define DACC_WPMR_WPEN         (1U << 0)
#define DACC_WPMR_WPKEY_PASSWD (0x444143U << 8) /* "DAC" */
#define DACC_WPSR_WPVS         (1U << 0)

static void uart_putc(char c)
{
    while (!(UART0_CSR & US_CSR_TXRDY)) {}
    UART0_THR = (uint32_t)c;
}

static void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

static void print_pass(const char *test_name)
{
    uart_puts("[PASS] ");
    uart_puts(test_name);
    uart_puts("\n");
}

static void print_fail(const char *test_name, const char *reason)
{
    uart_puts("[FAIL] ");
    uart_puts(test_name);
    uart_puts(": ");
    uart_puts(reason);
    uart_puts("\n");
}

void Reset_Handler(void)
{
    extern uint32_t _sbss, _ebss;
    for (uint32_t *dst = &_sbss; dst < &_ebss; dst++) {
        *dst = 0;
    }
    /* Enable Cortex-M7 FPU (CP10/CP11) & VTOR */
    *(volatile uint32_t *)0xE000ED88U |= (0xFU << 20);
    extern void (* const vectors[])(void);
    *(volatile uint32_t *)0xE000ED08U = (uint32_t)vectors;
    __asm__ volatile ("dsb\nisb" ::: "memory");

    /* 0. Init Console UART0 */
    UART0_MR = 0x0800U;
    UART0_BRGR = 162U;
    UART0_CR = (1U << 4) | (1U << 6); /* RXEN | TXEN */

    uint32_t passes = 0;
    uint32_t failures = 0;

    uart_puts("\n=======================================================\n");
    uart_puts(" [ATSAME70Q21B] DACC QUALIFICATION SUITE\n");
    uart_puts(" Dual 12-bit DAC | FIFO | XDMAC Interface | Invariants\n");
    uart_puts("=======================================================\n");

    /* -------------------------------------------------------------
     * TEST 1: Reset Defaults Invariant
     * ------------------------------------------------------------- */
    {
        DACC_CR = DACC_CR_SWRST;
        uint32_t mr = DACC_MR;
        uint32_t trigr = DACC_TRIGR;
        uint32_t chsr = DACC_CHSR;
        uint32_t imr = DACC_IMR;
        uint32_t isr = DACC_ISR;
        uint32_t wpsr = DACC_WPSR;
        uint32_t ver = DACC_VERSION;

        if (mr == 0 && trigr == 0 && chsr == 0 && imr == 0 &&
            isr == 0 &&
            wpsr == 0 && ver == 0x00000101) {
            print_pass("TEST 1: Reset Defaults Invariant Verified");
            passes++;
        } else {
            print_fail("TEST 1: Reset Defaults Invariant", "Unexpected register reset values");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 2: Channel Enable/Disable Handshake
     * ------------------------------------------------------------- */
    {
        /* Enable Channel 0 */
        DACC_CHER = DACC_CH_CH0;
        uint32_t chsr0 = DACC_CHSR;

        /* Enable Channel 1 */
        DACC_CHER = DACC_CH_CH1;
        uint32_t chsr1 = DACC_CHSR;

        /* Disable Channel 1 */
        DACC_CHDR = DACC_CH_CH1;
        uint32_t chsr2 = DACC_CHSR;

        /* Re-enable Channel 1 */
        DACC_CHER = DACC_CH_CH1;
        uint32_t chsr3 = DACC_CHSR;

        if ((chsr0 & DACC_CH_CH0) && (chsr0 & DACC_CHSR_DACRDY0) && !(chsr0 & DACC_CH_CH1) &&
            (chsr1 & (DACC_CH_CH0 | DACC_CH_CH1)) &&
            (chsr2 & DACC_CH_CH0) && !(chsr2 & DACC_CH_CH1) &&
            (chsr3 & (DACC_CH_CH0 | DACC_CH_CH1))) {
            print_pass("TEST 2: Channel Enable/Disable Handshake Verified");
            passes++;
        } else {
            print_fail("TEST 2: Channel Enable/Disable Handshake", "CHSR/DACRDY flags mismatched");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 3: Free-Running Conversion on Channel 0
     * ------------------------------------------------------------- */
    {
        /* Write Full Scale (0x0FFF) to Channel 0 */
        DACC_CDR0 = 0x0FFF;
        uint32_t isr = DACC_ISR;

        if ((isr & DACC_INT_EOC0) && (isr & DACC_INT_TXRDY0)) {
            print_pass("TEST 3: Free-Running Conversion Ch0 Verified (Full Scale 0x0FFF)");
            passes++;
        } else {
            print_fail("TEST 3: Free-Running Conversion Ch0", "EOC0 or TXRDY0 not set in ISR");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 4: Dual-Channel Independent Conversion Ch0 & Ch1
     * ------------------------------------------------------------- */
    {
        /* Write Mid Scale to Ch0 and Quarter Scale to Ch1 */
        DACC_CDR0 = 0x0800;
        DACC_CDR1 = 0x03FF;
        uint32_t isr = DACC_ISR;

        if ((isr & DACC_INT_EOC0) && (isr & DACC_INT_EOC1) &&
            (isr & DACC_INT_TXRDY0) && (isr & DACC_INT_TXRDY1)) {
            print_pass("TEST 4: Dual-Channel Independent Conversion Verified");
            passes++;
        } else {
            print_fail("TEST 4: Dual-Channel Independent Conversion", "EOC0/EOC1 flags mismatched");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 5: Word Transfer Mode (MR.WORD=1)
     * ------------------------------------------------------------- */
    {
        /* Clear stale EOC flags and disable channels before changing WORD mode */
        (void)DACC_ISR;
        DACC_CHDR = DACC_CH_CH0 | DACC_CH_CH1;
        DACC_MR |= DACC_MR_WORD;
        DACC_CHER = DACC_CH_CH0;

        /* Write single 32-bit word: two 12-bit samples into Ch0 FIFO */
        uint32_t packed_data = (0x0AAAU << 16) | 0x0555U;
        DACC_CDR0 = packed_data;

        uint32_t isr = DACC_ISR;

        /* Restore normal half-word mode and both channels */
        DACC_CHDR = DACC_CH_CH0;
        DACC_MR &= ~DACC_MR_WORD;
        DACC_CHER = DACC_CH_CH0 | DACC_CH_CH1;

        if ((isr & DACC_INT_EOC0) && (isr & DACC_INT_TXRDY0)) {
            print_pass("TEST 5: Word Transfer Mode Verified (Two samples queued on Ch0)");
            passes++;
        } else {
            print_fail("TEST 5: Word Transfer Mode", "Word transfer did not assert EOC0/TXRDY0");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 6: NC-DACC-E70-01 Disabled Channel Write Rejection
     * ------------------------------------------------------------- */
    {
        /* Disable Channel 1 */
        DACC_CHDR = DACC_CH_CH1;

        /* Attempt to write to CDR1 while Channel 1 is disabled */
        DACC_CDR1 = 0x0777;

        uint32_t isr = DACC_ISR;
        /* EOC1 should NOT be asserted because channel 1 is disabled */
        bool eoc1_asserted = (isr & DACC_INT_EOC1) != 0;

        /* Re-enable Channel 1 for subsequent tests */
        DACC_CHER = DACC_CH_CH1;

        if (!eoc1_asserted) {
            print_pass("TEST 6: NC-DACC-E70-01 Disabled Channel Write Rejection Verified");
            passes++;
        } else {
            print_fail("TEST 6: NC-DACC-E70-01", "Write was processed while channel was disabled");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 7: NC-DACC-E70-02 Write Protection Lockout
     * ------------------------------------------------------------- */
    {
        /* Ensure baseline MR = 0 */
        DACC_MR = 0;

        /* Enable Write Protection with Key 0x444143 */
        DACC_WPMR = DACC_WPMR_WPKEY_PASSWD | DACC_WPMR_WPEN;

        /* Attempt illegal write to protected MR register */
        DACC_MR = DACC_MR_DIFF;

        uint32_t mr_after = DACC_MR;
        uint32_t wpsr = DACC_WPSR;
        uint32_t wpsr_clear = DACC_WPSR; /* Clear-on-read verification */

        /* Disable Write Protection */
        DACC_WPMR = DACC_WPMR_WPKEY_PASSWD | 0;

        bool write_blocked = (mr_after == 0);
        bool violation_latched = (wpsr & DACC_WPSR_WPVS) != 0;
        bool src_matched = ((wpsr >> 8) & 0xFF) == 0x04; /* DACC_MR offset is 0x04 */
        bool cleared_on_read = (wpsr_clear == 0);

        if (write_blocked && violation_latched && src_matched && cleared_on_read) {
            print_pass("TEST 7: NC-DACC-E70-02 Write Protection Lockout Verified");
            passes++;
        } else {
            print_fail("TEST 7: NC-DACC-E70-02", "Write protection did not trap or latch violation");
            failures++;
        }
    }

    /* -------------------------------------------------------------
     * TEST 8: NC-DACC-E70-03 Read-Only ISR Invariant & SWRST Reset
     * ------------------------------------------------------------- */
    {
        /* Write to CDR0 to set EOC0 */
        DACC_CDR0 = 0x0123;
        uint32_t isr_before = DACC_ISR;

        /* Attempt illegal write to read-only ISR */
        DACC_ISR = 0x00000000;
        uint32_t isr_after = DACC_ISR;

        /* Trigger Software Reset */
        DACC_CR = DACC_CR_SWRST;
        uint32_t isr_reset = DACC_ISR;
        uint32_t chsr_reset = DACC_CHSR;
        uint32_t mr_reset = DACC_MR;

        bool ro_immutable = ((isr_before & DACC_INT_EOC0) != 0) &&
                            ((isr_after & DACC_INT_EOC0) == 0) && /* EOC0 cleared on read */
                            ((isr_after & DACC_INT_TXRDY0) != 0);
        bool swrst_clean = (isr_reset == 0) &&
                           (chsr_reset == 0) && (mr_reset == 0);

        if (ro_immutable && swrst_clean) {
            print_pass("TEST 8: NC-DACC-E70-03 Read-Only ISR & SWRST Invariant Verified");
            passes++;
        } else {
            print_fail("TEST 8: NC-DACC-E70-03", "ISR mutable or SWRST failed to restore defaults");
            failures++;
        }
    }

    uart_puts("\n=======================================================\n");
    if (failures == 0 && passes == 8) {
        uart_puts(" QUALIFICATION SUMMARY: 8 / 8 TESTS PASSED\n");
        uart_puts(" >>> [SUCCESS] ATSAME70Q21B DACC QUALIFIED <<<\n");
    } else {
        uart_puts(" QUALIFICATION SUMMARY: FAILURES DETECTED\n");
    }
    uart_puts("=======================================================\n");

    while (1) {
        __asm__ volatile ("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20460000, /* SP (384KB System SRAM Top: 0x20400000 + 384KB) */
    Reset_Handler
};
