#include <stdint.h>
#include <stdbool.h>

#define SERCOM3_CTRLA   (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB   (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA    (*(volatile uint32_t *)(0x41014028))

#define SERCOM0_CTRLA   (*(volatile uint32_t *)(0x40003000))
#define SERCOM0_CTRLB   (*(volatile uint32_t *)(0x40003004))
#define SERCOM0_INTFLAG (*(volatile uint8_t  *)(0x40003018))
#define SERCOM0_STATUS  (*(volatile uint16_t *)(0x4000301A))
#define SERCOM0_DATA    (*(volatile uint32_t *)(0x40003028))

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    SERCOM3_CTRLA = (1U << 1);
    SERCOM3_CTRLB = (1U << 16);

    puts_uart("[FUZZ-HW] SAMD51/PIC32CX SERCOM0 Overrun & Recovery...\n");
    SERCOM0_CTRLA = (3U << 2) | (1U << 1); /* SPI Master, ENABLE=1 */
    SERCOM0_CTRLB = (1U << 17); /* RXEN=1 */

    if (SERCOM0_STATUS & (1U << 2)) {
        puts_uart("[FUZZ-HW] Pre-condition BUFOVF not clear [FAIL]\n");
        while (1) {}
    }

    SERCOM0_DATA = 0xA1U;
    SERCOM0_DATA = 0xA2U; /* Overrun without reading DATA */
    if (!(SERCOM0_STATUS & (1U << 2)) || !(SERCOM0_INTFLAG & (1U << 7))) {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX BUFOVF/ERROR did not latch [FAIL]\n");
        while (1) {}
    }
    puts_uart("[FUZZ-HW] SAMD51/PIC32CX STATUS.BUFOVF & INTFLAG.ERROR Latched [PASS]\n");

    (void)SERCOM0_DATA;
    SERCOM0_STATUS = (1U << 2);  /* W1C BUFOVF */
    SERCOM0_INTFLAG = (1U << 7); /* W1C ERROR */
    if (SERCOM0_STATUS & (1U << 2)) {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX BUFOVF did not clear [FAIL]\n");
        while (1) {}
    }

    SERCOM0_DATA = 0x5AU;
    uint32_t rx = SERCOM0_DATA;
    if ((rx & 0xFFU) == 0x5AU && !(SERCOM0_STATUS & (1U << 2))) {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX SERCOM0 Clean Recovery 0x5A [PASS]\n");
    } else {
        puts_uart("[FUZZ-HW] SAMD51/PIC32CX SERCOM0 Recovery [FAIL]\n");
    }

    /* LIN Master (FORM=0x2, LINCMD=0x2) & RS-485 (TXPO=0x3) Hardware Verification */
    SERCOM0_CTRLA = 0;
    SERCOM0_CTRLA = (0x02U << 24) | (1U << 2) | (1U << 1);
    SERCOM0_INTFLAG = 0x02U;
    SERCOM0_CTRLB = (0x02U << 24); /* Negative: TXEN=0 */
    bool lin_neg_ok = !(SERCOM0_INTFLAG & 0x02U);
    SERCOM0_CTRLB = (0x02U << 24) | (1U << 16); /* Positive: LINCMD=2, TXEN=1 */
    bool lin_pos_ok = (SERCOM0_INTFLAG & 0x02U) && !((SERCOM0_CTRLB >> 24) & 0x03U);
    if (lin_neg_ok && lin_pos_ok) {
        puts_uart("[LIN-HW] SAMD51/PIC32CX SERCOM0 LIN Master Header & TXEN Gating [PASS]\n");
    } else {
        puts_uart("[LIN-HW] SAMD51/PIC32CX SERCOM0 LIN Master [FAIL]\n");
    }

    SERCOM0_CTRLA = 0;
    SERCOM0_CTRLA = (0x03U << 16) | (1U << 2) | (1U << 1);
    SERCOM0_INTFLAG = 0x02U;
    SERCOM0_CTRLB = 0;
    SERCOM0_DATA = 0x55U;
    bool rs485_neg_ok = !(SERCOM0_INTFLAG & 0x02U);
    SERCOM0_CTRLB = (1U << 16);
    SERCOM0_DATA = 0x55U;
    bool rs485_pos_ok = (SERCOM0_INTFLAG & 0x02U) != 0;
    if (rs485_neg_ok && rs485_pos_ok) {
        puts_uart("[RS485-HW] SAMD51/PIC32CX SERCOM0 RS-485 Auto-TE/DE & TXEN Gating [PASS]\n");
    } else {
        puts_uart("[RS485-HW] SAMD51/PIC32CX SERCOM0 RS-485 [FAIL]\n");
    }

    /* SERCOM v2 CTRLC.DATA32B (bit 24) Hardware Check */
    volatile uint32_t *sercom0_ctrlc = (volatile uint32_t *)0x40003008U;
    *sercom0_ctrlc = (1U << 24);
    if (*sercom0_ctrlc & (1U << 24)) {
        puts_uart("[FIFO-HW] SAMD51/PIC32CX SERCOM0 CTRLC.DATA32B Verified [PASS]\n");
    } else {
        puts_uart("[FIFO-HW] SAMD51/PIC32CX SERCOM0 CTRLC.DATA32B [FAIL]\n");
    }

    /* NC-105b: FatFs SD-over-SPI via SERCOM0 (ENABLE=0 Gating + CMD0/8/55/ACMD41/58/17/24) */
    SERCOM0_CTRLA = (3U << 2); /* SPI Master, ENABLE=0 */
    SERCOM0_CTRLB = (1U << 17);
    SERCOM0_INTFLAG = 0x04U;
    SERCOM0_DATA = 0x40U;
    bool sd_neg_ok = !(SERCOM0_INTFLAG & 0x04U);

    SERCOM0_CTRLA = (3U << 2) | (1U << 1); /* SPI Master, ENABLE=1 */
    SERCOM0_CTRLB = (1U << 17);
    #define SD_XFER(b) ({ SERCOM0_DATA = (uint32_t)(b); (uint8_t)SERCOM0_DATA; })
    uint8_t cmd0[6]   = {0x40, 0x00, 0x00, 0x00, 0x00, 0x95};
    uint8_t cmd8[6]   = {0x48, 0x00, 0x00, 0x01, 0xAA, 0x87};
    uint8_t cmd55[6]  = {0x77, 0x00, 0x00, 0x00, 0x00, 0x65};
    uint8_t acmd41[6] = {0x69, 0x40, 0x00, 0x00, 0x00, 0x77};
    uint8_t cmd58[6]  = {0x7A, 0x00, 0x00, 0x00, 0x00, 0xFD};
    uint8_t cmd17_0[6]= {0x51, 0x00, 0x00, 0x00, 0x00, 0xFF};
    uint8_t cmd24_2[6]= {0x58, 0x00, 0x00, 0x00, 0x02, 0xFF};
    uint8_t cmd17_2[6]= {0x51, 0x00, 0x00, 0x00, 0x02, 0xFF};

    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd0[i]);
    (void)SD_XFER(0xFF);
    uint8_t r_cmd0 = SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd8[i]);
    (void)SD_XFER(0xFF);
    uint8_t r_cmd8 = SD_XFER(0xFF);
    for (int i = 0; i < 4; i++) (void)SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd55[i]);
    (void)SD_XFER(0xFF); (void)SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)SD_XFER(acmd41[i]);
    (void)SD_XFER(0xFF);
    uint8_t r_acmd41 = SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd58[i]);
    (void)SD_XFER(0xFF);
    uint8_t r_cmd58 = SD_XFER(0xFF);
    uint8_t ocr0 = SD_XFER(0xFF);
    for (int i = 0; i < 3; i++) (void)SD_XFER(0xFF);

    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd17_0[i]);
    (void)SD_XFER(0xFF); (void)SD_XFER(0xFF); (void)SD_XFER(0xFF);
    uint8_t b0 = 0, b82 = 0, b510 = 0, b511 = 0;
    for (int i = 0; i < 512; i++) {
        uint8_t v = SD_XFER(0xFF);
        if (i == 12) b0 = v;
        if (i == 82) b82 = v;
        if (i == 510) b510 = v;
        if (i == 511) b511 = v;
    }
    (void)SD_XFER(0xFF); (void)SD_XFER(0xFF);

    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd24_2[i]);
    (void)SD_XFER(0xFF); (void)SD_XFER(0xFF);
    (void)SD_XFER(0xFE);
    for (int i = 0; i < 512; i++) (void)SD_XFER(i == 0 ? 0xA5 : (i == 1 ? 0x5A : 0x33));
    (void)SD_XFER(0xFF); (void)SD_XFER(0xFF);
    uint8_t wr_resp = SD_XFER(0xFF);
    (void)SD_XFER(0xFF);

    for (int i = 0; i < 6; i++) (void)SD_XFER(cmd17_2[i]);
    (void)SD_XFER(0xFF); (void)SD_XFER(0xFF); (void)SD_XFER(0xFF);
    uint8_t rb0 = SD_XFER(0xFF), rb1 = SD_XFER(0xFF);
    for (int i = 2; i < 514; i++) (void)SD_XFER(0xFF);

    if (sd_neg_ok && r_cmd0 == 0x01 && r_cmd8 == 0x01 && r_acmd41 == 0x00 &&
        r_cmd58 == 0x00 && (ocr0 & 0x40) && b0 == 0x02 && b82 == 'F' &&
        b510 == 0x55 && b511 == 0xAA && (wr_resp & 0x1F) == 0x05 &&
        rb0 == 0xA5 && rb1 == 0x5A) {
        puts_uart("[FATFS-SD-SPI] SAMD51/PIC32CX SERCOM0 SD-SPI FAT32 BPB & CMD24 R/W [PASS]\n");
    } else {
        puts_uart("[FATFS-SD-SPI] SAMD51/PIC32CX SERCOM0 SD-SPI [FAIL]\n");
    }
    while (1) { __asm__ volatile ("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000,
    Reset_Handler,
};
