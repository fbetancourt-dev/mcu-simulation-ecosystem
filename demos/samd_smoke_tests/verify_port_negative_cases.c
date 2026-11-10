/*
 * Microchip ATSAMD20 PORT Negative Controls Suite
 *
 * Enforces negative controls and silicon boundary compliance per DS60001504 §21:
 * - CASE 1: IN register is strictly Read-Only (writes ignored and IN remains 0)
 * - CASE 2: PINCFG reserved bit clipping (bits 7, 5, 4, 3 dropped, only 0x47 preserved)
 * - CASE 3: Unimplemented Port groups (Groups 2/3 = Port C/D) return 0 on read & ignore writes
 * - CASE 4: WRCONFIG is strictly Write-Only and rejects sub-word writes
 * - CASE 5: Atomic Alias registers (DIRCLR/SET/TGL, OUTCLR/SET/TGL) are Write-Only (reads return 0)
 * - CASE 6: PMUX and PINCFG boundary multi-byte read safety (zero buffer overrun)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#ifndef CASE_ID
#define CASE_ID 0
#endif

/* SERCOM0 UART */
#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define PORT_BASE        0x41004400UL

#define PORTA_DIRCLR     (*(volatile uint32_t *)(PORT_BASE + 0x04))
#define PORTA_DIRSET     (*(volatile uint32_t *)(PORT_BASE + 0x08))
#define PORTA_DIRTGL     (*(volatile uint32_t *)(PORT_BASE + 0x0C))
#define PORTA_OUTCLR     (*(volatile uint32_t *)(PORT_BASE + 0x14))
#define PORTA_OUTSET     (*(volatile uint32_t *)(PORT_BASE + 0x18))
#define PORTA_OUTTGL     (*(volatile uint32_t *)(PORT_BASE + 0x1C))
#define PORTA_IN         (*(volatile uint32_t *)(PORT_BASE + 0x20))
#define PORTA_WRCONFIG   (*(volatile uint32_t *)(PORT_BASE + 0x28))
#define PORTA_PINCFG(i)  (*(volatile uint8_t  *)(PORT_BASE + 0x40 + (i)))

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void fail(const char *msg)
{
    puts_uart("[FAIL] ");
    puts_uart(msg);
    puts_uart("\r\n");
    while (1) {
        __asm__ volatile("nop");
    }
}

void Reset_Handler(void)
{
    /* Initialize SERCOM0 UART */
    SERCOM0_CTRLA = (1 << 1);  /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD20 PORT NEGATIVE CONTROLS SUITE ===\r\n");

#if (CASE_ID == 0 || CASE_ID == 1)
    /* CASE 1: IN register Read-Only Protection */
    puts_uart(">>> [NC-PORT-01] Testing IN Register Read-Only Protection...\r\n");
    PORTA_IN = 0xFFFFFFFF;
    if (PORTA_IN != 0) {
        fail("NC-PORT-01: Writing to IN register mutated its value");
    }
    puts_uart("[PASS] NC-PORT-01: IN register write ignored successfully\r\n");
#endif

#if (CASE_ID == 0 || CASE_ID == 2)
    /* CASE 2: PINCFG Reserved Bit Clipping */
    puts_uart(">>> [NC-PORT-02] Testing PINCFG Reserved Bit Clipping (Mask 0x47)...\r\n");
    PORTA_PINCFG(0) = 0xBA; /* 0b10111010 -> preserved: 0x02 */
    if (PORTA_PINCFG(0) != (0xBA & 0x47)) {
        fail("NC-PORT-02: Reserved bits in PINCFG were not clipped to mask 0x47");
    }
    PORTA_PINCFG(0) = 0;
    puts_uart("[PASS] NC-PORT-02: PINCFG strictly clipped to 0x47\n");
#endif

#if (CASE_ID == 0 || CASE_ID == 3)
    /* CASE 3: Unimplemented Port Groups Isolation (Groups 2/3) */
    puts_uart(">>> [NC-PORT-03] Testing Unimplemented Groups (Port C/D) Access Isolation...\r\n");
    volatile uint32_t *port_c_dir = (volatile uint32_t *)(PORT_BASE + 0x100);
    volatile uint32_t *port_d_dir = (volatile uint32_t *)(PORT_BASE + 0x180);
    *port_c_dir = 0x12345678;
    *port_d_dir = 0x87654321;
    if (*port_c_dir != 0 || *port_d_dir != 0) {
        fail("NC-PORT-03: Unimplemented Port C/D registers returned non-zero");
    }
    puts_uart("[PASS] NC-PORT-03: Unimplemented Port C/D safely return 0 and drop writes\r\n");
#endif

#if (CASE_ID == 0 || CASE_ID == 4)
    /* CASE 4: WRCONFIG Read-Only Protection & Sub-word write rejection */
    puts_uart(">>> [NC-PORT-04] Testing WRCONFIG Write-Only & Sub-word rejection...\r\n");
    PORTA_WRCONFIG = 0x12345678;
    if (PORTA_WRCONFIG != 0) {
        fail("NC-PORT-04: Reading WRCONFIG returned non-zero (must be Write-Only per §21.8.11)");
    }
    /* Attempt sub-word 16-bit write to WRCONFIG high half */
    volatile uint16_t *wrconfig_h = (volatile uint16_t *)(PORT_BASE + 0x2A);
    *wrconfig_h = 0xFFFF;
    /* Sub-word write must be rejected -> no pins modified */
    if (PORTA_PINCFG(0) != 0 || PORTA_PINCFG(1) != 0) {
        fail("NC-PORT-04: Sub-word write to WRCONFIG modified pins");
    }
    puts_uart("[PASS] NC-PORT-04: WRCONFIG read returned 0 and sub-word write rejected\r\n");
#endif

#if (CASE_ID == 0 || CASE_ID == 5)
    /* CASE 5: Atomic Alias registers are Write-Only per DS60001504 Table 21-4 */
    puts_uart(">>> [NC-PORT-05] Testing Atomic Alias Write-Only Status...\r\n");
    if (PORTA_DIRCLR != 0 || PORTA_DIRSET != 0 || PORTA_DIRTGL != 0 ||
        PORTA_OUTCLR != 0 || PORTA_OUTSET != 0 || PORTA_OUTTGL != 0) {
        fail("NC-PORT-05: Reading atomic CLR/SET/TGL registers returned non-zero");
    }
    puts_uart("[PASS] NC-PORT-05: All atomic alias registers read strictly as zero\r\n");
#endif

#if (CASE_ID == 0 || CASE_ID == 6)
    /* CASE 6: Boundary Multi-byte Read Safety on PMUX and PINCFG */
    puts_uart(">>> [NC-PORT-06] Testing PMUX/PINCFG array boundary multi-byte read safety...\r\n");
    /* 32-bit read at PMUX index 15 (offset 0x3F) */
    volatile uint32_t *pmux_edge = (volatile uint32_t *)(PORT_BASE + 0x3F);
    uint32_t edge_val = *pmux_edge;
    /* 32-bit read at PINCFG index 31 (offset 0x5F) */
    volatile uint32_t *pincfg_edge = (volatile uint32_t *)(PORT_BASE + 0x5F);
    uint32_t pcfg_edge = *pincfg_edge;
    (void)edge_val;
    (void)pcfg_edge;
    puts_uart("[PASS] NC-PORT-06: Boundary array reads execute safely without OOB crash\r\n");
#endif

    puts_uart("\r\n=== ALL ATSAMD20 PORT NEGATIVE CONTROLS PASSED ===\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* SP (32KB SRAM Top) */
    Reset_Handler
};
