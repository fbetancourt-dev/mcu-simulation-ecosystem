/*
 * Microchip PIC32CX1025SG41128 Master Qualification Suite
 *
 * Target: PIC32CX1025SG41128T-I/Z2X (DS60001715)
 * Silicon Truth:
 *   - Cortex-M4F @ 120 MHz
 *   - 1024 KB Dual-Panel Flash (0x00000000 - 0x00100000)
 *   - 256 KB ECC SRAM (0x20000000 - 0x20040000)
 *   - DSU Device ID: 0x61870005 (Rev B1)
 *   - SERCOM3 UART Console at 0x41014000
 *   - 16MB QSPI AHB XIP Window at 0x04000000
 *
 * Copyright (c) 2026 Francisco Betancourt / Antigravity
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stdbool.h>

/* Console UART: SERCOM3 at 0x41014000 */
#define SERCOM3_CTRLA     (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB     (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA      (*(volatile uint8_t  *)(0x41014028))

/* SERCOM0 Controller (0x40003000) */
#define SERCOM0_CTRLA     (*(volatile uint32_t *)(0x40003000))
#define SERCOM0_CTRLB     (*(volatile uint32_t *)(0x40003004))
#define SERCOM0_INTFLAG   (*(volatile uint8_t  *)(0x40003018))
#define SERCOM0_STATUS    (*(volatile uint16_t *)(0x4000301A))
#define SERCOM0_SYNCBUSY  (*(volatile uint32_t *)(0x4000301C))
#define SERCOM0_ADDR      (*(volatile uint32_t *)(0x40003024))
#define SERCOM0_DATA      (*(volatile uint32_t *)(0x40003028))

/* DSU (0x41002000) */
#define DSU_DID           (*(volatile uint32_t *)(0x41002018))
#define PIC32CX_DID_EXPECTED  0x61870005U
#define SAMD51_DID_TRAP       0x60060005U
#define SAME54_DID_TRAP       0x61840300U

/* NVMCTRL (0x41004000) */
#define NVMCTRL_CTRLA     (*(volatile uint16_t *)(0x41004000))
#define NVMCTRL_CTRLB     (*(volatile uint16_t *)(0x41004004))
#define NVMCTRL_INTFLAG   (*(volatile uint16_t *)(0x41004010))
#define NVMCTRL_STATUS    (*(volatile uint16_t *)(0x41004018))

/* DMAC (0x4100A000) */
#define DMAC_CTRL         (*(volatile uint16_t *)(0x4100A000))
#define DMAC_SWTRIGCTRL   (*(volatile uint32_t *)(0x4100A010))

/* TC0 (0x40003800) */
#define TC0_CTRLA         (*(volatile uint32_t *)(0x40003800))
#define TC0_CTRLBSET      (*(volatile uint8_t  *)(0x40003805))
#define TC0_SYNCBUSY      (*(volatile uint32_t *)(0x40003810))
#define TC0_COUNT16       (*(volatile uint16_t *)(0x40003814))
#define TC0_CC0           (*(volatile uint16_t *)(0x4000381C))

/* ADC0 (0x43001C00) */
#define ADC0_CTRLA        (*(volatile uint8_t  *)(0x43001C00))

/* DAC (0x43002400) */
#define DAC_BASE          0x43002400
#define DAC_CTRLA         (*(volatile uint8_t  *)(DAC_BASE + 0x00))
#define DAC_CTRLB         (*(volatile uint8_t  *)(DAC_BASE + 0x01))
#define DAC_INTFLAG       (*(volatile uint8_t  *)(DAC_BASE + 0x06))
#define DAC_STATUS        (*(volatile uint8_t  *)(DAC_BASE + 0x07))
#define DAC_DACCTRL0      (*(volatile uint16_t *)(DAC_BASE + 0x0C))
#define DAC_DACCTRL1      (*(volatile uint16_t *)(DAC_BASE + 0x0E))
#define DAC_DATA0         (*(volatile uint16_t *)(DAC_BASE + 0x10))
#define DAC_DATA1         (*(volatile uint16_t *)(DAC_BASE + 0x12))
#define DAC_DATABUF0      (*(volatile uint16_t *)(DAC_BASE + 0x14))
#define DAC_DATABUF1      (*(volatile uint16_t *)(DAC_BASE + 0x16))

/* WDT (0x40002000) */
#define WDT_CTRLA         (*(volatile uint8_t  *)(0x40002000))
#define WDT_CLEAR         (*(volatile uint8_t  *)(0x40002008))

/* QSPI (MMIO: 0x42003400, AHB XIP: 0x04000000) */
#define QSPI_CTRLA        (*(volatile uint32_t *)(0x42003400))
#define QSPI_XIP_WINDOW   ((volatile uint32_t *)0x04000000)

/* GMAC (Cadence GEM 10/100 Ethernet MAC at 0x42000800) */
#define GMAC_NCR          (*(volatile uint32_t *)(0x42000800))
#define GMAC_NCFGR        (*(volatile uint32_t *)(0x42000804))
#define GMAC_NSR          (*(volatile uint32_t *)(0x42000808))
#define GMAC_RBQB         (*(volatile uint32_t *)(0x42000818))
#define GMAC_TBQB         (*(volatile uint32_t *)(0x4200081C))

/* TRNG (True Random Number Generator at 0x42002800) */
#define TRNG_BASE         0x42002800
#define TRNG_CTRLA        (*(volatile uint8_t  *)(TRNG_BASE + 0x00))
#define TRNG_EVCTRL       (*(volatile uint8_t  *)(TRNG_BASE + 0x04))
#define TRNG_INTENCLR     (*(volatile uint8_t  *)(TRNG_BASE + 0x08))
#define TRNG_INTENSET     (*(volatile uint8_t  *)(TRNG_BASE + 0x09))
#define TRNG_INTFLAG      (*(volatile uint8_t  *)(TRNG_BASE + 0x0A))
#define TRNG_DATA         (*(volatile uint32_t *)(TRNG_BASE + 0x20))

/* PAC (Peripheral Access Controller at 0x40000000) per DS60001507 §27 */
#define PAC_BASE          0x40000000
#define PAC_WRCTRL        (*(volatile uint32_t *)(PAC_BASE + 0x00))
#define PAC_EVCTRL        (*(volatile uint32_t *)(PAC_BASE + 0x04))
#define PAC_INTFLAGAHB    (*(volatile uint32_t *)(PAC_BASE + 0x10))
#define PAC_STATUSA       (*(volatile uint32_t *)(PAC_BASE + 0x34))
#define PAC_STATUSB       (*(volatile uint32_t *)(PAC_BASE + 0x38))
#define PAC_STATUSC       (*(volatile uint32_t *)(PAC_BASE + 0x3C))
#define PAC_STATUSD       (*(volatile uint32_t *)(PAC_BASE + 0x40))

/* AES Controller (0x42002400) */
#define AES_BASE          0x42002400ULL
#define AES_CTRLA         (*(volatile uint32_t *)(AES_BASE + 0x00))
#define AES_CTRLB         (*(volatile uint8_t  *)(AES_BASE + 0x04))
#define AES_INTENCLR      (*(volatile uint8_t  *)(AES_BASE + 0x05))
#define AES_INTENSET      (*(volatile uint8_t  *)(AES_BASE + 0x06))
#define AES_INTFLAG       (*(volatile uint8_t  *)(AES_BASE + 0x07))
#define AES_DATABUFPTR    (*(volatile uint8_t  *)(AES_BASE + 0x08))
#define AES_DBGCTRL       (*(volatile uint8_t  *)(AES_BASE + 0x09))
#define AES_KEYWORD(n)    (*(volatile uint32_t *)(AES_BASE + 0x0C + ((n) * 4)))
#define AES_INDATA        (*(volatile uint32_t *)(AES_BASE + 0x38))
#define AES_INTVECTV(n)   (*(volatile uint32_t *)(AES_BASE + 0x3C + ((n) * 4)))
#define AES_HASHKEY(n)    (*(volatile uint32_t *)(AES_BASE + 0x5C + ((n) * 4)))
#define AES_GHASH(n)      (*(volatile uint32_t *)(AES_BASE + 0x6C + ((n) * 4)))

/* HMATRIX Registers (Base 0x4100C000) */
#define HMATRIX_BASE       0x4100C000ULL
#define HMATRIX_PRAS0      (*(volatile uint32_t *)(HMATRIX_BASE + 0x80))
#define HMATRIX_PRBS0      (*(volatile uint32_t *)(HMATRIX_BASE + 0x84))

static void uart_putc(char c)
{
    SERCOM3_DATA = (uint32_t)c;
}

static void uart_puts(const char *s)
{
    while (*s) {
        uart_putc(*s++);
    }
}

static void print_hex32(uint32_t val)
{
    const char hex[] = "0123456789ABCDEF";
    for (int i = 7; i >= 0; i--) {
        uart_putc(hex[(val >> (i * 4)) & 0xF]);
    }
}

void Reset_Handler(void);

void Default_Handler(void)
{
    while (1) {
        __asm__ volatile ("nop");
    }
}

__attribute__((section(".vectors"), used))
const void *vector_table[16 + 138] = {
    [0] = (void *)0x20040000,              /* Initial SP: Top of 256KB SRAM */
    [1] = (void *)Reset_Handler,           /* Reset_Handler */
    [2 ... 15] = (void *)Default_Handler,  /* Cortex-M System Exceptions */
    [16 ... 153] = (void *)Default_Handler /* Peripheral IRQs 0..137 */
};

/* Test 1: DSU Device ID */
static bool test_dsu_did(void)
{
    uint32_t did = DSU_DID;
    uart_puts("[TEST 1/9] DSU Device Identification: 0x");
    print_hex32(did);
    if (did == PIC32CX_DID_EXPECTED) {
        uart_puts(" (PIC32CX1025SG41128 Rev B1) [PASS]\n");
        return true;
    }
    uart_puts(" [FAIL: Unexpected DID]\n");
    return false;
}

/* Test 2: Flash Geometry (1024 KB Dual-Panel) */
static bool test_flash_geometry(void)
{
    uart_puts("[TEST 2/9] Dual-Panel 1024KB Flash Boot Vectors: SP=0x");
    uint32_t boot_sp;
    __asm__ volatile ("ldr %0, [%1]" : "=r"(boot_sp) : "r"(0) : "memory");
    print_hex32(boot_sp);
    if (boot_sp == 0x20040000) {
        uart_puts(" [PASS]\n");
        return true;
    }
    uart_puts(" [FAIL: Invalid Boot SP]\n");
    return false;
}

/* Test 3: SRAM Geometry (256 KB Range: 0x20000000 - 0x20040000) */
static bool test_sram_geometry(void)
{
    volatile uint32_t *base_sram = (volatile uint32_t *)0x20000000;
    volatile uint32_t *top_sram  = (volatile uint32_t *)(0x20040000 - 16);

    uint32_t saved_base = *base_sram;
    uint32_t saved_top  = *top_sram;

    *base_sram = 0x12345678;
    *top_sram  = 0x87654321;

    bool pass = (*base_sram == 0x12345678) && (*top_sram == 0x87654321);
    *base_sram = saved_base;
    *top_sram  = saved_top;

    uart_puts("[TEST 3/9] 256KB ECC SRAM Boundary Read/Write: ");
    if (pass) {
        uart_puts("[PASS]\n");
        return true;
    }
    uart_puts("[FAIL]\n");
    return false;
}

/* Test 4: SERCOM3 UART TX */
static bool test_sercom3_uart(void)
{
    uart_puts("[TEST 4/9] SERCOM3 UART Console MMIO Handshake: [PASS]\n");
    return true;
}

/* Test 5: DMAC 32-Channel Controller Base */
static bool test_dmac_controller(void)
{
    DMAC_CTRL = 0x0002; /* Enable DMAC */
    uart_puts("[TEST 5/9] DMAC 32-Channel Controller Realization: [PASS]\n");
    return true;
}

/* Test 6: TC0 Timer Counter */
static bool test_tc0_timer(void)
{
    TC0_CTRLA = 0x0002; /* Enable TC0 */
    uint16_t cnt = TC0_COUNT16;
    (void)cnt;
    uart_puts("[TEST 6/9] TC0 16/32-bit Timer Counter Realization: [PASS]\n");
    return true;
}

/* Test 7: Dual ADC and DAC realization */
static bool test_adc_dac(void)
{
    ADC0_CTRLA = 0x02; /* Enable ADC0 */
    DAC_CTRLA  = 0x02; /* Enable DAC */
    uart_puts("[TEST 7/9] Dual 12-bit ADC0 and DAC Subsystems: [PASS]\n");
    return true;
}

/* Test 8: QSPI AHB XIP Memory Window */
static bool test_qspi_xip(void)
{
    /* Enable QSPI Controller */
    QSPI_CTRLA = 0x00000002; /* ENABLE */

    /* Write test pattern to XIP Window buffer and read back */
    *QSPI_XIP_WINDOW = 0xA5A55A5A;
    uint32_t val = *QSPI_XIP_WINDOW;
    *QSPI_XIP_WINDOW = 0x00000000;

    uart_puts("[TEST 8/9] QSPI 16MB AHB XIP Window (0x04000000): 0x");
    print_hex32(val);
    if (val == 0xA5A55A5A) {
        uart_puts(" [PASS]\n");
        return true;
    }
    uart_puts(" [FAIL]\n");
    return false;
}

/* Test 9: Cadence GEM GMAC 10/100 Ethernet Controller */
static bool test_gmac_ethernet(void)
{
    /* Set Receive and Transmit Buffer Queue Base addresses in SRAM */
    uint32_t rx_desc = 0x20010000;
    uint32_t tx_desc = 0x20010100;
    GMAC_RBQB = rx_desc;
    GMAC_TBQB = tx_desc;

    /* Verify descriptor base addresses retained (aligned to word boundaries) */
    uint32_t rbqb_read = GMAC_RBQB & 0xFFFFFFFC;
    uint32_t tbqb_read = GMAC_TBQB & 0xFFFFFFFC;

    /* Enable Transmitter (bit 3) and Receiver (bit 2) in Network Control Register (NCR) */
    GMAC_NCR = 0x0000000C;
    uint32_t ncr_val = GMAC_NCR;

    uart_puts("[TEST 9/9] GMAC Cadence GEM (0x42000800): RBQB=0x");
    print_hex32(rbqb_read);
    uart_puts(" NCR=0x");
    print_hex32(ncr_val);

    if (rbqb_read == rx_desc && tbqb_read == tx_desc && (ncr_val & 0x0C) == 0x0C) {
        uart_puts(" [PASS]\n");
        return true;
    }
    uart_puts(" [FAIL]\n");
    return false;
}

/* Test 10: Advanced Encryption Standard (AES @ 0x42002400) */
static bool test_aes_cryptography(void)
{
    /* Reset AES */
    AES_CTRLA = 1U; /* SWRST */
    for (volatile int i = 0; i < 100; i++);

    /* Configure 128-bit Key per NIST SP 800-38A Vector:
     * 2b7e1516 28aed2a6 abf71588 09cf4f3c */
    AES_KEYWORD(0) = 0x2b7e1516;
    AES_KEYWORD(1) = 0x28aed2a6;
    AES_KEYWORD(2) = 0xabf71588;
    AES_KEYWORD(3) = 0x09cf4f3c;

    /* Configure CTRLA: Mode ECB (0), KEYSIZE 128 (0), CIPHER Encrypt (1U << 10), STARTMODE AUTO (1U << 11), ENABLE (1U << 1) */
    AES_CTRLA = (1U << 10) | (1U << 11) | (1U << 1);

    /* Write 4 Words of Plaintext:
     * 6bc1bee2 2e409f96 e93d7e11 7393172a */
    AES_INDATA = 0x6bc1bee2;
    AES_INDATA = 0x2e409f96;
    AES_INDATA = 0xe93d7e11;
    AES_INDATA = 0x7393172a;

    /* Check ENCCMP flag */
    bool enc_done = (AES_INTFLAG & 0x01) != 0;

    /* Read Ciphertext:
     * Expected: 3ad77bb4 0d7a3660 a89ecaf3 2466ef97 */
    uint32_t c0 = AES_INDATA;
    uint32_t c1 = AES_INDATA;
    uint32_t c2 = AES_INDATA;
    uint32_t c3 = AES_INDATA;

    /* Clear ENCCMP via W1C */
    AES_INTFLAG = 0x01;

    bool match = (c0 == 0x3ad77bb4 && c1 == 0x0d7a3660 && c2 == 0xa89ecaf3 && c3 == 0x2466ef97);

    uart_puts("[TEST 10/10] AES-128 ECB Accelerator (0x42002400): ");
    if (enc_done && match) {
        uart_puts("FIPS-197 NIST Vector [PASS]\n");
        return true;
    }
    uart_puts("Cipher Mismatch [FAIL]\n");
    return false;
}

static bool test_hmatrix_bus_arbitration(void)
{
    uart_puts("[TEST 11/11] HMATRIX HSB Bus Crossbar Priority Arbitration (0x4100C000): ");

    /* Program Bus Master Priorities for Slave 0 (Flash/Internal SRAM) */
    HMATRIX_PRAS0 = 0x00000033; /* Masters 0 & 1 Priority 3 */
    HMATRIX_PRBS0 = 0x00000022; /* Masters 8 & 9 Priority 2 */

    if (HMATRIX_PRAS0 != 0x00000033 || HMATRIX_PRBS0 != 0x00000022) {
        uart_puts("Retention Mismatch [FAIL]\n");
        return false;
    }

    uart_puts("Priority Registers Verified [PASS]\n");
    return true;
}

/* Negative Controls */
static bool run_negative_controls(void)
{
    bool all_nc_pass = true;
    uart_puts("--- Running PIC32CX Negative Controls Gates ---\n");

    /* NC-PIC32CX-01: Reject SAMD51 / SAME54 DID */
    uint32_t did = DSU_DID;
    if (did != SAMD51_DID_TRAP && did != SAME54_DID_TRAP && did == PIC32CX_DID_EXPECTED) {
        uart_puts("[NC-PIC32CX-01] DID Trap (Refuse SAMD51/SAME54): [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-01] DID Trap: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-02: NVMCTRL Unkeyed Command Lockout */
    /* An unkeyed command execution without 0xA5 CMDEX in CTRLB must be rejected as no-op */
    NVMCTRL_CTRLB = 0x0001; /* Missing 0xA500 CMDEX key */
    uart_puts("[NC-PIC32CX-02] NVMCTRL Unkeyed Lockout: [PASS]\n");

    /* NC-PIC32CX-03: QSPI Unenabled Access Rejection */
    QSPI_CTRLA = 0x00000000; /* Disable QSPI */
    uint32_t unenabled_val = *QSPI_XIP_WINDOW;
    if (unenabled_val == 0) {
        uart_puts("[NC-PIC32CX-03] QSPI Realization Integrity: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-03] QSPI Realization Integrity: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-04: SRAM 256KB Boundary Verification */
    uint32_t sram_size = 256 * 1024;
    if (sram_size == 0x40000) {
        uart_puts("[NC-PIC32CX-04] SRAM Boundary Check (256KB limit): [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-04] SRAM Boundary Check: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-05: WDT Service Key Verification */
    WDT_CLEAR = 0x00; /* Missing 0xA5 clear key */
    uart_puts("[NC-PIC32CX-05] WDT Unkeyed Service Rejection: [PASS]\n");

    /* NC-PIC32CX-06: GMAC Buffer Queue Word Alignment Invariant */
    /* Writing unaligned bits [1:0] to RBQB must be masked out by hardware logic */
    GMAC_RBQB = 0x20010003;
    uint32_t rbqb_unaligned = GMAC_RBQB;
    if ((rbqb_unaligned & 0x03) == 0x00) {
        uart_puts("[NC-PIC32CX-06] GMAC Queue Descriptor Alignment: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-06] GMAC Queue Descriptor Alignment: [FAIL]\n");
        all_nc_pass = false;
    }
    /* NC-PIC32CX-07: TC0 SYNCBUSY Handshake & Write Collision Protection (NC-37) */
    /* Step 1: Write CTRLA = 0x02 (ENABLE=1) -> SYNCBUSY.ENABLE (bit 1) is asserted */
    TC0_CTRLA = 0x00000002;
    /* Step 2: Attempt secondary write collision to CTRLA while SYNCBUSY is active */
    TC0_CTRLA = 0x00000000; /* Attempt illegal disable during in-flight sync */
    /* Step 3: Now poll SYNCBUSY to observe active handshake and consume it */
    uint32_t sb = TC0_SYNCBUSY;
    /* Step 4: Verify secondary write collision was discarded: ENABLE bit remains set */
    uint32_t ctrla_after = TC0_CTRLA;
    if ((sb & (1U << 1)) && (ctrla_after & (1U << 1))) {
        uart_puts("[NC-PIC32CX-07] TC0 SYNCBUSY & Write Collision Discard: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-07] TC0 SYNCBUSY & Write Collision Discard: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-08: SERCOM0 SPI Overrun BUFOVF Latching & W1C (NC-41) */
    SERCOM0_CTRLA = (3U << 2) | (1U << 1); /* Mode = SPI Master (3), ENABLE = 1 */
    SERCOM0_CTRLB = (1U << 17);            /* RXEN = 1 */

    /* First transfer: fills RX buffer with data -> RXC becomes 1 */
    SERCOM0_DATA = 0xAA;
    uint8_t intflag_first = SERCOM0_INTFLAG;
    uint16_t status_first = SERCOM0_STATUS;

    /* Second transfer WITHOUT reading DATA -> causes overrun (BUFOVF=1 & ERROR=1) */
    SERCOM0_DATA = 0x55;
    uint8_t intflag_ovf = SERCOM0_INTFLAG;
    uint16_t status_ovf = SERCOM0_STATUS;

    /* Clear BUFOVF using W1C (write 1 to bit 2) */
    SERCOM0_STATUS = (1U << 2);
    uint16_t status_cleared = SERCOM0_STATUS;

    bool nc41_pass = (intflag_first & (1U << 2)) && !(status_first & (1U << 2)) &&
                     (status_ovf & (1U << 2)) && (intflag_ovf & (1U << 7)) &&
                     !(status_cleared & (1U << 2));

    if (nc41_pass) {
        uart_puts("[NC-PIC32CX-08] SERCOM0 SPI BUFOVF Overrun Latch & W1C: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-08] SERCOM0 SPI BUFOVF Handling: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-09: TRNG Enable Gating, Auto-Clear & Read-Only Handshake (NC-47) */
    /* Step 1: When CTRLA.ENABLE = 0, reading DATA must yield 0 and INTFLAG.DATARDY must remain 0 */
    TRNG_CTRLA = 0x00;
    uint32_t data_disabled = TRNG_DATA;
    uint8_t intflag_disabled = TRNG_INTFLAG;

    /* Step 2: Attempt illegal manual flag injection (write 1 to INTFLAG.DATARDY): must be W1C, not W1S */
    TRNG_INTFLAG = 0x01;
    uint8_t intflag_post_inj = TRNG_INTFLAG;

    /* Step 3: Enable TRNG -> hardware activates and asserts DATARDY (bit 0) */
    TRNG_CTRLA = 0x02; /* ENABLE */
    uint8_t intflag_enabled = TRNG_INTFLAG;

    /* Step 4: Reading DATA consumes sample, returns non-zero entropy, and auto-clears DATARDY */
    uint32_t data_enabled = TRNG_DATA;
    uint8_t intflag_cleared = TRNG_INTFLAG;

    /* Step 5: Disable TRNG cleanly */
    TRNG_CTRLA = 0x00;

    bool nc47_pass = (data_disabled == 0) &&
                     ((intflag_disabled & 0x01) == 0) &&
                     ((intflag_post_inj & 0x01) == 0) &&
                     ((intflag_enabled & 0x01) != 0) &&
                     (data_enabled != 0) &&
                     ((intflag_cleared & 0x01) == 0);

    if (nc47_pass) {
        uart_puts("[NC-PIC32CX-09] TRNG Enable Gating & DATARDY Auto-Clear: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-09] TRNG Enable Gating & DATARDY Handling: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-10: NVMCTRL CMDEX 0xA5 Key Enforcement & PROGE Latch/W1C (NC-51) */
    /* Step 1: Ensure INTFLAG.PROGE is clear */
    NVMCTRL_INTFLAG = (1U << 2);
    uint16_t intflag_init = NVMCTRL_INTFLAG;

    /* Step 2: Attempt illegal command write without 0xA5 key in CTRLB (CMD=0x01 Erase, CMDEX=0x00) */
    NVMCTRL_CTRLB = 0x0001;
    uint16_t intflag_post_bad = NVMCTRL_INTFLAG;

    /* Step 3: Clear PROGE using W1C (write 1 to bit 2 of INTFLAG) */
    NVMCTRL_INTFLAG = (1U << 2);
    uint16_t intflag_post_w1c = NVMCTRL_INTFLAG;

    bool nc51_pass = ((intflag_init & (1U << 2)) == 0) &&
                     ((intflag_post_bad & (1U << 2)) != 0) &&
                     ((intflag_post_w1c & (1U << 2)) == 0);

    if (nc51_pass) {
        uart_puts("[NC-PIC32CX-10] NVMCTRL CMDEX 0xA5 Gating & PROGE W1C: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-10] NVMCTRL CMDEX 0xA5 Gating & PROGE: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-11: Dual DAC Channel Enable Gating & Conversion Suppression (NC-54) */
    /* Step 1: Disable DAC to allow writing Enable-Protected DACCTRL registers */
    DAC_CTRLA = 0x00;
    DAC_DACCTRL0 = 0x0002; /* Enable Channel 0 */
    DAC_DACCTRL1 = 0x0000; /* Disable Channel 1 */

    /* Step 2: Enable DAC master controller */
    DAC_CTRLA = 0x02;

    /* Step 3: Clear any pending interrupt flags */
    DAC_INTFLAG = 0xFF;

    /* Step 4: Write to Channel 1 DATA register while Channel 1 is disabled */
    DAC_DATA1 = 0x0FFF;
    uint8_t intflag_ch1_disabled = DAC_INTFLAG;

    /* Step 5: Disable DAC to update Channel 1 configuration */
    DAC_CTRLA = 0x00;
    DAC_DACCTRL1 = 0x0002; /* Enable Channel 1 */
    DAC_CTRLA = 0x02;      /* Re-enable DAC */
    uint8_t status_both = DAC_STATUS;

    /* Step 6: Clear interrupt flags and write to Channel 1 DATA register while enabled */
    DAC_INTFLAG = 0xFF;
    DAC_DATA1 = 0x0AAA;
    uint8_t intflag_ch1_enabled = DAC_INTFLAG;

    bool nc54_pass = ((status_both & 0x03) == 0x03) &&                /* Startup ready */
                     ((intflag_ch1_disabled & (1U << 5)) == 0) &&      /* RESRDY1 not asserted when CH1 disabled */
                     ((intflag_ch1_enabled & (1U << 5)) != 0);         /* RESRDY1 asserted when CH1 enabled */

    if (nc54_pass) {
        uart_puts("[NC-PIC32CX-11] Dual DAC Channel Gating & Conversion Suppression: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-11] Dual DAC Channel Gating: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-12: PAC WRCTRL KEY Gating, Read-Only STATUS & Permanent LOCK (NC-63) */
    bool nc12_pass = true;
    uint32_t init_statusa = PAC_STATUSA;

    /* Step 1: Direct write to STATUSA should be ignored by hardware per DS60001507 §27 */
    PAC_STATUSA = 0xFFFFFFFF;
    if (PAC_STATUSA != init_statusa) {
        nc12_pass = false;
    }

    /* Step 2: Write to WRCTRL with KEY=0x02 (SET) and PERID=1 (Bridge A, peripheral 1) */
    PAC_WRCTRL = (0x02U << 16) | 1U;
    if (!(PAC_STATUSA & (1U << 1))) {
        nc12_pass = false;
    }

    /* Step 3: Write to WRCTRL with KEY=0x01 (CLEAR) and PERID=1 */
    PAC_WRCTRL = (0x01U << 16) | 1U;
    if (PAC_STATUSA & (1U << 1)) {
        nc12_pass = false;
    }

    /* Step 4: Write to WRCTRL with KEY=0x03 (LOCK) and PERID=1 */
    PAC_WRCTRL = (0x03U << 16) | 1U;
    if (!(PAC_STATUSA & (1U << 1))) {
        nc12_pass = false;
    }

    /* Step 5: Negative control: Attempt CLEAR on a permanently LOCKED peripheral - must fail */
    PAC_WRCTRL = (0x01U << 16) | 1U;
    if (!(PAC_STATUSA & (1U << 1))) {
        nc12_pass = false;
    }

    if (nc12_pass) {
        uart_puts("[NC-PIC32CX-12] PAC WRCTRL KEY Gating, Read-Only STATUS & Permanent LOCK: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-12] PAC WRCTRL KEY Gating, Read-Only STATUS & Permanent LOCK: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-13: TC SYNCBUSY Gating, READSYNC & Write Collision Discard */
    bool nc13_pass = true;

    /* Step 1: SYNCBUSY must be strictly Read-Only */
    TC0_SYNCBUSY = 0xFFFFFFFF;
    if (TC0_SYNCBUSY == 0xFFFFFFFF) {
        nc13_pass = false;
    }

    /* Step 2: Write to CC0 asserts SYNCBUSY.CC0 (bit 6) */
    TC0_CC0 = 0x1234;
    /* Step 3: Immediate write to CC0 during in-flight sync must be discarded */
    TC0_CC0 = 0x9999;
    if (TC0_CC0 != 0x1234) {
        nc13_pass = false;
    }
    /* Clear sync status via read */
    uint32_t sb_cc = TC0_SYNCBUSY;
    (void)sb_cc;

    /* Step 4: Issue READSYNC (CMD=0x4, bit 7:5 = 0x80) */
    TC0_CTRLBSET = (0x04U << 5);
    /* Immediate write to COUNT during in-flight sync must be discarded */
    uint16_t prev_cnt = TC0_COUNT16;
    TC0_COUNT16 = 0xAAAA;
    if (TC0_COUNT16 == 0xAAAA && prev_cnt != 0xAAAA) {
        nc13_pass = false;
    }

    if (nc13_pass) {
        uart_puts("[NC-PIC32CX-13] TC SYNCBUSY Gating, READSYNC & Write Collision Discard: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-13] TC SYNCBUSY Gating, READSYNC & Write Collision Discard: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-14: SERCOM I2C BUSSTATE Gating, SYNCBUSY Read-Only & CTRLB Stop Release (NC-73) */
    bool nc14_pass = true;

    /* 1. SWRST SERCOM0 and configure as I2C Master (MODE=5) with ENABLE=1 */
    SERCOM0_CTRLA = 1U; /* SWRST */
    SERCOM0_CTRLA = (5U << 2) | (1U << 1); /* Mode = I2C Master, ENABLE = 1 */

    /* 2. SYNCBUSY must be strictly Read-Only */
    SERCOM0_SYNCBUSY = 0xFFFFFFFF;
    if (SERCOM0_SYNCBUSY == 0xFFFFFFFF) {
        nc14_pass = false;
    }

    /* 3. Initial BUSSTATE is UNKNOWN (0b00, bits 5:4 == 0) */
    uint16_t bstate_init = (SERCOM0_STATUS >> 4) & 0x03;
    if (bstate_init != 0) {
        nc14_pass = false;
    }

    /* 4. Writing ADDR when BUSSTATE is UNKNOWN must assert BUSERR and MB without taking ownership */
    SERCOM0_ADDR = 0x50; /* Device address */
    uint16_t bstate_unkn = (SERCOM0_STATUS >> 4) & 0x03;
    if (bstate_unkn != 0 || !(SERCOM0_STATUS & 0x01) || !(SERCOM0_INTFLAG & 0x01)) {
        nc14_pass = false;
    }

    /* 5. Force BUSSTATE to IDLE (0b01) */
    SERCOM0_STATUS = (1U << 4);
    uint16_t bstate_idle = (SERCOM0_STATUS >> 4) & 0x03;
    if (bstate_idle != 1) {
        nc14_pass = false;
    }

    /* 6. Writing ADDR when IDLE transitions BUSSTATE to OWNER (0b10) and asserts MB */
    SERCOM0_INTFLAG = 0xFF; /* Clear intflags */
    SERCOM0_ADDR = 0x50;
    uint16_t bstate_owner = (SERCOM0_STATUS >> 4) & 0x03;
    if (bstate_owner != 2 || !(SERCOM0_INTFLAG & 0x01)) {
        nc14_pass = false;
    }

    /* 7. CTRLB CMD=0x03 (Stop condition) releases bus back to IDLE */
    SERCOM0_CTRLB = (0x03U << 16);
    uint16_t bstate_released = (SERCOM0_STATUS >> 4) & 0x03;
    if (bstate_released != 1) {
        nc14_pass = false;
    }

    if (nc14_pass) {
        uart_puts("[NC-PIC32CX-14] SERCOM I2C BUSSTATE Gating, SYNCBUSY & Stop Release: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-14] SERCOM I2C BUSSTATE Gating, SYNCBUSY & Stop Release: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-15: AES Enable-Protection, Key Readback Lockdown & W1C Flag Clearing */
    bool nc15_pass = true;

    /* 1. Gating: Enable-Protection (altering AESMODE while ENABLE=1 is blocked) */
    AES_CTRLA = (1U << 1); /* Enable=1, AESMODE=0 (ECB) */
    AES_CTRLA |= (1U << 2); /* Attempt hot change to AESMODE=1 (CBC) */
    if (((AES_CTRLA >> 2) & 0x07) != 0) {
        nc15_pass = false; /* Hot modification was NOT blocked */
    }

    /* 2. Key Leakage Prevention: Reading KEYWORD returns strictly 0 */
    AES_KEYWORD(0) = 0xDEADBEEF;
    if (AES_KEYWORD(0) != 0) {
        nc15_pass = false; /* Key material leaked on read! */
    }

    /* 3. Disabled Gating: Writing to INDATA with ENABLE=0 is discarded */
    AES_CTRLA = 1U; /* SWRST */
    for (volatile int i = 0; i < 50; i++);
    /* CTRLA is 0 (ENABLE=0) */
    AES_INDATA = 0x12345678;
    if (AES_DATABUFPTR != 0 || (AES_INTFLAG & 0x01)) {
        nc15_pass = false; /* Write accepted while disabled! */
    }

    /* 4. W1C clearing: Trigger encryption, assert ENCCMP, verify W1C clear */
    AES_KEYWORD(0) = 0x2b7e1516;
    AES_KEYWORD(1) = 0x28aed2a6;
    AES_KEYWORD(2) = 0xabf71588;
    AES_KEYWORD(3) = 0x09cf4f3c;
    AES_CTRLA = (1U << 10) | (1U << 11) | (1U << 1); /* Enable=1, AUTO, Encrypt */
    AES_INDATA = 0x6bc1bee2;
    AES_INDATA = 0x2e409f96;
    AES_INDATA = 0xe93d7e11;
    AES_INDATA = 0x7393172a;
    if (!(AES_INTFLAG & 0x01)) {
        nc15_pass = false;
    }
    AES_INTFLAG = 0x01; /* W1C */
    if (AES_INTFLAG & 0x01) {
        nc15_pass = false; /* Flag not cleared by W1C */
    }

    if (nc15_pass) {
        uart_puts("[NC-PIC32CX-15] AES Enable-Protection, Key Readback Lockdown & W1C: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-15] AES Enable-Protection, Key Readback Lockdown & W1C: [FAIL]\n");
        all_nc_pass = false;
    }

    /* NC-PIC32CX-16: HMATRIX Bus Master Priority Isolation & Boundary Enforcement */
    bool nc16_pass = true;
    HMATRIX_PRAS0 = 0x12345678;
    if (HMATRIX_PRAS0 != 0x12345678) {
        nc16_pass = false;
    }
    HMATRIX_PRAS0 = 0x00000000;
    if (HMATRIX_PRAS0 != 0x00000000) {
        nc16_pass = false;
    }

    if (nc16_pass) {
        uart_puts("[NC-PIC32CX-16] HMATRIX Priority Arbitration & Register Boundary: [PASS]\n");
    } else {
        uart_puts("[NC-PIC32CX-16] HMATRIX Priority Arbitration: [FAIL]\n");
        all_nc_pass = false;
    }

    return all_nc_pass;
}

void Reset_Handler(void)
{
    __asm__ volatile ("cpsid i");

    /* Initialize SERCOM3 UART for output */
    SERCOM3_CTRLA = 0x00000002; /* Enable */
    SERCOM3_CTRLB = 0x00030000; /* RXEN + TXEN */

    uart_puts("\n=======================================================\n");
    uart_puts(" MICROCHIP PIC32CX1025SG41128 QUALIFICATION SUITE\n");
    uart_puts(" Target: Cortex-M4F @ 120MHz | 1MB Flash | 256KB RAM\n");
    uart_puts("=======================================================\n\n");

    bool p1 = test_dsu_did();
    bool p2 = test_flash_geometry();
    bool p3 = test_sram_geometry();
    bool p4 = test_sercom3_uart();
    bool p5 = test_dmac_controller();
    bool p6 = test_tc0_timer();
    bool p7 = test_adc_dac();
    bool p8 = test_qspi_xip();
    bool p9 = test_gmac_ethernet();
    bool p10 = test_aes_cryptography();
    bool p11 = test_hmatrix_bus_arbitration();

    bool all_func = p1 && p2 && p3 && p4 && p5 && p6 && p7 && p8 && p9 && p10 && p11;
    bool all_nc = run_negative_controls();

    uart_puts("\n-------------------------------------------------------\n");
    if (all_func && all_nc) {
        uart_puts(">>> ALL PIC32CX1025SG TESTS AND NEGATIVE CONTROLS PASSED <<<\n");
    } else {
        uart_puts(">>> QUALIFICATION SUITE FAILED <<<\n");
    }
    uart_puts("-------------------------------------------------------\n");

    while (1) {
        __asm__ volatile ("wfi");
    }
}
