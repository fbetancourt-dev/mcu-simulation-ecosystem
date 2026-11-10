/*
 * Microchip ATSAMD20E18A PORT & Pin Multiplexer (PORT/PMUX)
 * Module Verification & Silicon Qualification Suite
 *
 * Exhaustive coverage of PORT hardware primitives per DS60001504 §21:
 * - DSU Device ID validation (0x10001400)
 * - TEST 1: Power-on reset defaults (DIR, OUT, IN, CTRL, PMUX, PINCFG)
 * - TEST 2: Atomic DIRSET / DIRCLR / DIRTGL semantics
 * - TEST 3: Atomic OUTSET / OUTCLR / OUTTGL semantics
 * - TEST 4: IN register input gating via PINCFG.INEN
 * - TEST 5: Pull-up and pull-down internal logic (DIR=0, INEN=1, PULLEN=1)
 * - TEST 6: PMUX configuration (PMUXE / PMUXO nibbles) and multi-width reads
 * - TEST 7: PINCFG register bitmask preservation (mask 0x47)
 * - TEST 8: WRCONFIG batch atomic configuration for lower pins 0..15 (HWSEL=0)
 * - TEST 9: WRCONFIG batch atomic configuration for upper pins 16..31 (HWSEL=1)
 * - TEST 10: Multi-width MMIO accesses and reserved hole isolation (0x2C..0x2F, 0x60..0x7F, Port C/D)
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

/* PORT Base: 0x41004400 */
#define PORT_BASE        0x41004400UL

/* Group 0 (Port A) */
#define PORTA_DIR        (*(volatile uint32_t *)(PORT_BASE + 0x00))
#define PORTA_DIRCLR     (*(volatile uint32_t *)(PORT_BASE + 0x04))
#define PORTA_DIRSET     (*(volatile uint32_t *)(PORT_BASE + 0x08))
#define PORTA_DIRTGL     (*(volatile uint32_t *)(PORT_BASE + 0x0C))
#define PORTA_OUT        (*(volatile uint32_t *)(PORT_BASE + 0x10))
#define PORTA_OUTCLR     (*(volatile uint32_t *)(PORT_BASE + 0x14))
#define PORTA_OUTSET     (*(volatile uint32_t *)(PORT_BASE + 0x18))
#define PORTA_OUTTGL     (*(volatile uint32_t *)(PORT_BASE + 0x1C))
#define PORTA_IN         (*(volatile uint32_t *)(PORT_BASE + 0x20))
#define PORTA_CTRL       (*(volatile uint32_t *)(PORT_BASE + 0x24))
#define PORTA_WRCONFIG   (*(volatile uint32_t *)(PORT_BASE + 0x28))
#define PORTA_PMUX(i)    (*(volatile uint8_t  *)(PORT_BASE + 0x30 + (i)))
#define PORTA_PINCFG(i)  (*(volatile uint8_t  *)(PORT_BASE + 0x40 + (i)))

/* Group 1 (Port B) */
#define PORTB_DIR        (*(volatile uint32_t *)(PORT_BASE + 0x80))
#define PORTB_DIRCLR     (*(volatile uint32_t *)(PORT_BASE + 0x84))
#define PORTB_DIRSET     (*(volatile uint32_t *)(PORT_BASE + 0x88))
#define PORTB_DIRTGL     (*(volatile uint32_t *)(PORT_BASE + 0x8C))
#define PORTB_OUT        (*(volatile uint32_t *)(PORT_BASE + 0x90))
#define PORTB_OUTCLR     (*(volatile uint32_t *)(PORT_BASE + 0x94))
#define PORTB_OUTSET     (*(volatile uint32_t *)(PORT_BASE + 0x98))
#define PORTB_OUTTGL     (*(volatile uint32_t *)(PORT_BASE + 0x9C))
#define PORTB_IN         (*(volatile uint32_t *)(PORT_BASE + 0xA0))
#define PORTB_CTRL       (*(volatile uint32_t *)(PORT_BASE + 0xA4))
#define PORTB_WRCONFIG   (*(volatile uint32_t *)(PORT_BASE + 0xA8))
#define PORTB_PMUX(i)    (*(volatile uint8_t  *)(PORT_BASE + 0xB0 + (i)))
#define PORTB_PINCFG(i)  (*(volatile uint8_t  *)(PORT_BASE + 0xC0 + (i)))

#define PORT_PINCFG_PMUXEN (1 << 0)
#define PORT_PINCFG_INEN   (1 << 1)
#define PORT_PINCFG_PULLEN (1 << 2)
#define PORT_PINCFG_DRVSTR (1 << 6)

#define PORT_WRCONFIG_PMUXEN   (1U << 16)
#define PORT_WRCONFIG_INEN     (1U << 17)
#define PORT_WRCONFIG_PULLEN   (1U << 18)
#define PORT_WRCONFIG_DRVSTR   (1U << 22)
#define PORT_WRCONFIG_WRPMUX   (1U << 28)
#define PORT_WRCONFIG_WRPINCFG (1U << 30)
#define PORT_WRCONFIG_HWSEL    (1U << 31)

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void print_hex32(uint32_t val)
{
    const char hex_chars[] = "0123456789ABCDEF";
    char buf[11];
    buf[0] = '0';
    buf[1] = 'x';
    for (int i = 7; i >= 0; i--) {
        buf[2 + (7 - i)] = hex_chars[(val >> (i * 4)) & 0xF];
    }
    buf[10] = '\0';
    puts_uart(buf);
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

    puts_uart("\r\n=== ATSAMD20E18A PORT QUALIFICATION SUITE ===\r\n");

    /* DSU Identity Verification */
    uint32_t did = DSU_DID;
    puts_uart("DSU.DID = ");
    print_hex32(did);
    puts_uart("\r\n");

    if (did != 0x10001400) {
        fail("Incorrect Device ID for ATSAMD20E18A");
    }
    puts_uart("[PASS] Silicon Identity: ATSAMD20E18A\r\n");

    /* TEST 1: Power-on Reset Defaults */
    puts_uart("[TEST 1] Power-on reset register defaults... ");
    if (PORTA_DIR != 0 || PORTA_OUT != 0 || PORTA_IN != 0 || PORTA_CTRL != 0) {
        fail("Group 0 registers non-zero on reset");
    }
    if (PORTB_DIR != 0 || PORTB_OUT != 0 || PORTB_IN != 0 || PORTB_CTRL != 0) {
        fail("Group 1 registers non-zero on reset");
    }
    for (int i = 0; i < 16; i++) {
        if (PORTA_PMUX(i) != 0 || PORTB_PMUX(i) != 0) {
            fail("PMUX non-zero on reset");
        }
    }
    for (int i = 0; i < 32; i++) {
        if (PORTA_PINCFG(i) != 0 || PORTB_PINCFG(i) != 0) {
            fail("PINCFG non-zero on reset");
        }
    }
    puts_uart("[PASS] (DIR=0, OUT=0, IN=0, PMUX=0, PINCFG=0)\r\n");

    /* TEST 2: Atomic DIRSET / DIRCLR / DIRTGL */
    puts_uart("[TEST 2] Atomic DIRSET / DIRCLR / DIRTGL semantics... ");
    PORTA_DIR = 0x12345678;
    if (PORTA_DIR != 0x12345678) fail("DIR direct write failed");

    PORTA_DIRSET = 0x00000007; /* Set bits 0, 1, 2 */
    if (PORTA_DIR != 0x1234567F) fail("DIRSET failed");

    PORTA_DIRCLR = 0x12000000; /* Clear bits 28, 25 */
    if (PORTA_DIR != 0x0034567F) fail("DIRCLR failed");

    PORTA_DIRTGL = 0x000000FF; /* Toggle low byte */
    if (PORTA_DIR != 0x00345680) fail("DIRTGL failed");

    PORTA_DIR = 0;
    if (PORTA_DIR != 0) fail("DIR reset failed");
    puts_uart("[PASS] (Atomic DIR mutations verified)\r\n");

    /* TEST 3: Atomic OUTSET / OUTCLR / OUTTGL */
    puts_uart("[TEST 3] Atomic OUTSET / OUTCLR / OUTTGL semantics... ");
    PORTA_OUT = 0xAAAAAAAA;
    if (PORTA_OUT != 0xAAAAAAAA) fail("OUT direct write failed");

    PORTA_OUTSET = 0x55555555;
    if (PORTA_OUT != 0xFFFFFFFF) fail("OUTSET failed");

    PORTA_OUTCLR = 0x0F0F0F0F;
    if (PORTA_OUT != 0xF0F0F0F0) fail("OUTCLR failed");

    PORTA_OUTTGL = 0xFFFFFFFF;
    if (PORTA_OUT != 0x0F0F0F0F) fail("OUTTGL failed");

    PORTA_OUT = 0;
    if (PORTA_OUT != 0) fail("OUT reset failed");
    puts_uart("[PASS] (Atomic OUT mutations verified)\r\n");

    /* TEST 4: IN register input gating via PINCFG.INEN */
    puts_uart("[TEST 4] IN register gating via PINCFG.INEN... ");
    /* Configure PA05 as output with OUT=1, but INEN=0 */
    PORTA_DIR = (1U << 5);
    PORTA_OUT = (1U << 5);
    PORTA_PINCFG(5) = 0; /* INEN = 0 */
    if ((PORTA_IN & (1U << 5)) != 0) {
        fail("IN read 1 when INEN=0 (must read 0 per §21.8.9)");
    }
    /* Now enable INEN */
    PORTA_PINCFG(5) = PORT_PINCFG_INEN;
    if ((PORTA_IN & (1U << 5)) == 0) {
        fail("IN read 0 when INEN=1 and OUT=1");
    }
    PORTA_OUTCLR = (1U << 5);
    if ((PORTA_IN & (1U << 5)) != 0) {
        fail("IN read 1 when OUT=0");
    }
    /* Reset state */
    PORTA_DIR = 0;
    PORTA_OUT = 0;
    PORTA_PINCFG(5) = 0;
    puts_uart("[PASS] (INEN input buffer gating strictly verified)\r\n");

    /* TEST 5: Internal Pull-Up and Pull-Down Logic */
    puts_uart("[TEST 5] Internal Pull-Up / Pull-Down logic... ");
    /* Configure PA10 as input (DIR=0) with INEN=1 and PULLEN=1 */
    PORTA_DIRCLR = (1U << 10);
    PORTA_PINCFG(10) = PORT_PINCFG_INEN | PORT_PINCFG_PULLEN;

    /* OUT=1 selects Pull-Up -> IN must read 1 */
    PORTA_OUTSET = (1U << 10);
    if ((PORTA_IN & (1U << 10)) == 0) {
        fail("Pull-Up failed: IN bit 10 read 0 with OUT=1, PULLEN=1");
    }

    /* OUT=0 selects Pull-Down -> IN must read 0 */
    PORTA_OUTCLR = (1U << 10);
    if ((PORTA_IN & (1U << 10)) != 0) {
        fail("Pull-Down failed: IN bit 10 read 1 with OUT=0, PULLEN=1");
    }
    PORTA_PINCFG(10) = 0;
    puts_uart("[PASS] (Pull-Up/Pull-Down level steering verified)\r\n");

    /* TEST 6: PMUX Configuration & Multi-Width Reads */
    puts_uart("[TEST 6] PMUX read/write & nibble mapping... ");
    /* PMUX[2] covers pins 4 (even) and 5 (odd) */
    PORTA_PMUX(2) = 0x53; /* Odd=5, Even=3 */
    if (PORTA_PMUX(2) != 0x53) {
        fail("PMUX byte write/read mismatch");
    }
    /* Check 16-bit halfword access on PMUX[2..3] */
    PORTA_PMUX(3) = 0x82;
    volatile uint16_t *pmux16 = (volatile uint16_t *)(PORT_BASE + 0x30 + 2);
    if (*pmux16 != 0x8253) {
        fail("PMUX 16-bit halfword read mismatch");
    }
    /* Reset PMUX */
    PORTA_PMUX(2) = 0;
    PORTA_PMUX(3) = 0;
    puts_uart("[PASS] (PMUX even/odd nibbles & halfword read verified)\r\n");

    /* TEST 7: PINCFG Bitmask Preservation (Mask 0x47) */
    puts_uart("[TEST 7] PINCFG register bitmask preservation (0x47)... ");
    PORTA_PINCFG(12) = 0xFF; /* Write all bits 1 */
    if (PORTA_PINCFG(12) != 0x47) {
        fail("PINCFG reserved bits were not clipped to 0x47");
    }
    PORTA_PINCFG(12) = 0;
    if (PORTA_PINCFG(12) != 0) {
        fail("PINCFG reset write failed");
    }
    puts_uart("[PASS] (Reserved bit clipping to 0x47 verified)\r\n");

    /* TEST 8: WRCONFIG Lower Half (Pins 0..15, HWSEL=0) */
    puts_uart("[TEST 8] WRCONFIG batch atomic configuration (Pins 0..15)... ");
    /* Configure pins 2 and 3 with PMUX=0x7, PMUXEN=1, INEN=1 */
    uint32_t wr_cmd = (1U << 2) | (1U << 3) | /* PINMASK for pins 2 and 3 */
                      PORT_WRCONFIG_WRPINCFG |
                      PORT_WRCONFIG_WRPMUX |
                      (0x7U << 24) |            /* PMUX = 7 */
                      PORT_WRCONFIG_PMUXEN |
                      PORT_WRCONFIG_INEN;       /* HWSEL = 0 */
    PORTA_WRCONFIG = wr_cmd;

    /* Verify pin 2 & 3 PINCFG */
    if (PORTA_PINCFG(2) != (PORT_PINCFG_PMUXEN | PORT_PINCFG_INEN)) {
        fail("WRCONFIG failed to set PINCFG for pin 2");
    }
    if (PORTA_PINCFG(3) != (PORT_PINCFG_PMUXEN | PORT_PINCFG_INEN)) {
        fail("WRCONFIG failed to set PINCFG for pin 3");
    }
    /* Pin 4 must remain 0 */
    if (PORTA_PINCFG(4) != 0) {
        fail("WRCONFIG inadvertently modified pin 4");
    }
    /* Verify PMUX[1] which holds pin 2 (even=0x7) and pin 3 (odd=0x7) */
    if (PORTA_PMUX(1) != 0x77) {
        fail("WRCONFIG failed to set PMUX[1] to 0x77");
    }
    /* PMUX[0] and PMUX[2] must remain 0 */
    if (PORTA_PMUX(0) != 0 || PORTA_PMUX(2) != 0) {
        fail("WRCONFIG corrupted surrounding PMUX entries");
    }
    /* Clean up */
    PORTA_PINCFG(2) = 0;
    PORTA_PINCFG(3) = 0;
    PORTA_PMUX(1) = 0;
    puts_uart("[PASS] (Batch atomic lower-half configuration verified)\r\n");

    /* TEST 9: WRCONFIG Upper Half (Pins 16..31, HWSEL=1) */
    puts_uart("[TEST 9] WRCONFIG batch atomic configuration (Pins 16..31)... ");
    /* Configure pins 18 and 19 (which are index 2 and 3 in upper half) with PMUX=0x4, PMUXEN=1 */
    wr_cmd = (1U << 2) | (1U << 3) |
             PORT_WRCONFIG_HWSEL |
             PORT_WRCONFIG_WRPINCFG |
             PORT_WRCONFIG_WRPMUX |
             (0x4U << 24) |
             PORT_WRCONFIG_PMUXEN;
    PORTA_WRCONFIG = wr_cmd;

    /* Pin 18 (base 16 + 2) and Pin 19 (base 16 + 3) */
    if (PORTA_PINCFG(18) != PORT_PINCFG_PMUXEN) {
        fail("WRCONFIG upper failed for pin 18");
    }
    if (PORTA_PINCFG(19) != PORT_PINCFG_PMUXEN) {
        fail("WRCONFIG upper failed for pin 19");
    }
    /* Pin 2 and 3 must remain untouched (0) */
    if (PORTA_PINCFG(2) != 0 || PORTA_PINCFG(3) != 0) {
        fail("WRCONFIG HWSEL=1 inadvertently modified lower pins");
    }
    /* PMUX index 9 corresponds to pins 18 (even=4) and 19 (odd=4) -> 0x44 */
    if (PORTA_PMUX(9) != 0x44) {
        fail("WRCONFIG upper failed to set PMUX[9] to 0x44");
    }
    /* Clean up */
    PORTA_PINCFG(18) = 0;
    PORTA_PINCFG(19) = 0;
    PORTA_PMUX(9) = 0;
    puts_uart("[PASS] (Batch atomic upper-half configuration verified)\r\n");

    /* TEST 10: Multi-Width MMIO & Reserved Hole Isolation */
    puts_uart("[TEST 10] Multi-width MMIO access & reserved gap isolation... ");
    /* Set known pattern in PORTA_OUT */
    PORTA_OUT = 0x87654321;
    /* 8-bit read at byte 1 (bits 15:8) -> 0x43 */
    volatile uint8_t *out_b1 = (volatile uint8_t *)(PORT_BASE + 0x11);
    if (*out_b1 != 0x43) {
        fail("8-bit MMIO read at OUT[1] failed");
    }
    /* 16-bit read at offset 0x12 (bits 31:16) -> 0x8765 */
    volatile uint16_t *out_h1 = (volatile uint16_t *)(PORT_BASE + 0x12);
    if (*out_h1 != 0x8765) {
        fail("16-bit MMIO read at OUT[1] failed");
    }
    PORTA_OUT = 0;

    /* Reserved gap 0x2C..0x2F must return 0 */
    volatile uint32_t *res_gap1 = (volatile uint32_t *)(PORT_BASE + 0x2C);
    if (*res_gap1 != 0) {
        fail("Reserved hole at 0x2C returned non-zero");
    }
    /* Reserved gap 0x60..0x7F must return 0 */
    volatile uint32_t *res_gap2 = (volatile uint32_t *)(PORT_BASE + 0x60);
    if (*res_gap2 != 0) {
        fail("Reserved hole at 0x60 returned non-zero");
    }
    /* Port C base (0x41004400 + 0x100) must return 0 */
    volatile uint32_t *port_c = (volatile uint32_t *)(PORT_BASE + 0x100);
    if (*port_c != 0) {
        fail("Unimplemented Port C returned non-zero");
    }
    puts_uart("[PASS] (Multi-width MMIO & reserved gap isolation verified)\r\n");

    puts_uart("\r\n=== ALL 10 PORT TESTS PASSED (100% DETERMINISTIC) ===\r\n");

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
