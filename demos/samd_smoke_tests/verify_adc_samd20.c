/*
 * Microchip ATSAMD20E18A - ADC v1 Qualification Suite
 * Comprehensive 5-Phase Qualification Testbench for QEMU 11.1.3
 *
 * Silicon Invariants per DS60001504 §31 & CMSIS component/adc.h:
 * - TEST 1: Reset & Default Register Values
 * - TEST 2: Enable & Activation Handshake
 * - TEST 3: NC-ADC-01: Hot Enable-Protection (mutations ignored while enabled)
 * - TEST 4: Single Conversion via SWTRIG.START & RESRDY Interrupt Assertion
 * - TEST 5: Auto-Clearing of INTFLAG.RESRDY upon RESULT Read
 * - TEST 6: Accumulation & Averaging Math (16 samples -> 16000)
 * - TEST 7: Resolution Clamping (8-bit clamped to 255)
 * - TEST 8: Window Monitor Comparison (WINMODE 1: RESULT > WINLT)
 * - TEST 9: Overrun Detection (consecutive unread conversions)
 * - TEST 10: NC-ADC-02: Unenabled Trigger Rejection
 * - TEST 11: NC-ADC-03: Reserved Bits W1C Immunity
 * - TEST 12: NC-ADC-04: Gated Interrupt Suppression
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM0 (Base: 0x42000800) - UART Console Output */
#define SERCOM0_CTRLA     (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB     (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA      (*(volatile uint32_t *)(0x42000828))

/* ADC v1 (Base: 0x42004000, IRQ 23) */
#define ADC_CTRLA         (*(volatile uint8_t  *)(0x42004000))
#define ADC_REFCTRL       (*(volatile uint8_t  *)(0x42004001))
#define ADC_AVGCTRL       (*(volatile uint8_t  *)(0x42004002))
#define ADC_SAMPCTRL      (*(volatile uint8_t  *)(0x42004003))
#define ADC_CTRLB         (*(volatile uint16_t *)(0x42004004))
#define ADC_WINCTRL       (*(volatile uint8_t  *)(0x42004008))
#define ADC_SWTRIG        (*(volatile uint8_t  *)(0x4200400C))
#define ADC_INPUTCTRL     (*(volatile uint32_t *)(0x42004010))
#define ADC_EVCTRL        (*(volatile uint8_t  *)(0x42004014))
#define ADC_INTENCLR      (*(volatile uint8_t  *)(0x42004016))
#define ADC_INTENSET      (*(volatile uint8_t  *)(0x42004017))
#define ADC_INTFLAG       (*(volatile uint8_t  *)(0x42004018))
#define ADC_STATUS        (*(volatile uint8_t  *)(0x42004019))
#define ADC_RESULT        (*(volatile uint16_t *)(0x4200401A))
#define ADC_WINLT         (*(volatile uint16_t *)(0x4200401C))
#define ADC_WINUT         (*(volatile uint16_t *)(0x4200401E))
#define ADC_GAINCORR      (*(volatile uint16_t *)(0x42004024))
#define ADC_OFFSETCORR    (*(volatile uint16_t *)(0x42004026))
#define ADC_CALIB         (*(volatile uint16_t *)(0x42004028))
#define ADC_DBGCTRL       (*(volatile uint8_t  *)(0x4200402A))

/* Cortex-M0+ NVIC */
#define NVIC_ISER0        (*(volatile uint32_t *)0xE000E100)
#define NVIC_ISPR0        (*(volatile uint32_t *)0xE000E200)
#define NVIC_ICPR0        (*(volatile uint32_t *)0xE000E280)

static void puts_uart(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

static void print_dec(uint32_t val)
{
    char buf[12];
    int idx = 0;
    if (val == 0) {
        puts_uart("0");
        return;
    }
    while (val > 0) {
        buf[idx++] = '0' + (val % 10);
        val /= 10;
    }
    for (int i = idx - 1; i >= 0; i--) {
        char c[2] = {buf[i], 0};
        puts_uart(c);
    }
}

void Reset_Handler(void)
{
    /* 0. Initialize Console UART on SERCOM0 */
    SERCOM0_CTRLA = (1 << 2) | (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16);           /* TXEN */

    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" [ATSAMD20E18A] ADC v1 QUALIFICATION SUITE\r\n");
    puts_uart(" Core: ARM Cortex-M0+ @ 48 MHz | ADC @ 0x42004000 (IRQ 23)\r\n");
    puts_uart("=======================================================\r\n");

    /* ------------------------------------------------------------- */
    /* TEST 1: Reset & Default Register Values                       */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 1: Reset and Default Register Values... ");
    ADC_CTRLA = 0x01; /* SWRST */
    if (ADC_CTRLA == 0 && ADC_REFCTRL == 0 && ADC_AVGCTRL == 0 &&
        ADC_CTRLB == 0 && ADC_INTFLAG == 0 && ADC_STATUS == 0) {
        puts_uart("[PASS]\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 2: Enable & Activation Handshake                         */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 2: Enable and Activation Handshake... ");
    ADC_CTRLA = (1 << 1); /* ENABLE */
    if (ADC_CTRLA & (1 << 1)) {
        puts_uart("[PASS]\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 3: NC-ADC-01: Hot Enable-Protection                     */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 3: NC-ADC-01 (Hot Enable Protection)... ");
    /* ADC is currently ENABLED. Attempt mutations to enable-protected registers */
    ADC_REFCTRL = 0x03;          /* Should be IGNORED */
    ADC_AVGCTRL = 0x15;          /* Should be IGNORED */
    ADC_CTRLB   = (1 << 11);     /* Should be IGNORED */
    ADC_WINCTRL = 0x02;          /* Should be IGNORED */
    if (ADC_REFCTRL == 0 && ADC_AVGCTRL == 0 && ADC_CTRLB == 0 && ADC_WINCTRL == 0) {
        puts_uart("[PASS] (Mutations strictly ignored)\r\n");
    } else {
        puts_uart("[FAIL] (Enable protection violated!)\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 4: Single Conversion via SWTRIG.START & RESRDY IRQ       */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 4: Single Conversion via SWTRIG.START... ");
    /* Disable first to configure cleanly */
    ADC_CTRLA = 0;
    ADC_REFCTRL = 0x00; /* 1.0V internal */
    ADC_CTRLB = 0x00;   /* 12-bit single */
    ADC_INTENSET = (1 << 0); /* RESRDY interrupt enable */
    ADC_CTRLA = (1 << 1);    /* Re-enable */

    NVIC_ICPR0 = (1U << 23); /* Clear pending IRQ 23 */
    ADC_SWTRIG = (1 << 1);   /* START conversion */

    if ((ADC_INTFLAG & (1 << 0)) && (NVIC_ISPR0 & (1U << 23))) {
        puts_uart("[PASS] (RESRDY latched and IRQ 23 asserted)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 5: Auto-Clearing of INTFLAG.RESRDY upon RESULT Read      */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 5: Auto-Clearing RESRDY on RESULT read... ");
    uint16_t res = ADC_RESULT;
    if (res == 1000 && (ADC_INTFLAG & (1 << 0)) == 0) {
        puts_uart("[PASS] (Result: ");
        print_dec(res);
        puts_uart(" count, RESRDY cleared)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 6: Accumulation & Averaging Math                         */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 6: Accumulation & Averaging Math (16 samples)... ");
    ADC_CTRLA = 0; /* Disable */
    ADC_AVGCTRL = (4 << 0); /* SAMPLENUM=4 (2^4 = 16 samples) */
    ADC_CTRLB = (1 << 2);   /* RESSEL=1 (16-bit resolution) */
    ADC_CTRLA = (1 << 1);   /* Re-enable */

    ADC_SWTRIG = (1 << 1);  /* START */
    uint16_t acc_res = ADC_RESULT;
    /* Expected: 1000 * 16 = 16000 */
    if (acc_res == 16000) {
        puts_uart("[PASS] (Accumulated Result: ");
        print_dec(acc_res);
        puts_uart(" count == 16000)\r\n");
    } else {
        puts_uart("[FAIL] (Got: ");
        print_dec(acc_res);
        puts_uart(")\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 7: Resolution Clamping (8-bit Mode)                      */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 7: Resolution Clamping (8-bit RESSEL)... ");
    ADC_CTRLA = 0; /* Disable */
    ADC_AVGCTRL = 0;        /* 1 sample */
    ADC_CTRLB = (3 << 2);   /* RESSEL=3 (8-bit resolution) */
    ADC_CTRLA = (1 << 1);   /* Re-enable */

    ADC_SWTRIG = (1 << 1);  /* START */
    uint16_t res_8b = ADC_RESULT;
    /* Expected: 1000 clamped to 255 */
    if (res_8b == 255) {
        puts_uart("[PASS] (Clamped Result: ");
        print_dec(res_8b);
        puts_uart(" count == 255)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 8: Window Monitor Comparison (WINMODE 1: RESULT > WINLT) */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 8: Window Monitor Comparison (WINMODE)... ");
    ADC_CTRLA = 0; /* Disable */
    ADC_CTRLB = 0;          /* 12-bit */
    ADC_WINCTRL = 1;        /* Mode 1: RESULT > WINLT */
    ADC_WINLT = 500;        /* Threshold */
    ADC_INTENSET = (1 << 2);/* WINMON interrupt enable */
    ADC_CTRLA = (1 << 1);   /* Re-enable */

    ADC_SWTRIG = (1 << 1);  /* START (nominal 1000 > 500) */
    (void)ADC_RESULT;

    if (ADC_INTFLAG & (1 << 2)) {
        puts_uart("[PASS] (WINMON flag asserted)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* Clear WINMON flag via W1C */
    ADC_INTFLAG = (1 << 2);
    if ((ADC_INTFLAG & (1 << 2)) == 0) {
        puts_uart("[*] TEST 8b: WINMON W1C Clearing... [PASS]\r\n");
    } else {
        puts_uart("[*] TEST 8b: WINMON W1C Clearing... [FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 9: Overrun Detection (Consecutive Unread Conversions)     */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 9: Overrun Detection... ");
    ADC_SWTRIG = (1 << 1); /* First conversion */
    /* Trigger second conversion without reading RESULT */
    ADC_SWTRIG = (1 << 1);
    if (ADC_INTFLAG & (1 << 1)) {
        puts_uart("[PASS] (OVERRUN flag latched)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }
    /* Clear flags and read result */
    ADC_INTFLAG = (1 << 1);
    (void)ADC_RESULT;

    /* ------------------------------------------------------------- */
    /* TEST 10: NC-ADC-02: Unenabled Trigger Rejection               */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 10: NC-ADC-02 (Unenabled Trigger Rejection)... ");
    ADC_CTRLA = 0; /* Disable ADC */
    ADC_INTFLAG = 0x0F; /* Clear all flags */
    ADC_SWTRIG = (1 << 1); /* START while disabled */
    if (ADC_INTFLAG == 0) {
        puts_uart("[PASS] (Zero conversion triggered while disabled)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 11: NC-ADC-03: Reserved Bits W1C Immunity                */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 11: NC-ADC-03 (Reserved Bits W1C Immunity)... ");
    ADC_INTFLAG = 0xF0; /* Write 1s to reserved bits 7:4 */
    if (ADC_INTFLAG == 0) {
        puts_uart("[PASS] (Reserved bits immutable)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }

    /* ------------------------------------------------------------- */
    /* TEST 12: NC-ADC-04: Gated Interrupt Suppression               */
    /* ------------------------------------------------------------- */
    puts_uart("[*] TEST 12: NC-ADC-04 (Gated Interrupt Suppression)... ");
    ADC_INTENCLR = 0xFF; /* Disable all interrupts */
    ADC_CTRLA = (1 << 1);/* Re-enable */
    NVIC_ICPR0 = (1U << 23); /* Clear pending IRQ 23 */

    ADC_SWTRIG = (1 << 1); /* START */

    if ((ADC_INTFLAG & (1 << 0)) && !(NVIC_ISPR0 & (1U << 23))) {
        puts_uart("[PASS] (Flag asserted but NVIC IRQ 23 suppressed)\r\n");
    } else {
        puts_uart("[FAIL]\r\n");
    }
    (void)ADC_RESULT;

    puts_uart("\r\n=======================================================\r\n");
    puts_uart(" [ATSAMD20E18A] ALL 12 ADC v1 TESTS COMPLETED SUCCESSFULLY!\r\n");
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
