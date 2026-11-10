/*
 * Microchip ATSAMD20E18A EIC Negative Controls Firmware
 *
 * Enforces negative controls and silicon boundary compliance per DS60001504 §22:
 * - Case 1: Write-Lockout on EVCTRL while ENABLE=1 (mutation rejected per §22.6.5)
 * - Case 2: Write-Lockout on CONFIG0 and CONFIG1 while ENABLE=1 (mutation rejected per §22.6.5)
 * - Case 3: Write-Lockout on NMICTRL while ENABLE=1 (byte and 32-bit word writes rejected)
 * - Case 4: STATUS register read-only immutability (direct write rejected)
 * - Case 5: Edge suppression on SENSE=NONE (zero spurious triggers across pin toggles)
 * - Case 6: Negative level sense gating (HIGH on LOW / LOW on HIGH produce zero triggers)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

#define SERCOM0_CTRLA    (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB    (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA     (*(volatile uint32_t *)(0x42000818))

#define PORTA_DIRSET     (*(volatile uint32_t *)0x41004408)
#define PORTA_DIRCLR     (*(volatile uint32_t *)0x41004404)
#define PORTA_OUTSET     (*(volatile uint32_t *)0x41004418)
#define PORTA_OUTCLR     (*(volatile uint32_t *)0x41004414)
#define PORTA_OUTTGL     (*(volatile uint32_t *)0x4100441C)

#define EIC_BASE         0x40001800UL
#define EIC_CTRL         (*(volatile uint8_t  *)(EIC_BASE + 0x00))
#define EIC_WORD0        (*(volatile uint32_t *)(EIC_BASE + 0x00))
#define EIC_STATUS       (*(volatile uint8_t  *)(EIC_BASE + 0x01))
#define EIC_NMICTRL      (*(volatile uint8_t  *)(EIC_BASE + 0x02))
#define EIC_NMIFLAG      (*(volatile uint8_t  *)(EIC_BASE + 0x03))
#define EIC_EVCTRL       (*(volatile uint32_t *)(EIC_BASE + 0x04))
#define EIC_INTENCLR     (*(volatile uint32_t *)(EIC_BASE + 0x08))
#define EIC_INTENSET     (*(volatile uint32_t *)(EIC_BASE + 0x0C))
#define EIC_INTFLAG      (*(volatile uint32_t *)(EIC_BASE + 0x10))
#define EIC_WAKEUP       (*(volatile uint32_t *)(EIC_BASE + 0x14))
#define EIC_CONFIG0      (*(volatile uint32_t *)(EIC_BASE + 0x18))
#define EIC_CONFIG1      (*(volatile uint32_t *)(EIC_BASE + 0x1C))

static void uart_puts(const char *s)
{
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void)
{
    SERCOM0_CTRLA = (1 << 1);  /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uart_puts("START_EIC_NC_TESTS\r\n");

    /* Initial state: Clean reset */
    EIC_CTRL = 0x01; /* SWRST */

    /* ------------------------------------------------------------- */
    /* Case 1: Write-Lockout on EVCTRL while ENABLE=1                */
    /* ------------------------------------------------------------- */
    EIC_CTRL = 0x00;           /* Disable */
    EIC_EVCTRL = 0x00001234;   /* Valid write while disabled */
    EIC_CTRL = 0x02;           /* Enable */

    EIC_EVCTRL = 0x0000FFFF;   /* Attempt illegal write while enabled */
    if (EIC_EVCTRL == 0x00001234) {
        uart_puts("NC_CASE1_PASS\r\n");
    } else {
        uart_puts("NC_CASE1_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 2: Write-Lockout on CONFIG0/CONFIG1 while ENABLE=1       */
    /* ------------------------------------------------------------- */
    EIC_CTRL = 0x00;           /* Disable */
    EIC_CONFIG0 = 0x00004321;
    EIC_CONFIG1 = 0x00008765;
    EIC_CTRL = 0x02;           /* Enable */

    EIC_CONFIG0 = 0x55555555;   /* Attempt illegal write */
    EIC_CONFIG1 = 0xAAAAAAAA;   /* Attempt illegal write */
    if (EIC_CONFIG0 == 0x00004321 && EIC_CONFIG1 == 0x00008765) {
        uart_puts("NC_CASE2_PASS\r\n");
    } else {
        uart_puts("NC_CASE2_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 3: Write-Lockout on NMICTRL while ENABLE=1               */
    /* ------------------------------------------------------------- */
    EIC_CTRL = 0x00;
    EIC_NMICTRL = 0x05;
    EIC_CTRL = 0x02;           /* Enable */

    EIC_NMICTRL = 0x0A;        /* Attempt illegal 8-bit write */
    EIC_WORD0 = (0x03 << 16) | 0x02; /* Attempt illegal 32-bit write while enabled */
    if (EIC_NMICTRL == 0x05) {
        uart_puts("NC_CASE3_PASS\r\n");
    } else {
        uart_puts("NC_CASE3_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 4: STATUS register read-only immutability                */
    /* ------------------------------------------------------------- */
    uint8_t orig_status = EIC_STATUS;
    EIC_STATUS = 0xFF;         /* Attempt write to RO status register */
    if (EIC_STATUS == orig_status) {
        uart_puts("NC_CASE4_PASS\r\n");
    } else {
        uart_puts("NC_CASE4_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 5: Edge suppression on SENSE=NONE                        */
    /* ------------------------------------------------------------- */
    EIC_CTRL = 0x00;
    PORTA_DIRSET = (1 << 4);
    EIC_CONFIG0 = (0x0 << 16); /* SENSE4 = NONE */
    EIC_CTRL = 0x02;
    EIC_INTFLAG = (1 << 4);    /* Clear flag */

    /* Toggle pin PA04 repeatedly */
    for (int i = 0; i < 16; i++) {
        PORTA_OUTTGL = (1 << 4);
    }
    if ((EIC_INTFLAG & (1 << 4)) == 0) {
        uart_puts("NC_CASE5_PASS\r\n");
    } else {
        uart_puts("NC_CASE5_FAIL\r\n");
    }

    /* ------------------------------------------------------------- */
    /* Case 6: Negative level sense gating (HIGH on LOW / LOW on HIGH)*/
    /* ------------------------------------------------------------- */
    EIC_CTRL = 0x00;
    PORTA_DIRSET = (1 << 5);
    PORTA_OUTCLR = (1 << 5);   /* Pin PA05 firmly LOW */
    EIC_CONFIG0 = (0x4 << 20); /* SENSE5 = HIGH */
    EIC_INTFLAG = (1 << 5);
    EIC_CTRL = 0x02;           /* Enable */

    bool high_on_low_ok = ((EIC_INTFLAG & (1 << 5)) == 0);

    /* Test LOW sense with pin HIGH */
    EIC_CTRL = 0x00;
    PORTA_OUTSET = (1 << 5);   /* Pin PA05 firmly HIGH */
    EIC_CONFIG0 = (0x5 << 20); /* SENSE5 = LOW */
    EIC_INTFLAG = (1 << 5);
    EIC_CTRL = 0x02;           /* Enable */

    bool low_on_high_ok = ((EIC_INTFLAG & (1 << 5)) == 0);

    if (high_on_low_ok && low_on_high_ok) {
        uart_puts("NC_CASE6_PASS\r\n");
    } else {
        uart_puts("NC_CASE6_FAIL\r\n");
    }

    uart_puts("END_EIC_NC_TESTS\r\n");

    while (1) {
        __asm__ volatile("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
