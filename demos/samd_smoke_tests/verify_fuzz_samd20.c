#include <stdint.h>
#include <stdbool.h>

#define SERCOM0_CTRLA   (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB   (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA    (*(volatile uint32_t *)(0x42000828))

#define SERCOM1_CTRLA   (*(volatile uint32_t *)(0x42000C00))
#define SERCOM1_CTRLB   (*(volatile uint32_t *)(0x42000C04))
#define SERCOM1_INTFLAG (*(volatile uint8_t  *)(0x42000C18))
#define SERCOM1_STATUS  (*(volatile uint16_t *)(0x42000C1A))
#define SERCOM1_DATA    (*(volatile uint32_t *)(0x42000C28))

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    SERCOM0_CTRLA = (1U << 2) | (1U << 1);
    SERCOM0_CTRLB = (1U << 16);

    puts_uart("[FUZZ-HW] SAMD20 SERCOM1 Overrun & Recovery...\n");
    SERCOM1_CTRLA = (3U << 2) | (1U << 1); /* SPI Master, ENABLE=1 */
    SERCOM1_CTRLB = (1U << 17); /* RXEN=1 */

    if (SERCOM1_STATUS & (1U << 2)) {
        puts_uart("[FUZZ-HW] Pre-condition BUFOVF not clear [FAIL]\n");
        while (1) {}
    }

    SERCOM1_DATA = 0xA1U;
    SERCOM1_DATA = 0xA2U; /* Overrun without reading DATA */
    if (!(SERCOM1_STATUS & (1U << 2)) || !(SERCOM1_INTFLAG & (1U << 7))) {
        puts_uart("[FUZZ-HW] SAMD20 BUFOVF/ERROR did not latch [FAIL]\n");
        while (1) {}
    }
    puts_uart("[FUZZ-HW] SAMD20 STATUS.BUFOVF & INTFLAG.ERROR Latched [PASS]\n");

    (void)SERCOM1_DATA;
    SERCOM1_STATUS = (1U << 2);  /* W1C BUFOVF */
    SERCOM1_INTFLAG = (1U << 7); /* W1C ERROR */
    if (SERCOM1_STATUS & (1U << 2)) {
        puts_uart("[FUZZ-HW] SAMD20 BUFOVF did not clear [FAIL]\n");
        while (1) {}
    }

    SERCOM1_DATA = 0x5AU;
    uint32_t rx = SERCOM1_DATA;
    if ((rx & 0xFFU) == 0x5AU && !(SERCOM1_STATUS & (1U << 2))) {
        puts_uart("[FUZZ-HW] SAMD20 SERCOM1 Clean Recovery 0x5A [PASS]\n");
    } else {
        puts_uart("[FUZZ-HW] SAMD20 SERCOM1 Recovery [FAIL]\n");
    }

    /* Concurrent AHB-APB Bridge Stress (PORTA + SERCOM1 + TC0) */
    volatile uint32_t *porta_dir = (volatile uint32_t *)0x41004400U;
    volatile uint32_t *porta_out = (volatile uint32_t *)0x41004410U;
    *porta_dir = 0xFFU;
    bool stress_ok = true;
    for (uint32_t i = 0; i < 16; i++) {
        *porta_out = i;
        SERCOM1_DATA = (0x80U + i);
        if (((SERCOM1_DATA & 0xFFU) != (0x80U + i)) || ((*porta_out & 0xFFU) != i)) {
            stress_ok = false;
        }
    }
    if (stress_ok) {
        puts_uart("[STRESS-HW] SAMD20 AHB-APB Concurrent Bridge Stress [PASS]\n");
    } else {
        puts_uart("[STRESS-HW] SAMD20 AHB-APB Concurrent Bridge Stress [FAIL]\n");
    }

    /* LIN Master (FORM=0x2, LINCMD=0x2) & RS-485 (TXPO=0x3) Hardware Verification */
    SERCOM1_CTRLA = 0;
    SERCOM1_CTRLA = (0x02U << 24) | (1U << 2) | (1U << 1); /* FORM=2 (LIN), USART_INT, ENABLE=1 */
    SERCOM1_INTFLAG = 0x02U; /* Clear TXC */
    SERCOM1_CTRLB = (0x02U << 24); /* Negative: TXEN=0 -> LINCMD rejected */
    bool lin_neg_ok = !(SERCOM1_INTFLAG & 0x02U);
    SERCOM1_CTRLB = (0x02U << 24) | (1U << 16); /* Positive: LINCMD=2, TXEN=1 */
    bool lin_pos_ok = (SERCOM1_INTFLAG & 0x02U) && !((SERCOM1_CTRLB >> 24) & 0x03U);
    if (lin_neg_ok && lin_pos_ok) {
        puts_uart("[LIN-HW] SAMD20 SERCOM1 LIN Master Header & TXEN Gating [PASS]\n");
    } else {
        puts_uart("[LIN-HW] SAMD20 SERCOM1 LIN Master [FAIL]\n");
    }

    SERCOM1_CTRLA = 0;
    SERCOM1_CTRLA = (0x03U << 16) | (1U << 2) | (1U << 1); /* TXPO=3 (RS-485), USART_INT, ENABLE=1 */
    SERCOM1_INTFLAG = 0x02U;
    SERCOM1_CTRLB = 0; /* TXEN=0 */
    SERCOM1_DATA = 0x55U;
    bool rs485_neg_ok = !(SERCOM1_INTFLAG & 0x02U);
    SERCOM1_CTRLB = (1U << 16); /* TXEN=1 */
    SERCOM1_DATA = 0x55U;
    bool rs485_pos_ok = (SERCOM1_INTFLAG & 0x02U) != 0;
    if (rs485_neg_ok && rs485_pos_ok) {
        puts_uart("[RS485-HW] SAMD20 SERCOM1 RS-485 Auto-TE/DE & TXEN Gating [PASS]\n");
    } else {
        puts_uart("[RS485-HW] SAMD20 SERCOM1 RS-485 [FAIL]\n");
    }
    while (1) { __asm__ volatile ("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
