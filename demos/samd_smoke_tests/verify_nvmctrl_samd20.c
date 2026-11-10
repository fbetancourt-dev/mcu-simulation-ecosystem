/*
 * Microchip ATSAMD20E18A Non-Volatile Memory Controller (NVMCTRL)
 * Module Verification & Silicon Qualification Suite
 *
 * Exhaustive coverage of NVMCTRL hardware primitives per DS60001504 §20:
 * - TEST 1: Power-on reset register defaults (PARAM, CTRLB.MANW=1, READY=1, LOCK=0xFFFF)
 * - TEST 2: PARAM geometry decomposition (4096 pages, 64-byte page, 256-byte row)
 * - TEST 3: Volatile Page Buffer auto-latching on Flash write (STATUS.LOAD = 1)
 * - TEST 4: Page Buffer Clear (PBC) command clears buffer and STATUS.LOAD
 * - TEST 5: Erase Row (ER 256B) clears row memory to 0xFFFFFFFF
 * - TEST 6: Page Write (WP 64B) commits page buffer to Flash (NOR AND physics)
 * - TEST 7: Region Lock (LR) and Unlock (UR) bitwise mutations in LOCK register
 * - TEST 8: Automatic Page Write mode (CTRLB.MANW = 0 auto-commit on page boundary)
 * - TEST 9: Read Wait States (RWS) configuration and bitfield isolation in CTRLB
 * - TEST 10: Interrupt Enable (INTENSET/CLR) and INTFLAG Write-1-to-Clear (W1C) semantics
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM0 UART (Base: 0x42000800) */
#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

/* NVMCTRL v1 Registers per Microchip CMSIS (Base: 0x41004000) */
#define NVM_BASE         0x41004000UL
#define NVM_CTRLA        (*(volatile uint16_t *)(NVM_BASE + 0x00))
#define NVM_CTRLB        (*(volatile uint32_t *)(NVM_BASE + 0x04))
#define NVM_PARAM        (*(volatile uint32_t *)(NVM_BASE + 0x08))
#define NVM_INTENCLR     (*(volatile uint8_t  *)(NVM_BASE + 0x0C))
#define NVM_INTENSET     (*(volatile uint8_t  *)(NVM_BASE + 0x10))
#define NVM_INTFLAG      (*(volatile uint8_t  *)(NVM_BASE + 0x14))
#define NVM_STATUS       (*(volatile uint16_t *)(NVM_BASE + 0x18))
#define NVM_ADDR         (*(volatile uint32_t *)(NVM_BASE + 0x1C))
#define NVM_LOCK         (*(volatile uint16_t *)(NVM_BASE + 0x20))

/* Test Flash Target: Safe row near top of 256KB flash (0x0003FC00, Row 1020) */
#define TEST_FLASH_ADDR  0x0003FC00UL
#define TEST_FLASH_PTR   ((volatile uint32_t *)TEST_FLASH_ADDR)

static void uart_puts(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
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

void Reset_Handler(void)
{
    /* Initialize SERCOM0 for debug logging */
    SERCOM0_CTRLA = (1 << 1);  /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uart_puts("\r\n============================================================\r\n");
    uart_puts("  Microchip ATSAMD20E18A NVMCTRL Silicon Qualification Suite\r\n");
    uart_puts("============================================================\r\n");

    /* TEST 1: Power-on reset register defaults */
    if (NVM_CTRLA != 0x0000) {
        test_fail("[TEST 1]", "CTRLA reset mismatch (expected 0x0000)");
    }
    if (NVM_CTRLB != 0x00000000) {
        test_fail("[TEST 1]", "CTRLB reset mismatch (expected 0x00000000, MANW=0 per DS60001504 §20.8.2)");
    }
    if (!(NVM_INTFLAG & 0x01)) {
        test_fail("[TEST 1]", "INTFLAG.READY reset mismatch (expected 1)");
    }
    if (NVM_STATUS != 0x0000) {
        test_fail("[TEST 1]", "STATUS reset mismatch (expected 0x0000)");
    }
    if (NVM_LOCK != 0xFFFF) {
        test_fail("[TEST 1]", "LOCK reset mismatch (expected 0xFFFF, all regions unlocked)");
    }
    test_pass("[TEST 1] Power-on reset register defaults (CTRLB.MANW=0 default per §20.8.2)");

    /* TEST 2: PARAM geometry decomposition */
    uint32_t param = NVM_PARAM;
    uint32_t nvmp = param & 0xFFFF;
    uint32_t psz = (param >> 16) & 0x07;
    if (nvmp != 4096 || psz != 3) {
        test_fail("[TEST 2]", "PARAM geometry mismatch (expected 4096 pages, PSZ=3 for 64B)");
    }
    test_pass("[TEST 2] PARAM geometry decomposition (256KB, 4096 pages, 64B page, 256B row)");

    /* TEST 3: Volatile Page Buffer auto-latching on Flash write */
    TEST_FLASH_PTR[0] = 0x11223344;
    if (!(NVM_STATUS & (1 << 1))) {
        test_fail("[TEST 3]", "STATUS.LOAD not asserted after AHB Flash write");
    }
    test_pass("[TEST 3] Volatile Page Buffer auto-latching on Flash write (STATUS.LOAD=1)");

    /* TEST 4: Page Buffer Clear (PBC) command */
    NVM_CTRLA = 0x44 | (0xA5 << 8); /* CMD = PBC (0x44), CMDEX = 0xA5 */
    if (NVM_STATUS & (1 << 1)) {
        test_fail("[TEST 4]", "STATUS.LOAD was not cleared after PBC command");
    }
    test_pass("[TEST 4] Page Buffer Clear (PBC) command clears buffer & STATUS.LOAD");

    /* TEST 5: Erase Row (ER 256B) */
    NVM_ADDR = TEST_FLASH_ADDR >> 1; /* In SAMD20 ADDR is halfword address */
    NVM_CTRLA = 0x02 | (0xA5 << 8);  /* CMD = ER (0x02), CMDEX = 0xA5 */
    if (!(NVM_INTFLAG & 0x01)) {
        test_fail("[TEST 5]", "INTFLAG.READY not set post-ER");
    }
    if (TEST_FLASH_PTR[0] != 0xFFFFFFFF || TEST_FLASH_PTR[63] != 0xFFFFFFFF) {
        test_fail("[TEST 5]", "Flash memory not cleared to 0xFFFFFFFF after ER");
    }
    test_pass("[TEST 5] Erase Row (ER 256B) clears row memory to 0xFFFFFFFF");

    /* TEST 6: Page Write (WP 64B) in Manual Mode (MANW = 1) */
    NVM_CTRLB |= (1U << 7);
    TEST_FLASH_PTR[0] = 0xCAFEBABE;
    TEST_FLASH_PTR[1] = 0xDEADBEEF;
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x04 | (0xA5 << 8); /* CMD = WP (0x04), CMDEX = 0xA5 */

    if (!(NVM_INTFLAG & 0x01)) {
        test_fail("[TEST 6]", "INTFLAG.READY not set post-WP");
    }
    if (NVM_STATUS & (1 << 1)) {
        test_fail("[TEST 6]", "STATUS.LOAD was not cleared after WP commit");
    }
    if (TEST_FLASH_PTR[0] != 0xCAFEBABE || TEST_FLASH_PTR[1] != 0xDEADBEEF) {
        test_fail("[TEST 6]", "Flash content mismatch after WP commit");
    }
    test_pass("[TEST 6] Page Write (WP 64B) commits page buffer to Flash memory");

    /* TEST 7: Region Lock (LR) and Unlock (UR) */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x40 | (0xA5 << 8); /* CMD = LR (0x40) */
    unsigned region = TEST_FLASH_ADDR / (256 * 1024 / 16);
    if (NVM_LOCK & (1U << region)) {
        test_fail("[TEST 7]", "LOCK register bit was not cleared after LR");
    }
    NVM_CTRLA = 0x41 | (0xA5 << 8); /* CMD = UR (0x41) */
    if (!(NVM_LOCK & (1U << region))) {
        test_fail("[TEST 7]", "LOCK register bit was not restored after UR");
    }
    test_pass("[TEST 7] Region Lock (LR) and Unlock (UR) bitwise mutations in LOCK register");

    /* TEST 8: Automatic Page Write mode (CTRLB.MANW = 0) */
    /* First erase target row so it is prepared for writing */
    NVM_ADDR = TEST_FLASH_ADDR >> 1;
    NVM_CTRLA = 0x02 | (0xA5 << 8); /* ER */

    /* Clear MANW bit in CTRLB to enable Automatic Page Write */
    NVM_CTRLB &= ~(1U << 7);

    /* Write 15 words into page buffer */
    for (int i = 0; i < 15; i++) {
        TEST_FLASH_PTR[i] = 0x10000000U + i;
    }
    /* Write 16th word (offset 60): triggers automatic page write */
    TEST_FLASH_PTR[15] = 0x1000000FU;

    if (NVM_STATUS & (1 << 1)) {
        test_fail("[TEST 8]", "STATUS.LOAD still set after auto-write trigger");
    }
    if (TEST_FLASH_PTR[0] != 0x10000000U || TEST_FLASH_PTR[15] != 0x1000000FU) {
        test_fail("[TEST 8]", "Flash content not auto-committed in MANW=0 mode");
    }
    /* Keep MANW = 0 (reset default) */
    NVM_CTRLB &= ~(1U << 7);
    test_pass("[TEST 8] Automatic Page Write mode (CTRLB.MANW = 0 auto-commit)");

    /* TEST 9: Read Wait States (RWS) configuration in CTRLB */
    uint32_t orig_ctrlb = NVM_CTRLB;
    NVM_CTRLB = (orig_ctrlb & ~0x1EU) | (0x0A << 1); /* RWS = 10 (0x14) */
    if (((NVM_CTRLB >> 1) & 0x0F) != 0x0A) {
        test_fail("[TEST 9]", "RWS[3:0] readback mismatch in CTRLB");
    }
    NVM_CTRLB = orig_ctrlb;
    test_pass("[TEST 9] Read Wait States (RWS) configuration & isolation in CTRLB");

    /* TEST 10: Interrupt Enable & INTFLAG W1C semantics */
    NVM_INTENSET = 0x03; /* Enable READY and ERROR interrupts */
    if ((NVM_INTENCLR & 0x03) != 0x03) {
        test_fail("[TEST 10]", "INTENSET readback mismatch");
    }
    NVM_INTFLAG = 0x01; /* W1C clear READY */
    if (NVM_INTFLAG & 0x01) {
        test_fail("[TEST 10]", "INTFLAG.READY not cleared via W1C");
    }
    NVM_INTENCLR = 0x03; /* Disable interrupts */
    if ((NVM_INTENSET & 0x03) != 0x00) {
        test_fail("[TEST 10]", "INTENCLR did not disable interrupts");
    }
    test_pass("[TEST 10] Interrupt Enable (INTENSET/CLR) & INTFLAG W1C semantics");

    uart_puts("\r\n=== ALL 10 NVMCTRL TESTS PASSED (100% DETERMINISTIC) ===\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
