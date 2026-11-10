/*
 * Microchip ATSAMD20E18A NVMCTRL Negative Controls Firmware
 *
 * Enforces negative controls and silicon boundary compliance per DS60001504 §20:
 * - Case 1: CMDEX security key guard (writes without 0xA5 key are silent no-ops)
 * - Case 2: Region Lock protection on Row Erase (asserts STATUS.LOCKE & INTFLAG.ERROR)
 * - Case 3: Region Lock protection on Page Write (asserts STATUS.LOCKE & INTFLAG.ERROR)
 * - Case 4: Invalid/unsupported command code execution (asserts STATUS.PROGE & INTFLAG.ERROR)
 * - Case 5: PARAM register read-only immutability
 * - Case 6: LOCK register read-only immutability (direct MMIO write rejected per §20.8.8)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>

#define NVM_BASE         0x41004000UL
#define NVM_CTRLA        (*(volatile uint16_t *)(NVM_BASE + 0x00))
#define NVM_CTRLB        (*(volatile uint32_t *)(NVM_BASE + 0x04))
#define NVM_PARAM        (*(volatile uint32_t *)(NVM_BASE + 0x08))
#define NVM_INTFLAG      (*(volatile uint8_t  *)(NVM_BASE + 0x14))
#define NVM_STATUS       (*(volatile uint16_t *)(NVM_BASE + 0x18))
#define NVM_ADDR         (*(volatile uint32_t *)(NVM_BASE + 0x1C))
#define NVM_LOCK         (*(volatile uint16_t *)(NVM_BASE + 0x20))

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define TEST_FLASH_ADDR  0x0003FC00UL
#define TEST_FLASH_PTR   ((volatile uint32_t *)TEST_FLASH_ADDR)

static void uart_puts(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1);  /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uart_puts("START_NVMCTRL_NC_TESTS\r\n");

    /* Clean initial state: erase target row to 0xFFFFFFFF */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x02 | (0xA5 << 8); /* ER */

    /* Case 1: CMDEX security key guard (writing without 0xA5 is silent no-op) */
    /* Write test pattern */
    TEST_FLASH_PTR[0] = 0x12345678;
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x04 | (0xA5 << 8); /* Commit WP */

    /* Attempt ER with invalid key (0x00) */
    NVM_CTRLA = 0x02 | (0x00 << 8);
    if ((TEST_FLASH_PTR[0] == 0x12345678) && (NVM_STATUS & (1 << 2)) && (NVM_INTFLAG & (1 << 1))) {
        uart_puts("NC_CASE1_PASS\r\n");
    } else {
        uart_puts("NC_CASE1_FAIL\r\n");
    }
    /* Clear error flags (STATUS.PROGE and INTFLAG.ERROR) */
    NVM_STATUS = (1 << 2);
    NVM_INTFLAG = (1 << 1);

    /* Case 2: Region Lock protection on Row Erase */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x40 | (0xA5 << 8); /* Lock region (LR) */

    /* Attempt to erase locked row */
    NVM_CTRLA = 0x02 | (0xA5 << 8); /* ER */
    if ((NVM_STATUS & (1 << 3)) && (NVM_INTFLAG & (1 << 1)) && (TEST_FLASH_PTR[0] == 0x12345678)) {
        uart_puts("NC_CASE2_PASS\r\n");
    } else {
        uart_puts("NC_CASE2_FAIL\r\n");
    }
    /* Clear error flags (STATUS.LOCKE and INTFLAG.ERROR) */
    NVM_STATUS = (1 << 3);
    NVM_INTFLAG = (1 << 1);

    /* Case 3: Region Lock protection on Page Write */
    TEST_FLASH_PTR[0] = 0x87654321;
    NVM_CTRLA = 0x04 | (0xA5 << 8); /* WP on locked region */
    if ((NVM_STATUS & (1 << 3)) && (NVM_INTFLAG & (1 << 1))) {
        uart_puts("NC_CASE3_PASS\r\n");
    } else {
        uart_puts("NC_CASE3_FAIL\r\n");
    }
    NVM_STATUS = (1 << 3);
    NVM_INTFLAG = (1 << 1);
    /* Unlock region */
    NVM_CTRLA = 0x41 | (0xA5 << 8);

    /* Case 4: Invalid/unsupported command code execution */
    NVM_CTRLA = 0x7E | (0xA5 << 8); /* Undefined command */
    if ((NVM_STATUS & (1 << 2)) && (NVM_INTFLAG & (1 << 1))) { /* PROGE (bit 2) */
        uart_puts("NC_CASE4_PASS\r\n");
    } else {
        uart_puts("NC_CASE4_FAIL\r\n");
    }
    NVM_STATUS = (1 << 2);
    NVM_INTFLAG = (1 << 1);

    /* Case 5: PARAM register read-only immutability */
    uint32_t orig_param = NVM_PARAM;
    NVM_PARAM = 0xDEADBEEF;
    if (NVM_PARAM == orig_param) {
        uart_puts("NC_CASE5_PASS\r\n");
    } else {
        uart_puts("NC_CASE5_FAIL\r\n");
    }

    /* Case 6: LOCK register read-only immutability */
    uint16_t orig_lock = NVM_LOCK;
    NVM_LOCK = 0x0000;
    if (NVM_LOCK == orig_lock) {
        uart_puts("NC_CASE6_PASS\r\n");
    } else {
        uart_puts("NC_CASE6_FAIL\r\n");
    }

    uart_puts("END_NVMCTRL_NC_TESTS\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
