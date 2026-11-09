/*
 * Microchip ATSAMD20E18A - NVMCTRL v1 Flash Memory Controller Qualification
 *
 * Tests:
 * 1. Geometry & PARAM verification (PSZ=64B, NVMP=4096)
 * 2. Status initial check (READY=1)
 * 3. Page Buffer active loading (STATUS.LOAD assertion on flash write)
 * 4. Page Buffer Clear (PBC command with CMDEX 0xA5 in CTRLA)
 * 5. Erase Row (ER command, 256-byte row cleared to 0xFF)
 * 6. Write Page (WP command, commits 64-byte page buffer to flash)
 * 7. NC-38: CMDEX Key Protection (writing CTRLA without 0xA5 is silent no-op)
 * 8. NC-39: Region Lock Protection (writing/erasing locked region rejected with LOCKE/ERROR)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM0 UART for console logging (SAMD20 Base: 0x42000800) */
#define SERCOM0_CTRLA (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA  (*(volatile uint32_t *)(0x42000818))

/* NVMCTRL v1 Registers (Base: 0x41004000) */
#define NVM_CTRLA     (*(volatile uint16_t *)(0x41004000))
#define NVM_CTRLB     (*(volatile uint32_t *)(0x41004004))
#define NVM_PARAM     (*(volatile uint32_t *)(0x41004008))
#define NVM_INTENCLR  (*(volatile uint8_t  *)(0x4100400C))
#define NVM_INTENSET  (*(volatile uint8_t  *)(0x4100400D))
#define NVM_INTFLAG   (*(volatile uint8_t  *)(0x4100400E))
#define NVM_STATUS    (*(volatile uint16_t *)(0x41004010))
#define NVM_ADDR      (*(volatile uint32_t *)(0x41004014))
#define NVM_LOCK      (*(volatile uint16_t *)(0x41004018))

/* Test Flash Target: Last row at 0x0003FE00 (Row size 256B) */
#define TEST_FLASH_ADDR 0x0003FE00
#define TEST_FLASH_PTR  ((volatile uint32_t *)TEST_FLASH_ADDR)

void puts_uart(const char *s) {
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    /* 1. Init UART for logging */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD20 SPRINT 5: NVMCTRL v1 FLASH CONTROLLER QUALIFICATION ===\r\n");

    /* ----------------------------------------------------
     * Test 1: Geometry & PARAM Verification
     * ---------------------------------------------------- */
    uint32_t param = NVM_PARAM;
    uint32_t nvmp = param & 0xFFFF;
    uint32_t psz = (param >> 16) & 0x07;

    if (nvmp != 4096 || psz != 3) {
        puts_uart("[FAIL] NVM_PARAM mismatch! Expected 4096 pages, PSZ=3 (64B)\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 1: PARAM Geometry Verified OK! (256KB Flash, 64B Page, 256B Row)\r\n");

    /* ----------------------------------------------------
     * Test 2: Initial Status & Ready Flag
     * ---------------------------------------------------- */
    if ((NVM_INTFLAG & 1) == 0) {
        puts_uart("[FAIL] Initial INTFLAG.READY is not 1!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 2: INTFLAG.READY Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 3: Page Buffer Loading & LOAD Flag
     * ---------------------------------------------------- */
    TEST_FLASH_PTR[0] = 0x11223344;
    if ((NVM_STATUS & (1 << 1)) == 0) { /* LOAD bit is bit 1 */
        puts_uart("[FAIL] STATUS.LOAD was not asserted after Flash write!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 3: Page Buffer Active Loading (STATUS.LOAD=1) Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 4: Page Buffer Clear (PBC) Command in CTRLA
     * ---------------------------------------------------- */
    NVM_CTRLA = 0x44 | (0xA5 << 8); /* CMD = PBC (0x44), CMDEX = 0xA5 */
    if ((NVM_STATUS & (1 << 1)) != 0) {
        puts_uart("[FAIL] STATUS.LOAD not cleared after PBC command!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 4: Page Buffer Clear (PBC) Command Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 5: Erase Row (ER) Command (ADDR is in half-words: ADDR = byte_addr >> 1)
     * ---------------------------------------------------- */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x02 | (0xA5 << 8); /* CMD = ER (0x02), CMDEX = 0xA5 */

    if ((NVM_INTFLAG & 1) == 0) {
        puts_uart("[FAIL] INTFLAG.READY not set after Erase Row!\r\n");
        while (1);
    }

    if (TEST_FLASH_PTR[0] != 0xFFFFFFFF) {
        puts_uart("[FAIL] Target row was not erased to 0xFFFFFFFF!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 5: Erase Row (ER 256B) Verified OK! (Target is 0xFFFFFFFF)\r\n");

    /* ----------------------------------------------------
     * Test 6: Write Page (WP) Command
     * ---------------------------------------------------- */
    TEST_FLASH_PTR[0] = 0x55667788;
    TEST_FLASH_PTR[1] = 0xAABBCCDD;

    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x04 | (0xA5 << 8); /* CMD = WP (0x04), CMDEX = 0xA5 */

    if ((NVM_INTFLAG & 1) == 0) {
        puts_uart("[FAIL] INTFLAG.READY not set after Write Page!\r\n");
        while (1);
    }

    if (TEST_FLASH_PTR[0] != 0x55667788 || TEST_FLASH_PTR[1] != 0xAABBCCDD) {
        puts_uart("[FAIL] Flash content mismatch after Write Page!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 6: Write Page (WP 64B) Verified OK! (Data committed to Flash)\r\n");

    /* ----------------------------------------------------
     * Test 7 (NC-38): CMDEX Key Guard (Silent No-Op)
     * ---------------------------------------------------- */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x02 | (0x00 << 8); /* CMD = ER, but CMDEX = 0x00 */

    if (TEST_FLASH_PTR[0] != 0x55667788) {
        puts_uart("[FAIL] NC-38: Flash was erased with invalid key!\r\n");
        while (1);
    }
    puts_uart("[PASS] NC-38: CMDEX Key Protection Enforced OK! (Invalid key is silent no-op)\r\n");

    /* ----------------------------------------------------
     * Test 8 (NC-39): Region Lock Protection (LR / UR)
     * ---------------------------------------------------- */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x40 | (0xA5 << 8); /* CMD = LR (0x40), CMDEX = 0xA5 */

    /* Attempt to erase locked region */
    NVM_CTRLA = 0x02 | (0xA5 << 8); /* CMD = ER */

    if ((NVM_STATUS & (1 << 3)) == 0) { /* LOCKE is bit 3 in STATUS */
        puts_uart("[FAIL] NC-39: STATUS.LOCKE was not asserted on locked erase!\r\n");
        while (1);
    }
    if ((NVM_INTFLAG & (1 << 1)) == 0) { /* ERROR is bit 1 in INTFLAG */
        puts_uart("[FAIL] NC-39: INTFLAG.ERROR was not asserted on locked erase!\r\n");
        while (1);
    }

    /* Data must still be intact */
    if (TEST_FLASH_PTR[0] != 0x55667788) {
        puts_uart("[FAIL] NC-39: Flash was erased in locked region!\r\n");
        while (1);
    }

    /* Unlock region back */
    NVM_CTRLA = 0x41 | (0xA5 << 8); /* CMD = UR (0x41), CMDEX = 0xA5 */
    puts_uart("[PASS] NC-39: Region Lock Protection Enforced OK! (LOCKE/ERROR asserted, data safe)\r\n");

    puts_uart("\r\n[PASS] SPRINT-5 COMPLETE: NVMCTRL v1 FLASH CONTROLLER 100% QUALIFIED!\r\n");

    while (1) {
        __asm__ volatile ("wfi");
    }
}

extern void Reset_Handler(void);

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* SP: 0x20000000 + 32KB */
    Reset_Handler,
};
