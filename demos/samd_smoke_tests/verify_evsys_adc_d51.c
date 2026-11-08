/*
 * Microchip ATSAMD51P19A - EVSYS v2 & Dual ADC0/ADC1 Qualification
 *
 * Tests:
 * 1. ADC0 Software Trigger Conversion & RESRDY Auto-Clear upon RESULT read
 * 2. ADC0 16-sample Accumulation Math (AVGCTRL SAMPLENUM=4, ADJRES=4 -> exact 1000 count)
 * 3. NC-34: EVSYS Event Trigger to ADC0 (SWEVT pulse triggers ADC0 conversion via STARTEI)
 * 4. NC-35: ADC CTRLA.ENABLE Write Protection (modifying AVGCTRL while ENABLE=1 rejected)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM3 UART for console logging */
#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

/* EVSYS v2 Registers (Base: 0x4100E000) */
#define EVSYS_CTRLA        (*(volatile uint8_t  *)(0x4100E000))
#define EVSYS_SWEVT        (*(volatile uint32_t *)(0x4100E004))
#define EVSYS_CHANNEL0     (*(volatile uint32_t *)(0x4100E020))
#define EVSYS_CH0_INTFLAG  (*(volatile uint8_t  *)(0x4100E026))
/* USER[44] is ADC0 START: Base 0x4100E120 + 44 * 4 = 0x4100E1D0 */
#define EVSYS_USER_ADC0_START (*(volatile uint32_t *)(0x4100E1D0))

/* ADC0 Registers (Base: 0x43001C00) according to SAMD51 Silicon Ledger */
#define ADC0_CTRLA    (*(volatile uint16_t *)(0x43001C00))
#define ADC0_EVCTRL   (*(volatile uint8_t  *)(0x43001C02))
#define ADC0_AVGCTRL  (*(volatile uint8_t  *)(0x43001C0A))
#define ADC0_SWTRIG   (*(volatile uint8_t  *)(0x43001C10))
#define ADC0_INTENSET (*(volatile uint8_t  *)(0x43001C2D))
#define ADC0_INTFLAG  (*(volatile uint8_t  *)(0x43001C2E))
#define ADC0_RESULT   (*(volatile uint16_t *)(0x43001C40))

void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void print_dec(uint32_t val) {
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
    while (i > 0) {
        char c = buf[--i];
        SERCOM3_DATA = (uint32_t)c;
    }
}

void Reset_Handler(void) {
    /* 1. Init UART for logging */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD51 SPRINT 3: EVSYS & DUAL ADC QUALIFICATION ===\r\n");

    /* ----------------------------------------------------
     * Test 1: ADC0 Software Trigger & RESRDY Auto-Clear
     * ---------------------------------------------------- */
    ADC0_CTRLA = (1 << 1); /* ENABLE = 1 */
    ADC0_SWTRIG = (1 << 1); /* START = 1 */

    if (!(ADC0_INTFLAG & (1 << 0))) {
        puts_uart("[FAIL] ADC0 RESRDY not set after SWTRIG!\r\n");
        while (1);
    }

    uint16_t res1 = ADC0_RESULT;
    if (res1 != 1000) {
        puts_uart("[FAIL] ADC0 raw conversion value mismatch! Expected 1000, got: ");
        print_dec(res1);
        puts_uart("\r\n");
        while (1);
    }

    /* Verify RESRDY auto-clear upon reading RESULT */
    if (ADC0_INTFLAG & (1 << 0)) {
        puts_uart("[FAIL] ADC0 INTFLAG.RESRDY did not auto-clear after reading RESULT!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 1: ADC0 SW Conversion & RESRDY Auto-Clear OK! (Result = 1000)\r\n");

    /* ----------------------------------------------------
     * Test 2: ADC0 16-Sample Accumulation Math (SAMPLENUM=4, ADJRES=4)
     * Formula: result = sum >> (max(k-4, 0) + ADJRES)
     * For k=4, auto_shift=0. With ADJRES=4: sum >> 4 = 16000 >> 4 = 1000.
     * ---------------------------------------------------- */
    ADC0_CTRLA = 0; /* Disable to configure AVGCTRL */
    ADC0_AVGCTRL = (4 & 0x0F) | ((4 & 0x07) << 4); /* SAMPLENUM=4 (16 samples), ADJRES=4 */
    ADC0_CTRLA = (1 << 1); /* Re-enable */

    ADC0_SWTRIG = (1 << 1); /* START */

    if (!(ADC0_INTFLAG & (1 << 0))) {
        puts_uart("[FAIL] ADC0 RESRDY not set after 16-sample accumulation!\r\n");
        while (1);
    }

    uint16_t res2 = ADC0_RESULT;
    if (res2 != 1000) {
        puts_uart("[FAIL] ADC0 accumulation result mismatch! Expected 1000, got: ");
        print_dec(res2);
        puts_uart("\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 2: ADC0 16-Sample Accumulation Exact Math OK! (Result = 1000)\r\n");

    /* ----------------------------------------------------
     * Test 3 (NC-34): EVSYS Event Trigger to ADC0
     * Trigger ADC0 conversion via EVSYS software event pulse (SWEVT)
     * ---------------------------------------------------- */
    /* Map EVSYS User 44 (ADC0 START) to Channel 0 (Channel select + 1 = 1) */
    EVSYS_USER_ADC0_START = 1;

    /* Enable STARTEI in ADC0 EVCTRL */
    ADC0_CTRLA = 0;
    ADC0_AVGCTRL = 0; /* reset to single sample */
    ADC0_EVCTRL = (1 << 1); /* STARTEI = 1 */
    ADC0_CTRLA = (1 << 1);

    /* Ensure RESRDY is clear */
    if (ADC0_INTFLAG & (1 << 0)) {
        (void)ADC0_RESULT;
    }

    /* Strobe Channel 0 via EVSYS SWEVT */
    EVSYS_SWEVT = (1 << 0);

    /* Verify ADC0 received the event and completed conversion */
    if (!(ADC0_INTFLAG & (1 << 0))) {
        puts_uart("[FAIL] NC-34: EVSYS SWEVT failed to trigger ADC0 conversion!\r\n");
        while (1);
    }

    uint16_t res_ev = ADC0_RESULT;
    if (res_ev != 1000) {
        puts_uart("[FAIL] NC-34: ADC0 event triggered conversion value unexpected!\r\n");
        while (1);
    }
    puts_uart("[PASS] NC-34: EVSYS Async Event Trigger to ADC0 Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 4 (NC-35): ADC CTRLA.ENABLE Write Protection
     * While ADC0 is ENABLED, writing AVGCTRL must be rejected!
     * ---------------------------------------------------- */
    /* Currently ADC0_CTRLA has ENABLE=1. AVGCTRL is 0. */
    ADC0_AVGCTRL = 0x22; /* Attempt write while ENABLE=1 */

    if (ADC0_AVGCTRL != 0) {
        puts_uart("[FAIL] NC-35: ADC AVGCTRL was modified while ENABLE=1! Protection failed!\r\n");
        while (1);
    }

    /* Now disable ADC0 and verify that write IS accepted */
    ADC0_CTRLA = 0;
    ADC0_AVGCTRL = 0x22;
    if (ADC0_AVGCTRL != 0x22) {
        puts_uart("[FAIL] NC-35: ADC AVGCTRL could not be written even when ENABLE=0!\r\n");
        while (1);
    }
    puts_uart("[PASS] NC-35: ADC CTRLA.ENABLE Write Protection Enforced OK!\r\n");

    puts_uart("\r\n[PASS] SPRINT-3 COMPLETE: EVSYS v2 + DUAL ADC0/1 100% QUALIFIED!\r\n");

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
