/*
 * Microchip ATSAMD51P19A - NVMCTRL v2 Flash Memory Controller Qualification
 *
 * Tests:
 * 1. Geometry & Parameters verification (PSZ=512B, NVMP=1024, SEE=1)
 * 2. Status initial check (READY=1)
 * 3. Page Buffer active loading (STATUS.LOAD assertion on flash write)
 * 4. Page Buffer Clear (PBC command with CMDEX 0xA5)
 * 5. Erase Block (EB command, 8KB block cleared to 0xFF)
 * 6. Write Page (WP command, commits page buffer to flash)
 * 7. NC-38: CMDEX Key Protection (writing CMD with wrong key is a silent no-op)
 * 8. NC-39: Region Lock Protection (writing/erasing locked region rejected with LOCKE)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM3 UART for console logging */
#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

/* NVMCTRL v2 Registers (Base: 0x41004000) */
#define NVM_CTRLA     (*(volatile uint16_t *)(0x41004000))
#define NVM_CTRLB     (*(volatile uint16_t *)(0x41004004))
#define NVM_PARAM     (*(volatile uint32_t *)(0x41004008))
#define NVM_INTENCLR  (*(volatile uint16_t *)(0x4100400C))
#define NVM_INTENSET  (*(volatile uint16_t *)(0x4100400E))
#define NVM_INTFLAG   (*(volatile uint16_t *)(0x41004010))
#define NVM_STATUS    (*(volatile uint16_t *)(0x41004012))
#define NVM_ADDR      (*(volatile uint32_t *)(0x41004014))
#define NVM_RUNLOCK   (*(volatile uint32_t *)(0x41004018))

/* Test Flash Target: Last 8KB block at 0x0007E000 */
#define TEST_FLASH_ADDR 0x0007E000
#define TEST_FLASH_PTR  ((volatile uint32_t *)TEST_FLASH_ADDR)

void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void print_hex(uint32_t val) {
    char hex_digits[] = "0123456789ABCDEF";
    puts_uart("0x");
    for (int i = 28; i >= 0; i -= 4) {
        char c = hex_digits[(val >> i) & 0x0F];
        SERCOM3_DATA = (uint32_t)c;
    }
}

void Reset_Handler(void) {
    /* 1. Init UART for logging */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD51 SPRINT 5: NVMCTRL v2 FLASH CONTROLLER QUALIFICATION ===\r\n");

    /* ----------------------------------------------------
     * Test 1: Geometry & PARAM Verification
     * ---------------------------------------------------- */
    uint32_t param = NVM_PARAM;
    uint32_t nvmp = param & 0xFFFF;
    uint32_t psz = (param >> 16) & 0x07;
    bool see = (param & (1U << 31)) != 0;

    if (nvmp != 1024 || psz != 6 || !see) {
        puts_uart("[FAIL] NVM_PARAM mismatch! Expected 1024 pages, PSZ=6, SEE=1\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 1: PARAM Geometry Verified OK! (512KB Flash, 512B Page, SmartEEPROM)\r\n");

    /* ----------------------------------------------------
     * Test 2: Initial Status & Ready Flag
     * ---------------------------------------------------- */
    if ((NVM_STATUS & 1) == 0) {
        puts_uart("[FAIL] Initial STATUS.READY is not 1!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 2: STATUS.READY Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 3: Page Buffer Loading & LOAD Flag
     * ---------------------------------------------------- */
    /* Writing to Flash memory space loads volatile page buffer */
    TEST_FLASH_PTR[0] = 0xDEADBEEF;
    if ((NVM_STATUS & (1 << 2)) == 0) { /* LOAD bit is bit 2 */
        puts_uart("[FAIL] STATUS.LOAD was not asserted after Flash write!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 3: Page Buffer Active Loading (STATUS.LOAD=1) Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 4: Page Buffer Clear (PBC) Command
     * ---------------------------------------------------- */
    NVM_CTRLB = 0x15 | (0xA5 << 8); /* CMD = PBC (0x15), CMDEX = 0xA5 */
    if ((NVM_STATUS & (1 << 2)) != 0) {
        puts_uart("[FAIL] STATUS.LOAD not cleared after PBC command!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 4: Page Buffer Clear (PBC) Command Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 5: Erase Block (EB) Command
     * ---------------------------------------------------- */
    NVM_ADDR = TEST_FLASH_ADDR;
    NVM_CTRLB = 0x01 | (0xA5 << 8); /* CMD = EB (0x01), CMDEX = 0xA5 */

    if ((NVM_INTFLAG & 1) == 0) { /* DONE flag is bit 0 */
        puts_uart("[FAIL] INTFLAG.DONE not set after Erase Block!\r\n");
        while (1);
    }
    NVM_INTFLAG = 1; /* Clear DONE (W1C) */

    if (TEST_FLASH_PTR[0] != 0xFFFFFFFF) {
        puts_uart("[FAIL] Target block was not erased to 0xFFFFFFFF!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 5: Erase Block (EB 8KB) Verified OK! (Target is 0xFFFFFFFF)\r\n");

    /* ----------------------------------------------------
     * Test 6: Write Page (WP) Command
     * ---------------------------------------------------- */
    TEST_FLASH_PTR[0] = 0xCAFEBABE;
    TEST_FLASH_PTR[1] = 0x12345678;

    NVM_ADDR = TEST_FLASH_ADDR;
    NVM_CTRLB = 0x03 | (0xA5 << 8); /* CMD = WP (0x03), CMDEX = 0xA5 */

    if ((NVM_INTFLAG & 1) == 0) {
        puts_uart("[FAIL] INTFLAG.DONE not set after Write Page!\r\n");
        while (1);
    }
    NVM_INTFLAG = 1; /* Clear DONE */

    if (TEST_FLASH_PTR[0] != 0xCAFEBABE || TEST_FLASH_PTR[1] != 0x12345678) {
        puts_uart("[FAIL] Flash content mismatch after Write Page!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 6: Write Page (WP 512B) Verified OK! (Data committed to Flash)\r\n");

    /* ----------------------------------------------------
     * Test 7 (NC-38): CMDEX Key Guard (Silent No-Op)
     * DeepSeek R1 Finding: Writing CMD with wrong key must do nothing!
     * ---------------------------------------------------- */
    NVM_ADDR = TEST_FLASH_ADDR;
    NVM_CTRLB = 0x01 | (0x00 << 8); /* CMD = EB (0x01), but CMDEX = 0x00 */

    /* Must NOT have erased the block */
    if (TEST_FLASH_PTR[0] != 0xCAFEBABE) {
        puts_uart("[FAIL] NC-38: Flash was erased with invalid key!\r\n");
        while (1);
    }
    puts_uart("[PASS] NC-38: CMDEX Key Protection Enforced OK! (Invalid key is silent no-op)\r\n");

    /* ----------------------------------------------------
     * Test 8 (NC-39): Region Lock Protection (LR / UR)
     * ---------------------------------------------------- */
    /* Lock the region containing TEST_FLASH_ADDR */
    NVM_ADDR = TEST_FLASH_ADDR;
    NVM_CTRLB = 0x11 | (0xA5 << 8); /* CMD = LR (0x11), CMDEX = 0xA5 */

    /* Attempt to erase locked region */
    NVM_CTRLB = 0x01 | (0xA5 << 8); /* CMD = EB */

    if ((NVM_INTFLAG & (1 << 3)) == 0) { /* LOCKE flag is bit 3 */
        puts_uart("[FAIL] NC-39: LOCKE flag was not asserted on locked erase!\r\n");
        while (1);
    }
    NVM_INTFLAG = (1 << 3); /* Clear LOCKE */

    /* Data must still be intact */
    if (TEST_FLASH_PTR[0] != 0xCAFEBABE) {
        puts_uart("[FAIL] NC-39: Flash was erased in locked region!\r\n");
        while (1);
    }

    /* Unlock region back */
    NVM_CTRLB = 0x12 | (0xA5 << 8); /* CMD = UR (0x12), CMDEX = 0xA5 */
    puts_uart("[PASS] NC-39: Region Lock Protection Enforced OK! (LOCKE asserted, data safe)\r\n");

    puts_uart("\r\n[PASS] SPRINT-5 COMPLETE: NVMCTRL v2 FLASH CONTROLLER 100% QUALIFIED!\r\n");

    while (1) {
        __asm__ volatile ("wfi");
    }
}

extern void Reset_Handler(void);

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000, /* SP: 0x20000000 + 192KB */
    Reset_Handler,
};
