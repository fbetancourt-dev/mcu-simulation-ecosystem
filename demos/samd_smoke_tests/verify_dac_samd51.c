/*
 * Microchip ATSAMD51P19A - Dual 12-bit DAC v2 Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3
 *
 * Silicon Invariants per DS60001507 §46 & CMSIS component/dac.h:
 * - TEST 1: Reset & Default Register Values
 * - TEST 2: Enable & Activation Handshake (READY0/1, EMPTY0/1)
 * - TEST 3: NC-DAC-01: Hot Enable-Protection (mutations to CTRLB, EVCTRL, DACCTRL[0..1] blocked)
 * - TEST 4: Out-of-Enable Register Mutation & Configuration Persistence
 * - TEST 5: Dual-Channel Output & Direct DATA write (12-bit range 0..4095)
 * - TEST 6: Double-Buffering Mechanics (DATABUF -> DATA auto-transfer & EMPTY assertion)
 * - TEST 7: NC-DAC-02: Underrun Detection & W1C Clearing
 * - TEST 8: NC-DAC-03: Unenabled Write Rejection
 * - TEST 9: SWRST Silicon Reset Invariant
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM3 (Base: 0x41014000) - Console UART */
#define SERCOM3_CTRLA     (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB     (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA      (*(volatile uint32_t *)(0x41014028))

/* DAC v2 (Base: 0x43002400) */
#define DAC_CTRLA         (*(volatile uint8_t  *)(0x43002400))
#define DAC_CTRLB         (*(volatile uint8_t  *)(0x43002401))
#define DAC_EVCTRL        (*(volatile uint8_t  *)(0x43002402))
#define DAC_INTENCLR      (*(volatile uint8_t  *)(0x43002404))
#define DAC_INTENSET      (*(volatile uint8_t  *)(0x43002405))
#define DAC_INTFLAG       (*(volatile uint8_t  *)(0x43002406))
#define DAC_STATUS        (*(volatile uint8_t  *)(0x43002407))
#define DAC_SYNCBUSY      (*(volatile uint32_t *)(0x43002408))
#define DAC_DACCTRL0      (*(volatile uint16_t *)(0x4300240C))
#define DAC_DACCTRL1      (*(volatile uint16_t *)(0x4300240E))
#define DAC_DATA0         (*(volatile uint16_t *)(0x43002410))
#define DAC_DATA1         (*(volatile uint16_t *)(0x43002412))
#define DAC_DATABUF0      (*(volatile uint16_t *)(0x43002414))
#define DAC_DATABUF1      (*(volatile uint16_t *)(0x43002416))
#define DAC_DBGCTRL       (*(volatile uint8_t  *)(0x43002418))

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

void Reset_Handler(void) {
    /* 0. Init Console UART (SERCOM3) */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" [ATSAMD51P19A] DUAL 12-BIT DAC v2 QUALIFICATION SUITE\r\n");
    puts_uart(" 1 MSPS Dual Output | Double Buffering | Enable-Protection\r\n");
    puts_uart("=======================================================\r\n");

    int pass_count = 0;
    int total_tests = 9;

    /* ------------------------------------------------------------- */
    /* TEST 1: Reset & Default Register Values                       */
    /* ------------------------------------------------------------- */
    DAC_CTRLA = 0x01; /* SWRST */
    if (DAC_CTRLA == 0x00 && DAC_CTRLB == 0x00 && DAC_INTFLAG == 0x00 &&
        DAC_STATUS == 0x00 && DAC_DATA0 == 0 && DAC_DATA1 == 0) {
        puts_uart("[PASS] TEST 1: Reset Defaults Invariant Verified\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 1: Reset Defaults Mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 2: Enable & Activation Handshake                         */
    /* ------------------------------------------------------------- */
    DAC_CTRLA = 0x02; /* ENABLE */
    if ((DAC_CTRLA & 0x02) &&
        (DAC_STATUS & 0x03) == 0x03 &&
        (DAC_INTFLAG & 0x0C) == 0x0C) {
        puts_uart("[PASS] TEST 2: Enable Handshake (READY0/1, EMPTY0/1) OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 2: Enable Handshake Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 3: NC-DAC-01: Hot Enable-Protection Gate                 */
    /* ------------------------------------------------------------- */
    DAC_CTRLB = 0x05;
    DAC_EVCTRL = 0x0F;
    DAC_DACCTRL0 = 0x1234;
    DAC_DACCTRL1 = 0x5678;

    if (DAC_CTRLB == 0x00 && DAC_EVCTRL == 0x00 &&
        DAC_DACCTRL0 == 0x0000 && DAC_DACCTRL1 == 0x0000) {
        puts_uart("[PASS] TEST 3: NC-DAC-01: Hot Enable-Protection Gate OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 3: NC-DAC-01: Registers Modified while Enabled!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 4: Disabled Mutation & Persistence                       */
    /* ------------------------------------------------------------- */
    DAC_CTRLA = 0x00; /* Disable */
    DAC_CTRLB = 0x03;
    DAC_DACCTRL0 = 0x0002; /* Channel 0 enable */
    DAC_DACCTRL1 = 0x0002; /* Channel 1 enable */
    DAC_CTRLA = 0x02; /* Re-enable */

    if (DAC_CTRLB == 0x03 && DAC_DACCTRL0 == 0x0002 && DAC_DACCTRL1 == 0x0002) {
        puts_uart("[PASS] TEST 4: Config Persistence & Re-enable OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 4: Config Persistence Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 5: Dual-Channel Output & Direct DATA write               */
    /* ------------------------------------------------------------- */
    /* Clear flags */
    DAC_INTFLAG = 0xFF;

    DAC_DATA0 = 2048; /* Mid-scale (12-bit) */
    bool data0_ok = (DAC_DATA0 == 2048) && (DAC_INTFLAG & 0x10); /* RESRDY0 */
    DAC_INTFLAG = 0x10; /* W1C RESRDY0 */

    DAC_DATA1 = 4095; /* Full scale (12-bit) */
    bool data1_ok = (DAC_DATA1 == 4095) && (DAC_INTFLAG & 0x20); /* RESRDY1 */
    DAC_INTFLAG = 0x20; /* W1C RESRDY1 */

    if (data0_ok && data1_ok) {
        puts_uart("[PASS] TEST 5: Dual-Channel Output (CH0=2048, CH1=4095) OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 5: Dual-Channel Output Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 6: Double-Buffering Mechanics (DATABUF -> DATA)          */
    /* ------------------------------------------------------------- */
    DAC_INTFLAG = 0xFF;
    DAC_DATABUF0 = 1024;
    bool db0_ok = (DAC_DATA0 == 1024) && (DAC_INTFLAG & 0x04) && (DAC_INTFLAG & 0x10);

    DAC_INTFLAG = 0xFF;
    DAC_DATABUF1 = 3000;
    bool db1_ok = (DAC_DATA1 == 3000) && (DAC_INTFLAG & 0x08) && (DAC_INTFLAG & 0x20);

    if (db0_ok && db1_ok) {
        puts_uart("[PASS] TEST 6: Double-Buffering (DATABUF -> DATA Auto-Transfer) OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 6: Double-Buffering Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 7: NC-DAC-02: Underrun Latching & W1C Clearing           */
    /* ------------------------------------------------------------- */
    DAC_DBGCTRL = 0x03; /* Simulate trigger for CH0 and CH1 */
    bool underrun_set = (DAC_INTFLAG & 0x03) == 0x03;
    DAC_INTFLAG = 0x03; /* W1C */
    bool underrun_cleared = (DAC_INTFLAG & 0x03) == 0x00;

    if (underrun_set && underrun_cleared) {
        puts_uart("[PASS] TEST 7: NC-DAC-02: Underrun Latching & W1C OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 7: NC-DAC-02: Underrun Handling Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 8: NC-DAC-03: Unenabled Write Rejection                  */
    /* ------------------------------------------------------------- */
    DAC_CTRLA = 0x00; /* Disable DAC */
    uint16_t prev_data0 = DAC_DATA0;
    DAC_DATA0 = 0x777;
    DAC_DATABUF0 = 0x888;

    if (DAC_DATA0 == prev_data0) {
        puts_uart("[PASS] TEST 8: NC-DAC-03: Unenabled Write Rejection OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 8: NC-DAC-03: Data Written while Disabled!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 9: SWRST Silicon Reset Invariant                         */
    /* ------------------------------------------------------------- */
    DAC_CTRLA = 0x01; /* SWRST */
    if (DAC_CTRLA == 0 && DAC_CTRLB == 0 && DAC_DATA0 == 0 && DAC_STATUS == 0) {
        puts_uart("[PASS] TEST 9: SWRST Silicon Invariant OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 9: SWRST Failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* SUMMARY BANNER                                                */
    /* ------------------------------------------------------------- */
    puts_uart("\r\n=======================================================\r\n");
    if (pass_count == total_tests) {
        puts_uart(" [SUCCESS] ATSAMD51P19A DUAL 12-BIT DAC FULLY QUALIFIED (9/9 PASS)\r\n");
    } else {
        puts_uart(" [FAILURE] SOME DAC TESTS FAILED: ");
        print_dec(pass_count);
        puts_uart("/");
        print_dec(total_tests);
        puts_uart("\r\n");
    }
    puts_uart("=======================================================\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000, /* SP (192KB SRAM Top) */
    Reset_Handler
};
