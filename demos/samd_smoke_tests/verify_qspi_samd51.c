/*
 * Microchip ATSAMD51P19A - Quad SPI (QSPI) with XIP Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3
 *
 * Silicon Invariants per DS60001507 & ATSAMD51P19A.svd (§37):
 * - QSPI APB Control Registers: Base 0x42003400, Size 0x50, IRQ 134
 * - QSPI AHB Memory Space (XIP Window): Base 0x04000000, Size 16 MB (0x01000000)
 *
 * Test Matrix:
 *   TEST 1: QSPI Reset Defaults (STATUS.CSSTATUS=1, INTFLAG.DRE=1, CTRLA=0)
 *   TEST 2: SPI Mode Loopback Transfer (LOOPEN=1, TXDATA -> RXDATA, TXC & RXC)
 *   TEST 3: NC-QSPI-01: Hot Enable-Protection (CTRLB & BAUD write-locked while ENABLE=1)
 *   TEST 4: Instruction Execution Handshake (INSTRCTRL/INSTRFRAME -> INSTREND IRQ)
 *   TEST 5: Serial Memory Mode Switch (CTRLB.MODE=1, Memory Execute-In-Place)
 *   TEST 6: AHB Direct XIP Read/Write Window (32-bit and 8-bit memory access)
 *   TEST 7: NC-QSPI-02: Unenabled AHB Rejection (Access blocked when ENABLE=0)
 *   TEST 8: Software Reset (SWRST) Silicon Invariant (Restores all state)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM3 (Base: 0x41014000) - Console UART */
#define SERCOM3_CTRLA     (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB     (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA      (*(volatile uint32_t *)(0x41014028))

/* QSPI APB Registers (Base: 0x42003400) */
#define QSPI_CTRLA        (*(volatile uint32_t *)(0x42003400))
#define QSPI_CTRLB        (*(volatile uint32_t *)(0x42003404))
#define QSPI_BAUD         (*(volatile uint32_t *)(0x42003408))
#define QSPI_RXDATA       (*(volatile uint16_t *)(0x4200340C))
#define QSPI_TXDATA       (*(volatile uint16_t *)(0x42003410))
#define QSPI_INTENCLR     (*(volatile uint32_t *)(0x42003414))
#define QSPI_INTENSET     (*(volatile uint32_t *)(0x42003418))
#define QSPI_INTFLAG      (*(volatile uint32_t *)(0x4200341C))
#define QSPI_STATUS       (*(volatile uint32_t *)(0x42003420))
#define QSPI_INSTRADDR    (*(volatile uint32_t *)(0x42003430))
#define QSPI_INSTRCTRL    (*(volatile uint32_t *)(0x42003434))
#define QSPI_INSTRFRAME   (*(volatile uint32_t *)(0x42003438))
#define QSPI_SCRAMBCTRL   (*(volatile uint32_t *)(0x42003440))
#define QSPI_SCRAMBKEY    (*(volatile uint32_t *)(0x42003444))

/* QSPI AHB Direct XIP Window Base (0x04000000) */
#define QSPI_AHB_BASE     (0x04000000)

/* Bit Definitions */
#define QSPI_CTRLA_SWRST      (1 << 0)
#define QSPI_CTRLA_ENABLE     (1 << 1)

#define QSPI_CTRLB_MODE_MEM   (1 << 0)
#define QSPI_CTRLB_LOOPEN     (1 << 1)
#define QSPI_CTRLB_WRENH      (1 << 4)

#define QSPI_INTFLAG_RXC      (1 << 0)
#define QSPI_INTFLAG_DRE      (1 << 1)
#define QSPI_INTFLAG_TXC      (1 << 2)
#define QSPI_INTFLAG_ERROR    (1 << 3)
#define QSPI_INTFLAG_CSRISE   (1 << 8)
#define QSPI_INTFLAG_INSTREND (1 << 10)

#define QSPI_STATUS_ENABLE    (1 << 1)
#define QSPI_STATUS_CSSTATUS  (1 << 9)

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

static void print_dec(uint32_t val) {
    char buf[12];
    int i = 0;
    if (val == 0) {
        puts_uart("0");
        return;
    }
    while (val > 0) {
        buf[i++] = '0' + (val % 10);
        val /= 10;
    }
    for (int j = i - 1; j >= 0; j--) {
        char c[2] = { buf[j], '\0' };
        puts_uart(c);
    }
}

static void print_hex(uint32_t val) {
    const char hex_chars[] = "0123456789ABCDEF";
    puts_uart("0x");
    for (int i = 28; i >= 0; i -= 4) {
        char c[2] = { hex_chars[(val >> i) & 0xF], '\0' };
        puts_uart(c);
    }
}

void Reset_Handler(void) {
    /* 0. Init Console UART (SERCOM3) */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" [ATSAMD51P19A] QSPI & XIP QUALIFICATION SUITE\r\n");
    puts_uart(" Quad SPI Controller | Serial Memory Mode | AHB Window\r\n");
    puts_uart("=======================================================\r\n");

    int pass_count = 0;
    int total_tests = 8;

    /* ------------------------------------------------------------- */
    /* TEST 1: QSPI Reset & Default Register Values                  */
    /* ------------------------------------------------------------- */
    if (QSPI_CTRLA == 0x00 && QSPI_CTRLB == 0x00 && QSPI_BAUD == 0x00 &&
        (QSPI_INTFLAG & QSPI_INTFLAG_DRE) != 0 &&
        (QSPI_STATUS & QSPI_STATUS_CSSTATUS) != 0) {
        puts_uart("[PASS] TEST 1: QSPI Reset Defaults Invariant Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 1: QSPI Reset Defaults Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 2: SPI Mode Loopback Transfer (LOOPEN=1)                  */
    /* ------------------------------------------------------------- */
    /* In SPI mode, CTRLB.LOOPEN=1 routes TXDATA directly to RXDATA */
    QSPI_CTRLB = QSPI_CTRLB_LOOPEN;
    QSPI_CTRLA = QSPI_CTRLA_ENABLE;

    QSPI_TXDATA = 0x5A5A;
    if ((QSPI_INTFLAG & QSPI_INTFLAG_TXC) != 0 &&
        (QSPI_INTFLAG & QSPI_INTFLAG_RXC) != 0 &&
        QSPI_RXDATA == 0x5A5A) {
        puts_uart("[PASS] TEST 2: SPI Mode Loopback Transfer Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 2: SPI Mode Loopback Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 3: NC-QSPI-01: Hot Enable-Protection                     */
    /* ------------------------------------------------------------- */
    /* While ENABLE=1, writes to CTRLB and BAUD must be rejected */
    uint32_t saved_ctrlb = QSPI_CTRLB;
    uint32_t saved_baud = QSPI_BAUD;

    QSPI_CTRLB = 0xDEADBEEF;
    QSPI_BAUD = 0x12345678;

    if (QSPI_CTRLB == saved_ctrlb && QSPI_BAUD == saved_baud) {
        puts_uart("[PASS] TEST 3: NC-QSPI-01 Hot Enable-Protection Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 3: NC-QSPI-01 Enable-Protection Violated!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 4: Instruction Execution Handshake                       */
    /* ------------------------------------------------------------- */
    /* Clear flags first */
    QSPI_INTFLAG = 0xFFFFFFFF;

    /* Issue instruction (e.g., WREN 0x06) */
    QSPI_INSTRCTRL = 0x06;
    QSPI_INSTRFRAME = 0x00010001; /* Single SPI, Data transfer */

    if ((QSPI_INTFLAG & QSPI_INTFLAG_INSTREND) != 0) {
        /* Verify atomic W1C */
        QSPI_INTFLAG = QSPI_INTFLAG_INSTREND;
        if ((QSPI_INTFLAG & QSPI_INTFLAG_INSTREND) == 0) {
            puts_uart("[PASS] TEST 4: Instruction Execution & INSTREND Handshake Verified\r\n");
            pass_count++;
        } else {
            puts_uart("[FAIL] TEST 4: INSTREND W1C Clear Failed!\r\n");
        }
    } else {
        puts_uart("[FAIL] TEST 4: INSTREND Flag Not Asserted!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 5: Serial Memory Mode Switch                             */
    /* ------------------------------------------------------------- */
    /* Must disable to modify CTRLB */
    QSPI_CTRLA = 0;
    QSPI_CTRLB = QSPI_CTRLB_MODE_MEM | QSPI_CTRLB_WRENH;
    QSPI_CTRLA = QSPI_CTRLA_ENABLE;

    if ((QSPI_CTRLB & QSPI_CTRLB_MODE_MEM) != 0 && (QSPI_CTRLA & QSPI_CTRLA_ENABLE) != 0) {
        puts_uart("[PASS] TEST 5: Serial Memory Mode Switch Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 5: Serial Memory Mode Switch Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 6: AHB Direct XIP Read/Write Window                      */
    /* ------------------------------------------------------------- */
    volatile uint32_t *xip_word = (volatile uint32_t *)(QSPI_AHB_BASE + 0x0200);
    volatile uint8_t  *xip_byte = (volatile uint8_t  *)(QSPI_AHB_BASE + 0x0200);

    xip_word[0] = 0xDEADBEEF;
    xip_word[1] = 0xCAFEBABE;

    bool xip_pass = (xip_word[0] == 0xDEADBEEF && xip_word[1] == 0xCAFEBABE);
    /* Verify byte-lane endianness */
    xip_pass = xip_pass && (xip_byte[0] == 0xEF && xip_byte[1] == 0xBE &&
                           xip_byte[2] == 0xAD && xip_byte[3] == 0xDE);

    if (xip_pass) {
        puts_uart("[PASS] TEST 6: AHB Direct XIP Read/Write Window Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 6: AHB Direct XIP Window Data Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 7: NC-QSPI-02: Unenabled AHB Rejection                   */
    /* ------------------------------------------------------------- */
    /* Disable QSPI controller */
    QSPI_CTRLA = 0;

    /* When disabled, reads from AHB must return 0 and writes must be rejected */
    uint32_t unenabled_read = xip_word[0];
    xip_word[0] = 0x55AA55AA; /* Should be rejected */

    /* Re-enable to check if write was rejected */
    QSPI_CTRLA = QSPI_CTRLA_ENABLE;
    uint32_t read_after = xip_word[0];

    if (unenabled_read == 0 && read_after == 0xDEADBEEF) {
        puts_uart("[PASS] TEST 7: NC-QSPI-02 Unenabled AHB Access Rejection Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 7: NC-QSPI-02 Unenabled Access Allowed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 8: Software Reset (SWRST) Silicon Invariant              */
    /* ------------------------------------------------------------- */
    QSPI_CTRLA = QSPI_CTRLA_SWRST;

    if (QSPI_CTRLA == 0 && QSPI_CTRLB == 0 && QSPI_BAUD == 0 &&
        (QSPI_STATUS & QSPI_STATUS_CSSTATUS) != 0 &&
        (QSPI_INTFLAG & QSPI_INTFLAG_DRE) != 0) {
        puts_uart("[PASS] TEST 8: SWRST Silicon Invariant Restores Defaults\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 8: SWRST Invariant Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* QUALIFICATION SUMMARY                                         */
    /* ------------------------------------------------------------- */
    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" QUALIFICATION SUMMARY: ");
    print_dec(pass_count);
    puts_uart(" / ");
    print_dec(total_tests);
    puts_uart(" TESTS PASSED\r\n");

    if (pass_count == total_tests) {
        puts_uart(" >>> [SUCCESS] ATSAMD51P19A QSPI & XIP QUALIFIED <<<\r\n");
    } else {
        puts_uart(" >>> [FAILURE] SILICON INVARIANT VIOLATIONS DETECTED <<<\r\n");
    }
    puts_uart("=======================================================\r\n");

    while (1) {
        __asm__ volatile ("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000, /* SP (192KB SRAM Top) */
    Reset_Handler
};
