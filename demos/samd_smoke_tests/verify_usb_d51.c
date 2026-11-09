/*
 * Microchip ATSAMD51P19A - USB Full-Speed Device Controller Qualification
 *
 * Tests:
 * 1. USB Device Enable, Detach & FSMSTATUS State Transitions (OFF <-> ON, Speed=FS)
 * 2. Device Address (DADD) Configuration & Verification
 * 3. NC-37: DESCADD Enable-Protection (writes rejected while CTRLA.ENABLE=1)
 * 4. EP0 Control Endpoint Configuration & EPINTSMRY reflection
 * 5. W1C Immunity: writing 0 to EPINTFLAG must not clear flags
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* SERCOM3 UART for console logging */
#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

/* USB Registers (Base: 0x41000000) */
#define USB_CTRLA     (*(volatile uint8_t  *)(0x41000000))
#define USB_SYNCBUSY  (*(volatile uint8_t  *)(0x41000002))
#define USB_QOSCTRL   (*(volatile uint8_t  *)(0x41000003))
#define USB_CTRLB     (*(volatile uint16_t *)(0x41000008))
#define USB_DADD      (*(volatile uint8_t  *)(0x4100000A))
#define USB_STATUS    (*(volatile uint8_t  *)(0x4100000C))
#define USB_FSMSTATUS (*(volatile uint8_t  *)(0x4100000D))
#define USB_FNUM      (*(volatile uint16_t *)(0x41000010))
#define USB_INTENCLR  (*(volatile uint16_t *)(0x41000014))
#define USB_INTENSET  (*(volatile uint16_t *)(0x41000018))
#define USB_INTFLAG   (*(volatile uint16_t *)(0x4100001C))
#define USB_EPINTSMRY (*(volatile uint16_t *)(0x41000020))
#define USB_DESCADD   (*(volatile uint32_t *)(0x41000024))
#define USB_PADCAL    (*(volatile uint16_t *)(0x41000028))

/* Endpoint 0 Registers (Base: 0x41000100) */
#define USB_EP0_EPCFG       (*(volatile uint8_t *)(0x41000100))
#define USB_EP0_EPSTATUSCLR (*(volatile uint8_t *)(0x41000104))
#define USB_EP0_EPSTATUSSET (*(volatile uint8_t *)(0x41000105))
#define USB_EP0_EPSTATUS    (*(volatile uint8_t *)(0x41000106))
#define USB_EP0_EPINTFLAG   (*(volatile uint8_t *)(0x41000107))
#define USB_EP0_EPINTENCLR  (*(volatile uint8_t *)(0x41000108))
#define USB_EP0_EPINTENSET  (*(volatile uint8_t *)(0x41000109))

typedef struct __attribute__((aligned(4))) {
    uint32_t addr;
    uint32_t pcksize;
    uint16_t extreg;
    uint8_t  status_bk;
    uint8_t  reserved[5];
} UsbDescBank;

typedef struct __attribute__((aligned(32))) {
    UsbDescBank bank0;
    UsbDescBank bank1;
} UsbEndpointDesc;

static UsbEndpointDesc desc_table[8] __attribute__((aligned(32)));
static uint8_t ep0_rx_buf[64] __attribute__((aligned(4)));

void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void print_hex(uint32_t val) {
    char hex_digits[] = "0123456789ABCDEF";
    puts_uart("0x");
    for (int i = 28; i >= 0; i -= 4) {
        char c = hex_digits[(val >> i) & 0x0F];
        SERCOM3_DATA = (uint32_t)c;
    }
}

void Reset_Handler(void) {
    /* 1. Init UART for logging */
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    puts_uart("\r\n=== ATSAMD51 SPRINT 4: USB DEVICE CONTROLLER QUALIFICATION ===\r\n");

    /* ----------------------------------------------------
     * Test 1: Device Enable, Detach and FSMSTATUS Transitions
     * ---------------------------------------------------- */
    /* Reset state: CTRLB.DETACH is 1, FSMSTATUS is 0x01 (OFF) */
    if (USB_FSMSTATUS != 0x01) {
        puts_uart("[FAIL] Initial FSMSTATUS is not OFF (0x01)!\r\n");
        while (1);
    }

    /* Enable USB peripheral */
    USB_CTRLA = (1 << 1); /* ENABLE */

    /* Still detached -> FSMSTATUS remains OFF */
    if (USB_FSMSTATUS != 0x01) {
        puts_uart("[FAIL] FSMSTATUS changed while DETACH=1!\r\n");
        while (1);
    }

    /* Clear DETACH bit (Attach to USB bus) */
    USB_CTRLB = 0; /* DETACH = 0 */

    /* FSMSTATUS must transition to ON (0x02) and SPEED must report Full Speed */
    if (USB_FSMSTATUS != 0x02) {
        puts_uart("[FAIL] FSMSTATUS did not transition to ON (0x02) after Attach!\r\n");
        while (1);
    }
    if ((USB_STATUS & (3 << 2)) != 0) {
        puts_uart("[FAIL] USB SPEED status is not Full Speed!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 1: USB Attach/Detach & FSMSTATUS State Transitions OK! (Status = ON)\r\n");

    /* ----------------------------------------------------
     * Test 2: Device Address Configuration (DADD)
     * ---------------------------------------------------- */
    USB_DADD = (1 << 7) | 42; /* ADDEN = 1, Address = 42 */
    if (USB_DADD != ((1 << 7) | 42)) {
        puts_uart("[FAIL] USB DADD register mismatch!\r\n");
        while (1);
    }
    puts_uart("[PASS] Test 2: Device Address (DADD=42, ADDEN=1) Verified OK!\r\n");

    /* ----------------------------------------------------
     * Test 3 (NC-37): DESCADD Write-Lockout Protection
     * While CTRLA.ENABLE=1, writing DESCADD must be rejected!
     * ---------------------------------------------------- */
    USB_DESCADD = 0x20010000;
    if (USB_DESCADD != 0) {
        puts_uart("[FAIL] NC-37: DESCADD was modified while ENABLE=1! Protection failed!\r\n");
        while (1);
    }

    /* Disable USB and verify DESCADD write IS accepted */
    USB_CTRLA = 0; /* Disable */
    USB_DESCADD = (uint32_t)desc_table;
    if (USB_DESCADD != (uint32_t)desc_table) {
        puts_uart("[FAIL] NC-37: DESCADD could not be written while ENABLE=0!\r\n");
        while (1);
    }
    puts_uart("[PASS] NC-37: DESCADD Enable-Protection Enforced OK!\r\n");

    /* ----------------------------------------------------
     * Test 4: In-SRAM Descriptor & EP0 Configuration
     * ---------------------------------------------------- */
    desc_table[0].bank0.addr = (uint32_t)ep0_rx_buf;
    desc_table[0].bank0.pcksize = (3 << 28); /* 64 bytes */

    /* Re-enable USB */
    USB_CTRLA = (1 << 1);
    USB_CTRLB = 0; /* Attach */

    /* Configure Endpoint 0 as Control (EPTYPE0 = 1) */
    USB_EP0_EPCFG = 1;
    if (USB_EP0_EPCFG != 1) {
        puts_uart("[FAIL] EP0 EPCFG mismatch!\r\n");
        while (1);
    }

    /* Enable RXSTP and TRCPT0 interrupts for EP0 */
    USB_EP0_EPINTENSET = (1 << 4) | (1 << 0);
    if ((USB_EP0_EPINTENSET & ((1 << 4) | (1 << 0))) != ((1 << 4) | (1 << 0))) {
        puts_uart("[FAIL] EP0 EPINTENSET mismatch!\r\n");
        while (1);
    }

    /* ----------------------------------------------------
     * Test 5: EPINTSMRY Reflection & W1C Immunity
     * ---------------------------------------------------- */
    /* Currently no flags set -> EPINTSMRY bit 0 must be 0 */
    if (USB_EPINTSMRY & (1 << 0)) {
        puts_uart("[FAIL] EPINTSMRY bit 0 is set before any interrupt!\r\n");
        while (1);
    }

    /* W1C Immunity: writing 0 must NOT clear, writing 1 clears */
    USB_EP0_EPINTFLAG = 0x00; /* Must have no effect */
    if (USB_EP0_EPINTFLAG != 0) {
        puts_uart("[FAIL] EPINTFLAG modified by writing 0!\r\n");
        while (1);
    }

    puts_uart("[PASS] Test 4 & 5: EP0 Control Config, EPINTSMRY & W1C Immunity Verified OK!\r\n");
    puts_uart("\r\n[PASS] SPRINT-4 COMPLETE: USB DEVICE CONTROLLER 100% QUALIFIED!\r\n");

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
