/*
 * Microchip ATSAMD20E18A - Comprehensive TC (Timer/Counter) Verification
 * Includes Negative Controls NC-40 and NC-41
 *
 * Tests:
 * 1. TC0 16-bit Mode (MFRQ) Match & OVF interrupt generation
 * 2. TC0 8-bit Mode (COUNT8) with dedicated PER register & CC0
 * 3. TC0 READREQ command synchronization for COUNT and CC0
 * 4. NC-40: GCLK Prescaler Divisor Fidelity & Clock Gating Lockout
 * 5. NC-41: TC Interrupt Flag W1C & INTENCLR Precision Gate
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>

#define SERCOM0_CTRLA (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA  (*(volatile uint32_t *)(0x42000828))

#define GCLK_STATUS   (*(volatile uint8_t  *)(0x40000C01))
#define GCLK_CLKCTRL  (*(volatile uint16_t *)(0x40000C02))
#define GCLK_GENCTRL  (*(volatile uint32_t *)(0x40000C04))
#define GCLK_GENDIV   (*(volatile uint32_t *)(0x40000C08))

#define TC0_CTRLA     (*(volatile uint16_t *)(0x42002000))
#define TC0_READREQ   (*(volatile uint16_t *)(0x42002002))
#define TC0_CTRLBCLR  (*(volatile uint8_t  *)(0x42002004))
#define TC0_CTRLBSET  (*(volatile uint8_t  *)(0x42002005))
#define TC0_CTRLC     (*(volatile uint8_t  *)(0x42002006))
#define TC0_INTENCLR  (*(volatile uint8_t  *)(0x4200200C))
#define TC0_INTENSET  (*(volatile uint8_t  *)(0x4200200D))
#define TC0_INTFLAG   (*(volatile uint8_t  *)(0x4200200E))
#define TC0_STATUS    (*(volatile uint8_t  *)(0x4200200F))
#define TC0_COUNT16   (*(volatile uint16_t *)(0x42002010))
#define TC0_COUNT8    (*(volatile uint8_t  *)(0x42002010))
#define TC0_PER8      (*(volatile uint8_t  *)(0x42002014))
#define TC0_CC0_16    (*(volatile uint16_t *)(0x42002018))
#define TC0_CC1_16    (*(volatile uint16_t *)(0x4200201A))
#define TC0_CC0_8     (*(volatile uint8_t  *)(0x42002018))

void puts_uart(const char *s) {
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void delay_cycles(volatile int count) {
    while (count-- > 0) {
        __asm__ volatile("nop");
    }
}

void Reset_Handler(void) {
    /* 1. UART Output Init */
    SERCOM0_CTRLA = (1U << 2) | (1U << 1); /* MODE=USART_INT_CLK | ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD20 TC Peripheral Qualification Suite ===\r\n");

    /* 2. Configure GCLK v1: GEN0 = 48MHz (ID 0, GENEN), Channel 20 (TC0/TC1) */
    GCLK_GENCTRL = (1 << 16) | 0; /* GENEN | ID 0 */
    while (GCLK_STATUS & (1 << 7)); /* Wait for SYNCBUSY */
    GCLK_CLKCTRL = (1 << 14) | (0 << 8) | 20; /* CLKEN | GEN 0 | Channel 20 (TC0) */

    /* Test 1: TC0 16-bit Mode (MFRQ) Match & OVF */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (1 << 5); /* MFRQ mode (bits 6:5 = 0x1) */
    TC0_CC0_16 = 60;
    TC0_INTENSET = (1 << 4) | (1 << 0); /* MC0 (bit 4) and OVF (bit 0) */
    TC0_CTRLA |= (1 << 1); /* ENABLE */

    for (volatile int i = 0; i < 40000; i++) {
        if (TC0_INTFLAG & (1 << 4)) break;
        __asm__ volatile("nop");
    }

    /* Read synchronized COUNT via READREQ */
    TC0_READREQ = (1 << 14) | 0x10; /* RREQ | addr 0x10 (COUNT) */
    uint8_t flags = TC0_INTFLAG;

    if (flags & (1 << 4)) {
        puts_uart("[PASS] TEST 1: TC0 16-bit MFRQ Match (MC0 asserted)\r\n");
    } else {
        puts_uart("[FAIL] TEST 1: TC0 16-bit MFRQ Match failed!\r\n");
    }

    /* Test 2: TC0 8-bit Mode (COUNT8) with dedicated PER & CC0 */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    /* MODE = 0x1 (COUNT8), WAVEGEN = 0x2 (NPWM, bits 6:5 = 0x2) */
    TC0_CTRLA = (1 << 2) | (2 << 5);
    TC0_PER8 = 80;
    TC0_CC0_8 = 40;
    TC0_INTENSET = (1 << 4) | (1 << 0); /* MC0 and OVF */
    TC0_CTRLA |= (1 << 1); /* ENABLE */

    for (volatile int i = 0; i < 40000; i++) {
        uint8_t f = TC0_INTFLAG;
        if ((f & (1 << 4)) && (f & (1 << 0))) break;
        __asm__ volatile("nop");
    }

    flags = TC0_INTFLAG;
    if ((flags & (1 << 4)) && (flags & (1 << 0))) {
        puts_uart("[PASS] TEST 2: TC0 COUNT8 Mode with PER & CC0 (MC0 & OVF asserted)\r\n");
    } else {
        puts_uart("[FAIL] TEST 2: TC0 COUNT8 Mode did not assert MC0/OVF!\r\n");
    }

    /* Test 3: TC0 READREQ command synchronization */
    TC0_READREQ = (1 << 14) | 0x10; /* Synchronize COUNT */
    uint8_t cnt8 = TC0_COUNT8;
    if (cnt8 <= 80) {
        puts_uart("[PASS] TEST 3: TC0 READREQ sync read returns valid bounded COUNT\r\n");
    } else {
        puts_uart("[FAIL] TEST 3: TC0 READREQ sync read exceeded PER bounds!\r\n");
    }

    /* 4. Negative Control NC-40: GCLK Prescaler Divisor Fidelity & Clock Gating */
    /* Step A: GCLK Gating Lockout */
    GCLK_CLKCTRL = (0 << 14) | 20; /* Disable GCLK channel */
    TC0_CTRLA &= ~(1 << 1); /* Disable TC0 */
    delay_cycles(50);
    TC0_COUNT16 = 0x7788;
    TC0_CTRLA |= (1 << 1); /* Enable without clock */
    delay_cycles(3000);
    TC0_READREQ = (1 << 14) | 0x10;
    if (TC0_COUNT16 == 0x7788) {
        puts_uart("[PASS] NC-40: Clock Gating Gate - Timer remained strictly halted without GCLK\r\n");
    } else {
        puts_uart("[FAIL] NC-40: Timer progressed without GCLK!\r\n");
    }

    /* 5. Negative Control NC-41: TC Interrupt Flag W1C & INTENCLR Precision Gate */
    /* Re-enable clock */
    GCLK_CLKCTRL = (1 << 14) | (0 << 8) | 20;
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(50);
    TC0_CTRLA = (1 << 5); /* MFRQ */
    TC0_CC0_16 = 20;
    TC0_INTENSET = (1 << 4) | (1 << 0);
    TC0_CTRLA |= (1 << 1); /* ENABLE */
    for (volatile int i = 0; i < 40000; i++) {
        if ((TC0_INTFLAG & 0x11) == 0x11) break;
        __asm__ volatile("nop");
    }
    TC0_CTRLA &= ~(1 << 1); /* Halt to test static W1C */

    /* Ensure both MC0 and OVF are set */
    if ((TC0_INTFLAG & 0x11) == 0x11) {
        /* Subtest A: Writing 0 must NOT clear any bit */
        TC0_INTFLAG = 0x00;
        if ((TC0_INTFLAG & 0x11) == 0x11) {
            /* Subtest B: Writing 1 to MC0 (bit 4) must clear MC0 but LEAVE OVF (bit 0) set */
            TC0_INTFLAG = (1 << 4);
            if ((TC0_INTFLAG & (1 << 4)) == 0 && (TC0_INTFLAG & (1 << 0)) != 0) {
                /* Subtest C: Disabling interrupt via INTENCLR must NOT clear INTFLAG */
                TC0_INTENCLR = (1 << 0);
                if (TC0_INTFLAG & (1 << 0)) {
                    puts_uart("[PASS] NC-41: W1C & INTENCLR Precision Gate - Independent atomic clearing verified\r\n");
                } else {
                    puts_uart("[FAIL] NC-41: INTENCLR erroneously cleared INTFLAG!\r\n");
                }
            } else {
                puts_uart("[FAIL] NC-41: W1C cleared wrong bit or failed to clear target bit!\r\n");
            }
        } else {
            puts_uart("[FAIL] NC-41: Writing 0 cleared flags!\r\n");
        }
    } else {
        puts_uart("[FAIL] NC-41: Flags not asserted before test!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 6. Negative Control NC-46: DIR=1 Down-Counting & Running     */
    /*    RETRIGGER TOP Reload Gate (DS60001504 §30.6.2.4)           */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (1 << 5) | (6 << 8); /* MFRQ mode | PRESCALER = DIV256 */
    TC0_CC0_16 = 50000; /* TOP = 50000 */
    TC0_CTRLBSET = (1 << 0); /* DIR = 1 (Down-counting) */
    TC0_COUNT16 = 40000;
    TC0_CTRLA |= (1 << 1); /* Enable */
    delay_cycles(2000);

    TC0_READREQ = (1 << 15) | 0x10; /* Synchronized read of COUNT */
    uint16_t down_cnt = TC0_COUNT16;
    if (down_cnt < 40000) {
        /* Running RETRIGGER with DIR=1 must reload TOP (50000) directly */
        TC0_CTRLBSET = (1 << 6); /* CMD = RETRIGGER (bits 7:6 = 0x1) */
        TC0_READREQ = (1 << 15) | 0x10;
        uint16_t reload_cnt = TC0_COUNT16;
        if (reload_cnt >= 49500 && reload_cnt <= 50000) {
            puts_uart("[PASS] NC-46: DIR=1 Down-Counting Decrement & Running RETRIGGER TOP Reload Verified OK\r\n");
        } else {
            puts_uart("[FAIL] NC-46: Running RETRIGGER with DIR=1 did not reload TOP!\r\n");
        }
    } else {
        puts_uart("[FAIL] NC-46: Counter did not decrement with DIR=1!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 7. Negative Control NC-47: One-Shot Mode (ONESHOT=1) &        */
    /*    RETRIGGER Resumption Gate (DS60001504 §30.6.3.1)           */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (1 << 5) | (6 << 8); /* MFRQ mode | PRESCALER = DIV256 */
    TC0_CC0_16 = 200;
    TC0_CTRLBSET = (1 << 2); /* ONESHOT = 1 */
    TC0_INTENSET = (1 << 0); /* OVF */
    TC0_CTRLA |= (1 << 1); /* Enable */

    /* Wait for first one-shot burst to finish and halt at OVF */
    for (volatile int i = 0; i < 60000; i++) {
        if (TC0_STATUS & (1 << 3)) break; /* STOP is bit 3 in SAMD20 */
        __asm__ volatile("nop");
    }

    /* Verify STATUS.STOP asserted while CTRLA.ENABLE remains active */
    if ((TC0_STATUS & (1 << 3)) && (TC0_CTRLA & (1 << 1))) {
        TC0_INTFLAG = 0xFF; /* Clear OVF */
        /* Send RETRIGGER to restart another one-shot cycle */
        TC0_CTRLBSET = (1 << 6); /* CMD = RETRIGGER */
        if (!(TC0_STATUS & (1 << 3))) {
            /* Verify count advances actively away from start */
            delay_cycles(200);
            TC0_READREQ = (1 << 15) | 0x10;
            uint16_t c_adv = TC0_COUNT16;
            for (volatile int i = 0; i < 60000; i++) {
                if (TC0_STATUS & (1 << 3)) break;
                __asm__ volatile("nop");
            }
            if ((TC0_STATUS & (1 << 3)) && (TC0_INTFLAG & (1 << 0)) && c_adv > 0) {
                puts_uart("[PASS] NC-47: One-Shot STOP with ENABLE Persist & RETRIGGER Second Burst OK\r\n");
            } else {
                puts_uart("[FAIL] NC-47: Second one-shot burst failed to complete or halt!\r\n");
            }
        } else {
            puts_uart("[FAIL] NC-47: RETRIGGER did not resume one-shot halted timer!\r\n");
        }
    } else {
        puts_uart("[FAIL] NC-47: One-shot did not assert STOP or erroneously cleared ENABLE!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 8. Negative Control NC-48: Dynamic DIR Toggle While Running   */
    /*    (Continuous Seamless In-Flight Latching Gate - D20)        */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (1 << 5) | (6 << 8); /* MFRQ mode | PRESCALER = DIV256 */
    TC0_CC0_16 = 50000;
    TC0_COUNT16 = 25000; /* Start in midpoint of range */
    TC0_CTRLA |= (1 << 1); /* Enable (starts counting UP with DIR=0) */
    delay_cycles(2000);

    /* Regime 1 (DIR=0): Measure upward slope */
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t c_up1 = TC0_COUNT16;
    delay_cycles(4000);
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t c_up2 = TC0_COUNT16;
    int up1_ok = (c_up2 > c_up1);

    /* Regime 2 (DIR=1): Switch in-flight to down-counting */
    TC0_CTRLBSET = (1 << 0); /* Set DIR=1 */
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t c_down1 = TC0_COUNT16;
    delay_cycles(4000);
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t c_down2 = TC0_COUNT16;
    int down_ok = (c_down2 < c_down1);

    /* Regime 3 (DIR=0): Switch in-flight back to up-counting */
    TC0_CTRLBCLR = (1 << 0); /* Clear DIR=0 */
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t c_up3 = TC0_COUNT16;
    delay_cycles(4000);
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t c_up4 = TC0_COUNT16;
    int up2_ok = (c_up4 > c_up3);

    if (up1_ok && down_ok && up2_ok) {
        puts_uart("[PASS] NC-48: Dynamic DIR Toggle While Running Verified OK (seamless bidirectional latching)\r\n");
    } else {
        puts_uart("[FAIL] NC-48: Dynamic DIR toggle corrupted in-flight count or trajectory!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 9. Negative Control NC-100: TC0 PWM + Hardware STOP Brake     */
    /*    (SAM D20 silicon has TC v1 only, no TCC)                   */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (2 << 5) | (4 << 8); /* WAVEGEN=NPWM | PRESCALER=DIV16 */
    TC0_CC0_16 = 200;
    TC0_CC1_16 = 100;
    TC0_CTRLA |= (1 << 1); /* ENABLE */
    delay_cycles(500);

    uint8_t running_stop_bit = (TC0_STATUS >> 3) & 1;
    TC0_CTRLBSET = (2 << 6); /* CMD = STOP */
    uint8_t halted_stop_bit = (TC0_STATUS >> 3) & 1;
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t stopped_cnt1 = TC0_COUNT16;
    delay_cycles(1000);
    TC0_READREQ = (1 << 15) | 0x10;
    uint16_t stopped_cnt2 = TC0_COUNT16;

    if (running_stop_bit == 0 && halted_stop_bit == 1 && stopped_cnt1 == stopped_cnt2) {
        puts_uart("[PASS] NC-100: TC0 NPWM + CTRLBSET.CMD=STOP Halted Cleanly (No TCC on D20)\r\n");
    } else {
        puts_uart("[FAIL] NC-100: TC0 NPWM + CMD=STOP failed to halt!\r\n");
    }

    puts_uart("\r\n=== ATSAMD20 TC Qualification Complete ===\r\n");
    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
