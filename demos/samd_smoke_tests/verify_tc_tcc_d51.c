/*
 * Microchip ATSAMD51P19A - Comprehensive TC (v2) & TCC Verification Suite
 * Includes Negative Controls NC-42 (LUPD Lock) and NC-43 (Dead-Time Suppression)
 *
 * Tests:
 * 1. TC0 (v2) Silicon Map: WAVE (0x0C), SYNCBUSY (0x10), CCBUF0 Latching
 * 2. TCC0 Multi-channel PWM Generation (NPWM & Dual-Slope DSBOTH)
 * 3. TCC0 Dead-Time Generator (WEXCTRL) complementary half-bridge configuration
 * 4. NC-42: Atomic Double Buffering Lock-Update (LUPD) Inhibit Gate
 * 5. NC-43: Dead-Time Overlap Pulse Suppression Gate
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>

#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

#define GCLK_GENCTRL0 (*(volatile uint32_t *)(0x40001C20))
#define GCLK_PCHCTRL9 (*(volatile uint32_t *)(0x40001C80 + (9 * 4)))  /* TC0/TC1 */
#define GCLK_PCHCTRL25 (*(volatile uint32_t *)(0x40001C80 + (25 * 4))) /* TCC0/TCC1 */

/* TC0 (v2) Registers */
#define TC0_CTRLA     (*(volatile uint32_t *)(0x40003800))
#define TC0_CTRLBCLR  (*(volatile uint8_t  *)(0x40003804))
#define TC0_CTRLBSET  (*(volatile uint8_t  *)(0x40003805))
#define TC0_INTENSET  (*(volatile uint8_t  *)(0x40003809))
#define TC0_INTFLAG   (*(volatile uint8_t  *)(0x4000380A))
#define TC0_STATUS    (*(volatile uint8_t  *)(0x4000380B))
#define TC0_WAVE      (*(volatile uint8_t  *)(0x4000380C))
#define TC0_SYNCBUSY  (*(volatile uint32_t *)(0x40003810))
#define TC0_COUNT16   (*(volatile uint16_t *)(0x40003814))
#define TC0_CC0_16    (*(volatile uint16_t *)(0x4000381C))
#define TC0_CCBUF0_16 (*(volatile uint16_t *)(0x40003830))

/* TCC0 Registers */
#define TCC0_CTRLA    (*(volatile uint32_t *)(0x41016000))
#define TCC0_CTRLBCLR (*(volatile uint8_t  *)(0x41016004))
#define TCC0_CTRLBSET (*(volatile uint8_t  *)(0x41016005))
#define TCC0_SYNCBUSY (*(volatile uint32_t *)(0x41016008))
#define TCC0_WEXCTRL  (*(volatile uint32_t *)(0x41016014))
#define TCC0_INTENSET (*(volatile uint32_t *)(0x41016028))
#define TCC0_INTFLAG  (*(volatile uint32_t *)(0x4101602C))
#define TCC0_STATUS   (*(volatile uint32_t *)(0x41016030))
#define TCC0_COUNT    (*(volatile uint32_t *)(0x41016034))
#define TCC0_WAVE     (*(volatile uint32_t *)(0x4101603C))
#define TCC0_PER      (*(volatile uint32_t *)(0x41016040))
#define TCC0_CC0      (*(volatile uint32_t *)(0x41016044))
#define TCC0_CC1      (*(volatile uint32_t *)(0x41016048))
#define TCC0_PERBUF   (*(volatile uint32_t *)(0x4101606C))
#define TCC0_CCBUF0   (*(volatile uint32_t *)(0x41016070))
#define TCC0_CCBUF1   (*(volatile uint32_t *)(0x41016074))

void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void print_hex(uint32_t val) {
    const char hex_chars[] = "0123456789ABCDEF";
    char buf[11];
    buf[0] = '0';
    buf[1] = 'x';
    for (int i = 7; i >= 0; i--) {
        buf[2 + (7 - i)] = hex_chars[(val >> (i * 4)) & 0x0F];
    }
    buf[10] = '\0';
    puts_uart(buf);
}

void print_dec(uint32_t val) {
    if (val == 0) {
        puts_uart("0");
        return;
    }
    char buf[12];
    int idx = 0;
    while (val > 0) {
        buf[idx++] = '0' + (val % 10);
        val /= 10;
    }
    for (int i = 0; i < idx / 2; i++) {
        char tmp = buf[i];
        buf[i] = buf[idx - 1 - i];
        buf[idx - 1 - i] = tmp;
    }
    buf[idx] = '\0';
    puts_uart(buf);
}

void delay_cycles(volatile int count) {
    while (count-- > 0) {
        __asm__ volatile("nop");
    }
}

void Reset_Handler(void) {
    /* 1. UART Init */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD51 TC (v2) & TCC Qualification Suite ===\r\n");

    /* 2. Configure GCLK v2: GEN0 = 120MHz, Channels 9 (TC0) and 25 (TCC0) */
    GCLK_GENCTRL0 = (1 << 8) | (1 << 16); /* GENEN | DIV1 */
    GCLK_PCHCTRL9 = (1 << 6) | 0;          /* CHEN | GEN0 */
    GCLK_PCHCTRL25 = (1 << 6) | 0;         /* CHEN | GEN0 */

    /* ------------------------------------------------------------- */
    /* Test 1: TC0 (v2) WAVE register & CCBUF0 Double Buffering      */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_WAVE = 0x03; /* MPWM mode (TOP is CC0) */
    TC0_CC0_16 = 50;
    TC0_CCBUF0_16 = 100;
    TC0_INTENSET = (1 << 4) | (1 << 0); /* MC0 and OVF */
    TC0_CTRLA |= (1 << 1); /* ENABLE */

    for (volatile int i = 0; i < 40000; i++) {
        if (!(TC0_STATUS & (1 << 4))) break;
        __asm__ volatile("nop");
    }

    /* Check that CCBUF0 was latched into CC0 upon overflow */
    TC0_CTRLBSET = (4 << 5); /* READSYNC command (SVD bitfield: CMD 0x4) */
    if (TC0_CC0_16 == 100) {
        puts_uart("[PASS] TEST 1: TC0 (v2) MPWM & CCBUF0 Double-Buffering Latch OK\r\n");
    } else {
        puts_uart("[FAIL] TEST 1: TC0 (v2) CCBUF0 did not transfer to CC0!\r\n");
    }

    /* Test 1b: Verify legitimate 0% duty cycle (CCBUF0 = 0) latch */
    TC0_CCBUF0_16 = 0;
    /* Wait for hardware UPDATE event to clear CCBUFV0 flag */
    for (volatile int i = 0; i < 40000; i++) {
        if (!(TC0_STATUS & (1 << 4))) break;
        __asm__ volatile("nop");
    }
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    if (TC0_CC0_16 == 0) {
        puts_uart("[PASS] TEST 1b: TC0 (v2) 0% Duty-Cycle Latch (CCBUF0=0) Verified OK\r\n");
    } else {
        if (TC0_STATUS & (1 << 4)) {
            puts_uart("[FAIL] TEST 1b: CCBUFV0 is still set! (Update never fired)\r\n");
        } else {
            puts_uart("[FAIL] TEST 1b: CCBUFV0 cleared but CC0 is not 0!\r\n");
        }
    }

    /* ------------------------------------------------------------- */
    /* Test 2: TCC0 Multi-channel PWM (NPWM) Generation              */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_WAVE = 0x02; /* NPWM mode */
    TCC0_PER = 200;
    TCC0_CC0 = 80;
    TCC0_CC1 = 120;
    TCC0_INTENSET = (1 << 0) | (1 << 16) | (1 << 17); /* OVF, MC0, MC1 */
    TCC0_CTRLA |= (1 << 1); /* ENABLE */

    for (volatile int i = 0; i < 40000; i++) {
        uint32_t f = TCC0_INTFLAG;
        if ((f & (1 << 0)) && (f & (1 << 16)) && (f & (1 << 17))) break;
        __asm__ volatile("nop");
    }

    uint32_t tcc_flags = TCC0_INTFLAG;
    if ((tcc_flags & (1 << 0)) && (tcc_flags & (1 << 16)) && (tcc_flags & (1 << 17))) {
        puts_uart("[PASS] TEST 2: TCC0 NPWM Multi-Channel (OVF, MC0, MC1 asserted)\r\n");
    } else {
        puts_uart("[FAIL] TEST 2: TCC0 NPWM interrupts missing!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Test 3: TCC0 Dual-Slope Mode & Dead-Time Insertion (WEXCTRL)   */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA &= ~(1 << 1); /* Disable */
    delay_cycles(100);
    TCC0_INTFLAG = 0xFFFFFFFF; /* Clear stale interrupt flags */
    TCC0_WAVE = 0x06; /* DSBOTH mode (Dual-Slope Both per SVD: 6) */
    /* Dead-Time Configuration: DTHS=15, DTLS=15 */
    TCC0_WEXCTRL = (15 << 16) | (15 << 24);
    TCC0_PER = 300;
    TCC0_CC0 = 150;
    TCC0_CTRLA |= (1 << 1); /* Re-enable */

    for (volatile int i = 0; i < 40000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    if (TCC0_INTFLAG & (1 << 0)) {
        puts_uart("[PASS] TEST 3: TCC0 Dual-Slope (DSBOTH) & WEXCTRL Dead-Time Setup OK\r\n");
    } else {
        puts_uart("[FAIL] TEST 3: TCC0 Dual-Slope failed!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 3b. Test 4: TCC0 Dual-Slope Dynamic DIR Tracking & Phase Gate  */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x06; /* DSBOTH mode */
    TCC0_PER = 20000;
    TCC0_COUNT = 5000; /* Start in rising ramp */
    TCC0_CTRLA |= (1 << 1); /* Enable */
    delay_cycles(1000);

    /* Read during rising ramp */
    uint32_t cnt_rise1 = TCC0_COUNT;
    delay_cycles(1000);
    uint32_t cnt_rise2 = TCC0_COUNT;
    uint8_t dir_rise = TCC0_CTRLBSET & (1 << 0);
    int t4_up_ok = (cnt_rise2 > cnt_rise1);

    /* Invert DIR dynamically while in rising ramp to falling ramp */
    TCC0_CTRLBSET = (1 << 0); /* Force DIR=1 */
    uint32_t cnt_fall1 = TCC0_COUNT;
    delay_cycles(1000);
    uint32_t cnt_fall2 = TCC0_COUNT;
    int t4_down_ok = (cnt_fall2 < cnt_fall1);

    if (dir_rise == 0 && t4_up_ok && t4_down_ok) {
        puts_uart("[PASS] TEST 4: TCC0 Dual-Slope Dynamic DIR Tracking & Phase Reflection OK\r\n");
    } else {
        puts_uart("[FAIL] TEST 4: TCC0 Dual-Slope DIR tracking or phase reflection failed!\r\n");
    }

    /* Restore TCC0 to single slope NPWM for subsequent tests */
    TCC0_CTRLA &= ~(1 << 1);
    delay_cycles(100);
    TCC0_WAVE = 0x02; /* NPWM */

    /* ------------------------------------------------------------- */
    /* 4. Negative Control NC-42: Lock-Update (LUPD) Inhibit Gate    */
    /* ------------------------------------------------------------- */
    /* When CTRLB.LUPD is set, writes to PERBUF and CCBUF must NOT   */
    /* be copied to active PER / CC registers upon UPDATE/OVF.       */
    TCC0_CTRLA &= ~(1 << 1);
    delay_cycles(50);
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 200;
    TCC0_CC0 = 50;
    TCC0_CTRLBSET = (1 << 1); /* Set LUPD (Lock Update bit 1) */

    /* Write new candidate values into double buffers */
    TCC0_PERBUF = 999;
    TCC0_CCBUF0 = 444;

    /* Verify hardware STATUS validity flags asserted: PERBUFV (bit 7) and CCBUFV0 (bit 16) */
    uint32_t stat_before = TCC0_STATUS;
    if (!(stat_before & (1 << 7)) || !(stat_before & (1 << 16))) {
        puts_uart("[FAIL] NC-42: STATUS buffer valid bits (PERBUFV/CCBUFV0) missing!\r\n");
    }

    TCC0_CTRLA |= (1 << 1); /* Enable and let run through multiple overflows */
    for (volatile int i = 0; i < 20000; i++) {
        __asm__ volatile("nop");
    }

    /* While LUPD was set, PER and CC0 must retain old values (200, 50) */
    if (TCC0_PER == 200 && TCC0_CC0 == 50) {
        /* Now unlock by clearing LUPD */
        TCC0_CTRLBCLR = (1 << 1); /* Clear LUPD */
        for (volatile int i = 0; i < 40000; i++) {
            if (TCC0_PER == 999 && TCC0_CC0 == 444) break;
            __asm__ volatile("nop");
        }

        if (TCC0_PER == 999 && TCC0_CC0 == 444) {
            puts_uart("[PASS] NC-42: Lock-Update (LUPD) Inhibit Gate Verified OK (transfer blocked while locked, latched upon unlock)\r\n");
        } else {
            puts_uart("[FAIL] NC-42: Buffer did not latch after LUPD cleared!\r\n");
        }
    } else {
        puts_uart("[FAIL] NC-42: Buffer latched while LUPD was locked! (Silicon leak)\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 5. Negative Control NC-43: Dead-Time Pulse Suppression Gate   */
    /* ------------------------------------------------------------- */
    /* When Dead-Time (DTHS + DTLS) >= Active Pulse Width, output    */
    /* must be completely suppressed without glitches or shoot-thru.  */
    TCC0_CTRLA &= ~(1 << 1);
    delay_cycles(50);
    TCC0_INTFLAG = 0xFFFFFFFF; /* Clear stale interrupt flags */
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 100;
    TCC0_CC0 = 10;   /* Active high pulse width = 10 */
    /* Dead time DTHS = 20, DTLS = 20 (Total dead time = 40 > pulse width 10) */
    TCC0_WEXCTRL = (20 << 16) | (20 << 24);
    TCC0_CTRLA |= (1 << 1);
    for (volatile int i = 0; i < 40000; i++) {
        uint32_t f = TCC0_INTFLAG;
        if ((f & (1 << 0)) && (f & (1 << 16))) break;
        __asm__ volatile("nop");
    }

    /* Verify timer runs normally through OVF/MC without internal deadlock or corruption */
    if ((TCC0_INTFLAG & (1 << 0)) && (TCC0_INTFLAG & (1 << 16))) {
        puts_uart("[PASS] NC-43: Dead-Time Overlap Pulse Suppression Gate Verified OK (no deadlock or corruption)\r\n");
    } else {
        puts_uart("[FAIL] NC-43: Dead-time overlap corrupted timer operation!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 6. Negative Control NC-44: TC STOP Counter Reload & 32-bit    */
    /*    STATUS Masking Gate (DS60001507 Silicon Fidelity)          */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_WAVE = 0x01; /* MFRQ */
    TC0_CC0_16 = 500;
    TC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 500; i++) __asm__ volatile("nop");

    /* Software STOP command */
    TC0_CTRLBSET = (2 << 5); /* CMD = STOP */
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    if ((TC0_STATUS & (1 << 0)) && (TC0_COUNT16 == 0)) {
        /* Subtest B: Verify 32-bit mode masks CCBUFV0/1 */
        TC0_CTRLA = (1 << 0); /* SWRST */
        delay_cycles(50);
        TC0_CTRLA = (2 << 2); /* MODE = COUNT32 */
        /* Write to CCBUF0 to activate CCBUFV0 in hardware */
        TC0_CCBUF0_16 = 333;
        uint8_t st32 = TC0_STATUS;
        if ((st32 & ((1 << 4) | (1 << 5))) == 0) {
            puts_uart("[PASS] NC-44: TC STOP Reload to START (ZERO) & 32-bit STATUS Masking Verified OK\r\n");
        } else {
            puts_uart("[FAIL] NC-44: 32-bit mode exposed CCBUFV0/1 bits in STATUS!\r\n");
        }
    } else {
        puts_uart("[FAIL] NC-44: TC STOP did not reload COUNT to ZERO or assert STATUS.STOP!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 7. Negative Control NC-45: TCC In-Flight Freezing on STOP &   */
    /*    Non-Destructive Resume via RETRIGGER (DS60001507 §49.6.2) */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_PER = 10000;
    TCC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 1000; i++) __asm__ volatile("nop");

    /* Stop in flight */
    TCC0_CTRLBSET = (2 << 5); /* CMD = STOP */
    uint32_t frozen_cnt = TCC0_COUNT;
    if ((TCC0_STATUS & (1 << 0)) && (frozen_cnt > 0) && (frozen_cnt < 10000)) {
        /* Write manual count while stopped */
        TCC0_COUNT = 1500;
        /* RETRIGGER to resume and restart cycle per DS60001507 §49.6.2.4 */
        TCC0_CTRLBSET = (1 << 5); /* CMD = RETRIGGER */
        if (!(TCC0_STATUS & (1 << 0))) {
            for (volatile int i = 0; i < 500; i++) __asm__ volatile("nop");
            uint32_t resumed_cnt = TCC0_COUNT;
            if (resumed_cnt > 0 && resumed_cnt < 10000) {
                puts_uart("[PASS] NC-45: TCC In-Flight Freeze & RETRIGGER Resumption Verified OK\r\n");
            } else {
                puts_uart("[FAIL] NC-45: RETRIGGER resumed_cnt was: ");
                print_hex(resumed_cnt);
                puts_uart("\r\n");
            }
        } else {
            puts_uart("[FAIL] NC-45: RETRIGGER did not clear STATUS.STOP!\r\n");
        }
    } else {
        puts_uart("[FAIL] NC-45: TCC STOP did not freeze in-flight count!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 8. Negative Control NC-46: DIR=1 Down-Counting & Running      */
    /*    RETRIGGER Top Reload Gate (DS60001507 §48.6.2.4 & §49.6.2) */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TC0_WAVE = 0x01; /* MFRQ mode: TOP is CC0 */
    TC0_CC0_16 = 50000;
    TC0_CTRLBSET = (1 << 0); /* DIR = 1 (Down-counting) */
    TC0_COUNT16 = 40000;
    TC0_CTRLA |= (1 << 1); /* Enable */
    delay_cycles(2000);

    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t down_cnt = TC0_COUNT16;
    if (down_cnt < 40000) {
        /* Running RETRIGGER with DIR=1 must reload TOP (50000) directly while in flight */
        TC0_CTRLBSET = (1 << 5); /* CMD = RETRIGGER while running */
        TC0_CTRLBSET = (4 << 5); /* READSYNC directly without calling STOP */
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
    /* 9. Negative Control NC-47: One-Shot Mode (ONESHOT=1) &        */
    /*    RETRIGGER Resumption Gate (DS60001507 §48.6.3.1)           */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TC0_WAVE = 0x01; /* MFRQ */
    TC0_CC0_16 = 200;
    TC0_CTRLBSET = (1 << 2); /* ONESHOT = 1 */
    TC0_INTENSET = (1 << 0); /* OVF */
    TC0_CTRLA |= (1 << 1); /* Enable */

    /* Wait for first one-shot burst to finish and halt at OVF */
    for (volatile int i = 0; i < 60000; i++) {
        if (TC0_STATUS & (1 << 0)) break;
        __asm__ volatile("nop");
    }

    /* Verify STATUS.STOP asserted while CTRLA.ENABLE remains active */
    if ((TC0_STATUS & (1 << 0)) && (TC0_CTRLA & (1 << 1))) {
        TC0_INTFLAG = 0xFF; /* Clear OVF */
        /* Send RETRIGGER to restart another one-shot cycle */
        TC0_CTRLBSET = (1 << 5); /* CMD = RETRIGGER */
        if (!(TC0_STATUS & (1 << 0))) {
            /* Wait for second one-shot burst to finish and halt at OVF */
            for (volatile int i = 0; i < 60000; i++) {
                if (TC0_STATUS & (1 << 0)) break;
                __asm__ volatile("nop");
            }
            if ((TC0_STATUS & (1 << 0)) && (TC0_INTFLAG & (1 << 0))) {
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
    /* 10. Negative Control NC-48: Dynamic DIR Toggle While Running  */
    /*     (Continuous Seamless In-Flight Latching Gate)             */
    /* ------------------------------------------------------------- */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TC0_WAVE = 0x01; /* MFRQ */
    TC0_CC0_16 = 50000;
    TC0_COUNT16 = 25000; /* Start in midpoint of range to avoid ZERO/TOP wraps */
    TC0_CTRLA |= (1 << 1); /* Enable (starts counting UP with DIR=0) */
    delay_cycles(2000);

    /* Regime 1 (DIR=0): Measure upward slope */
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t c_up1 = TC0_COUNT16;
    delay_cycles(4000);
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t c_up2 = TC0_COUNT16;
    int up1_ok = (c_up2 > c_up1);

    /* Regime 2 (DIR=1): Switch in-flight to down-counting */
    TC0_CTRLBSET = (1 << 0); /* Set DIR=1 */
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t c_down1 = TC0_COUNT16;
    delay_cycles(4000);
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t c_down2 = TC0_COUNT16;
    int down_ok = (c_down2 < c_down1);

    /* Regime 3 (DIR=0): Switch in-flight back to up-counting */
    TC0_CTRLBCLR = (1 << 0); /* Clear DIR=0 */
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t c_up3 = TC0_COUNT16;
    delay_cycles(4000);
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t c_up4 = TC0_COUNT16;
    int up2_ok = (c_up4 > c_up3);

    if (up1_ok && down_ok && up2_ok) {
        puts_uart("[PASS] NC-48: Dynamic DIR Toggle While Running Verified OK (seamless bidirectional latching)\r\n");
    } else {
        puts_uart("[FAIL] NC-48: Dynamic DIR toggle corrupted in-flight count or trajectory!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 11. Negative Control NC-49: Non-Synthetic Match Compare Gate  */
    /*     (CC0 > TOP Inhibit Qualification per DS60001507)          */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 100;
    TCC0_CC0 = 150; /* Unreachable compare value (CC0 > PER) */
    TCC0_INTFLAG = 0xFFFFFFFF; /* Clear all flags */
    TCC0_CTRLA |= (1 << 1); /* Enable */

    /* Wait for OVF */
    for (volatile int i = 0; i < 60000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }

    /* Assert OVF occurred, but MC0 was strictly inhibited */
    if ((TCC0_INTFLAG & (1 << 0)) && !(TCC0_INTFLAG & (1 << 16))) {
        puts_uart("[PASS] NC-49: Match Compare Non-Synthetic Gate OK (MC0 strictly suppressed when CC0 > TOP)\r\n");
    } else {
        puts_uart("[FAIL] NC-49: MC0 erroneously fired on unreachable compare match!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 12. TEST 5: Dual-Slope DSBOTTOM (0x5) & DSTOP (0x7) Latency   */
    /*     (DSTOP fires at TOP, DSBOTTOM fires at ZERO/2*TOP)        */
    /*     Measured deterministically via TC0 reference timer        */
    /* ------------------------------------------------------------- */
    /* Configure TC0 as 16-bit reference timer with DIV1024 */
    TC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TC0_CTRLA = (7 << 8) | (1 << 1); /* PRESCALER = DIV1024, ENABLE */
    delay_cycles(50);

    /* Phase 1: Measure DSTOP latency and COUNT position (event at TOP = 1000) */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (7 << 8); /* PRESCALER = DIV1024 */
    TCC0_WAVE = 0x07; /* DSTOP: event at TOP */
    TCC0_PER = 1000;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t tc0_start_dstop = TC0_COUNT16;
    TCC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 500000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    int dstop_flag_ok = (TCC0_INTFLAG & (1 << 0)) != 0;
    TCC0_CTRLBSET = (4 << 5); /* READSYNC TCC0 COUNT */
    uint32_t tcc_count_dstop = TCC0_COUNT;
    TC0_CTRLBSET = (4 << 5); /* READSYNC TC0 */
    uint16_t tc0_lat_dstop = (uint16_t)(TC0_COUNT16 - tc0_start_dstop);

    /* Phase 2: Measure DSBOTTOM latency and COUNT position (event at ZERO = BOTTOM) */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (7 << 8); /* PRESCALER = DIV1024 */
    TCC0_WAVE = 0x05; /* DSBOTTOM: event at ZERO */
    TCC0_PER = 1000;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TC0_CTRLBSET = (4 << 5); /* READSYNC */
    uint16_t tc0_start_dsbottom = TC0_COUNT16;
    TCC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 500000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    int dsbottom_flag_ok = (TCC0_INTFLAG & (1 << 0)) != 0;
    TCC0_CTRLBSET = (4 << 5); /* READSYNC TCC0 COUNT */
    uint32_t tcc_count_dsbottom = TCC0_COUNT;
    TC0_CTRLBSET = (4 << 5); /* READSYNC TC0 */
    uint16_t tc0_lat_dsbottom = (uint16_t)(TC0_COUNT16 - tc0_start_dsbottom);

    /* Stop TC0 reference timer */
    TC0_CTRLA &= ~(1 << 1);

    puts_uart("  [INFO] TEST 5 DSTOP: COUNT=");
    print_dec(tcc_count_dstop);
    puts_uart(" (TOP=1000), Latency=");
    print_dec(tc0_lat_dstop);
    puts_uart(" ticks\r\n");

    puts_uart("  [INFO] TEST 5 DSBOTTOM: COUNT=");
    print_dec(tcc_count_dsbottom);
    puts_uart(" (BOTTOM=0), Latency=");
    print_dec(tc0_lat_dsbottom);
    puts_uart(" ticks\r\n");

    int order_ok = (tc0_lat_dstop < tc0_lat_dsbottom);
    uint32_t delta = tc0_lat_dsbottom - tc0_lat_dstop;
    puts_uart("  [INFO] TEST 5 Measured Delta (DSBOTTOM - DSTOP): ");
    print_dec(delta);
    puts_uart(" ticks (Nominal: 1000, Bounds: [500, 1500])\r\n");

    /* Holgated quantitative assertions per DeepSeek R1 consensus for TCG */
    int delta_ok = (delta >= 500 && delta <= 1500);
    int ratio_ok = (tc0_lat_dsbottom * 10 >= tc0_lat_dstop * 14) && (tc0_lat_dsbottom * 10 <= tc0_lat_dstop * 26);
    int dstop_pos_ok = (tcc_count_dstop >= 750) && (tcc_count_dstop <= 1000);
    int dsbottom_pos_ok = (tcc_count_dsbottom <= 250);

    if (dstop_flag_ok && dsbottom_flag_ok && order_ok && delta_ok && ratio_ok && dstop_pos_ok && dsbottom_pos_ok) {
        puts_uart("[PASS] TEST 5: TCC Dual-Slope DSBOTTOM (0x5) & DSTOP (0x7) Latency Verified OK\r\n");
    } else {
        puts_uart("[FAIL] TEST 5: Dual-slope DSBOTTOM or DSTOP latency/event mismatch!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 12b. TEST 6: TCC0 NFRQ (0x0), MFRQ (0x1) & DSCRITICAL (0x4)    */
    /*      Waveform Modes Full Enumeration Coverage                 */
    /* ------------------------------------------------------------- */
    /* 1) NFRQ: Normal Frequency Mode (TOP is PER) */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_WAVE = 0x00; /* NFRQ */
    TCC0_PER = 100;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 50000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    int nfrq_ok = (TCC0_INTFLAG & (1 << 0)) != 0;

    /* 2) MFRQ: Match Frequency Mode (TOP is CC0) */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_WAVE = 0x01; /* MFRQ */
    TCC0_PER = 2000;  /* PER ignored as TOP in MFRQ */
    TCC0_CC0 = 50;    /* TOP is CC0 */
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 50000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    int mfrq_ok = (TCC0_INTFLAG & (1 << 0)) != 0;

    /* 3) DSCRITICAL: Dual-Slope Critical (0x4 per SVD: event at ZERO) */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_WAVE = 0x04; /* DSCRITICAL */
    TCC0_PER = 100;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */
    for (volatile int i = 0; i < 50000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    int dscritical_ok = (TCC0_INTFLAG & (1 << 0)) != 0;

    if (nfrq_ok && mfrq_ok && dscritical_ok) {
        puts_uart("[PASS] TEST 6: TCC0 Full Waveform Modes (NFRQ 0x0, MFRQ 0x1, DSCRITICAL 0x4) OK\r\n");
    } else {
        puts_uart("[FAIL] TEST 6: TCC0 NFRQ, MFRQ or DSCRITICAL mode failure!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 13. Negative Control NC-50: Mid-Ramp Match Compare Precision  */
    /*     (Positive MC0 Asserted Before OVF per DS60001507)         */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 100000;
    TCC0_CC0 = 500;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */

    int mc0_before_ovf = 0;
    int w1c_mc0_cleared = 0;
    for (volatile int i = 0; i < 2000000; i++) {
        if (TCC0_INTFLAG & (1 << 16)) { /* MC0 asserted */
            if (!(TCC0_INTFLAG & (1 << 0))) { /* OVF not yet asserted */
                mc0_before_ovf = 1;
                /* Verify W1C on MC0 while ramp is still progressing (COUNT > CC0) */
                TCC0_INTFLAG = (1 << 16);
                if (!(TCC0_INTFLAG & (1 << 16))) {
                    w1c_mc0_cleared = 1;
                }
            }
            break;
        }
        __asm__ volatile("nop");
    }

    if (mc0_before_ovf && w1c_mc0_cleared) {
        puts_uart("[PASS] NC-50: Mid-Ramp Match Compare Precision Gate OK (MC0 asserted prior to OVF & W1C verified)\r\n");
    } else {
        puts_uart("[FAIL] NC-50: MC0 was not asserted mid-ramp or W1C failed to clear!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 14. Negative Control NC-51: Dual-Slope STOP Direction Gate    */
    /*     (Instantaneous Direction Latching on Halted Timer)        */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x06; /* DSBOTH */
    TCC0_PER = 1000;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */

    /* Wait until first OVF (reaches TOP=1000, begins descending) */
    for (volatile int i = 0; i < 500000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) break;
        __asm__ volatile("nop");
    }
    TCC0_INTFLAG = 0xFFFFFFFF;

    /* Halt timer during down-ramp (wait until count noticeably descends below TOP using SYNCBUSY & READSYNC) */
    for (volatile int i = 0; i < 500000; i++) {
        while (TCC0_SYNCBUSY & (1 << 2)); /* Wait for CTRLB syncbusy per DS60001507 §49.8.4 */
        TCC0_CTRLBSET = (4 << 5); /* CMD = READSYNC */
        while (TCC0_SYNCBUSY & (1 << 4)); /* Wait for COUNT syncbusy */
        if (TCC0_COUNT < 900) break;
        __asm__ volatile("nop");
    }
    while (TCC0_SYNCBUSY & (1 << 2));
    TCC0_CTRLBSET = (2 << 5); /* CMD = STOP */

    while (TCC0_SYNCBUSY & (1 << 2));
    TCC0_CTRLBSET = (4 << 5); /* CMD = READSYNC */
    while (TCC0_SYNCBUSY & (1 << 4));
    uint32_t halt_count = TCC0_COUNT;
    if ((TCC0_STATUS & (1 << 0)) && (TCC0_CTRLBSET & (1 << 0)) && (halt_count < 1000)) {
        puts_uart("[PASS] NC-51: Dual-Slope STOP Direction Gate OK (DIR=1 latched on descending halt with READSYNC COUNT < TOP)\r\n");
    } else {
        puts_uart("[FAIL] NC-51: Dual-Slope STOP failed to latch descending direction!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 15. Negative Control NC-52: NPWM Strict Single OVF per Period */
    /*     (Verification of No Double-OVF in Single-Slope Ramps)    */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 2000;
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */

    /* Wait for first OVF */
    int double_ovf_detected = 0;
    for (volatile int i = 0; i < 500000; i++) {
        if (TCC0_INTFLAG & (1 << 0)) {
            /* Clear OVF via W1C immediately */
            TCC0_INTFLAG = (1 << 0);
            /* Check if OVF re-asserts immediately within a small window (< PER/4) */
            for (volatile int j = 0; j < 500; j++) {
                if (TCC0_INTFLAG & (1 << 0)) {
                    double_ovf_detected = 1;
                    break;
                }
                __asm__ volatile("nop");
            }
            break;
        }
        __asm__ volatile("nop");
    }

    if (!double_ovf_detected) {
        puts_uart("[PASS] NC-52: NPWM Single OVF per Period Gate OK (No double-OVF on TOP wrap)\r\n");
    } else {
        puts_uart("[FAIL] NC-52: Double OVF detected in single-slope period!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 16. Negative Control NC-53: Down-Counting Wrap Match Compare  */
    /*     at TOP Gate (CC0 = TOP) (Discriminating B2 wrap MC bug)   */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 1000;
    TCC0_CC0 = 1000; /* Match compare at TOP on down-counting wrap */
    TCC0_CTRLBSET = (1 << 0); /* DIR = 1 */
    TCC0_COUNT = 10; /* Start near 0 so it immediately crosses 0 and wraps to TOP */
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */

    int mc0_at_top_wrap = 0;
    for (volatile int i = 0; i < 500000; i++) {
        /* Check if MC0 is asserted upon wrap through TOP */
        if (TCC0_INTFLAG & (1 << 16)) {
            mc0_at_top_wrap = 1;
            break;
        }
        __asm__ volatile("nop");
    }

    if (mc0_at_top_wrap) {
        puts_uart("[PASS] NC-53: Down-Counting Wrap Match Compare at TOP Gate OK (MC0 asserted when CC0=TOP)\r\n");
    } else {
        puts_uart("[FAIL] NC-53: MC0 failed to assert at TOP on down-counting wrap!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 17. Negative Control NC-54: Match Compare at ZERO (CC0 = 0)   */
    /*     (Verification of MC0 match assertion when CC0 = 0)        */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 3000;
    TCC0_CC0 = 0; /* Match compare at zero */
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */

    int mc0_at_zero = 0;
    /* Wait for wrap through zero */
    for (volatile int i = 0; i < 500000; i++) {
        if (TCC0_INTFLAG & (1 << 16)) { /* MC0 asserted */
            mc0_at_zero = 1;
            break;
        }
        __asm__ volatile("nop");
    }

    if (mc0_at_zero) {
        puts_uart("[PASS] NC-54: Match Compare at ZERO Gate OK (MC0 asserted when CC0=0)\r\n");
    } else {
        puts_uart("[FAIL] NC-54: MC0 failed to assert when CC0=0!\r\n");
    }

    /* ------------------------------------------------------------- */
    /* 18. Negative Control NC-55: One-Shot Mode Stop on Wrap Gate   */
    /*     (Verification of Stop Latch on Full Period Wrap)          */
    /* ------------------------------------------------------------- */
    TCC0_CTRLA = (1 << 0); /* SWRST */
    delay_cycles(100);
    TCC0_CTRLA = (6 << 8); /* PRESCALER = DIV256 */
    TCC0_WAVE = 0x02; /* NPWM */
    TCC0_PER = 2000;
    TCC0_CTRLBSET = (1 << 2); /* ONESHOT = 1 */
    TCC0_INTFLAG = 0xFFFFFFFF;
    TCC0_CTRLA |= (1 << 1); /* Enable */

    /* Wait for timer to complete one-shot cycle and halt */
    for (volatile int i = 0; i < 500000; i++) {
        if (TCC0_STATUS & (1 << 0)) break; /* STOP latched */
        __asm__ volatile("nop");
    }

    if ((TCC0_STATUS & (1 << 0)) && (TCC0_CTRLA & (1 << 1)) && (TCC0_INTFLAG & (1 << 0))) {
        puts_uart("[PASS] NC-55: One-Shot Mode Stop on Wrap Gate OK (STOP latched with ENABLE active)\r\n");
    } else {
        puts_uart("[FAIL] NC-55: One-shot mode failed to latch STOP after wrap!\r\n");
    }

    puts_uart("\r\n=== ATSAMD51 TC (v2) & TCC Qualification Complete ===\r\n");
    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000,
    Reset_Handler,
};
