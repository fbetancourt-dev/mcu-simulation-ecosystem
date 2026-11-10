/*
 * Microchip ATSAMD20E18A - 10-bit DAC v1 Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3
 *
 * Silicon Invariants per DS60001504 §32 & CMSIS component/dac.h:
 * - TEST 1: Reset Defaults & SWRST Invariant
 * - TEST 2: Enable Handshake & INTFLAG.EMPTY Initial State
 * - TEST 3: NC-DAC-D20-01: Hot Enable-Protection (CTRLB, EVCTRL writes ignored while ENABLE==1)
 * - TEST 4: Direct 10-bit Output (DATA write & 1023 Full Scale)
 * - TEST 5: Double-Buffering Mechanics (DATABUF -> DATA Auto-Transfer)
 * - TEST 6: NC-DAC-D20-02: Unenabled Write Rejection
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM0 (Base: 0x42000800) - Console UART */
#define SERCOM0_CTRLA     (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB     (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA      (*(volatile uint32_t *)(0x42000828))

/* DAC v1 (Base: 0x42004800, IRQ 25) */
#define DAC_CTRLA         (*(volatile uint8_t  *)(0x42004800))
#define DAC_CTRLB         (*(volatile uint8_t  *)(0x42004801))
#define DAC_EVCTRL        (*(volatile uint8_t  *)(0x42004802))
#define DAC_INTENCLR      (*(volatile uint8_t  *)(0x42004804))
#define DAC_INTENSET      (*(volatile uint8_t  *)(0x42004805))
#define DAC_INTFLAG       (*(volatile uint8_t  *)(0x42004806))
#define DAC_STATUS        (*(volatile uint8_t  *)(0x42004807))
#define DAC_DATA          (*(volatile uint16_t *)(0x42004808))
#define DAC_DATABUF       (*(volatile uint16_t *)(0x4200480C))

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    /* SERCOM0 UART init */
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" [ATSAMD20E18A] 10-BIT DAC v1 QUALIFICATION SUITE\r\n");
    puts_uart(" 350 ksps Output | 10-bit Double-Buffering | Enable-Prot\r\n");
    puts_uart("=======================================================\r\n");

    int pass_count = 0;
    int total_tests = 6;

    /* TEST 1: Reset Defaults */
    DAC_CTRLA = 0x01; /* SWRST */
    if (DAC_CTRLA == 0 && DAC_CTRLB == 0 && DAC_DATA == 0 && DAC_INTFLAG == 0) {
        puts_uart("[PASS] TEST 1: Reset Defaults Invariant OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 1: Reset Defaults Mismatch!\r\n");
    }

    /* TEST 2: Enable Handshake */
    DAC_CTRLA = 0x02; /* ENABLE */
    if ((DAC_CTRLA & 0x02) && (DAC_INTFLAG & 0x02)) { /* EMPTY */
        puts_uart("[PASS] TEST 2: Enable Handshake & EMPTY Initial State OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 2: Enable Handshake Failed!\r\n");
    }

    /* TEST 3: NC-DAC-D20-01: Hot Enable-Protection */
    DAC_CTRLB = 0x55;
    DAC_EVCTRL = 0x03;
    if (DAC_CTRLB == 0x00 && DAC_EVCTRL == 0x00) {
        puts_uart("[PASS] TEST 3: NC-DAC-D20-01: Enable-Protection Gate OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 3: Registers Modified While Enabled!\r\n");
    }

    /* TEST 4: Direct 10-bit Output (DATA write) */
    DAC_DATA = 512; /* Mid-scale (10-bit) */
    if (DAC_DATA == 512) {
        puts_uart("[PASS] TEST 4: Direct Output (DATA=512) OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 4: DATA Output Failed!\r\n");
    }

    /* TEST 5: Double-Buffering Mechanics */
    DAC_DATABUF = 1023; /* Full scale */
    if (DAC_DATA == 1023 && (DAC_INTFLAG & 0x02)) {
        puts_uart("[PASS] TEST 5: Double-Buffering (DATABUF -> DATA Auto-Transfer) OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 5: Double-Buffering Failed!\r\n");
    }

    /* TEST 6: NC-DAC-D20-02: Unenabled Write Rejection */
    DAC_CTRLA = 0x00; /* Disable */
    DAC_DATA = 0x123;
    if (DAC_DATA == 1023) {
        puts_uart("[PASS] TEST 6: NC-DAC-D20-02: Unenabled Write Rejection OK\r\n");
        pass_count++;
    } else {
        puts_uart("[FAIL] TEST 6: Data Written while Disabled!\r\n");
    }

    puts_uart("\r\n=======================================================\r\n");
    if (pass_count == total_tests) {
        puts_uart(" [SUCCESS] ATSAMD20E18A 10-BIT DAC FULLY QUALIFIED (6/6 PASS)\r\n");
    } else {
        puts_uart(" [FAILURE] SOME DAC TESTS FAILED\r\n");
    }
    puts_uart("=======================================================\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000, /* SP (32KB SRAM Top) */
    Reset_Handler
};
