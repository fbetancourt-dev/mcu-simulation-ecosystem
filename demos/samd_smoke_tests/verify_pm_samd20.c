/*
 * Microchip ATSAMD20E18A PM (Power Manager)
 * Module Verification & Silicon Qualification Suite
 *
 * Exhaustive coverage of PM hardware primitives per DS60001504 §16:
 * - DSU Device ID validation (0x10001400)
 * - TEST 1: Power-on reset register state verification
 * - TEST 2: CPUSEL, APBASEL, APBBSEL, APBCSEL prescalers & reserved bit clipping
 * - TEST 3: INTFLAG.CKRDY assertion upon divider mutation & W1C semantics
 * - TEST 4: Atomic INTENSET / INTENCLR semantics
 * - TEST 5: NVIC IRQ 0 (PM) interrupt delivery and execution
 * - TEST 6: AHBMASK peripheral clock gating register mutations
 * - TEST 7: APBAMASK, APBBMASK, APBCMASK peripheral clock gating registers
 * - TEST 8: RCAUSE read-only immutability (silicon reset cause protection)
 * - TEST 9: SLEEP.IDLE mode configuration and masking
 * - TEST 10: Sub-word (8-bit) and word (32-bit) MMIO access alignment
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

/* Cortex-M0+ NVIC Registers */
#define NVIC_ISER0       (*(volatile uint32_t *)0xE000E100)
#define NVIC_ICER0       (*(volatile uint32_t *)0xE000E180)
#define NVIC_ISPR0       (*(volatile uint32_t *)0xE000E200)
#define NVIC_ICPR0       (*(volatile uint32_t *)0xE000E280)

/* Cortex-M0+ SysTick Hardware Timer Registers */
#define SYST_CSR         (*(volatile uint32_t *)0xE000E010)
#define SYST_RVR         (*(volatile uint32_t *)0xE000E014)
#define SYST_CVR         (*(volatile uint32_t *)0xE000E018)

/* PM Registers (Base: 0x40000400) */
#define PM_BASE          0x40000400ULL
#define PM_CTRL          (*(volatile uint8_t  *)(PM_BASE + 0x00))
#define PM_SLEEP         (*(volatile uint8_t  *)(PM_BASE + 0x01))
#define PM_EXTCTRL       (*(volatile uint8_t  *)(PM_BASE + 0x02))

#define PM_CPUSEL        (*(volatile uint8_t  *)(PM_BASE + 0x08))
#define PM_APBASEL       (*(volatile uint8_t  *)(PM_BASE + 0x09))
#define PM_APBBSEL       (*(volatile uint8_t  *)(PM_BASE + 0x0A))
#define PM_APBCSEL       (*(volatile uint8_t  *)(PM_BASE + 0x0B))

#define PM_AHBMASK       (*(volatile uint32_t *)(PM_BASE + 0x14))
#define PM_APBAMASK      (*(volatile uint32_t *)(PM_BASE + 0x18))
#define PM_APBBMASK      (*(volatile uint32_t *)(PM_BASE + 0x1C))
#define PM_APBCMASK      (*(volatile uint32_t *)(PM_BASE + 0x20))

#define PM_INTENCLR      (*(volatile uint8_t  *)(PM_BASE + 0x34))
#define PM_INTENSET      (*(volatile uint8_t  *)(PM_BASE + 0x35))
#define PM_INTFLAG       (*(volatile uint8_t  *)(PM_BASE + 0x36))
#define PM_RCAUSE        (*(volatile uint8_t  *)(PM_BASE + 0x38))

#define PM_IRQ_BIT       (1 << 0) /* IRQ 0 */

static volatile uint32_t pm_irq_count = 0;
static volatile uint32_t systick_ticks = 0;

void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void print_hex32(uint32_t val)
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

void SysTick_Handler(void)
{
    systick_ticks++;
}

void PM_Handler(void)
{
    pm_irq_count++;
    PM_INTFLAG = 0x01; /* W1C clear CKRDY */
    NVIC_ICPR0 = PM_IRQ_BIT;
}

void Reset_Handler(void)
{
    /* Initialize UART Transmitter */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n======================================================\r\n");
    puts_uart("   ATSAMD20E18A PM SILICON QUALIFICATION SUITE        \r\n");
    puts_uart("   Module: Power Manager (Round 1)                    \r\n");
    puts_uart("======================================================\r\n\r\n");

    /* DSU Device ID check */
    if (DSU_DID != 0x10001400) {
        puts_uart("[FAIL] DSU Device Identification mismatch for ATSAMD20E18A!\r\n");
        while (1);
    }
    puts_uart("[PASS] DSU Device ID Verified: ATSAMD20E18A (0x10001400)\r\n");

    /* TEST 1: Reset State */
    puts_uart("[TEST 1] Power-on reset state check... ");
    if (PM_CTRL == 0 && PM_SLEEP == 0 && PM_EXTCTRL == 0 &&
        PM_CPUSEL == 0 && PM_APBASEL == 0 && PM_APBBSEL == 0 && PM_APBCSEL == 0 &&
        PM_AHBMASK == 0x7F && PM_APBAMASK == 0x7F && PM_APBBMASK == 0x0F && PM_APBCMASK == 0x00010000 &&
        PM_INTFLAG == 0 && PM_RCAUSE == 0x01) {
        puts_uart("[PASS] (POR defaults verified, RCAUSE=0x01)\r\n");
    } else {
        puts_uart("[FAIL] Reset state mismatch (RCAUSE=");
        print_hex32(PM_RCAUSE);
        puts_uart(", AHB=");
        print_hex32(PM_AHBMASK);
        puts_uart(")\r\n");
        while (1);
    }

    /* TEST 2: Prescaler registers & reserved bit clipping */
    puts_uart("[TEST 2] CPUSEL & APBxSEL prescalers & clipping... ");
    PM_CPUSEL = 0xFF; /* Write out-of-bounds */
    uint8_t cpu_read = PM_CPUSEL;
    PM_APBASEL = 0x03; /* DIV8 */
    PM_APBBSEL = 0x04; /* DIV16 */
    PM_APBCSEL = 0x07; /* DIV128 */
    if (cpu_read == 0x07 && PM_APBASEL == 0x03 && PM_APBBSEL == 0x04 && PM_APBCSEL == 0x07) {
        puts_uart("[PASS] (Reserved bits [7:3] clipped, valid dividers retained)\r\n");
    } else {
        puts_uart("[FAIL] Prescaler configuration failed\r\n");
        while (1);
    }
    /* Reset dividers back to DIV1 and wait for stabilization */
    PM_CPUSEL = 0; PM_APBASEL = 0; PM_APBBSEL = 0; PM_APBCSEL = 0;
    while (!(PM_INTFLAG & 0x01));
    PM_INTFLAG = 0x01;

    /* TEST 3: INTFLAG.CKRDY assertion upon divider mutation & W1C semantics */
    puts_uart("[TEST 3] INTFLAG.CKRDY transition timing & W1C semantics... ");
    PM_INTFLAG = 0x01; /* Clear flag */
    if (PM_INTFLAG == 0) {
        PM_CPUSEL = 0x01; /* Mutate divider -> initiates clock transition */
        uint8_t flag_transient = PM_INTFLAG & 0x01; /* Per §16.6.2.2: reads as 0 during transition */
        while (!(PM_INTFLAG & 0x01)); /* Wait for clocks to stabilize */
        uint8_t flag_stable = PM_INTFLAG & 0x01;

        if (flag_transient == 0 && flag_stable == 1) {
            PM_INTFLAG = 0x01; /* W1C clear */
            if ((PM_INTFLAG & 0x01) == 0) {
                puts_uart("[PASS] (CKRDY transient 0 -> stable 1 -> cleared via W1C)\r\n");
            } else {
                puts_uart("[FAIL] W1C failed to clear CKRDY\r\n");
                while (1);
            }
        } else {
            puts_uart("[FAIL] CKRDY transition timing mismatch (transient=");
            print_hex32(flag_transient);
            puts_uart(", stable=");
            print_hex32(flag_stable);
            puts_uart(")\r\n");
            while (1);
        }
    } else {
        puts_uart("[FAIL] Initial CKRDY not zero (val=");
        print_hex32(PM_INTFLAG);
        puts_uart(")\r\n");
        while (1);
    }
    PM_CPUSEL = 0;
    while (!(PM_INTFLAG & 0x01));
    PM_INTFLAG = 0x01;

    /* TEST 4: Atomic INTENSET / INTENCLR semantics */
    puts_uart("[TEST 4] Atomic INTENSET / INTENCLR semantics... ");
    PM_INTENCLR = 0xFF;
    if (PM_INTENSET == 0) {
        PM_INTENSET = 0x01;
        uint8_t en1 = PM_INTENSET;
        PM_INTENSET = 0x00; /* No-op */
        uint8_t en2 = PM_INTENSET;
        PM_INTENCLR = 0x01;
        uint8_t en3 = PM_INTENSET;
        if (en1 == 0x01 && en2 == 0x01 && en3 == 0x00) {
            puts_uart("[PASS]\r\n");
        } else {
            puts_uart("[FAIL] Atomic INTEN set/clr failed\r\n");
            while (1);
        }
    } else {
        puts_uart("[FAIL] INTENCLR failed to clear all\r\n");
        while (1);
    }

    /* TEST 5: NVIC IRQ 0 (PM) Interrupt Dispatch */
    puts_uart("[TEST 5] NVIC IRQ 0 (PM_Handler) execution... ");
    pm_irq_count = 0;
    PM_INTENSET = 0x01; /* Enable CKRDY interrupt */
    NVIC_ICPR0 = PM_IRQ_BIT;
    NVIC_ISER0 = PM_IRQ_BIT; /* Unmask IRQ 0 */

    PM_APBCSEL = 0x02; /* Mutate divider -> transition -> asserts CKRDY -> fires IRQ 0 */
    for (volatile uint32_t timeout = 0; pm_irq_count == 0 && timeout < 2000000; timeout++) {
        __asm__ volatile("nop");
    }

    if (pm_irq_count >= 1) {
        puts_uart("[PASS] (IRQ 0 delivered, count=");
        print_hex32(pm_irq_count);
        puts_uart(")\r\n");
    } else {
        puts_uart("[FAIL] PM interrupt not delivered to NVIC\r\n");
        while (1);
    }
    NVIC_ICER0 = PM_IRQ_BIT;
    PM_INTENCLR = 0x01;
    PM_APBCSEL = 0;
    while (!(PM_INTFLAG & 0x01));
    PM_INTFLAG = 0x01;

    /* TEST 6: AHBMASK peripheral clock gating register */
    puts_uart("[TEST 6] AHBMASK clock gating register mutations... ");
    uint32_t ahb_orig = PM_AHBMASK;
    PM_AHBMASK = 0x0000001F;
    uint32_t ahb_mut = PM_AHBMASK;
    PM_AHBMASK = ahb_orig;
    if (ahb_mut == 0x0000001F && PM_AHBMASK == ahb_orig) {
        puts_uart("[PASS]\r\n");
    } else {
        puts_uart("[FAIL] AHBMASK mutation failed\r\n");
        while (1);
    }

    /* TEST 7: APBAMASK, APBBMASK, APBCMASK registers & reserved bit clipping */
    puts_uart("[TEST 7] APBAMASK, APBBMASK, APBCMASK & reserved bit clipping... ");
    PM_AHBMASK  = 0xFFFFFFFF;
    PM_APBAMASK = 0xFFFFFFFF;
    PM_APBBMASK = 0xFFFFFFFF;
    PM_APBCMASK = 0xFFFFFFFF;
    if (PM_AHBMASK == 0x7F && PM_APBAMASK == 0x7F &&
        PM_APBBMASK == 0x0F && PM_APBCMASK == 0x00073FFD) {
        puts_uart("[PASS] (Reserved bits strictly clipped on 0xFFFFFFFF writes)\r\n");
    } else {
        puts_uart("[FAIL] Reserved bits not clipped on mask registers (APBC=");
        print_hex32(PM_APBCMASK);
        puts_uart(")\r\n");
        while (1);
    }
    PM_AHBMASK  = 0x7F;
    PM_APBAMASK = 0x7F;
    PM_APBBMASK = 0x0F;
    PM_APBCMASK = 0x00010000;

    /* TEST 8: RCAUSE Read-Only Immutability (§16.8.14) */
    puts_uart("[TEST 8] RCAUSE read-only immutability (§16.8.14)... ");
    uint8_t rc_before = PM_RCAUSE;
    PM_RCAUSE = 0x00; /* Attempt write */
    uint8_t rc_after1 = PM_RCAUSE;
    PM_RCAUSE = 0xFF; /* Attempt write */
    uint8_t rc_after2 = PM_RCAUSE;
    if (rc_before == 0x01 && rc_after1 == 0x01 && rc_after2 == 0x01) {
        puts_uart("[PASS] (RCAUSE is strictly read-only, preserved POR=0x01)\r\n");
    } else {
        puts_uart("[FAIL] RCAUSE was corrupted by write access\r\n");
        while (1);
    }

    /* TEST 9: SLEEP.IDLE Mode Configuration */
    puts_uart("[TEST 9] SLEEP.IDLE mode configuration and masking... ");
    PM_SLEEP = 0x02; /* IDLE2 */
    uint8_t sl1 = PM_SLEEP;
    PM_SLEEP = 0xFF; /* Masking bits [1:0] */
    uint8_t sl2 = PM_SLEEP;
    PM_SLEEP = 0x00;
    if (sl1 == 0x02 && sl2 == 0x03) {
        puts_uart("[PASS]\r\n");
    } else {
        puts_uart("[FAIL] SLEEP register configuration mismatch\r\n");
        while (1);
    }

    /* TEST 10: Sub-word and word MMIO access consistency & APBxSEL 8-bit compliance (§16.8) */
    puts_uart("[TEST 10] Sub-word/word consistency & APBxSEL 8-bit compliance (§16.8)... ");
    
    /* 1. Test 32-bit register (APBCMASK) byte and half-word sub-accesses */
    PM_APBCMASK = 0x00073305;
    volatile uint8_t  *apbc_byte0 = (volatile uint8_t  *)(PM_BASE + 0x20);
    volatile uint8_t  *apbc_byte1 = (volatile uint8_t  *)(PM_BASE + 0x21);
    volatile uint16_t *apbc_half0 = (volatile uint16_t *)(PM_BASE + 0x20);
    volatile uint16_t *apbc_half1 = (volatile uint16_t *)(PM_BASE + 0x22);

    bool mask_consistent = (*apbc_byte0 == 0x05) &&
                           (*apbc_byte1 == 0x33) &&
                           (*apbc_half0 == 0x3305) &&
                           (*apbc_half1 == 0x0007);
    PM_APBCMASK = 0x00010000; /* Restore default */

    /* 2. Strict 8-bit accesses to APBASEL, APBBSEL, APBCSEL per DS60001504 §16.8 */
    PM_CPUSEL  = 0x01;
    PM_APBASEL = 0x02;
    PM_APBBSEL = 0x03;
    PM_APBCSEL = 0x04;

    bool apb_div_ok = (PM_CPUSEL == 0x01) &&
                      (PM_APBASEL == 0x02) &&
                      (PM_APBBSEL == 0x03) &&
                      (PM_APBCSEL == 0x04);
    PM_CPUSEL  = 0;
    PM_APBASEL = 0;
    PM_APBBSEL = 0;
    PM_APBCSEL = 0;

    if (mask_consistent && apb_div_ok) {
        puts_uart("[PASS] (Multi-width sub-access on APBCMASK and 8-bit APBxSEL verified)\r\n");
    } else {
        puts_uart("[FAIL] MMIO access inconsistency detected\r\n");
        while (1);
    }

    puts_uart("\r\n=== ALL 10 PM TESTS PASSED (100% DETERMINISTIC) ===\r\n");
    while (1) {
        __asm__ volatile("wfi");
    }
}

/* Vector Table per ARM Cortex-M0+ specification */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* 0: Initial SP (32KB SRAM Top) */
    Reset_Handler,              /* 1: Reset */
    0,                          /* 2: NMI */
    0,                          /* 3: HardFault */
    0, 0, 0, 0, 0, 0, 0,        /* 4..10: Reserved */
    0,                          /* 11: SVCall */
    0, 0,                       /* 12..13: Reserved */
    0,                          /* 14: PendSV */
    SysTick_Handler,            /* 15: SysTick */
    PM_Handler,                 /* 16: IRQ 0 (PM) */
};
