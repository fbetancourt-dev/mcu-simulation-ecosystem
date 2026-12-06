/*
 * Microchip ATSAME70Q21B - Quad SPI (QSPI) & XIP Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3 & Renode v1.17.0
 *
 * Silicon Invariants per DS60001527 §42, DS80000767D & CMSIS component/qspi.h:
 * - APB Control Registers: Base 0x4007C000, Size 0x100, IRQ 43 (ID_QSPI)
 * - AHB Serial Memory Space: Base 0x80000000, Size 16 MB (External Flash XIP)
 *
 * Test Matrix:
 *   TEST 1: QSPI Reset Defaults (SR=0, MR=0, IMR=0, WPSR=0, VERSION=0x00000110)
 *   TEST 2: QSPI Enable Handshake (CR.QSPIEN=1 -> SR.QSPIENS=1, TDRE=1, TXEMPTY=1)
 *   TEST 3: SPI Mode Loopback Transfer (MR.LLB=1, TDR -> RDR, RDRF & TDRE flags)
 *   TEST 4: NC-QSPI-E70-03 Non-W1C Read-Clear Invariant (RDRF cleared solely on RDR read)
 *   TEST 5: Instruction Execution & Clear-On-Read Events (IFR/ICR -> INSTRE in SR)
 *   TEST 6: Serial Memory Mode Switch & AHB Direct XIP (32-bit & 8-bit Read/Write at 0x80000200)
 *   TEST 7: NC-QSPI-E70-02 Unenabled AHB Access Rejection (Access blocked when QSPIENS=0)
 *   TEST 8: NC-QSPI-E70-01 Write Protection Lockout (WPMR Key 0x515350, WPSR.WPVS latch)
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

/* QSPI APB Control Registers (Base: 0x4007C000) */
#define QSPI_BASE        0x4007C000
#define QSPI_CR          (*(volatile uint32_t *)(QSPI_BASE + 0x00))
#define QSPI_MR          (*(volatile uint32_t *)(QSPI_BASE + 0x04))
#define QSPI_RDR         (*(volatile uint32_t *)(QSPI_BASE + 0x08))
#define QSPI_TDR         (*(volatile uint32_t *)(QSPI_BASE + 0x0C))
#define QSPI_SR          (*(volatile uint32_t *)(QSPI_BASE + 0x10))
#define QSPI_IER         (*(volatile uint32_t *)(QSPI_BASE + 0x14))
#define QSPI_IDR         (*(volatile uint32_t *)(QSPI_BASE + 0x18))
#define QSPI_IMR         (*(volatile uint32_t *)(QSPI_BASE + 0x1C))
#define QSPI_SCR         (*(volatile uint32_t *)(QSPI_BASE + 0x20))
#define QSPI_IAR         (*(volatile uint32_t *)(QSPI_BASE + 0x30))
#define QSPI_ICR         (*(volatile uint32_t *)(QSPI_BASE + 0x34))
#define QSPI_IFR         (*(volatile uint32_t *)(QSPI_BASE + 0x38))
#define QSPI_SMR         (*(volatile uint32_t *)(QSPI_BASE + 0x40))
#define QSPI_SKR         (*(volatile uint32_t *)(QSPI_BASE + 0x44))
#define QSPI_WPMR        (*(volatile uint32_t *)(QSPI_BASE + 0xE4))
#define QSPI_WPSR        (*(volatile uint32_t *)(QSPI_BASE + 0xE8))
#define QSPI_VERSION     (*(volatile uint32_t *)(QSPI_BASE + 0xFC))

/* QSPI AHB Direct XIP Window Base (0x80000000) */
#define QSPI_AHB_BASE    (0x80000000)

/* Bit Definitions */
#define QSPI_CR_QSPIEN       (1U << 0)
#define QSPI_CR_QSPIDIS      (1U << 1)
#define QSPI_CR_SWRST        (1U << 7)
#define QSPI_CR_LASTXFER     (1U << 24)

#define QSPI_MR_SMM          (1U << 0)
#define QSPI_MR_LLB          (1U << 1)

#define QSPI_SR_RDRF         (1U << 0)
#define QSPI_SR_TDRE         (1U << 1)
#define QSPI_SR_TXEMPTY      (1U << 2)
#define QSPI_SR_OVRES        (1U << 3)
#define QSPI_SR_CSR          (1U << 8)
#define QSPI_SR_CSS          (1U << 9)
#define QSPI_SR_INSTRE       (1U << 10)
#define QSPI_SR_QSPIENS      (1U << 24)

#define QSPI_WPMR_WPEN       (1U << 0)
#define QSPI_WPMR_KEY_QSP    (0x515350U << 8)
#define QSPI_WPSR_WPVS       (1U << 0)

static void uart_putc(char c) {
    while (!(UART0_CSR & US_CSR_TXRDY));
    UART0_THR = (uint8_t)c;
}

static void uart_puts(const char *s) {
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

static void print_dec(uint32_t val) {
    char buf[12];
    int i = 0;
    if (val == 0) {
        uart_puts("0");
        return;
    }
    while (val > 0) {
        buf[i++] = '0' + (val % 10);
        val /= 10;
    }
    for (int j = i - 1; j >= 0; j--) {
        char c[2] = { buf[j], '\0' };
        uart_puts(c);
    }
}

void Reset_Handler(void) {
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

    uart_puts("\n=======================================================\n");
    uart_puts(" [ATSAME70Q21B] QSPI & XIP HARDWARE QUALIFICATION SUITE\n");
    uart_puts(" Quad SPI Controller | Serial Memory Mode | AHB Window\n");
    uart_puts("=======================================================\n");

    int pass_count = 0;
    int total_tests = 8;

    /* ------------------------------------------------------------- */
    /* TEST 1: QSPI Reset & Default Register Values                  */
    /* ------------------------------------------------------------- */
    if (QSPI_MR == 0 && QSPI_IMR == 0 && QSPI_WPSR == 0 &&
        QSPI_VERSION == 0x00000110 && (QSPI_SR & QSPI_SR_QSPIENS) == 0) {
        uart_puts("[PASS] TEST 1: QSPI Reset Defaults Invariant Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 1: QSPI Reset Defaults Mismatch!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 2: QSPI Enable Handshake (CR.QSPIEN=1 -> QSPIENS=1)      */
    /* ------------------------------------------------------------- */
    QSPI_CR = QSPI_CR_QSPIEN;
    if ((QSPI_SR & QSPI_SR_QSPIENS) != 0 &&
        (QSPI_SR & QSPI_SR_TDRE) != 0 &&
        (QSPI_SR & QSPI_SR_TXEMPTY) != 0) {
        uart_puts("[PASS] TEST 2: QSPI Enable Handshake Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 2: QSPI Enable Handshake Failed!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 3: SPI Mode Loopback Transfer (MR.LLB=1)                 */
    /* ------------------------------------------------------------- */
    QSPI_MR = QSPI_MR_LLB;
    QSPI_TDR = 0x5A5A;

    if ((QSPI_SR & QSPI_SR_RDRF) != 0 &&
        (QSPI_SR & QSPI_SR_TDRE) != 0 &&
        (QSPI_RDR & 0xFFFF) == 0x5A5A) {
        uart_puts("[PASS] TEST 3: SPI Mode Loopback Transfer Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 3: SPI Mode Loopback Transfer Failed!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 4: NC-QSPI-E70-03 Non-W1C Read-Clear Invariant on RDRF   */
    /* ------------------------------------------------------------- */
    /* Transmit another word to set RDRF */
    QSPI_TDR = 0xA5A5;
    /* Attempt illegal direct writes to SR to clear RDRF */
    QSPI_SR = 0xFFFFFFFF;
    bool rdrf_still_set = (QSPI_SR & QSPI_SR_RDRF) != 0;

    /* Reading RDR must atomically clear RDRF */
    uint32_t read_data = QSPI_RDR;
    bool rdrf_cleared_on_read = (QSPI_SR & QSPI_SR_RDRF) == 0;

    if (rdrf_still_set && rdrf_cleared_on_read && (read_data & 0xFFFF) == 0xA5A5) {
        uart_puts("[PASS] TEST 4: NC-QSPI-E70-03 Non-W1C Read-Clear Invariant Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 4: NC-QSPI-E70-03 Read-Clear Invariant Violated!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 5: Instruction Execution & Clear-On-Read Events          */
    /* ------------------------------------------------------------- */
    /* Clear any old SR events by reading SR */
    (void)QSPI_SR;

    /* Issue instruction (e.g., WREN 0x06 with INSTEN=1, DATAEN=0) */
    QSPI_ICR = 0x06;
    QSPI_IFR = (1U << 4); /* INSTEN = 1, DATAEN = 0 */

    if ((QSPI_SR & QSPI_SR_INSTRE) != 0) {
        /* Reading SR must clear latched INSTRE event (Clear-on-read side effect) */
        uint32_t sr_after = QSPI_SR;
        if ((sr_after & QSPI_SR_INSTRE) == 0) {
            uart_puts("[PASS] TEST 5: Instruction Execution & Clear-On-Read Handshake Verified\n");
            pass_count++;
        } else {
            uart_puts("[FAIL] TEST 5: INSTRE Event Not Cleared on SR Read!\n");
        }
    } else {
        uart_puts("[FAIL] TEST 5: INSTRE Event Flag Not Asserted!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 6: Serial Memory Mode Switch & AHB Direct XIP Window     */
    /* ------------------------------------------------------------- */
    QSPI_MR = QSPI_MR_SMM; /* Serial Memory Mode */

    volatile uint32_t *xip_word = (volatile uint32_t *)(QSPI_AHB_BASE + 0x0200);
    volatile uint8_t  *xip_byte = (volatile uint8_t  *)(QSPI_AHB_BASE + 0x0200);

    xip_word[0] = 0xDEADBEEF;
    xip_word[1] = 0xCAFEBABE;

    bool xip_pass = (xip_word[0] == 0xDEADBEEF && xip_word[1] == 0xCAFEBABE);
    xip_pass = xip_pass && (xip_byte[0] == 0xEF && xip_byte[1] == 0xBE &&
                           xip_byte[2] == 0xAD && xip_byte[3] == 0xDE);

    if (xip_pass) {
        uart_puts("[PASS] TEST 6: AHB Direct XIP Read/Write Window Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 6: AHB Direct XIP Window Data Mismatch!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 7: NC-QSPI-E70-02 Unenabled AHB Access Rejection         */
    /* ------------------------------------------------------------- */
    /* Disable QSPI */
    QSPI_CR = QSPI_CR_QSPIDIS;

    /* When disabled (QSPIENS=0), AHB reads return 0 and writes are dropped */
    uint32_t unenabled_read = xip_word[0];
    xip_word[0] = 0x55AA55AA; /* Discarded */

    /* Re-enable to check */
    QSPI_CR = QSPI_CR_QSPIEN;
    uint32_t read_after = xip_word[0];

    if (unenabled_read == 0 && read_after == 0xDEADBEEF) {
        uart_puts("[PASS] TEST 7: NC-QSPI-E70-02 Unenabled AHB Access Rejection Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 7: NC-QSPI-E70-02 Unenabled Access Allowed!\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 8: NC-QSPI-E70-01 Write Protection Mode Lockout          */
    /* ------------------------------------------------------------- */
    /* Enable Write Protection with silicon key 0x515350 ("QSP") */
    QSPI_WPMR = QSPI_WPMR_KEY_QSP | QSPI_WPMR_WPEN;

    /* Attempt to mutate protected register QSPI_MR */
    QSPI_MR = 0x12345678;

    /* Verify modification was blocked and WPVS was latched in WPSR */
    bool wp_blocked = (QSPI_MR == QSPI_MR_SMM);
    bool wp_latched = (QSPI_WPSR & QSPI_WPSR_WPVS) != 0;
    /* Reading WPSR clears WPVS */
    bool wp_cleared = (QSPI_WPSR & QSPI_WPSR_WPVS) == 0;

    if (wp_blocked && wp_latched && wp_cleared) {
        uart_puts("[PASS] TEST 8: NC-QSPI-E70-01 Write Protection Lockout Verified\n");
        pass_count++;
    } else {
        uart_puts("[FAIL] TEST 8: NC-QSPI-E70-01 Write Protection Failed!\n");
    }

    /* ------------------------------------------------------------- */
    /* QUALIFICATION SUMMARY                                         */
    /* ------------------------------------------------------------- */
    uart_puts("\n=======================================================\n");
    uart_puts(" QUALIFICATION SUMMARY: ");
    print_dec(pass_count);
    uart_puts(" / ");
    print_dec(total_tests);
    uart_puts(" TESTS PASSED\n");

    if (pass_count == total_tests) {
        uart_puts(" >>> [SUCCESS] ATSAME70Q21B QSPI & XIP QUALIFIED <<<\n");
    } else {
        uart_puts(" >>> [FAILURE] SILICON INVARIANT VIOLATIONS DETECTED <<<\n");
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
