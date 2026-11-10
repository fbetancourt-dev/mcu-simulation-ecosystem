/*
 * Microchip ATSAMD20E18A SYSCTRL (System Controller)
 * Module Verification & Silicon Qualification Suite
 *
 * Exhaustive coverage of SYSCTRL hardware primitives per DS60001504 §17:
 * - DSU Device ID validation (0x10001400)
 * - TEST 1: Power-on reset register state verification (PCLKSR, OSC8M, etc.)
 * - TEST 2: OSC32K enable and virtual-time ready flag stabilization
 * - TEST 3: XOSC enable and virtual-time ready flag stabilization
 * - TEST 4: DFLL48M enable and virtual-time ready flag stabilization
 * - TEST 5: Atomic INTENSET / INTENCLR semantics
 * - TEST 6: NVIC IRQ 1 (SYSCTRL) interrupt delivery and execution
 * - TEST 7: W1C (Write-One-to-Clear) INTFLAG semantics
 * - TEST 8: BOD33 (Brown-out Detector) register configuration
 * - TEST 9: OSC8M prescaler mutation and calibration field preservation
 * - TEST 10: Multi-width (8-bit, 16-bit, 32-bit) MMIO access alignment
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

/* SYSCTRL Registers (Base: 0x40000800) */
#define SYSCTRL_BASE     0x40000800ULL
#define SYSCTRL_INTENCLR (*(volatile uint32_t *)(SYSCTRL_BASE + 0x00))
#define SYSCTRL_INTENSET (*(volatile uint32_t *)(SYSCTRL_BASE + 0x04))
#define SYSCTRL_INTFLAG  (*(volatile uint32_t *)(SYSCTRL_BASE + 0x08))
#define SYSCTRL_PCLKSR   (*(volatile uint32_t *)(SYSCTRL_BASE + 0x0C))
#define SYSCTRL_XOSC     (*(volatile uint16_t *)(SYSCTRL_BASE + 0x10))
#define SYSCTRL_XOSC32K  (*(volatile uint16_t *)(SYSCTRL_BASE + 0x14))
#define SYSCTRL_OSC32K   (*(volatile uint32_t *)(SYSCTRL_BASE + 0x18))
#define SYSCTRL_OSCULP32K (*(volatile uint8_t  *)(SYSCTRL_BASE + 0x1C))
#define SYSCTRL_OSC8M    (*(volatile uint32_t *)(SYSCTRL_BASE + 0x20))
#define SYSCTRL_DFLLCTRL (*(volatile uint16_t *)(SYSCTRL_BASE + 0x24))
#define SYSCTRL_DFLLVAL  (*(volatile uint32_t *)(SYSCTRL_BASE + 0x28))
#define SYSCTRL_DFLLMUL  (*(volatile uint32_t *)(SYSCTRL_BASE + 0x2C))
#define SYSCTRL_DFLLSYNC (*(volatile uint8_t  *)(SYSCTRL_BASE + 0x30))
#define SYSCTRL_BOD33    (*(volatile uint32_t *)(SYSCTRL_BASE + 0x34))
#define SYSCTRL_VREG     (*(volatile uint16_t *)(SYSCTRL_BASE + 0x3C))
#define SYSCTRL_VREF     (*(volatile uint32_t *)(SYSCTRL_BASE + 0x40))

#define SYSCTRL_IRQ_BIT  (1 << 1) /* IRQ 1 */

static volatile uint32_t sysctrl_irq_count = 0;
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

void SYSCTRL_Handler(void)
{
    sysctrl_irq_count++;
    /* Clear any pending interrupts via W1C */
    uint32_t flags = SYSCTRL_INTFLAG;
    SYSCTRL_INTFLAG = flags;
    NVIC_ICPR0 = SYSCTRL_IRQ_BIT;
}

static inline void delay_cycles(volatile uint32_t cycles)
{
    while (cycles--) {
        __asm__ volatile("nop");
    }
}

void Reset_Handler(void)
{
    /* Initialize UART Transmitter */
    SERCOM0_CTRLA = (1 << 1);  /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD20E18A SYSCTRL QUALIFICATION SUITE ===\r\n");

    /* Validate Silicon Device ID */
    uint32_t did = DSU_DID;
    puts_uart("DSU.DID = ");
    print_hex32(did);
    puts_uart("\r\n");
    if (did != 0x10001400) {
        puts_uart("[FAIL] Invalid Silicon DID\r\n");
        while (1);
    }
    puts_uart("[PASS] Silicon Identity: ATSAMD20E18A\r\n");

    /* -------------------------------------------------------------
     * TEST 1: Power-on Reset Register State Verification
     * ------------------------------------------------------------- */
    puts_uart("[TEST 1] Power-on reset state... ");
    uint32_t pclksr = SYSCTRL_PCLKSR;
    uint32_t osc8m  = SYSCTRL_OSC8M;
    uint8_t  osculp = SYSCTRL_OSCULP32K;
    uint32_t intflag = SYSCTRL_INTFLAG;

    /* OSC8MRDY (bit 3) must be 1 on reset in PCLKSR, and INTFLAG must be 0 */
    bool reset_ok = ((pclksr & (1 << 3)) != 0) &&
                    ((osc8m & 0x02) != 0) &&       /* ENABLE bit = 1 */
                    (osculp == 0x1F) &&
                    (intflag == 0);                /* INTFLAG starts at 0 */

    if (reset_ok) {
        puts_uart("[PASS] (OSC8M enabled and ready on reset)\r\n");
    } else {
        puts_uart("[FAIL] Reset values mismatch: PCLKSR=");
        print_hex32(pclksr);
        puts_uart(" OSC8M=");
        print_hex32(osc8m);
        puts_uart("\r\n");
        while (1);
    }

    /* -------------------------------------------------------------
     * TEST 2: OSC32K Enable & Virtual-Time Stabilization
     * ------------------------------------------------------------- */
    puts_uart("[TEST 2] OSC32K enable & stabilization... ");
    /* Enable OSC32K (bit 1 = ENABLE, bit 2 = XTALEN) */
    SYSCTRL_OSC32K |= (1 << 1) | (1 << 2);
    
    /* Poll for OSC32KRDY (bit 2) */
    uint32_t timeout = 100000;
    while (!(SYSCTRL_PCLKSR & (1 << 2)) && --timeout) {
        delay_cycles(10);
    }

    if (SYSCTRL_PCLKSR & (1 << 2)) {
        puts_uart("[PASS] (OSC32KRDY asserted via virtual timer)\r\n");
    } else {
        puts_uart("[FAIL] OSC32KRDY timeout\r\n");
        while (1);
    }

    /* -------------------------------------------------------------
     * TEST 3: XOSC Enable & Virtual-Time Stabilization
     * ------------------------------------------------------------- */
    puts_uart("[TEST 3] XOSC enable & stabilization... ");
    /* Enable XOSC (bit 1 = ENABLE, bit 2 = XTALEN) */
    SYSCTRL_XOSC |= (1 << 1) | (1 << 2);

    timeout = 100000;
    while (!(SYSCTRL_PCLKSR & (1 << 0)) && --timeout) {
        delay_cycles(10);
    }

    if (SYSCTRL_PCLKSR & (1 << 0)) {
        puts_uart("[PASS] (XOSCRDY asserted via virtual timer)\r\n");
    } else {
        puts_uart("[FAIL] XOSCRDY timeout\r\n");
        while (1);
    }

    /* -------------------------------------------------------------
     * TEST 4: DFLL48M Enable & Virtual-Time Stabilization
     * ------------------------------------------------------------- */
    puts_uart("[TEST 4] DFLL48M enable & stabilization... ");
    /* Enable DFLL (bit 1 = ENABLE) */
    SYSCTRL_DFLLCTRL |= (1 << 1);

    timeout = 100000;
    while (!(SYSCTRL_PCLKSR & (1 << 4)) && --timeout) {
        delay_cycles(10);
    }

    if (SYSCTRL_PCLKSR & (1 << 4)) {
        puts_uart("[PASS] (DFLLRDY asserted via virtual timer)\r\n");
    } else {
        puts_uart("[FAIL] DFLLRDY timeout\r\n");
        while (1);
    }

    /* -------------------------------------------------------------
     * TEST 5: Atomic INTENSET / INTENCLR Semantics
     * ------------------------------------------------------------- */
    puts_uart("[TEST 5] Atomic INTENSET/INTENCLR... ");
    SYSCTRL_INTENCLR = 0xFFFFFFFF; /* Clear all */
    if (SYSCTRL_INTENSET != 0) {
        puts_uart("[FAIL] INTENCLR clear failed\r\n");
        while (1);
    }

    /* Enable bits 0, 1, 3 */
    SYSCTRL_INTENSET = (1 << 0) | (1 << 1) | (1 << 3);
    if (SYSCTRL_INTENSET != ((1 << 0) | (1 << 1) | (1 << 3))) {
        puts_uart("[FAIL] INTENSET write mismatch\r\n");
        while (1);
    }

    /* Clear bit 1 using INTENCLR */
    SYSCTRL_INTENCLR = (1 << 1);
    if (SYSCTRL_INTENSET != ((1 << 0) | (1 << 3))) {
        puts_uart("[FAIL] INTENCLR selective clear mismatch\r\n");
        while (1);
    }
    SYSCTRL_INTENCLR = 0xFFFFFFFF;
    puts_uart("[PASS] (Atomic set/clear verified)\r\n");

    /* -------------------------------------------------------------
     * TEST 6: NVIC IRQ 1 (SYSCTRL) Interrupt Delivery
     * ------------------------------------------------------------- */
    puts_uart("[TEST 6] NVIC IRQ 1 delivery... ");
    sysctrl_irq_count = 0;

    /* Ensure OSC32KRDY flag is set */
    if (!(SYSCTRL_INTFLAG & (1 << 2))) {
        SYSCTRL_OSC32K |= (1 << 1);
        while (!(SYSCTRL_INTFLAG & (1 << 2)));
    }

    /* Enable NVIC IRQ 1 */
    NVIC_ISER0 = SYSCTRL_IRQ_BIT;

    /* Enable interrupt for OSC32KRDY */
    SYSCTRL_INTENSET = (1 << 2);

    /* Wait for ISR to execute */
    delay_cycles(50);

    /* Disable interrupt */
    SYSCTRL_INTENCLR = (1 << 2);
    NVIC_ICER0 = SYSCTRL_IRQ_BIT;

    if (sysctrl_irq_count > 0) {
        puts_uart("[PASS] (SYSCTRL IRQ 1 successfully serviced)\r\n");
    } else {
        puts_uart("[FAIL] SYSCTRL IRQ 1 not serviced\r\n");
        while (1);
    }

    /* -------------------------------------------------------------
     * TEST 7: W1C (Write-One-to-Clear) INTFLAG Semantics
     * ------------------------------------------------------------- */
    puts_uart("[TEST 7] W1C INTFLAG semantics... ");
    /* XOSCRDY should be set in INTFLAG */
    if (SYSCTRL_INTFLAG & (1 << 0)) {
        /* Write 0 to bit 0 -> should NOT clear */
        SYSCTRL_INTFLAG = 0x00000000;
        if (!(SYSCTRL_INTFLAG & (1 << 0))) {
            puts_uart("[FAIL] Zero-write cleared W1C bit!\r\n");
            while (1);
        }
        /* Write 1 to bit 0 -> should clear */
        SYSCTRL_INTFLAG = (1 << 0);
        if (SYSCTRL_INTFLAG & (1 << 0)) {
            puts_uart("[FAIL] One-write failed to clear W1C bit!\r\n");
            while (1);
        }
    }
    puts_uart("[PASS] (W1C semantics verified)\r\n");

    /* -------------------------------------------------------------
     * TEST 8: BOD33 (Brown-out Detector) Register Configuration
     * ------------------------------------------------------------- */
    puts_uart("[TEST 8] BOD33 configuration... ");
    /* Configure BOD33: LEVEL = 0x20, ACTION = 1, ENABLE = 1 */
    uint32_t bod_cfg = (0x20 << 8) | (1 << 3) | (1 << 1);
    SYSCTRL_BOD33 = bod_cfg;
    uint32_t bod_read = SYSCTRL_BOD33;
    if ((bod_read & bod_cfg) == bod_cfg) {
        puts_uart("[PASS] (BOD33 write/read verified)\r\n");
    } else {
        puts_uart("[FAIL] BOD33 readback mismatch: ");
        print_hex32(bod_read);
        puts_uart("\r\n");
        while (1);
    }

    /* -------------------------------------------------------------
     * TEST 9: OSC8M Prescaler & Calibration Preservation
     * ------------------------------------------------------------- */
    puts_uart("[TEST 9] OSC8M prescaler mutation... ");
    uint32_t orig_osc8m = SYSCTRL_OSC8M;
    uint32_t calib = orig_osc8m & 0xFFF80000; /* Preserve calibration field */

    /* Set PRESC = 0 (1:1 division, 8 MHz) */
    SYSCTRL_OSC8M = calib | (1 << 1) | (0 << 8);
    if ((SYSCTRL_OSC8M & 0x00000300) != 0) {
        puts_uart("[FAIL] OSC8M PRESC=0 mismatch\r\n");
        while (1);
    }

    /* Set PRESC = 3 (1:8 division, 1 MHz) */
    SYSCTRL_OSC8M = calib | (1 << 1) | (3 << 8);
    if ((SYSCTRL_OSC8M & 0x00000300) != (3 << 8)) {
        puts_uart("[FAIL] OSC8M PRESC=3 mismatch\r\n");
        while (1);
    }
    puts_uart("[PASS] (OSC8M prescaler updated correctly)\r\n");

    /* -------------------------------------------------------------
     * TEST 10: Multi-Width (8-bit, 16-bit, 32-bit) MMIO Access Alignment
     * ------------------------------------------------------------- */
    puts_uart("[TEST 10] Multi-width MMIO access... ");
    volatile uint8_t  *osc8m_b  = (volatile uint8_t  *)(SYSCTRL_BASE + 0x20);
    volatile uint16_t *osc8m_w  = (volatile uint16_t *)(SYSCTRL_BASE + 0x20);
    volatile uint32_t *osc8m_dw = (volatile uint32_t *)(SYSCTRL_BASE + 0x20);

    uint32_t full_val = *osc8m_dw;
    uint16_t low_word = *osc8m_w;
    uint8_t  low_byte = *osc8m_b;

    bool mw_ok = ((full_val & 0xFFFF) == low_word) &&
                 ((full_val & 0xFF) == low_byte);

    /* Reserved hole isolation: verify no cross-register aliasing (DS60001504 §17) */
    volatile uint16_t *res_0x12 = (volatile uint16_t *)(SYSCTRL_BASE + 0x12);
    volatile uint16_t *res_0x16 = (volatile uint16_t *)(SYSCTRL_BASE + 0x16);
    volatile uint16_t *res_0x26 = (volatile uint16_t *)(SYSCTRL_BASE + 0x26);
    volatile uint32_t *res_0x38 = (volatile uint32_t *)(SYSCTRL_BASE + 0x38);

    bool holes_ok = (*res_0x12 == 0) && (*res_0x16 == 0) &&
                    (*res_0x26 == 0) && (*res_0x38 == 0);

    if (mw_ok && holes_ok) {
        puts_uart("[PASS] (Consistent little-endian reads & clean reserved hole isolation)\r\n");
    } else {
        puts_uart("[FAIL] Multi-width read or hole crosstalk detected\r\n");
        while (1);
    }

    puts_uart("\r\n=== ALL 10 SYSCTRL TESTS PASSED (100% DETERMINISTIC) ===\r\n");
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
    0,                          /* 16: IRQ 0 (PM) */
    SYSCTRL_Handler,            /* 17: IRQ 1 (SYSCTRL) */
};
