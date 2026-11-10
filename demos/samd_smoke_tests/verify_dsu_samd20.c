/*
 * Microchip ATSAMD20E18A Device Service Unit (DSU)
 * Module Verification & Silicon Qualification Suite
 *
 * Exhaustive coverage of DSU hardware primitives per DS60001504 §12:
 * - TEST 1: Power-on reset defaults (STATUSA=0, STATUSB=0x10, ADDR=0, LENGTH=0, DATA=0)
 * - TEST 2: Device Identification (DID) validation & bitfields decomposition
 * - TEST 3: CoreSight ROM Table identification registers (ENTRY0, ENTRY1, END, PIDs, CIDs)
 * - TEST 4: Address and Length register word-alignment truncation (bits [1:0] forced to 0)
 * - TEST 5: Debug Communication Channels (DCC0/1) read/write & STATUSB dirty flags
 * - TEST 6: Hardware CRC32 generation against software reference (polynomial 0x04C11DB7)
 * - TEST 7: STATUSA Write-1-to-Clear (W1C) semantics
 * - TEST 8: Software Reset (CTRL.SWRST) register restoration
 * - TEST 9: Multi-width MMIO access and CoreSight ROM read protection
 * - TEST 10: Bus Error detection (STATUSA.BERR) on invalid memory range CRC
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM0 UART (Base: 0x42000800) */
#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

/* DSU Base: 0x41002000 */
#define DSU_BASE         0x41002000UL

#define DSU_CTRL         (*(volatile uint8_t  *)(DSU_BASE + 0x00))
#define DSU_STATUSA      (*(volatile uint8_t  *)(DSU_BASE + 0x01))
#define DSU_STATUSB      (*(volatile uint8_t  *)(DSU_BASE + 0x02))
#define DSU_ADDR         (*(volatile uint32_t *)(DSU_BASE + 0x04))
#define DSU_LENGTH       (*(volatile uint32_t *)(DSU_BASE + 0x08))
#define DSU_DATA         (*(volatile uint32_t *)(DSU_BASE + 0x0C))
#define DSU_DCC0         (*(volatile uint32_t *)(DSU_BASE + 0x10))
#define DSU_DCC1         (*(volatile uint32_t *)(DSU_BASE + 0x14))
#define DSU_DID          (*(volatile uint32_t *)(DSU_BASE + 0x18))

#define DSU_ENTRY0       (*(volatile uint32_t *)(DSU_BASE + 0x1000))
#define DSU_ENTRY1       (*(volatile uint32_t *)(DSU_BASE + 0x1004))
#define DSU_END          (*(volatile uint32_t *)(DSU_BASE + 0x1008))
#define DSU_PID0         (*(volatile uint32_t *)(DSU_BASE + 0x1FE0))
#define DSU_PID1         (*(volatile uint32_t *)(DSU_BASE + 0x1FE4))
#define DSU_PID2         (*(volatile uint32_t *)(DSU_BASE + 0x1FE8))
#define DSU_CID0         (*(volatile uint32_t *)(DSU_BASE + 0x1FF0))
#define DSU_CID1         (*(volatile uint32_t *)(DSU_BASE + 0x1FF4))
#define DSU_CID2         (*(volatile uint32_t *)(DSU_BASE + 0x1FF8))
#define DSU_CID3         (*(volatile uint32_t *)(DSU_BASE + 0x1FFC))

/* Helpers */
static void uart_puts(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void uart_put_hex32(uint32_t val)
{
    const char hex[] = "0123456789ABCDEF";
    uart_puts("0x");
    for (int i = 7; i >= 0; i--) {
        SERCOM0_DATA = (uint32_t)hex[(val >> (i * 4)) & 0xF];
    }
}

static void test_pass(const char *name)
{
    uart_puts(name);
    uart_puts("... [PASS]\r\n");
}

static void test_fail(const char *name, const char *reason)
{
    uart_puts(name);
    uart_puts("... [FAIL] (");
    uart_puts(reason);
    uart_puts(")\r\n");
    while (1) {
        __asm__ volatile("wfi");
    }
}

/* Reference software CRC32 using SAMD silicon reversed polynomial 0xEDB88320 */
static uint32_t sw_crc32(const uint32_t *words, uint32_t num_words, uint32_t seed)
{
    uint32_t crc = seed;
    for (uint32_t w = 0; w < num_words; w++) {
        uint32_t word = words[w];
        for (int i = 0; i < 4; i++) {
            uint8_t byte = (word >> (i * 8)) & 0xFF;
            crc ^= (uint32_t)byte;
            for (int b = 0; b < 8; b++) {
                crc = (crc >> 1) ^ (0xEDB88320U & (-(crc & 1)));
            }
        }
    }
    return ~crc;
}

static volatile uint32_t crc_test_buffer[4] = {
    0x12345678, 0x9ABCDEF0, 0x0FEDCBA9, 0x87654321
};

void Reset_Handler(void)
{
    /* Initialize SERCOM0 for 115200 baud debug logging */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uart_puts("\r\n============================================================\r\n");
    uart_puts("  Microchip ATSAMD20E18A DSU Module Silicon Qualification\r\n");
    uart_puts("============================================================\r\n");

    /* TEST 1: Power-on reset state */
    if (DSU_STATUSA != 0x00) {
        test_fail("[TEST 1]", "STATUSA reset mismatch (expected 0x00)");
    }
    if ((DSU_STATUSB & 0x10) != 0x10) {
        test_fail("[TEST 1]", "STATUSB.HPE reset mismatch (expected HPE=1)");
    }
    if (DSU_ADDR != 0x00000000 || DSU_LENGTH != 0x00000000 || DSU_DATA != 0x00000000) {
        test_fail("[TEST 1]", "ADDR, LENGTH or DATA reset mismatch");
    }
    test_pass("[TEST 1] Power-on reset default states");

    /* TEST 2: Device Identification (DID) validation */
    uint32_t did = DSU_DID;
    if (did != 0x10001400) {
        test_fail("[TEST 2]", "ATSAMD20E18A DID mismatch (expected 0x10001400)");
    }
    uint8_t devsel = did & 0xFF;
    uint8_t processor = (did >> 28) & 0x0F;
    if (devsel != 0x00 || processor != 0x01) {
        test_fail("[TEST 2]", "DID DEVSEL or PROCESSOR bitfields mismatch");
    }
    test_pass("[TEST 2] Device Identification (DID) and bitfield decomposition");

    /* TEST 3: CoreSight ROM Table registers */
    if (DSU_ENTRY0 != 0x9F9FC002 || DSU_ENTRY1 != 0x00003002 || DSU_END != 0x00000000) {
        test_fail("[TEST 3]", "CoreSight ROM Table ENTRY0/1/END mismatch");
    }
    if ((DSU_PID0 & 0xFF) != 0xD0 || (DSU_PID1 & 0xFF) != 0xFC || (DSU_PID2 & 0xFF) != 0x1F) {
        test_fail("[TEST 3]", "CoreSight Peripheral ID (PID0..2) mismatch (expected PID2=0x1F)");
    }
    if ((DSU_CID0 & 0xFF) != 0x0D || (DSU_CID1 & 0xFF) != 0xF0 ||
        (DSU_CID2 & 0xFF) != 0x05 || (DSU_CID3 & 0xFF) != 0xB1) {
        test_fail("[TEST 3]", "CoreSight Component ID (CID0..3) mismatch");
    }
    test_pass("[TEST 3] CoreSight ROM Table identification and PID/CID registers");

    /* TEST 4: Address and Length word-alignment truncation */
    DSU_ADDR = 0x20000003;
    if (DSU_ADDR != 0x20000000) {
        test_fail("[TEST 4]", "DSU ADDR bits [1:0] not forced to 0");
    }
    DSU_LENGTH = 0x0000001F;
    if (DSU_LENGTH != 0x0000001C) {
        test_fail("[TEST 4]", "DSU LENGTH bits [1:0] not forced to 0");
    }
    DSU_ADDR = 0;
    DSU_LENGTH = 0;
    test_pass("[TEST 4] ADDR and LENGTH word-alignment truncation (bits [1:0] zeroed)");

    /* TEST 5: Debug Communication Channels (DCC0/1) */
    if (DSU_STATUSB & 0x0C) {
        test_fail("[TEST 5]", "STATUSB.DCCD0/1 dirty bits should be 0 initially");
    }
    DSU_DCC0 = 0xCAFEBABE;
    if (!(DSU_STATUSB & 0x04)) {
        test_fail("[TEST 5]", "STATUSB.DCCD0 was not asserted after DCC0 write");
    }
    uint32_t val0 = DSU_DCC0;
    if (val0 != 0xCAFEBABE || (DSU_STATUSB & 0x04)) {
        test_fail("[TEST 5]", "DCC0 read mismatch or DCCD0 dirty bit not cleared");
    }

    DSU_DCC1 = 0xDEADBEEF;
    if (!(DSU_STATUSB & 0x08)) {
        test_fail("[TEST 5]", "STATUSB.DCCD1 was not asserted after DCC1 write");
    }
    uint32_t val1 = DSU_DCC1;
    if (val1 != 0xDEADBEEF || (DSU_STATUSB & 0x08)) {
        test_fail("[TEST 5]", "DCC1 read mismatch or DCCD1 dirty bit not cleared");
    }
    test_pass("[TEST 5] Debug Communication Channels (DCC0/1) & STATUSB flags");

    /* TEST 6: Hardware CRC32 generation */
    /* Initialize test buffer in RAM explicitly (bare-metal environment without crt0 .data copy) */
    crc_test_buffer[0] = 0x12345678;
    crc_test_buffer[1] = 0x9ABCDEF0;
    crc_test_buffer[2] = 0x0FEDCBA9;
    crc_test_buffer[3] = 0x87654321;

    /* Canonical IEEE 802.3 CRC32 vector for test buffer: binascii.crc32(...) = 0x0ACFDBBB */
    const uint32_t CANONICAL_SILICON_CRC = 0x0ACFDBBBU;
    uint32_t ref_crc = sw_crc32((const uint32_t *)crc_test_buffer, 4, 0xFFFFFFFF);
    if (ref_crc != CANONICAL_SILICON_CRC) {
        test_fail("[TEST 6]", "Software reference CRC deviates from canonical IEEE 802.3 standard");
    }

    DSU_DATA = 0xFFFFFFFF;
    DSU_ADDR = (uint32_t)crc_test_buffer;
    DSU_LENGTH = 16; /* 16 bytes = 4 words */
    DSU_CTRL = 0x04; /* CRC bit */

    if (!(DSU_STATUSA & 0x01)) {
        test_fail("[TEST 6]", "STATUSA.DONE not asserted post-CRC");
    }
    if (DSU_STATUSA & 0x04) {
        test_fail("[TEST 6]", "STATUSA.BERR was unexpectedly asserted");
    }
    if (DSU_DATA != CANONICAL_SILICON_CRC) {
        uart_puts("Hardware CRC: ");
        uart_put_hex32(DSU_DATA);
        uart_puts(" vs Canonical Expected: ");
        uart_put_hex32(CANONICAL_SILICON_CRC);
        uart_puts("\r\n");
        test_fail("[TEST 6]", "Hardware CRC32 mismatch with canonical IEEE 802.3 vector");
    }
    test_pass("[TEST 6] Hardware CRC32 computation matches canonical IEEE 802.3 vector (0x0ACFDBBB)");

    /* TEST 7: STATUSA Write-1-to-Clear (W1C) semantics */
    DSU_STATUSA = 0x01; /* Clear DONE */
    if (DSU_STATUSA & 0x01) {
        test_fail("[TEST 7]", "STATUSA.DONE was not cleared via W1C");
    }
    test_pass("[TEST 7] STATUSA Write-1-to-Clear (W1C) semantics");

    /* TEST 8: Software Reset (CTRL.SWRST) */
    DSU_ADDR = 0x20000040;
    DSU_LENGTH = 0x40;
    DSU_DATA = 0x12345678;
    DSU_CTRL = 0x01; /* SWRST */

    if (DSU_ADDR != 0 || DSU_LENGTH != 0 || DSU_DATA != 0 || DSU_STATUSA != 0) {
        test_fail("[TEST 8]", "SWRST did not reset registers to initial state");
    }
    test_pass("[TEST 8] Software Reset (CTRL.SWRST) register restoration");

    /* TEST 9: Multi-width MMIO access and CoreSight ROM protection */
    volatile uint8_t *did_bytes = (volatile uint8_t *)(DSU_BASE + 0x18);
    if (did_bytes[0] != 0x00 || did_bytes[1] != 0x14 || did_bytes[2] != 0x00 || did_bytes[3] != 0x10) {
        test_fail("[TEST 9]", "Byte lane reads of DID mismatch");
    }
    /* Attempt to write to CoreSight ROM table */
    DSU_ENTRY0 = 0x00000000;
    if (DSU_ENTRY0 != 0x9F9FC002) {
        test_fail("[TEST 9]", "CoreSight ROM table is not read-only");
    }
    test_pass("[TEST 9] Multi-width MMIO access & CoreSight ROM read-only protection");

    /* TEST 10: Bus Error detection (STATUSA.BERR) on invalid memory range */
    DSU_DATA = 0xFFFFFFFF;
    DSU_ADDR = 0xF0000000; /* Unmapped address space */
    DSU_LENGTH = 16;
    DSU_CTRL = 0x04; /* Start CRC */

    if (!(DSU_STATUSA & 0x04)) {
        test_fail("[TEST 10]", "STATUSA.BERR was not asserted on unmapped bus address");
    }
    if (!(DSU_STATUSA & 0x01)) {
        test_fail("[TEST 10]", "STATUSA.DONE was not asserted on bus error completion");
    }
    DSU_STATUSA = 0x05; /* Clear BERR and DONE */
    if (DSU_STATUSA != 0x00) {
        test_fail("[TEST 10]", "Failed to clear BERR/DONE via W1C");
    }
    test_pass("[TEST 10] Bus Error (STATUSA.BERR) detection on unmapped memory access");

    uart_puts("\r\n=== ALL 10 DSU TESTS PASSED (100% DETERMINISTIC) ===\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
