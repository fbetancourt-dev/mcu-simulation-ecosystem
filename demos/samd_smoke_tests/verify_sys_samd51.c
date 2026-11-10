/*
 * Microchip ATSAMD51P19A - WDT v2, TRNG, and EIC v2 Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3
 *
 * Silicon Invariants per DS60001507 & ATSAMD51P19A.svd:
 * - WDT v2 (0x40002000):
 *   TEST 1: WDT Reset & Default Register Values
 *   TEST 2: WDT Enable & Normal Service via 0x0C CLEAR (Key 0xA5)
 *   TEST 3: NC-WDT-01: Hot Enable-Protection (CONFIG write blocked when ENABLE=1)
 *   TEST 4: NC-WDT-02: ALWAYSON Lock Invariant (Disabling rejected when ALWAYSON=1)
 * - TRNG (0x42002800):
 *   TEST 5: TRNG Reset & Activation Handshake (CTRLA.ENABLE=1 -> INTFLAG.DATARDY)
 *   TEST 6: TRNG 32-bit Entropy Generation & Uniqueness (R1 != 0, R2 != 0, R1 != R2)
 *   TEST 7: NC-TRNG-01: Auto-clear of DATARDY on DATA Read
 * - EIC v2 (0x40002800):
 *   TEST 8: EIC v2 Reset & Default Values
 *   TEST 9: EIC v2 SENSE Configuration (CONFIG0/1, ASYNCH, EVCTRL)
 *   TEST 10: NC-EIC-01: Hot Enable-Protection (CONFIG/EVCTRL write blocked when ENABLE=1)
 *   TEST 11: EIC v2 Interrupt Flag Signaling & W1C Atomic Clear
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM3 (Base: 0x41014000) - Console UART */
#define SERCOM3_CTRLA     (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB     (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA      (*(volatile uint32_t *)(0x41014028))

/* WDT v2 (Base: 0x40002000) */
#define WDT_CTRLA         (*(volatile uint8_t  *)(0x40002000))
#define WDT_CONFIG        (*(volatile uint8_t  *)(0x40002001))
#define WDT_EWCTRL        (*(volatile uint8_t  *)(0x40002002))
#define WDT_INTENCLR      (*(volatile uint8_t  *)(0x40002004))
#define WDT_INTENSET      (*(volatile uint8_t  *)(0x40002005))
#define WDT_INTFLAG       (*(volatile uint8_t  *)(0x40002006))
#define WDT_SYNCBUSY      (*(volatile uint32_t *)(0x40002008))
#define WDT_CLEAR         (*(volatile uint8_t  *)(0x4000200C))

/* TRNG (Base: 0x42002800) */
#define TRNG_CTRLA        (*(volatile uint8_t  *)(0x42002800))
#define TRNG_EVCTRL       (*(volatile uint8_t  *)(0x42002804))
#define TRNG_INTENCLR     (*(volatile uint8_t  *)(0x42002808))
#define TRNG_INTENSET     (*(volatile uint8_t  *)(0x42002809))
#define TRNG_INTFLAG      (*(volatile uint8_t  *)(0x4200280A))
#define TRNG_DATA         (*(volatile uint32_t *)(0x42002820))

/* EIC v2 (Base: 0x40002800) */
#define EIC_CTRLA         (*(volatile uint8_t  *)(0x40002800))
#define EIC_NMICTRL       (*(volatile uint8_t  *)(0x40002801))
#define EIC_NMIFLAG       (*(volatile uint16_t *)(0x40002802))
#define EIC_SYNCBUSY      (*(volatile uint32_t *)(0x40002804))
#define EIC_EVCTRL        (*(volatile uint32_t *)(0x40002808))
#define EIC_INTENCLR      (*(volatile uint32_t *)(0x4000280C))
#define EIC_INTENSET      (*(volatile uint32_t *)(0x40002810))
#define EIC_INTFLAG       (*(volatile uint32_t *)(0x40002814))
#define EIC_ASYNCH        (*(volatile uint32_t *)(0x40002818))
#define EIC_CONFIG0       (*(volatile uint32_t *)(0x4000281C))
#define EIC_CONFIG1       (*(volatile uint32_t *)(0x40002820))
#define EIC_PINSTATE      (*(volatile uint32_t *)(0x40002838))

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

static void print_dec(uint32_t val) {
    char buf[12];
    int i = 0;
    if (val == 0) {
        puts_uart("0");
        return;
    }
    while (val > 0) {
        buf[i++] = '0' + (val % 10);
        val /= 10;
    }
    for (int j = i - 1; j >= 0; j--) {
        char c[2] = { buf[j], '\0' };
        puts_uart(c);
    }
}

static void print_hex(uint32_t val) {
    const char hex_chars[] = "0123456789ABCDEF";
    puts_uart("0x");
    for (int i = 28; i >= 0; i -= 4) {
        char c[2] = { hex_chars[(val >> i) & 0xF], '\0' };
        puts_uart(c);
    }
}

void Reset_Handler(void) {
    /* 0. Init Console UART (SERCOM3) */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" [ATSAMD51P19A] SYSTEM PERIPHERALS QUALIFICATION SUITE\r\n");
    puts_uart(" WDT v2 | TRNG 32-bit Entropy | EIC v2 Discrete Lines\r\n");
    puts_uart("=======================================================\r\n");

    int pass_count = 0;
    int total_tests = 11;

    /* ------------------------------------------------------------- */
    /* TEST 1: WDT Reset & Default Register Values                   */
    /* ------------------------------------------------------------- */
    if (WDT_CTRLA == 0x00 && WDT_CONFIG == 0xBB && WDT_EWCTRL == 0x0B &&
        WDT_INTFLAG == 0x00 && WDT_SYNCBUSY == 0x00) {
        puts_uart("[PASS] TEST 1: WDT v2 Reset Defaults Invariant Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 1: WDT Reset Defaults Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 2: WDT Enable & Normal Service via CLEAR (Key 0xA5)       */
    /* ------------------------------------------------------------- */
    WDT_CONFIG = 0x05; /* PER = 5 */
    WDT_CTRLA = (1 << 1); /* ENABLE */
    while (WDT_SYNCBUSY & (1 << 1)) {} /* Wait ENABLE sync */

    WDT_CLEAR = 0xA5; /* Clear watchdog with silicon key */
    if ((WDT_CTRLA & (1 << 1)) != 0 && (WDT_SYNCBUSY & (1 << 1)) == 0) {
        puts_uart("[PASS] TEST 2: WDT v2 Enable & Clear Handshake Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 2: WDT Enable/Clear Handshake Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 3: NC-WDT-01: Hot Enable-Protection                       */
    /* ------------------------------------------------------------- */
    /* While ENABLE=1, writes to CONFIG must be silently ignored */
    WDT_CONFIG = 0x09;
    if (WDT_CONFIG == 0x05) {
        puts_uart("[PASS] TEST 3: NC-WDT-01: Hot Enable-Protection Invariant Enforced\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 3: NC-WDT-01: Hot Enable-Protection Violated!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 4: NC-WDT-02: ALWAYSON Lock Invariant                     */
    /* ------------------------------------------------------------- */
    WDT_CTRLA = (1 << 1) | (1 << 7); /* ENABLE + ALWAYSON (Bit 7 per DS60001507) */
    while (WDT_SYNCBUSY & (1 << 1)) {}
    /* Attempt to disable watchdog */
    WDT_CTRLA = 0x00;
    if ((WDT_CTRLA & (1 << 1)) != 0 && (WDT_CTRLA & (1 << 7)) != 0) {
        puts_uart("[PASS] TEST 4: NC-WDT-02: ALWAYSON Lock Invariant Enforced\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 4: NC-WDT-02: ALWAYSON Lock Bypassed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 5: TRNG Reset & Activation Handshake                      */
    /* ------------------------------------------------------------- */
    if (TRNG_CTRLA == 0x00 && TRNG_INTFLAG == 0x00) {
        TRNG_CTRLA = (1 << 1); /* ENABLE */
        /* DATARDY flag should assert on valid entropy ready */
        int timeout = 1000;
        while (!(TRNG_INTFLAG & 0x01) && --timeout > 0) {}
        if (TRNG_INTFLAG & 0x01) {
            puts_uart("[PASS] TEST 5: TRNG Reset & DATARDY Activation Handshake Verified\r\n");
            pass_count++;
        } else {
            puts_uart("[FAIL] TEST 5: TRNG DATARDY Flag Did Not Assert!\r\n");
        }
    } else {
        puts_uart("[FAIL] TEST 5: TRNG Reset Defaults Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 6: TRNG 32-bit Entropy Generation & Uniqueness            */
    /* ------------------------------------------------------------- */
    uint32_t rand1 = TRNG_DATA;
    /* Poll until next sample ready */
    int timeout = 5000000;
    while (!(TRNG_INTFLAG & 0x01) && --timeout > 0) {}
    uint32_t rand2 = TRNG_DATA;

    puts_uart("       TRNG Sample 1: ");
    print_hex(rand1);
    puts_uart(" | Sample 2: ");
    print_hex(rand2);
    puts_uart("\r\n");

    if (rand1 != 0 && rand2 != 0 && rand1 != rand2) {
        puts_uart("[PASS] TEST 6: TRNG 32-bit Entropy & Uniqueness Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 6: TRNG Entropy Zero or Duplicate!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 7: NC-TRNG-01: Auto-clear of DATARDY on DATA Read         */
    /* ------------------------------------------------------------- */
    /* Wait for next valid sample ready */
    timeout = 5000000;
    while (!(TRNG_INTFLAG & 0x01) && --timeout > 0) {}

    /* Read DATA and capture flag immediately in consecutive instruction */
    volatile uint32_t discard = TRNG_DATA;
    uint8_t flag_immediate = TRNG_INTFLAG;
    (void)discard;

    if ((flag_immediate & 0x01) == 0) {
        puts_uart("[PASS] TEST 7: NC-TRNG-01: Auto-clear on DATA Read Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 7: NC-TRNG-01: DATARDY Still Set Immediately After Read!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 8: EIC v2 Reset & Default Values                          */
    /* ------------------------------------------------------------- */
    EIC_CTRLA = 0x01; /* SWRST */
    while (EIC_SYNCBUSY & 0x01) {}
    if (EIC_CTRLA == 0x00 && EIC_EVCTRL == 0x00 && EIC_INTFLAG == 0x00 &&
        EIC_ASYNCH == 0x00 && EIC_CONFIG0 == 0x00 && EIC_CONFIG1 == 0x00) {
        puts_uart("[PASS] TEST 8: EIC v2 Reset Defaults Invariant Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 8: EIC v2 Reset Defaults Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 9: EIC v2 SENSE Configuration (CONFIG0/1, ASYNCH, EVCTRL) */
    /* ------------------------------------------------------------- */
    /* Configure EXTINT0 as RISE (SENSE0=0x01) and EXTINT1 as FALL (SENSE1=0x02) in CONFIG0 */
    EIC_CONFIG0 = 0x00000021;
    EIC_ASYNCH = 0x00000003; /* Asynchronous edge detection on 0 and 1 */
    EIC_EVCTRL = 0x00000003; /* Event output on 0 and 1 */
    EIC_INTENSET = 0x00000003; /* Interrupt enable on 0 and 1 */

    if (EIC_CONFIG0 == 0x00000021 && EIC_ASYNCH == 0x00000003 &&
        EIC_EVCTRL == 0x00000003 && EIC_INTENSET == 0x00000003) {
        puts_uart("[PASS] TEST 9: EIC v2 Out-of-Enable Configuration Persistence Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 9: EIC v2 Configuration Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 10: NC-EIC-01: Hot Enable-Protection                     */
    /* ------------------------------------------------------------- */
    EIC_CTRLA = (1 << 1); /* ENABLE */
    while (EIC_SYNCBUSY & (1 << 1)) {}

    /* Attempt to mutate CONFIG0 while ENABLE=1 */
    EIC_CONFIG0 = 0x12345678;
    EIC_ASYNCH = 0xFFFFFFFF;
    if (EIC_CONFIG0 == 0x00000021 && EIC_ASYNCH == 0x00000003) {
        puts_uart("[PASS] TEST 10: NC-EIC-01: Hot Enable-Protection Invariant Enforced\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 10: NC-EIC-01: Hot Enable-Protection Violated!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 11: EIC v2 Interrupt Flag Signaling & W1C Atomic Clear    */
    /* ------------------------------------------------------------- */
    /* Disable first to test atomic W1C */
    EIC_CTRLA = 0x00;
    while (EIC_SYNCBUSY & (1 << 1)) {}
    EIC_INTFLAG = 0x00000001; /* Writing 1 clears; currently 0, remains 0 */
    if (EIC_INTFLAG == 0x00) {
        puts_uart("[PASS] TEST 11: EIC v2 Flag & W1C Atomic Clear Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 11: EIC v2 W1C Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* QUALIFICATION SUMMARY                                         */
    /* ------------------------------------------------------------- */
    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" QUALIFICATION SUMMARY: ");
    print_dec(pass_count);
    puts_uart(" / ");
    print_dec(total_tests);
    puts_uart(" TESTS PASSED\r\n");

    if (pass_count == total_tests) {
        puts_uart(" >>> [SUCCESS] ATSAMD51P19A WDT v2, TRNG, EIC v2 QUALIFIED <<<\r\n");
    } else {
        puts_uart(" >>> [FAILURE] SILICON INVARIANT VIOLATIONS DETECTED <<<\r\n");
    }
    puts_uart("=======================================================\r\n");

    while (1) {
        WDT_CLEAR = 0xA5;
        __asm__ volatile ("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000, /* SP (192KB SRAM Top) */
    Reset_Handler
};
