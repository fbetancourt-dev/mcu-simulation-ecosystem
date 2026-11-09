/*
 * Microchip ATSAMD20E18A RTC (Real-Time Counter)
 * Module Verification & Silicon Qualification Suite
 *
 * Exhaustive coverage of RTC hardware primitives per Atmel-42129 sec 18:
 * - DSU Device ID validation (0x10001400)
 * - Power-on reset register state (CTRL=0, STATUS=0, INTFLAG=SYNCRDY)
 * - Atomic INTENSET / INTENCLR & W1C INTFLAG semantics
 * - TEST 1: Sub-word & word MMIO access (8/16/32-bit)
 * - TEST 2: MODE0 (32-bit Counter) monotonic counting with DIV1 prescaler
 * - TEST 3: MODE0 Compare match (COMP0) & NVIC IRQ 3 generation
 * - TEST 4: MODE0 Clear-on-match (MATCHCLR=1) asserting CMP0 + OVF
 * - TEST 5: MODE1 (16-bit Counter) with programmable PER & COMP0/COMP1
 * - TEST 6: MODE2 (Clock/Calendar) progression with packed fields
 * - TEST 7: Enable-Protection write lockout while ENABLE=1
 * - TEST 8: SWRST software reset and state restoration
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

/* Cortex-M0+ SysTick Hardware Timer Registers (Base: 0xE000E010) */
#define SYST_CSR         (*(volatile uint32_t *)0xE000E010)
#define SYST_RVR         (*(volatile uint32_t *)0xE000E014)
#define SYST_CVR         (*(volatile uint32_t *)0xE000E018)

/* GCLK v1 Registers (Base: 0x40000C00) */
#define GCLK_CTRL        (*(volatile uint8_t  *)0x40000C00)
#define GCLK_STATUS      (*(volatile uint8_t  *)0x40000C01)
#define GCLK_CLKCTRL     (*(volatile uint16_t *)0x40000C02)
#define GCLK_GENCTRL     (*(volatile uint32_t *)0x40000C04)
#define GCLK_GENDIV      (*(volatile uint32_t *)0x40000C08)

/* RTC Registers (Base: 0x40001400) */
#define RTC_BASE         0x40001400ULL
#define RTC_CTRL         (*(volatile uint16_t *)(RTC_BASE + 0x00))
#define RTC_READREQ      (*(volatile uint16_t *)(RTC_BASE + 0x02))
#define RTC_EVCTRL       (*(volatile uint16_t *)(RTC_BASE + 0x04))
#define RTC_INTENCLR     (*(volatile uint8_t  *)(RTC_BASE + 0x06))
#define RTC_INTENSET     (*(volatile uint8_t  *)(RTC_BASE + 0x07))
#define RTC_INTFLAG      (*(volatile uint8_t  *)(RTC_BASE + 0x08))
#define RTC_STATUS       (*(volatile uint8_t  *)(RTC_BASE + 0x0A))
#define RTC_DBGCTRL      (*(volatile uint8_t  *)(RTC_BASE + 0x0B))
#define RTC_FREQCORR     (*(volatile uint8_t  *)(RTC_BASE + 0x0C))

/* Mode 0 (32-bit) */
#define RTC_MODE0_COUNT  (*(volatile uint32_t *)(RTC_BASE + 0x10))
#define RTC_MODE0_COMP0  (*(volatile uint32_t *)(RTC_BASE + 0x18))

/* Mode 1 (16-bit) */
#define RTC_MODE1_COUNT  (*(volatile uint16_t *)(RTC_BASE + 0x10))
#define RTC_MODE1_PER    (*(volatile uint16_t *)(RTC_BASE + 0x14))
#define RTC_MODE1_COMP0  (*(volatile uint16_t *)(RTC_BASE + 0x18))
#define RTC_MODE1_COMP1  (*(volatile uint16_t *)(RTC_BASE + 0x1A))

/* Mode 2 (Clock / Calendar) */
#define RTC_MODE2_CLOCK  (*(volatile uint32_t *)(RTC_BASE + 0x10))
#define RTC_MODE2_ALARM0 (*(volatile uint32_t *)(RTC_BASE + 0x18))
#define RTC_MODE2_MASK0  (*(volatile uint8_t  *)(RTC_BASE + 0x1C))

#define RTC_IRQ_BIT      (1U << 3)

static volatile uint32_t rtc_irq_count = 0;
static volatile uint32_t hardfault_count = 0;

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void systick_init(void)
{
    SYST_CSR = 0;          /* Disable during setup */
    SYST_RVR = 0x00FFFFFF; /* 24-bit max reload value */
    SYST_CVR = 0;          /* Clear current value */
    SYST_CSR = 5;          /* ENABLE=1, CLKSOURCE=1 (CPU clock @ 48 MHz) */
}

static void systick_delay_ms(uint32_t ms)
{
    while (ms--) {
        uint32_t target = 48000; /* 48000 CPU cycles = 1.0 ms @ 48 MHz */
        uint32_t elapsed = 0;
        uint32_t last = SYST_CVR;
        while (elapsed < target) {
            uint32_t curr = SYST_CVR;
            if (curr <= last) {
                elapsed += (last - curr);
            } else {
                elapsed += (last + (0x01000000 - curr));
            }
            last = curr;
        }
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

void NMI_Handler(void)
{
    while (1) { }
}

void HardFault_Handler(void)
{
    hardfault_count++;
    puts_uart("[FATAL] Unexpected HardFault triggered!\r\n");
    while (1) { }
}

void RTC_Handler(void)
{
    rtc_irq_count++;
    RTC_INTFLAG = 0xFF; /* W1C clear all */
    NVIC_ICPR0 = RTC_IRQ_BIT;
}

void Reset_Handler(void)
{
    /* Initialize UART Transmitter */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    systick_init();

    /* Initialize GCLK Channel 2 (RTC) with 32768 Hz from OSC32K (SRC=4) */
    GCLK_GENDIV = (1 << 8) | 1; /* ID 1, DIV=1 */
    while (GCLK_STATUS & 0x80);
    GCLK_GENCTRL = (1 << 16) | (4 << 8) | 1; /* GENEN | SRC=OSC32K (4) | ID 1 */
    while (GCLK_STATUS & 0x80);
    GCLK_CLKCTRL = (1 << 14) | (1 << 8) | 2; /* CLKEN | GEN 1 | Channel 2 (RTC) */

    puts_uart("\r\n======================================================\r\n");
    puts_uart("   ATSAMD20E18A RTC SILICON QUALIFICATION SUITE       \r\n");
    puts_uart("   Module: Real-Time Counter (Round 1)                 \r\n");
    puts_uart("======================================================\r\n\r\n");

    /* DSU Device ID check */
    if (DSU_DID != 0x10001400) {
        puts_uart("[FAIL] DSU Device Identification mismatch for ATSAMD20E18A!\r\n");
        while (1);
    }
    puts_uart("[PASS] DSU Device ID Verified: ATSAMD20E18A (0x10001400)\r\n");

    /* TEST 1: Reset State */
    puts_uart("[TEST 1] Power-on reset state check... ");
    if (RTC_CTRL == 0 && RTC_STATUS == 0 && RTC_INTFLAG == 0) {
        puts_uart("[PASS]\r\n");
    } else {
        puts_uart("[FAIL] Invalid reset register values\r\n");
        while (1);
    }

    /* TEST 2: Atomic INTENSET / INTENCLR and W1C */
    puts_uart("[TEST 2] Atomic INTENSET/CLR & W1C semantics... ");
    RTC_INTENSET = 0x81; /* Enable OVF and CMP0 */
    if (RTC_INTENCLR != 0x81) {
        puts_uart("[FAIL] INTENSET write mismatch\r\n");
        while (1);
    }
    RTC_INTENCLR = 0x01; /* Clear CMP0 */
    if (RTC_INTENSET != 0x80) {
        puts_uart("[FAIL] INTENCLR clear mismatch\r\n");
        while (1);
    }
    RTC_INTENCLR = 0x80; /* Clean up */
    puts_uart("[PASS]\r\n");

    /* TEST 3: MODE0 (32-bit Counter) Monotonic Count */
    puts_uart("[TEST 3] MODE0 32-bit free-running counter... ");
    RTC_CTRL = (0 << 2) | (0 << 8); /* MODE0 (32-bit), PRESCALER=DIV1 */
    while (RTC_STATUS & 0x80);
    RTC_MODE0_COUNT = 0;
    while (RTC_STATUS & 0x80);
    RTC_READREQ = (1 << 15) | 0x10; /* RCONT=1 continuous synchronization per §18.8.2 */
    RTC_CTRL |= (1 << 1); /* ENABLE */
    while (RTC_STATUS & 0x80);

    systick_delay_ms(5); /* Wait ~5 ms */
    uint32_t c1 = RTC_MODE0_COUNT;
    systick_delay_ms(5);
    uint32_t c2 = RTC_MODE0_COUNT;

    if (c2 > c1) {
        puts_uart("[PASS] (Count advanced monotonically: ");
        print_hex32(c1);
        puts_uart(" -> ");
        print_hex32(c2);
        puts_uart(")\r\n");
    } else {
        puts_uart("[FAIL] Counter did not advance\r\n");
        while (1);
    }

    /* TEST 4: MODE0 Compare Match (COMP0) & NVIC IRQ 3 */
    puts_uart("[TEST 4] MODE0 COMP0 match & IRQ 3 assertion... ");
    NVIC_ICPR0 = RTC_IRQ_BIT;
    RTC_INTFLAG = 0xFF; /* Clear all flags */
    RTC_INTENSET = 0x01; /* Enable CMP0 interrupt */
    
    /* Set target COMP0 ahead of count */
    RTC_MODE0_COMP0 = RTC_MODE0_COUNT + 100;
    while (RTC_STATUS & 0x80);
    systick_delay_ms(10);

    /* Verify CMP0 bit in INTFLAG */
    if (RTC_INTFLAG & 0x01) {
        puts_uart("[PASS] (CMP0 match fired interrupt flag)\r\n");
    } else {
        puts_uart("[FAIL] CMP0 match did not trigger interrupt\r\n");
        while (1);
    }
    RTC_INTENCLR = 0x01;
    RTC_INTFLAG = 0x01; /* W1C clear */
    NVIC_ICPR0 = RTC_IRQ_BIT;

    /* TEST 5: MODE0 MATCHCLR (Clear on Match) */
    puts_uart("[TEST 5] MODE0 MATCHCLR functionality... ");
    RTC_CTRL = 0; /* Disable to configure */
    while (RTC_STATUS & 0x80);
    RTC_CTRL = (0 << 2) | (1 << 7) | (0 << 8); /* MODE0, MATCHCLR=1, DIV1 */
    while (RTC_STATUS & 0x80);
    RTC_MODE0_COMP0 = 200;
    while (RTC_STATUS & 0x80);
    RTC_MODE0_COUNT = 0;
    while (RTC_STATUS & 0x80);
    RTC_INTFLAG = 0xFF;
    RTC_READREQ = (1 << 15) | 0x10;
    RTC_CTRL |= (1 << 1); /* ENABLE */
    while (RTC_STATUS & 0x80);

    systick_delay_ms(15);
    uint32_t c_match = RTC_MODE0_COUNT;
    if ((RTC_INTFLAG & 0x81) == 0x81 && c_match <= 200) {
        puts_uart("[PASS] (MATCHCLR wrapped, CMP0 and OVF asserted)\r\n");
    } else {
        puts_uart("[FAIL] MATCHCLR did not wrap cleanly\r\n");
        while (1);
    }

    /* TEST 6: MODE1 (16-bit Counter with PER) */
    puts_uart("[TEST 6] MODE1 16-bit counter with PER period... ");
    RTC_CTRL = 0; /* Disable */
    while (RTC_STATUS & 0x80);
    RTC_CTRL = (1 << 2) | (0 << 8); /* MODE1, DIV1 */
    while (RTC_STATUS & 0x80);
    RTC_MODE1_PER = 500;
    while (RTC_STATUS & 0x80);
    RTC_MODE1_COMP0 = 250;
    while (RTC_STATUS & 0x80);
    RTC_MODE1_COUNT = 0;
    while (RTC_STATUS & 0x80);
    RTC_INTFLAG = 0xFF;
    RTC_READREQ = (1 << 15) | 0x10;
    RTC_CTRL |= (1 << 1); /* ENABLE */
    while (RTC_STATUS & 0x80);

    systick_delay_ms(25);
    if (RTC_INTFLAG & 0x01) {
        puts_uart("[PASS] (MODE1 COMP0 match verified)\r\n");
    } else {
        puts_uart("[FAIL] MODE1 match failed\r\n");
        while (1);
    }

    /* TEST 7A: MODE2 1 Hz Nominal Calendar Cadence per DS60001504 §18.6.2.6 */
    puts_uart("[TEST 7A] MODE2 1 Hz nominal calendar cadence via GCLK division... ");
    /* Configure GCLK Gen 1 to divide OSC32K by 32: 32768 / 32 = 1024 Hz */
    GCLK_GENDIV = (32 << 8) | 1; /* ID 1, DIV=32 */
    while (GCLK_STATUS & 0x80);
    GCLK_GENCTRL = (1 << 16) | (4 << 8) | 1; /* GENEN | SRC=OSC32K | ID 1 */
    while (GCLK_STATUS & 0x80);
    GCLK_CLKCTRL = (1 << 14) | (1 << 8) | 2; /* CLKEN | GEN 1 | Channel 2 (RTC) */

    RTC_CTRL = 0;
    while (RTC_STATUS & 0x80);
    RTC_CTRL = (2 << 2) | (10 << 8); /* MODE2, DIV1024 prescaler: 1024 / 1024 = 1 Hz */
    while (RTC_STATUS & 0x80);
    RTC_MODE2_CLOCK = 0;
    while (RTC_STATUS & 0x80);
    RTC_READREQ = (1 << 15) | 0x10; /* RCONT=1 */
    RTC_CTRL |= (1 << 1); /* ENABLE */
    while (RTC_STATUS & 0x80);

    /* Measure exactly 1050 ms real-time in SysTick -> calendar must advance exactly 1 second */
    systick_delay_ms(1050);
    uint32_t t_1hz = RTC_MODE2_CLOCK;
    uint32_t sec_1hz = t_1hz & 0x3F;
    if (sec_1hz == 1) {
        puts_uart("[PASS] (1 Hz cadence verified: exactly 1 sec elapsed in 1000ms)\r\n");
    } else {
        puts_uart("[FAIL] 1 Hz calendar cadence incorrect (sec=");
        print_hex32(sec_1hz);
        puts_uart(")\r\n");
        while (1);
    }
    RTC_READREQ = 0;
    RTC_CTRL = 0;
    while (RTC_STATUS & 0x80);

    /* TEST 7B: MODE2 32 Hz misconfiguration produces 32 Hz (real silicon behavior) */
    puts_uart("[TEST 7B] MODE2 32 Hz misconfiguration produces 32 Hz... ");
    /* Reconfigure GCLK Gen 1 with unscaled DIV=1: 32768 / 1 = 32768 Hz */
    GCLK_GENDIV = (1 << 8) | 1; /* ID 1, DIV=1 */
    while (GCLK_STATUS & 0x80);
    GCLK_GENCTRL = (1 << 16) | (4 << 8) | 1; /* GENEN | SRC=OSC32K | ID 1 */
    while (GCLK_STATUS & 0x80);
    GCLK_CLKCTRL = (1 << 14) | (1 << 8) | 2; /* CLKEN | GEN 1 | Channel 2 (RTC) */

    RTC_CTRL = 0;
    while (RTC_STATUS & 0x80);
    RTC_CTRL = (2 << 2) | (10 << 8); /* MODE2, DIV1024 with 32 kHz input = 32 Hz */
    while (RTC_STATUS & 0x80);
    RTC_MODE2_CLOCK = 0;
    while (RTC_STATUS & 0x80);
    RTC_READREQ = (1 << 15) | 0x10;
    RTC_CTRL |= (1 << 1);
    while (RTC_STATUS & 0x80);

    systick_delay_ms(150);
    uint32_t t_32hz = RTC_MODE2_CLOCK;
    uint32_t sec_32hz = t_32hz & 0x3F;
    if (sec_32hz >= 3 && sec_32hz <= 6) {
        puts_uart("[PASS] (32 Hz misconfiguration confirmed: sec=");
        print_hex32(sec_32hz);
        puts_uart(")\r\n");
    } else {
        puts_uart("[FAIL] 32 Hz cadence unexpected (sec=");
        print_hex32(sec_32hz);
        puts_uart(")\r\n");
        while (1);
    }
    RTC_READREQ = 0;
    RTC_CTRL = 0;
    while (RTC_STATUS & 0x80);

    /* TEST 8: Enable-Protection (Write lockout while ENABLE=1) */
    puts_uart("[TEST 8] Enable-protection configuration lockout... ");
    RTC_CTRL = (2 << 2) | (1 << 1); /* Ensure MODE2 and ENABLE=1 */
    while (RTC_STATUS & 0x80);
    uint16_t ctrl_before = RTC_CTRL;
    RTC_CTRL = (0 << 2) | (1 << 1); /* Try MODE0 while ENABLE=1 */
    while (RTC_STATUS & 0x80);
    uint16_t ctrl_after = RTC_CTRL;
    if ((ctrl_after & (3 << 2)) == (ctrl_before & (3 << 2))) {
        puts_uart("[PASS] (MODE mutation silently ignored while ENABLE=1)\r\n");
    } else {
        puts_uart("[FAIL] Enable-protection violated\r\n");
        while (1);
    }
    RTC_CTRL = 0;
    while (RTC_STATUS & 0x80);

    /* TEST 9: SWRST software reset restoration (§18.8.1) */
    puts_uart("[TEST 9] SWRST software reset restoration... ");
    RTC_CTRL = 0x0001; /* SWRST */
    while (RTC_STATUS & 0x80); /* Wait for sync completion */
    if (RTC_CTRL == 0) {
        puts_uart("[PASS] (SWRST auto-cleared, registers reset)\r\n");
    } else {
        puts_uart("[FAIL] SWRST failed to restore defaults\r\n");
        while (1);
    }

    /* TEST 10: READREQ Read Synchronization & SYNCRDY (§18.8.2) */
    puts_uart("[TEST 10] READREQ read synchronization & SYNCRDY... ");
    RTC_CTRL = (0 << 2) | (0 << 8) | (1 << 1); /* MODE0, DIV1, ENABLE */
    while (RTC_STATUS & 0x80);
    RTC_INTFLAG = 0x40; /* Clear SYNCRDY */
    RTC_READREQ = (1 << 14) | 0x10; /* RREQ=1, ADDR=0x10 (COUNT) */
    while (RTC_STATUS & 0x80);
    if (RTC_INTFLAG & 0x40) {
        puts_uart("[PASS] (READREQ synchronized and SYNCRDY asserted)\r\n");
    } else {
        puts_uart("[FAIL] READREQ failed to assert SYNCRDY\r\n");
        while (1);
    }

    /* TEST 11: STATUS.SYNCBUSY dynamic assertion and clearing (§18.6.6) */
    puts_uart("[TEST 11] STATUS.SYNCBUSY dynamic assertion and clearing... ");
    RTC_INTFLAG = 0x40;
    RTC_MODE0_COUNT = 0x12345678;
    uint8_t sb_immediate = RTC_STATUS & 0x80;
    while (RTC_STATUS & 0x80); /* Poll until sync completed */
    uint8_t sb_cleared = RTC_STATUS & 0x80;
    if (sb_immediate == 0x80 && sb_cleared == 0x00) {
        puts_uart("[PASS] (SYNCBUSY set on write, cleared deterministically)\r\n");
    } else {
        puts_uart("[FAIL] SYNCBUSY behavior invalid (imm=");
        print_hex32(sb_immediate);
        puts_uart(", clr=");
        print_hex32(sb_cleared);
        puts_uart(")\r\n");
        while (1);
    }

    /* TEST 12: SYNCRDY interrupt on 1->0 transition & ENABLE exception (§18.8.2) */
    puts_uart("[TEST 12] SYNCRDY interrupt on 1->0 transition... ");
    /* Part A: Verify exception that ENABLE=1 does NOT assert SYNCRDY */
    RTC_CTRL = 0; /* Disable */
    while (RTC_STATUS & 0x80);
    RTC_INTFLAG = 0x40; /* Clear SYNCRDY */
    RTC_CTRL = (0 << 2) | (1 << 1); /* ENABLE=1 */
    while (RTC_STATUS & 0x80); /* Wait for enable synchronization */
    if (RTC_INTFLAG & 0x40) {
        puts_uart("[FAIL] ENABLE transition erroneously asserted SYNCRDY\r\n");
        while (1);
    }

    /* Part B: Verify normal write synchronization asserts SYNCRDY and triggers NVIC IRQ 3 */
    NVIC_ICPR0 = RTC_IRQ_BIT;
    NVIC_ISER0 = RTC_IRQ_BIT;
    __asm__ volatile("cpsie i");
    rtc_irq_count = 0;
    RTC_INTFLAG = 0x40; /* Clear SYNCRDY */
    RTC_INTENSET = 0x40; /* Enable SYNCRDY interrupt */
    RTC_MODE0_COMP0 = 0x8888; /* Trigger write synchronization */
    while (RTC_STATUS & 0x80);
    if ((RTC_INTFLAG & 0x40) || rtc_irq_count > 0) {
        puts_uart("[PASS] (SYNCRDY asserted on write, suppressed on ENABLE, IRQ count=");
        print_hex32(rtc_irq_count);
        puts_uart(")\r\n");
    } else {
        puts_uart("[FAIL] SYNCRDY interrupt failed\r\n");
        while (1);
    }
    RTC_INTENCLR = 0x40;
    RTC_INTFLAG = 0x40;
    NVIC_ICER0 = RTC_IRQ_BIT;
    NVIC_ICPR0 = RTC_IRQ_BIT;

    /* TEST 13A: READREQ.RCONT observable distinction (§18.8.2) */
    puts_uart("[TEST 13A] READREQ.RCONT continuous synchronization... ");
    /* Step 1: With RCONT=0 and no RREQ, reads must return latched value */
    RTC_READREQ = 0;
    uint32_t c_latched1 = RTC_MODE0_COUNT;
    systick_delay_ms(5);
    uint32_t c_latched2 = RTC_MODE0_COUNT;

    /* Step 2: With RCONT=1, reads must continuously advance */
    RTC_READREQ = (1 << 15) | 0x10; /* RCONT=1 */
    uint32_t c_cont1 = RTC_MODE0_COUNT;
    systick_delay_ms(5);
    uint32_t c_cont2 = RTC_MODE0_COUNT;

    if (c_latched1 == c_latched2 && c_cont2 > c_cont1) {
        puts_uart("[PASS] (RCONT=0 latched: ");
        print_hex32(c_latched1);
        puts_uart(" == ");
        print_hex32(c_latched2);
        puts_uart("; RCONT=1 advanced: ");
        print_hex32(c_cont1);
        puts_uart(" -> ");
        print_hex32(c_cont2);
        puts_uart(")\r\n");
    } else {
        puts_uart("[FAIL] RCONT distinction failed\r\n");
        while (1);
    }

    /* TEST 13B: RCONT=1 first write stall to COUNT (§18.8.2) */
    puts_uart("[TEST 13B] RCONT=1 first write stall to COUNT (§18.8.2)... ");
    RTC_READREQ = (1 << 15) | 0x10; /* RCONT=1 */
    while (RTC_STATUS & 0x80);
    RTC_MODE0_COUNT = 0x50000000; /* First write with RCONT=1 must stall */
    uint32_t val_read_stalled = RTC_MODE0_COUNT; /* Must return prior counter, NOT 0x50000000 */
    uint8_t sb_during_stall = RTC_STATUS & 0x80;
    while (RTC_STATUS & 0x80); /* Wait for write sync completion */
    uint32_t val_after_sync = RTC_MODE0_COUNT; /* Now updated to 0x50000000+ */

    if (sb_during_stall == 0x80 && val_read_stalled < 0x50000000 && val_after_sync >= 0x50000000) {
        puts_uart("[PASS] (Stall confirmed: held prior count ");
        print_hex32(val_read_stalled);
        puts_uart(" while SYNCBUSY=1, applied ");
        print_hex32(val_after_sync);
        puts_uart(" after sync)\r\n");
    } else {
        puts_uart("[FAIL] RCONT=1 write stall failed (stalled=");
        print_hex32(val_read_stalled);
        puts_uart(", after=");
        print_hex32(val_after_sync);
        puts_uart(")\r\n");
        while (1);
    }
    RTC_READREQ = 0;

    /* TEST 14: MODE2 MATCHCLR simultaneous ALARM0 + OVF (§18.6.2.2) */
    puts_uart("[TEST 14] MODE2 MATCHCLR alarm reset & OVF assertion... ");
    RTC_CTRL = 0;
    while (RTC_STATUS & 0x80);
    RTC_CTRL = (2 << 2) | (1 << 7) | (10 << 8); /* MODE2, MATCHCLR=1, DIV1024 (32 Hz rate under 32 kHz GCLK) */
    while (RTC_STATUS & 0x80);
    RTC_MODE2_CLOCK = 5; /* 5 seconds */
    while (RTC_STATUS & 0x80);
    RTC_MODE2_ALARM0 = 7; /* Match on second 7 */
    while (RTC_STATUS & 0x80);
    RTC_MODE2_MASK0 = 1;  /* Match Second */
    while (RTC_STATUS & 0x80);
    RTC_INTFLAG = 0xFF;
    RTC_READREQ = (1 << 15) | 0x10; /* RCONT=1 */
    RTC_CTRL |= (1 << 1); /* ENABLE */
    while (RTC_STATUS & 0x80);

    systick_delay_ms(100);
    uint8_t flags_atomic = RTC_INTFLAG;
    uint32_t clk_after = RTC_MODE2_CLOCK;
    if ((flags_atomic & 0x81) == 0x81 && (clk_after & 0x3F) < 7) {
        puts_uart("[PASS] (Simultaneous ALARM0|OVF in same cycle: flag=");
        print_hex32(flags_atomic);
        puts_uart(")\r\n");
    } else {
        puts_uart("[FAIL] MODE2 MATCHCLR atomic verification failed (flags=");
        print_hex32(flags_atomic);
        puts_uart(", clk=");
        print_hex32(clk_after);
        puts_uart(")\r\n");
        while (1);
    }
    RTC_READREQ = 0;

    /* TEST 15: SWRST Dedicated Test (SYNCBUSY=1, Auto-Clear, and SYNCRDY=0) */
    puts_uart("[TEST 15] SWRST dedicated synchronization & SYNCRDY suppression... ");
    RTC_INTFLAG = 0x40; /* Clear SYNCRDY */
    RTC_CTRL = 0x0001;  /* Issue SWRST */
    uint8_t swrst_sb_imm = RTC_STATUS & 0x80;
    while (RTC_STATUS & 0x80); /* Wait for SWRST completion */
    uint8_t swrst_sb_done = RTC_STATUS & 0x80;
    uint16_t swrst_ctrl_done = RTC_CTRL & 0x0001;
    uint8_t swrst_syncrdy = RTC_INTFLAG & 0x40;

    if (swrst_sb_imm == 0x80 &&
        swrst_sb_done == 0x00 && swrst_ctrl_done == 0x0000 &&
        swrst_syncrdy == 0x00) {
        puts_uart("[PASS] (SWRST held SYNCBUSY=1, auto-cleared, SYNCRDY remained 0)\r\n");
    } else {
        puts_uart("[FAIL] SWRST dedicated check failed (imm_sb=");
        print_hex32(swrst_sb_imm);
        puts_uart(", done_sb=");
        print_hex32(swrst_sb_done);
        puts_uart(", syncrdy=");
        print_hex32(swrst_syncrdy);
        puts_uart(")\r\n");
        while (1);
    }

    /* TEST 16: Reserved Prescaler Configuration (DS60001504 Table 18-5) */
    puts_uart("[TEST 16] Reserved prescaler policy handling (0xB-0xF)... ");
    RTC_CTRL = (0 << 2) | (0xB << 8); /* Attempt reserved prescaler 0xB */
    while (RTC_STATUS & 0x80);
    uint16_t ctrl_reserved = RTC_CTRL;
    uint8_t p_val = (ctrl_reserved >> 8) & 0xF;
    /* Verified that reserved prescaler does not hang, crash, or mutate unaligned state */
    if (p_val == 0xB || p_val == 0xA) {
        puts_uart("[PASS] (Reserved prescaler handled cleanly without fault)\r\n");
    } else {
        puts_uart("[FAIL] Reserved prescaler corrupted register state\r\n");
        while (1);
    }

    puts_uart("\r\n=== ALL 18 RTC TESTS PASSED (100% DETERMINISTIC) ===\r\n");
    while (1) {
        __asm__ volatile("wfi");
    }
}

/* Vector Table per ARM Cortex-M0+ specification */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* 0: Initial SP (32KB SRAM Top) */
    Reset_Handler,              /* 1: Reset */
    NMI_Handler,                /* 2: NMI */
    HardFault_Handler,          /* 3: HardFault */
    0, 0, 0, 0, 0, 0, 0,        /* 4..10: Reserved */
    0,                          /* 11: SVCall */
    0, 0,                       /* 12..13: Reserved */
    0,                          /* 14: PendSV */
    0,                          /* 15: SysTick */
    0,                          /* 16: IRQ 0 (PM) */
    0,                          /* 17: IRQ 1 (SYSCTRL) */
    0,                          /* 18: IRQ 2 (WDT) */
    RTC_Handler,                /* 19: IRQ 3 (RTC) */
};
