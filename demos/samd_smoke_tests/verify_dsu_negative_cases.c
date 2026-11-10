/*
 * Microchip ATSAMD20E18A DSU Negative Controls Firmware
 *
 * Negative control cases:
 * - Case 1: DID register read-only immutability
 * - Case 2: STATUSB register read-only immutability
 * - Case 3: CTRL register write-only behavior (reads return 0)
 * - Case 4: Word-alignment truncation on ADDR and LENGTH registers
 * - Case 5: Bus Error detection (STATUSA.BERR) on unmapped address range
 * - Case 6: CoreSight ROM table read-only immutability
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>

#define DSU_BASE         0x41002000UL

#define DSU_CTRL         (*(volatile uint8_t  *)(DSU_BASE + 0x00))
#define DSU_STATUSA      (*(volatile uint8_t  *)(DSU_BASE + 0x01))
#define DSU_STATUSB      (*(volatile uint8_t  *)(DSU_BASE + 0x02))
#define DSU_ADDR         (*(volatile uint32_t *)(DSU_BASE + 0x04))
#define DSU_LENGTH       (*(volatile uint32_t *)(DSU_BASE + 0x08))
#define DSU_DATA         (*(volatile uint32_t *)(DSU_BASE + 0x0C))
#define DSU_DID          (*(volatile uint32_t *)(DSU_BASE + 0x18))
#define DSU_ENTRY0       (*(volatile uint32_t *)(DSU_BASE + 0x1000))

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

static void uart_puts(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uart_puts("START_DSU_NC_TESTS\r\n");

    /* Case 1: DID read-only immutability */
    uint32_t orig_did = DSU_DID;
    DSU_DID = 0xDEADBEEF;
    if (DSU_DID == orig_did) {
        uart_puts("NC_CASE1_PASS\r\n");
    } else {
        uart_puts("NC_CASE1_FAIL\r\n");
    }

    /* Case 2: STATUSB read-only immutability */
    uint8_t orig_statusb = DSU_STATUSB;
    DSU_STATUSB = 0x00;
    if (DSU_STATUSB == orig_statusb) {
        uart_puts("NC_CASE2_PASS\r\n");
    } else {
        uart_puts("NC_CASE2_FAIL\r\n");
    }

    /* Case 3: CTRL write-only behavior */
    DSU_CTRL = 0x00;
    if (DSU_CTRL == 0x00) {
        uart_puts("NC_CASE3_PASS\r\n");
    } else {
        uart_puts("NC_CASE3_FAIL\r\n");
    }

    /* Case 4: Word-alignment truncation on ADDR and LENGTH */
    DSU_ADDR = 0x20000003;
    DSU_LENGTH = 0x0000002B;
    if (DSU_ADDR == 0x20000000 && DSU_LENGTH == 0x00000028) {
        uart_puts("NC_CASE4_PASS\r\n");
    } else {
        uart_puts("NC_CASE4_FAIL\r\n");
    }

    /* Case 5: Bus Error detection on unmapped address range */
    DSU_DATA = 0xFFFFFFFF;
    DSU_ADDR = 0xF0000000;
    DSU_LENGTH = 16;
    DSU_CTRL = 0x04; /* Trigger CRC */
    if ((DSU_STATUSA & 0x04) && (DSU_STATUSA & 0x01)) {
        uart_puts("NC_CASE5_PASS\r\n");
    } else {
        uart_puts("NC_CASE5_FAIL\r\n");
    }
    DSU_STATUSA = 0x05; /* W1C clear */

    /* Case 6: CoreSight ROM table read-only immutability */
    uint32_t orig_entry0 = DSU_ENTRY0;
    DSU_ENTRY0 = 0x12345678;
    if (DSU_ENTRY0 == orig_entry0) {
        uart_puts("NC_CASE6_PASS\r\n");
    } else {
        uart_puts("NC_CASE6_FAIL\r\n");
    }

    /* Case 7: DSU register space CRC protection (STATUSA.BERR) per DS60001504 §12.11.3 */
    /* Target DSU register space (0x41002100): must assert STATUSA.BERR and STATUSA.DONE */
    DSU_DATA = 0xA5A5A5A5;
    DSU_ADDR = 0x41002100;
    DSU_LENGTH = 16;
    DSU_CTRL = 0x04; /* Trigger CRC */
    if ((DSU_STATUSA & 0x04) && (DSU_STATUSA & 0x01)) {
        uart_puts("NC_CASE7_PASS\r\n");
    } else {
        uart_puts("NC_CASE7_FAIL\r\n");
    }
    DSU_STATUSA = 0x05; /* Clear BERR and DONE */

    /* Case 8: DONE status verification and W1C integrity per §12.11.1 */
    if ((DSU_STATUSA & 0x01) == 0) {
        uart_puts("NC_CASE8_PASS\r\n");
    } else {
        uart_puts("NC_CASE8_FAIL\r\n");
    }

    uart_puts("END_DSU_NC_TESTS\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
