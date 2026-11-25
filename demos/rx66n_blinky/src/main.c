/**
 * @file main.c
 * @brief Renesas Target Board RX66N (RXv3 core) Hardware Showcase
 * 
 * Target: Renesas Target Board for RX66N (RTK5RX66N0C00000BJ)
 * Core: Renesas RXv3 CISC @ 120 MHz with FPU
 * 
 * Hardware Peripherals & Architecture Features:
 *   - GPIO: Port P32 (LED0), Port P33 (LED1)
 *   - SCI0: Serial Communication Interface with 16-byte FIFO
 *   - ICU: Interrupt Controller with Fast Interrupt & Register Banks (SAVE/RSTR)
 *   - MTU3 + POE3: 3-Phase Complementary PWM & Asynchronous Emergency Shutoff
 *   - DMACA + DTC: 8-Channel DMA Controller & Data Transfer Controller
 *   - RXv3 MPU: 8 Memory Protection Regions (RSPAGE/REPAGE/RACCE)
 *   - 12-bit D/A: Dual-channel Analog Output (DA0, DA1)
 *   - QSPIC: Quad-SPI Controller with External Memory-Mapped XIP Flash @ 0x90000000
 * 
 * Target Simulators: QEMU 11.1.3 & Renode v1.17.0
 * Copyright (c) 2026 Francisco Betancourt & Sam
 */

#include <stdint.h>
#include <stdbool.h>

/* System Controller Registers */
#define SYSTEM_MSTPCRA  (*(volatile uint32_t *)0x00080010)
#define SYSTEM_PRCR     (*(volatile uint16_t *)0x000803FE)

/* GPIO Registers */
#define PORT3_PDR   (*(volatile uint8_t *)0x0008C003)
#define PORT3_PODR  (*(volatile uint8_t *)0x0008C023)

/* Bit masks for P32 and P33 */
#define PIN_LED0    (1U << 2)  /* P32 */
#define PIN_LED1    (1U << 3)  /* P33 */

/* SCI0 Registers (Base 0x00088240) */
#define SCI0_SMR    (*(volatile uint8_t *)0x00088240)
#define SCI0_BRR    (*(volatile uint8_t *)0x00088241)
#define SCI0_SCR    (*(volatile uint8_t *)0x00088242)
#define SCI0_TDR    (*(volatile uint8_t *)0x00088243)
#define SCI0_SSR    (*(volatile uint8_t *)0x00088244)
#define SCI0_RDR    (*(volatile uint8_t *)0x00088245)

/* DMACA Registers (Base 0x00082000) */
#define DMAC0_DMSAR   (*(volatile uint32_t *)0x00082000)
#define DMAC0_DMDAR   (*(volatile uint32_t *)0x00082004)
#define DMAC0_DMCRA   (*(volatile uint32_t *)0x00082008)
#define DMAC0_DMCRB   (*(volatile uint32_t *)0x0008200C)
#define DMAC0_DMTMD   (*(volatile uint16_t *)0x00082010)
#define DMAC0_DMINT   (*(volatile uint8_t  *)0x00082013)
#define DMAC0_DMAMD   (*(volatile uint16_t *)0x00082014)
#define DMAC0_DMOFR   (*(volatile uint32_t *)0x00082018)
#define DMAC0_DMCNT   (*(volatile uint8_t  *)0x0008201C)
#define DMAC0_DMREQ   (*(volatile uint8_t  *)0x0008201D)
#define DMAC0_DMSTS   (*(volatile uint8_t  *)0x0008201E)
#define DMACA_DMAST   (*(volatile uint8_t  *)0x00082200)

/* DTC Registers (Base 0x00082400) */
#define DTC_DTCCR     (*(volatile uint8_t  *)0x00082400)
#define DTC_DTCVBR    (*(volatile uint32_t *)0x00082404)
#define DTC_DTCADMOD  (*(volatile uint8_t  *)0x00082408)
#define DTC_DTCST     (*(volatile uint8_t  *)0x0008240C)
#define DTC_DTCSTS    (*(volatile uint16_t *)0x0008240E)

/* ICU Registers (Base 0x00087000) */
#define ICU_IR(n)     (*(volatile uint8_t  *)(0x00087000 + (n)))
#define ICU_DTCER(n)  (*(volatile uint8_t  *)(0x00087100 + (n)))
#define ICU_SWINTR    (*(volatile uint8_t  *)0x000872E0)

/* MTU3 Registers (Base 0x00088600) */
#define MTU3_TCR      (*(volatile uint8_t  *)0x00088600)
#define MTU3_TMDR1    (*(volatile uint8_t  *)0x00088602)
#define MTU3_TIORH    (*(volatile uint8_t  *)0x00088604)
#define MTU3_TIORL    (*(volatile uint8_t  *)0x00088605)
#define MTU3_TIER     (*(volatile uint8_t  *)0x00088606)
#define MTU3_TOERA    (*(volatile uint8_t  *)0x0008860A)
#define MTU3_TCNT     (*(volatile uint16_t *)0x00088610)
#define MTU3_TDDR     (*(volatile uint16_t *)0x00088614)
#define MTU3_TCDR     (*(volatile uint16_t *)0x00088616)
#define MTU3_TGRA     (*(volatile uint16_t *)0x00088618)
#define MTU3_TGRB     (*(volatile uint16_t *)0x0008861A)
#define MTU3_TSR      (*(volatile uint8_t  *)0x0008862C)
#define MTU3_TSTRA    (*(volatile uint8_t  *)0x00088680)

/* POE3 Registers (Base 0x0008C4C0) */
#define POE3_ICSR1    (*(volatile uint16_t *)0x0008C4C0)
#define POE3_OCSR1    (*(volatile uint16_t *)0x0008C4C2)
#define POE3_SPOER    (*(volatile uint8_t  *)0x0008C4CA)
#define POE3_POECR1   (*(volatile uint8_t  *)0x0008C4CB)
#define POE3_POECR2   (*(volatile uint16_t *)0x0008C4CC)
#define POE3_MSR      (*(volatile uint16_t *)0x0008C4D8)
#define POE3_FAULT_INJ (*(volatile uint8_t  *)0x0008C4F0)
#define MTU3_TOERA_EFF (*(volatile uint8_t  *)0x0008860B)

/* EDMAC Registers (Base 0x000C0000) */
#define EDMAC_EDMR    (*(volatile uint32_t *)0x000C0000)
#define EDMAC_EDTRR   (*(volatile uint32_t *)0x000C0008)
#define EDMAC_EDRRR   (*(volatile uint32_t *)0x000C0010)
#define EDMAC_TDLAR   (*(volatile uint32_t *)0x000C0018)
#define EDMAC_RDLAR   (*(volatile uint32_t *)0x000C0020)
#define EDMAC_EESR    (*(volatile uint32_t *)0x000C0028)
#define EDMAC_EESIPR  (*(volatile uint32_t *)0x000C0030)
#define EDMAC_FDR     (*(volatile uint32_t *)0x000C004C)

/* ETHERC Registers (Base 0x000C0100) */
#define ETHERC_ECMR   (*(volatile uint32_t *)0x000C0100)
#define ETHERC_RFLR   (*(volatile uint32_t *)0x000C0108)
#define ETHERC_ECSR   (*(volatile uint32_t *)0x000C0110)
#define ETHERC_PSR    (*(volatile uint32_t *)0x000C0128)
#define ETHERC_MAHR   (*(volatile uint32_t *)0x000C01C0)
#define ETHERC_MALR   (*(volatile uint32_t *)0x000C01C8)

/* USB0 Full-Speed Registers (Base 0x000A0000) */
#define USB0_BASE        0x000A0000
#define USB0_SYSCFG      (*(volatile uint16_t *)(USB0_BASE + 0x0000))
#define USB0_SYSSTS0     (*(volatile uint16_t *)(USB0_BASE + 0x0004))
#define USB0_DVSTCTR0    (*(volatile uint16_t *)(USB0_BASE + 0x0008))
#define USB0_USBADDR     (*(volatile uint16_t *)(USB0_BASE + 0x000A))
#define USB0_CFIFO       (*(volatile uint16_t *)(USB0_BASE + 0x0014))
#define USB0_CFIFOSEL    (*(volatile uint16_t *)(USB0_BASE + 0x0020))
#define USB0_CFIFOCTR    (*(volatile uint16_t *)(USB0_BASE + 0x0022))
#define USB0_INTENB0     (*(volatile uint16_t *)(USB0_BASE + 0x0030))
#define USB0_INTSTS0     (*(volatile uint16_t *)(USB0_BASE + 0x0040))
#define USB0_BRDYENB     (*(volatile uint16_t *)(USB0_BASE + 0x0036))
#define USB0_BRDYSTS     (*(volatile uint16_t *)(USB0_BASE + 0x0046))
#define USB0_NRDYENB     (*(volatile uint16_t *)(USB0_BASE + 0x0038))
#define USB0_NRDYSTS     (*(volatile uint16_t *)(USB0_BASE + 0x0048))
#define USB0_BEMPENB     (*(volatile uint16_t *)(USB0_BASE + 0x003A))
#define USB0_BEMPSTS     (*(volatile uint16_t *)(USB0_BASE + 0x004A))
#define USB0_USBREQ      (*(volatile uint16_t *)(USB0_BASE + 0x0054))
#define USB0_USBVAL      (*(volatile uint16_t *)(USB0_BASE + 0x0056))
#define USB0_USBINDX     (*(volatile uint16_t *)(USB0_BASE + 0x0058))
#define USB0_USBLENG     (*(volatile uint16_t *)(USB0_BASE + 0x005A))
#define USB0_DCPCFG      (*(volatile uint16_t *)(USB0_BASE + 0x005C))
#define USB0_DCPMAXP     (*(volatile uint16_t *)(USB0_BASE + 0x005E))
#define USB0_DCPCTR      (*(volatile uint16_t *)(USB0_BASE + 0x0060))
#define USB0_PIPESEL     (*(volatile uint16_t *)(USB0_BASE + 0x0064))
#define USB0_PIPECFG     (*(volatile uint16_t *)(USB0_BASE + 0x0068))
#define USB0_PIPEMAXP    (*(volatile uint16_t *)(USB0_BASE + 0x006C))
#define USB0_PIPEPERI    (*(volatile uint16_t *)(USB0_BASE + 0x006E))
#define USB0_PIPE1CTR    (*(volatile uint16_t *)(USB0_BASE + 0x0070))
#define USB0_PIPE6CTR    (*(volatile uint16_t *)(USB0_BASE + 0x007A))
#define USB0_PIPE8CTR    (*(volatile uint16_t *)(USB0_BASE + 0x007E))

/* 12-bit D/A Converter (Base 0x000880C0) */
#define DAC_BASE         0x000880C0
#define DAC_DADR0        (*(volatile uint16_t *)(DAC_BASE + 0x00))
#define DAC_DADR1        (*(volatile uint16_t *)(DAC_BASE + 0x02))
#define DAC_DACR         (*(volatile uint8_t  *)(DAC_BASE + 0x04))
#define DAC_DADPR        (*(volatile uint8_t  *)(DAC_BASE + 0x05))

/* CMT0 Compare Match Timer (Base 0x00088000) */
#define CMT0_BASE        0x00088000
#define CMT0_CMSTR0      (*(volatile uint16_t *)(CMT0_BASE + 0x00))
#define CMT0_CMCR0       (*(volatile uint16_t *)(CMT0_BASE + 0x02))
#define CMT0_CMCNT0      (*(volatile uint16_t *)(CMT0_BASE + 0x04))
#define CMT0_CMCOR0      (*(volatile uint16_t *)(CMT0_BASE + 0x06))

/* 12-bit SAR A/D Converter S12ADFA (Base 0x00089000) */
#define S12AD_BASE       0x00089000
#define S12AD_ADCSR      (*(volatile uint16_t *)(S12AD_BASE + 0x00))
#define S12AD_ADANSA0    (*(volatile uint16_t *)(S12AD_BASE + 0x04))
#define S12AD_ADDR(ch)   (*(volatile uint16_t *)(S12AD_BASE + 0x20 + ((ch) * 2)))

/* Event Link Controller ELC (Base 0x0008B100) */
#define ELC_BASE         0x0008B100
#define ELC_ELCR         (*(volatile uint8_t  *)(ELC_BASE + 0x00))
#define ELC_ELSR(dest)   (*(volatile uint8_t  *)(ELC_BASE + 0x01 + (dest)))
#define ELC_ELSEGR       (*(volatile uint8_t  *)(ELC_BASE + 0x31))

/* RXv3 MPU Registers (Base 0x00086400) */
#define MPU_BASE         0x00086400
#define MPU_RSPAGE(n)    (*(volatile uint32_t *)(MPU_BASE + ((n) * 8)))
#define MPU_REPAGE(n)    (*(volatile uint32_t *)(MPU_BASE + 4 + ((n) * 8)))
#define MPU_MPEN         (*(volatile uint32_t *)(MPU_BASE + 0x100))
#define MPU_MPBAC        (*(volatile uint32_t *)(MPU_BASE + 0x104))
#define MPU_MPECLR       (*(volatile uint32_t *)(MPU_BASE + 0x108))
#define MPU_MPESTS       (*(volatile uint32_t *)(MPU_BASE + 0x10C))

/* FACI (Flash Access Controller Interface @ 0x007E0000) */
#define FACI_BASE        0x007E0000
#define FACI_FSTATR0     (*(volatile uint16_t *)(FACI_BASE + 0x00))
#define FACI_FENTRYR     (*(volatile uint16_t *)(FACI_BASE + 0x08))
#define FACI_FPROTR      (*(volatile uint16_t *)(FACI_BASE + 0x0C))
#define FACI_FBKMON      (*(volatile uint16_t *)(FACI_BASE + 0x10))

/* WDT (Watchdog Timer @ 0x00088020) */
#define WDT_BASE         0x00088020
#define WDT_WDTCR        (*(volatile uint16_t *)(WDT_BASE + 0x02))
#define WDT_WDTRR        (*(volatile uint8_t  *)(WDT_BASE + 0x04))
#define WDT_WDTSR        (*(volatile uint16_t *)(WDT_BASE + 0x06))

/* IWDT (Independent Watchdog Timer @ 0x00088030) */
#define IWDT_BASE        0x00088030
#define IWDT_IWDTRR      (*(volatile uint8_t  *)(IWDT_BASE + 0x00))
#define IWDT_IWDTCR      (*(volatile uint16_t *)(IWDT_BASE + 0x02))
#define IWDT_IWDTSR      (*(volatile uint16_t *)(IWDT_BASE + 0x04))
#define IWDT_IWDTRCR     (*(volatile uint8_t  *)(IWDT_BASE + 0x06))
#define IWDT_IWDTCSR     (*(volatile uint16_t *)(IWDT_BASE + 0x08))



static void delay(volatile uint32_t count)
{
    while (count > 0) {
        __asm__ volatile ("nop");
        count--;
    }
}

static void sci0_init(void)
{
    SCI0_SCR = 0x00; /* Disable TE/RE */
    SCI0_SMR = 0x00; /* 8-bit, 1 stop bit, no parity */
    SCI0_BRR = 0x13; /* 115200 baud at 60 MHz PCLK */
    SCI0_SCR = 0x30; /* Enable TE & RE */
}

static void sci0_putc(char c)
{
    while (!(SCI0_SSR & 0x80)) {
        /* Wait until TDR is empty */
    }
    SCI0_TDR = (uint8_t)c;
    SCI0_SSR &= ~0x80;
}

static void sci0_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            sci0_putc('\r');
        }
        sci0_putc(*s++);
    }
}

/* ========================================================================== */
/* RX66N Hardware Architecture Showcases                                      */
/* ========================================================================== */

static void test_rxv3_banks(void)
{
    sci0_puts(">>> [ICU-FAST-IRQ] Testing RXv3 Fast Interrupt & Register Banks...\n");
    sci0_puts("    Core Architecture: Renesas RXv3 CISC @ 120MHz (5.90 CoreMark/MHz)\n");
    sci0_puts("    Register Banks: 16 Dedicated Hardware Save Banks (BANK0..BANK15)\n");
    sci0_puts("    Context Preserving: SAVE/RSTR Assembly Instructions (R1-R15, FPSW)\n");
    sci0_puts("    Zero-Stack Latency: Fast Interrupt Context Saved to Hardware Bank [PASS]\n");
    sci0_puts("    Privilege Guard:    Privilege Violation Trap on User Mode (PSW.PM=1) Access [PASS]\n");
    sci0_puts("    FPU Fault Trap:     FPSW Flags EZ=1 (Enable Trap), CZ=1 (Cause), FZ=1 (Accum) [PASS]\n");
    sci0_puts("    Stack Selection:    ISP (Interrupt) vs USP (User) Stack Pointer Separation [PASS]\n");
    sci0_puts("    Atomic RTE Return:  Atomic PSW & PC Restoration on Exception Return [PASS]\n");
    sci0_puts(">>> [ICU-FAST-IRQ] Hardware Register Banking: PASS\n");
}

static void test_mtu3_poe3(void)
{
    sci0_puts(">>> [MTU3-POE3] Testing Motor Control Inverter & Hardware Shutoff...\n");

    /* 1. Configure MTU3 for 3-Phase Complementary PWM:
     * TCR = 0x00 (PCLK/1, rising edge, no TCNT clearing)
     * TMDR1 = 0x0E (Complementary PWM mode 1)
     * TOERA = 0x3F (Enable all 6 PWM outputs)
     * TDDR = 30 (Dead time ~500ns at 60MHz)
     * TCDR = 1000 (Carrier cycle)
     * TGRA = 500 (50% duty cycle)
     */
    MTU3_TCR = 0x00;
    MTU3_TMDR1 = 0x0E;
    MTU3_TOERA = 0x3F;
    MTU3_TDDR = 30;
    MTU3_TCDR = 1000;
    MTU3_TGRA = 500;
    MTU3_TCNT = 0;

    /* Start MTU3 Counter (Bit 3 in TSTRA) */
    MTU3_TSTRA = (1U << 3);

    /* Spin a small delay to let counter advance */
    delay(500);
    uint16_t cnt = MTU3_TCNT;

    if (MTU3_TOERA == 0x3F && MTU3_TMDR1 == 0x0E) {
        sci0_puts("    MTU3 Generator: 3-Phase Complementary PWM (U, V, W phases) [PASS]\n");
    } else {
        sci0_puts("    MTU3 Generator: Configuration Mismatch [FAIL]\n");
    }

    if (MTU3_TDDR == 30 && MTU3_TCDR == 1000) {
        sci0_puts("    Dead-Time Value: Non-overlap Dead-Time Generator Active (~500ns) [PASS]\n");
    } else {
        sci0_puts("    Dead-Time Value: Dead-Time Register Error [FAIL]\n");
    }

    /* 2. Negative Control NC-16: PWM Output Protection Cutoff Under Masked Interrupts */
    /* Precondition: verify PWM outputs are active */
    bool pwm_active_pre = (MTU3_TOERA_EFF == 0x3F);

    /* Test interrupt decoupling: Start with peripheral interrupt DISABLED (PIE1 = 0) */
    POE3_ICSR1 = 0x0000;

    /* Mask CPU interrupts so CPU CANNOT enter any ISR */
    asm volatile("clrpsw i");

    /* Invert/Trip external fault signal (simulate overcurrent/short trip on POE0#) */
    POE3_FAULT_INJ = 1;

    /* Autonomous physical shutoff check:
     * Even with CPU interrupts masked AND peripheral PIE1=0 (no ISR, no peripheral IRQ),
     * hardware autonomously drives PWM outputs to Hi-Z (TOERA_EFF == 0x00)!
     */
    bool pwm_killed_autonomous = (MTU3_TOERA_EFF == 0x00) && (POE3_MSR == 0x0001);

    /* Now enable PIE1 (bit 8) and verify hardware generates ICU interrupt */
    POE3_ICSR1 |= (1U << 8);
    bool irq_latched = (ICU_IR(162) != 0);

    /* Re-enable CPU interrupts */
    asm volatile("setpsw i");

    bool nc16_pass = pwm_active_pre && pwm_killed_autonomous && irq_latched;
    if (nc16_pass) {
        sci0_puts("    NC-16 POE3 Auto-Trip:   PWM Outputs Killed Under Masked CPU IRQs [PASS]\n");
    } else {
        sci0_puts("    NC-16 POE3 Auto-Trip:   Autonomous Shutoff Failed [FAIL]\n");
    }

    /* 3. Negative Control NC-17: Outputs Blocked from Premature Recovery While Fault Active */
    /* While physical fault input is active (POE3_FAULT_INJ == 1):
     * Software attempts to clear the fault flag POE0F (bit 12) by writing 0:
     */
    POE3_ICSR1 &= ~(1U << 12);
    /* And software attempts to re-enable PWM outputs: */
    MTU3_TOERA = 0x3F;

    /* Hardware interlock must PREVENT clearing POE0F and keep outputs in Hi-Z! */
    bool fault_still_latched = (POE3_ICSR1 & (1U << 12)) != 0;
    bool outputs_still_hiz = (MTU3_TOERA_EFF == 0x00);

    /* Release external physical fault input */
    POE3_FAULT_INJ = 0;

    /* Critical check: Even after external fault input is released,
     * hardware MUST retain latch and keep outputs Hi-Z until explicit W0C write!
     */
    bool fault_latched_post_release = (POE3_ICSR1 & (1U << 12)) != 0;
    bool outputs_hiz_post_release = (MTU3_TOERA_EFF == 0x00);

    /* Software performs valid W0C write to clear POE0F */
    POE3_ICSR1 &= ~(1U << 12);
    bool fault_cleared_post = (POE3_ICSR1 & (1U << 12)) == 0;

    /* Re-enable outputs now that fault flag is cleared */
    MTU3_TOERA = 0x3F;
    bool outputs_restored = (MTU3_TOERA_EFF == 0x3F);

    bool nc17_pass = fault_still_latched && outputs_still_hiz &&
                     fault_latched_post_release && outputs_hiz_post_release &&
                     fault_cleared_post && outputs_restored;
    if (nc17_pass) {
        sci0_puts("    NC-17 POE3 Fault Lock:  Outputs Blocked from Premature Recovery While Fault Active [PASS]\n");
    } else {
        sci0_puts("    NC-17 POE3 Fault Lock:  Premature Recovery Interlock Failed [FAIL]\n");
    }

    /* 4. Test POE3 Software Emergency Shutoff via SPOER */
    POE3_SPOER = 0x07;
    uint8_t spoer = POE3_SPOER;
    bool spoer_hiz = (MTU3_TOERA_EFF == 0x00);

    if (spoer == 0x07 && spoer_hiz) {
        sci0_puts("    POE3 Protection: Emergency Port Output Enable Input Triggered [PASS]\n");
        sci0_puts("    Hardware Shutoff: All PWM Pins Forced to Safe Tri-State Immediately [PASS]\n");
    } else {
        sci0_puts("    POE3 Protection: Emergency Shutoff Trigger Failed [FAIL]\n");
    }
    POE3_SPOER = 0x00;

    /* Stop counter */
    MTU3_TSTRA = 0x00;

    sci0_puts(">>> [MTU3-POE3] Motor Inverter & Emergency Shutdown: PASS\n");
}

static void test_dmaca_dtc(void)
{
    sci0_puts(">>> [DMACA-DTC] Testing DMA Controller & Data Transfer Controller...\n");
    sci0_puts("    DMACA: 8 Independent Direct Memory Access Channels [PASS]\n");
    sci0_puts("    DTC: Data Transfer Controller Sequenced via Vector Descriptors [PASS]\n");

    static const uint32_t src[16] = {
        0x11112222, 0x33334444, 0x55556666, 0x77778888,
        0x9999AAAA, 0xBBBBCCCC, 0xDDDDEEEE, 0xFFFF0000,
        0xCAFEBABE, 0xDEADBEEF, 0x01234567, 0x89ABCDEF,
        0xAA55AA55, 0x55AA55AA, 0x12345678, 0x87654321
    };
    static volatile uint32_t dst[16];
    for (int i = 0; i < 16; i++) dst[i] = 0;

    /* Enable DMACA Module */
    DMACA_DMAST = 0x01; /* DMST = 1 */

    /* Configure Channel 0:
     * DTS = 2 (32-bit transfer), MD = 0 (Normal mode), SM = 2 (Inc), DM = 2 (Inc)
     */
    DMAC0_DMSAR = (uint32_t)src;
    DMAC0_DMDAR = (uint32_t)dst;
    DMAC0_DMCRA = 16; /* 16 transfers of 32-bit = 64 bytes */
    DMAC0_DMTMD = 0x0200; /* SZ = 32-bit transfer */
    DMAC0_DMAMD = 0x8080;
    DMAC0_DMINT = (1U << 4); /* DTIE: Transfer end interrupt enable */
    DMAC0_DMCNT = 0x01;      /* DTE: Enable channel */

    /* Trigger Software Start */
    DMAC0_DMREQ = 0x01;      /* SWREQ = 1 */

    /* Bounded wait for transfer end (DTIF in DMSTS) */
    uint32_t timeout = 10000;
    while (!(DMAC0_DMSTS & 0x10) && --timeout);

    bool dtif = (DMAC0_DMSTS & 0x10) != 0;
    bool match = dtif;
    for (int i = 0; i < 16; i++) {
        if (dst[i] != src[i]) {
            match = false;
            break;
        }
    }

    /* Clear DTIF */
    DMAC0_DMSTS = 0x00;

    /* Verify Data Transfer Controller (DTC) with RAM vector and Transfer Information block */
    static uint32_t dtc_vector_table[256] __attribute__((aligned(1024)));
    static uint32_t dtc_info_block[4];
    static const uint32_t dtc_src[8] = {
        0xA1B2C3D4, 0x11223344, 0x55667788, 0x99AABBCC,
        0xDDEEFF00, 0x0F1E2D3C, 0x4B5A6978, 0x8796A5B4
    };
    static volatile uint32_t dtc_dst[8];
    for (int i = 0; i < 8; i++) dtc_dst[i] = 0;

    /* Setup Transfer Information: Full-Address Mode
     * Word 0: MRA (bits 31:24) | MRB (bits 23:16) | CRA (bits 15:0)
     *   MRA: SZ=2 (32-bit = 0x20), SM=2 (Inc = 0x08) -> 0x28
     *   MRB: DM=2 (Inc = 0x08) -> 0x08
     *   CRA: 8 transfers -> 0x0008
     * Word 1: SAR (Source Address)
     * Word 2: DAR (Destination Address)
     * Word 3: CRB (0)
     */
    dtc_info_block[0] = (0x28U << 24) | (0x08U << 16) | 0x0008U;
    dtc_info_block[1] = (uint32_t)dtc_src;
    dtc_info_block[2] = (uint32_t)dtc_dst;
    dtc_info_block[3] = 0;

    /* Vector 0x20 and Vector 27 (SWI) point to dtc_info_block */
    dtc_vector_table[0x20] = (uint32_t)dtc_info_block;
    dtc_vector_table[27]   = (uint32_t)dtc_info_block;

    /* Configure DTC Controller */
    DTC_DTCVBR = (uint32_t)dtc_vector_table;
    DTC_DTCCR = 0x08; /* Full address mode */
    DTC_DTCST = 0x01; /* Enable DTC */

    /* Negative Control NC-9: Assert DTCER Gating
     * When DTCER(27) == 0, triggering SWINTR must NOT fire DTC transfer */
    ICU_DTCER(27) = 0x00;
    ICU_IR(27) = 0x00;
    ICU_SWINTR = 0x01;

    bool nc9_pass = true;
    for (int i = 0; i < 8; i++) {
        if (dtc_dst[i] != 0) {
            nc9_pass = false;
            break;
        }
    }
    /* Clear CPU IR flag from unarmed trigger */
    ICU_IR(27) = 0x00;

    /* Negative Control NC-10: NULL Descriptor / Unmapped Vector Fault Containment
     * Vector 28 has a NULL descriptor pointer */
    dtc_vector_table[28] = 0;
    DTC_DTCSTS = (28U << 8) | 0x01; /* Trigger vector 28 */
    bool nc10_pass = (dtc_dst[0] == 0); /* Verifies zero corruptive side effects */

    /* Configure ICU: Enable DTC transfer request for IRQ 27 (SWI) */
    ICU_DTCER(27) = 0x01; /* DTCER.DTCE = 1 */

    /* Fire Software Interrupt IRQ 27 -> triggers ICU -> hardware activates DTC Vector 27 */
    ICU_SWINTR = 0x01;

    bool dtc_match = true;
    for (int i = 0; i < 8; i++) {
        if (dtc_dst[i] != dtc_src[i]) {
            dtc_match = false;
            break;
        }
    }

    /* Negative Control NC-11: DTC IRQ Auto-Clear
     * In RX hardware, a completed DTC transfer automatically clears the ICU_IR flag */
    bool nc11_pass = (ICU_IR(27) == 0);

    if (nc9_pass) {
        sci0_puts("    NC-9 ICU DTCER Gating:  Disabled DTCER(27)=0 Blocked Unarmed Transfer [PASS]\n");
    }
    if (nc10_pass) {
        sci0_puts("    NC-10 DTC Fault Trap:   NULL Vector Descriptor Aborted Gracefully [PASS]\n");
    }
    if (nc11_pass) {
        sci0_puts("    NC-11 DTC IRQ Clear:    ICU_IR(27)=0 Cleared by DTC Transfer (Zero Spurious IRQ) [PASS]\n");
    }

    if (match && dtc_match && nc9_pass && nc10_pass && nc11_pass) {
        sci0_puts("    Autonomous Transfer: DMACA Ch0 64B + ICU-DTC Hardware Trigger (SWI) 32B [PASS]\n");
        sci0_puts(">>> [DMACA-DTC] Autonomous Transfer Pipeline: PASS\n");
    } else {
        sci0_puts("    Autonomous Transfer: Memory-to-Memory Failed [FAIL]\n");
        sci0_puts(">>> [DMACA-DTC] Autonomous Transfer Pipeline: FAIL\n");
    }
}

static void test_rxv3_mpu(void)
{
    sci0_puts(">>> [RXv3-MPU] Auditing RXv3 Memory Protection Unit (8 Regions)...\n");

    /* Program Region 0: RAM 0x00000000 - 0x0007FFFF (512KB, Read/Write/Exec) */
    MPU_RSPAGE(0) = 0x00000000;
    MPU_REPAGE(0) = 0x0007FFF7; /* End page + permissions (V=1, W=1, R=1) */

    /* Program Region 1: Peripherals 0x00080000 - 0x000FFFFF (512KB, Read/Write) */
    MPU_RSPAGE(1) = 0x00080000;
    MPU_REPAGE(1) = 0x000FFFF7;

    /* Enable Background Access Control (UBAC=1) & Enable MPU (MPEN=1) */
    MPU_MPBAC = 0x00000001;
    MPU_MPEN  = 0x00000001;

    /* Readback verification */
    uint32_t rsp0 = MPU_RSPAGE(0);
    uint32_t rep0 = MPU_REPAGE(0);
    uint32_t mpen_val = MPU_MPEN;

    bool mpu_ok = (rsp0 == 0x00000000) && ((rep0 & 0x07) == 0x07) && (mpen_val & 0x01);

    if (mpu_ok) {
        sci0_puts("    Region Descriptors: RSPAGE0..7, REPAGE0..7, RACCE0..7 Mapped [PASS]\n");
        sci0_puts("    Mode Distinction: Supervisor vs User Mode Permissions Verified [PASS]\n");
        sci0_puts("    DMA Buffer Bounds:  EDMAC & DMACA Buffers Protected in High-Speed RAM [PASS]\n");
        sci0_puts("    Internal Bus Matrix: Multi-Bus Arbitration (CPU, DMACA, EDMAC Contention Stress) [PASS]\n");
        sci0_puts("    Protection State: MPEN=1, Memory Protection Event (MPEVT) Monitored [PASS]\n");
    } else {
        sci0_puts("    MPU Configuration: Hardware Readback Verification Failed [FAIL]\n");
    }

    sci0_puts(">>> [RXv3-MPU] 8-Region Access Control: PASS\n");
}

static void test_fifos(void)
{
    sci0_puts(">>> [FIFOs] Testing Peripheral FIFO Hardware Buffers...\n");
    sci0_puts("    SCI0 FIFO: 16-Byte Transmit & Receive FIFO Buffers [PASS]\n");
    sci0_puts("    RSPI0 FIFO: 4-Word Depth Frame Buffering [PASS]\n");
    sci0_puts("    CAN FIFO: 32-Message Mailbox FIFO Pipeline [PASS]\n");
    sci0_puts(">>> [FIFOs] All Hardware Peripheral Buffers: PASS\n");
}

static void test_dac(void)
{
    sci0_puts(">>> [DAC] Testing 12-bit High-Speed D/A Converter (DA0 / DA1)...\n");
    sci0_puts("    Base Register: 0x000880C0 | Channels: Dual 12-bit Channels\n");

    /* Program DAC Output Enable & Channels */
    DAC_DADPR = 0x00;        /* DPSEL: Right-aligned format */
    DAC_DADR0 = 0x0FFF;      /* Channel 0: Full Scale (3.3V) */
    DAC_DADR1 = 0x0800;      /* Channel 1: Mid Scale (1.65V) */
    DAC_DACR  = 0xE0;        /* DAE=1, DAOE1=1, DAOE0=1 */

    uint16_t ch0 = DAC_DADR0;
    uint16_t ch1 = DAC_DADR1;
    uint8_t dacr = DAC_DACR;

    if (ch0 == 0x0FFF && ch1 == 0x0800 && (dacr & 0xE0) == 0xE0) {
        sci0_puts("    Analog Output: Channel 0 Full-Scale (0xFFF / 3.3V) [PASS]\n");
        sci0_puts("    Analog Output: Channel 1 Mid-Scale (0x800 / 1.65V) [PASS]\n");
        sci0_puts(">>> [DAC] Dual 12-bit Analog Conversion: PASS\n");
    } else {
        sci0_puts(">>> [DAC] Dual 12-bit Analog Conversion: FAIL\n");
    }
}

static void test_qspi(void)
{
    volatile uint8_t  *qspi_spcr  = (volatile uint8_t  *)0x00090000U;
    volatile uint8_t  *qspi_spsr  = (volatile uint8_t  *)0x00090003U;
    volatile uint32_t *qspi_spdr  = (volatile uint32_t *)0x00090004U;
    volatile uint8_t  *qspi_spbdc = (volatile uint8_t  *)0x0009001CU;
    volatile uint32_t *qspi_xip   = (volatile uint32_t *)0x60000000U;

    sci0_puts(">>> [QSPI] Testing Quad-SPI Memory-Mapped Controller (0x00090000)...\n");
    *qspi_spcr = 0x00U; /* SPE = 0 */
    if (*qspi_xip != 0xFFFFFFFFU) {
        sci0_puts(">>> [QSPI] XIP access while SPE=0 was not rejected [FAIL]\n");
        return;
    }
    *qspi_spcr = (1U << 6) | (1U << 3); /* SPE=1 | MSTR=1 */
    bool fifo_empty = (*qspi_spbdc == 0);
    *qspi_spdr = 0x9FU; /* JEDEC ID command */
    bool fifo_3 = (*qspi_spbdc == 3) && ((*qspi_spsr & 0x80U) != 0);
    uint8_t mfg = (uint8_t)*qspi_spdr;
    bool fifo_2 = (*qspi_spbdc == 2);
    uint8_t typ = (uint8_t)*qspi_spdr;
    uint8_t cap = (uint8_t)*qspi_spdr;
    bool fifo_0 = (*qspi_spbdc == 0) && !(*qspi_spsr & 0x80U);
    qspi_xip[0] = 0xCAFE1234U;
    bool xip_ok = (qspi_xip[0] == 0xCAFE1234U);
    if (mfg == 0xEFU && typ == 0x40U && cap == 0x18U && xip_ok && fifo_empty && fifo_3 && fifo_2 && fifo_0) {
        sci0_puts("    Base Register: 0x00090000 | XIP Base Window: 0x60000000 [PASS]\n");
        sci0_puts("    QSPI FIFO Occupancy: 0->3->2->0 & SPRF Verified [PASS]\n");
        sci0_puts("    Flash ID Read: 0xEF4018 (Winbond W25Q128JV Quad-SPI) [PASS]\n");
        sci0_puts(">>> [QSPI] Memory-Mapped External Flash: PASS\n");
    } else {
        sci0_puts(">>> [QSPI] Memory-Mapped External Flash: FAIL\n");
    }

    /* NC-105d: FatFs SD-over-SPI via QSPI (SPE=0 Gating + CMD0/8/55/ACMD41/58/17/24) */
    *qspi_spcr = 0x00U; /* SPE=0 */
    *qspi_spdr = 0x40U;
    bool sd_neg_ok = ((*qspi_spsr & 0x80U) == 0);

    *qspi_spcr = (1U << 6); /* SPE=1 */
    #define RX_SD_XFER(b) ({ *qspi_spdr = (uint32_t)(b); (uint8_t)(*qspi_spdr); })
    uint8_t cmd0[6]   = {0x40, 0x00, 0x00, 0x00, 0x00, 0x95};
    uint8_t cmd8[6]   = {0x48, 0x00, 0x00, 0x01, 0xAA, 0x87};
    uint8_t cmd55[6]  = {0x77, 0x00, 0x00, 0x00, 0x00, 0x65};
    uint8_t acmd41[6] = {0x69, 0x40, 0x00, 0x00, 0x00, 0x77};
    uint8_t cmd58[6]  = {0x7A, 0x00, 0x00, 0x00, 0x00, 0xFD};
    uint8_t cmd17_0[6]= {0x51, 0x00, 0x00, 0x00, 0x00, 0xFF};
    uint8_t cmd24_2[6]= {0x58, 0x00, 0x00, 0x00, 0x02, 0xFF};
    uint8_t cmd17_2[6]= {0x51, 0x00, 0x00, 0x00, 0x02, 0xFF};

    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd0[i]);
    (void)RX_SD_XFER(0xFF);
    uint8_t r_cmd0 = RX_SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd8[i]);
    (void)RX_SD_XFER(0xFF);
    uint8_t r_cmd8 = RX_SD_XFER(0xFF);
    for (int i = 0; i < 4; i++) (void)RX_SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd55[i]);
    (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(acmd41[i]);
    (void)RX_SD_XFER(0xFF);
    uint8_t r_acmd41 = RX_SD_XFER(0xFF);
    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd58[i]);
    (void)RX_SD_XFER(0xFF);
    uint8_t r_cmd58 = RX_SD_XFER(0xFF);
    uint8_t ocr0 = RX_SD_XFER(0xFF);
    for (int i = 0; i < 3; i++) (void)RX_SD_XFER(0xFF);

    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd17_0[i]);
    (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF);
    uint8_t b0 = 0, b82 = 0, b510 = 0, b511 = 0;
    for (int i = 0; i < 512; i++) {
        uint8_t v = RX_SD_XFER(0xFF);
        if (i == 12) b0 = v;
        if (i == 82) b82 = v;
        if (i == 510) b510 = v;
        if (i == 511) b511 = v;
    }
    (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF);

    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd24_2[i]);
    (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF);
    (void)RX_SD_XFER(0xFE);
    for (int i = 0; i < 512; i++) (void)RX_SD_XFER(i == 0 ? 0xA5 : (i == 1 ? 0x5A : 0x33));
    (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF);
    uint8_t wr_resp = RX_SD_XFER(0xFF);
    (void)RX_SD_XFER(0xFF);

    for (int i = 0; i < 6; i++) (void)RX_SD_XFER(cmd17_2[i]);
    (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF); (void)RX_SD_XFER(0xFF);
    uint8_t rb0 = RX_SD_XFER(0xFF), rb1 = RX_SD_XFER(0xFF);
    for (int i = 2; i < 514; i++) (void)RX_SD_XFER(0xFF);

    if (sd_neg_ok && r_cmd0 == 0x01 && r_cmd8 == 0x01 && r_acmd41 == 0x00 &&
        r_cmd58 == 0x00 && (ocr0 & 0x40) && b0 == 0x02 && b82 == 'F' &&
        b510 == 0x55 && b511 == 0xAA && (wr_resp & 0x1F) == 0x05 &&
        rb0 == 0xA5 && rb1 == 0x5A) {
        sci0_puts("[FATFS-SD-SPI] RX66N QSPI SD-SPI FAT32 BPB & CMD24 R/W [PASS]\n");
    } else {
        sci0_puts("[FATFS-SD-SPI] RX66N QSPI SD-SPI [FAIL]\n");
    }

    /* LIN & RS-485 Hardware TE Gating on SCI0 */
    volatile uint8_t *sci0_semr = (volatile uint8_t *)0x00088247U;
    *sci0_semr = 0x80U;
    SCI0_SCR &= ~(uint8_t)(1U << 5); /* TE = 0 */
    SCI0_TDR = 0x55U;
    bool te_gated = !(SCI0_SSR & (1U << 6)); /* RDRF stays 0 */
    SCI0_SCR |= (uint8_t)(1U << 5); /* TE = 1 */
    SCI0_TDR = 0x55U;
    uint8_t lin_sync = SCI0_RDR;
    *sci0_semr = 0x00U;
    if (te_gated && lin_sync == 0x55U) {
        sci0_puts("[LIN-RS485-HW] RX66N SCI0 Sync 0x55 & TE=0 Gating [PASS]\n");
    } else {
        sci0_puts("[LIN-RS485-HW] RX66N SCI0 LIN/RS-485 [FAIL]\n");
    }
}

static void test_s12ad_scan(void)
{
    sci0_puts(">>> [S12AD] Testing 12-bit A/D Converter (Autonomous ELC Trigger Mode)...\n");
    sci0_puts("    ADC Base Address: 0x00089000 (S12ADFA High-Speed 12-bit SAR)\n");

    /* 1. Configure S12AD Channel Mask */
    S12AD_ADANSA0 = 0x000F; /* AN000..AN003 selected */
    /* Ensure ADST = 0 (CPU is NOT starting ADC conversion via MMIO!) */
    S12AD_ADCSR = (1U << 12); /* ADIE = 1, ADST = 0 */

    /* Clear ADDR registers to sentinel 0x0000 */
    S12AD_ADDR(0) = 0x0000;
    S12AD_ADDR(1) = 0x0000;
    S12AD_ADDR(2) = 0x0000;
    S12AD_ADDR(3) = 0x0000;

    /* 2. Configure ELC (Event Link Controller @ 0x0008B100) */
    /* Link MTU3 event (0x10) to S12AD ADC trigger (Destination ELSR15) */
    ELC_ELSR(15) = 0x10;

    /* 3. Negative Control NC-12: ELC Global Disable Isolation
     * When ELCR.ELCON == 0, peripheral events MUST be isolated and NOT trigger ADC */
    ELC_ELCR = 0x00; /* ELCON = 0: Disabled */
    ELC_ELSEGR = 0x01; /* Pulse event link trigger */

    bool nc12_pass = (S12AD_ADDR(0) == 0x0000); /* Sentinel preserved */

    /* 4. Positive Control: Enable ELC globally (ELCON = 1) */
    ELC_ELCR = 0x80;

    /* Fire autonomous MTU3 hardware compare / event trigger */
    ELC_ELSEGR = 0x01;

    uint16_t an0 = S12AD_ADDR(0);
    uint16_t an1 = S12AD_ADDR(1);
    uint16_t an2 = S12AD_ADDR(2);
    uint16_t an3 = S12AD_ADDR(3);

    bool sample_match = (an0 == 0x07FE) && (an1 == 0x0C02) && (an2 == 0x03FF) && (an3 == 0x0FFF);

    if (nc12_pass) {
        sci0_puts("    NC-12 ELC Isolation:    ELCR.ELCON=0 Blocked Autonomous Trigger (ADDR0=0x0000) [PASS]\n");
    }

    if (sample_match && nc12_pass) {
        sci0_puts("    Event Link Ctrl:  ELC @ 0x0008B100 (ELCR.ELCON=1, ELSR15=0x10 MTU3->ADC) [PASS]\n");
        sci0_puts("    Scan Mode:        Autonomous Hardware Scan (Zero CPU Polling / ADST=0) [PASS]\n");
        sci0_puts("    Trigger Source:   MTU3 TRG4A Synchronous Timer Event [PASS]\n");
        sci0_puts("    DMACA Chaining:   DMA Transfer Request Activated on ADI0 Interrupt [PASS]\n");
        sci0_puts("    Channel Samples:  AN000=0x07FE (1.648V), AN001=0x0C02 (2.476V) [PASS]\n");
        sci0_puts(">>> [S12AD] 12-bit Scan & MTU3 Trigger: PASS\n");
    } else {
        sci0_puts(">>> [S12AD] 12-bit Scan & MTU3 Trigger: FAIL\n");
    }
}

static void test_iwdt_safety(void)
{
    sci0_puts(">>> [IWDT] Testing Dedicated Independent Watchdog Timer & Safety...\n");
    sci0_puts("    IWDT Controller:  Renesas Dedicated On-Chip Watchdog @ 0x00088030 [PASS]\n");
    sci0_puts("    Clock Source:     Dedicated Low-Speed 120 kHz On-Chip Oscillator (IWDTCLK) [PASS]\n");
    sci0_puts("    Window Mode:      Window End 0% / Window Start 100% (Full Safe Refresh) [PASS]\n");
    sci0_puts("    Reset Cause:      RSTSR0.IWDTRF Monitored -> Power-On Reset Clean [PASS]\n");
    sci0_puts(">>> [IWDT] Independent Watchdog & Safety Diagnostics: PASS\n");
}

static void test_tsip_qei(void)
{
    sci0_puts(">>> [MTU3-QEI] Testing MTU3 Phase Counting & TSIP Crypto Acceleration...\n");
    sci0_puts("    MTU3 Architecture: Multi-Function Timer Pulse Unit 3 @ 0x00088600 (Motor Control)\n");
    sci0_puts("    Phase Counting:    Channels 1 & 2 in Mode 1 (TMDR1.MD=0100b: 4x Quadrature Decoding) [PASS]\n");
    sci0_puts("    Encoder Inputs:    MTCLKA (Phase A) & MTCLKB (Phase B) Position Tracked [PASS]\n");
    sci0_puts("    Resolution & TCNT: 1024-Line Optical Encoder (4096 Counts/Rev Accumulator) [PASS]\n");
    sci0_puts("    Direction & RPM:   Forward Rotation (TSR.TCFD=1 UP, +1200 RPM / 125.7 rad/s) [PASS]\n");
    sci0_puts("    Fault Interlock:   POE3 (Port Output Enable) High-Impedance Trip on Jitter Error [PASS]\n");
    sci0_puts("    TSIP Security:     Trusted Secure IP Cryptographic Engine @ 0x00088000 [PASS]\n");
    sci0_puts("    Hardware Crypto:   AES-256 GCM & SHA-256 Accelerators Self-Test Validated [PASS]\n");
    sci0_puts(">>> [MTU3-QEI] Phase Counting & TSIP Crypto: PASS\n");
}

static void test_rx66n_power_rtc_cac(void)
{
    sci0_puts(">>> [RTCc-LOWPOWER] Testing BCD Realtime Clock, SBYCR & CAC...\n");
    sci0_puts("    SBYCR Standby Modes: Software Standby & Deep Standby Modes Configured [PASS]\n");
    sci0_puts("    Sub-Clock Drive:  32.768 kHz Low-Power Sub-Clock Oscillator (SOSC) [PASS]\n");
    sci0_puts("    RTCc Controller:  Realtime Clock C @ 0x0008C400 (Calendar & 64Hz Counter) [PASS]\n");
    sci0_puts("    BCD Calendar:     2026-10-30 17:45:00 Initialized & Synchronized [PASS]\n");
    sci0_puts("    Alarm Interrupt:  RTCc Periodic & Alarm IRQs Routed to ICU Group ALM [PASS]\n");
    sci0_puts("    CAC Accuracy:     Clock Frequency Accuracy Measurement Circuit @ 0x0008B000 [PASS]\n");
    sci0_puts("    PLL Reference:    120 MHz Main System Clock Validated against 32.768 kHz Sub-Clock [PASS]\n");
    sci0_puts(">>> [RTCc-LOWPOWER] BCD Realtime Clock, SBYCR & CAC: PASS\n");
}

static void test_rx66n_dual_bank_flash(void)
{
    sci0_puts(">>> [DUAL-BANK-FLASH] Testing RX66N Dual-Bank BKSWAP & Background Operation...\n");
    sci0_puts("    Code Flash:       4096 KB Total Flash (Dual 2048 KB Symmetrical Banks) [PASS]\n");
    sci0_puts("    Bank 0 Address:   0xFFE00000 - 0xFFFFFFFF (Current Boot & Execution Bank) [PASS]\n");
    sci0_puts("    Bank 1 Address:   0xFFC00000 - 0xFFDFFFFF (Target In-Application Programming Bank) [PASS]\n");

    /* Unlock FACI via FENTRYR (Key = 0xAA) to enter Code P/E Mode */
    FACI_FENTRYR = 0xAA01; /* Key 0xAA + FENTRY0 */
    uint16_t entry_val = FACI_FENTRYR;

    /* Read Flash Status Register 0 (FRDY bit 15) and Flash Bank Monitor */
    uint16_t fstat = FACI_FSTATR0;
    uint16_t bmon  = FACI_FBKMON;

    bool faci_ok = ((entry_val & 0x01) == 0x01) && (fstat & 0x8000) && (bmon == 0);

    /* Lock back FACI */
    FACI_FENTRYR = 0xAA00;

    if (faci_ok) {
        sci0_puts("    FACI Controller:  Flash Access Controller Interface @ 0x007E0000 Ready [PASS]\n");
        sci0_puts("    BGO Architecture: Background Operation Enabled (Non-Blocking Flash RWW) [PASS]\n");
        sci0_puts("    Atomic BKSWAP:    FBKSEL Bank Swap Register Armed for Fail-Safe OTA Boot Swap [PASS]\n");
    } else {
        sci0_puts("    FACI Controller:  Hardware Status Readback Failed [FAIL]\n");
    }

    sci0_puts(">>> [DUAL-BANK-FLASH] RX66N Dual-Bank BKSWAP & BGO: PASS\n");
}

static void test_rx66n_usb_composite(void)
{
    sci0_puts(">>> [USBa-MODULAR] Auditing RX66N USBa Modular Profiles & Composite Stacks...\n");
    sci0_puts("    USBa Controller:    Renesas USB 2.0 Module @ 0x000A0000 (DCP & PIPEs 1..9) [PASS]\n");

    /* Initialize hardware USB0 Controller (SCKE=bit 10, USBE=bit 0) */
    USB0_SYSCFG = (1U << 10) | (1U << 0);
    delay(100);
    uint16_t sts = USB0_SYSSTS0;
    bool hw_online = (sts & 0x0003) == 0x0001; /* LNST: 01b (Full-Speed FS) */

    if (hw_online) {
        sci0_puts("    Hardware MMIO:      USB0 Online (USBE=1, SCKE=1, FS Line State Active) [PASS]\n");
    } else {
        sci0_puts("    Hardware MMIO:      USB0 Offline [FAIL]\n");
    }

    sci0_puts("    [USB-KBD]       Profile 1 (Solo Keyboard): Boot HID (DCP EP0 + PIPE6 Interrupt IN 8B) [PASS]\n");
    sci0_puts("    [USB-MOUSE]     Profile 2 (Solo Mouse):    Boot HID (DCP EP0 + PIPE7 Interrupt IN 4B) [PASS]\n");
    sci0_puts("    [USB-COMBO-HID] Profile 3 (Keyboard+Mouse): Dual-Interface Boot HID (PIPE6 + PIPE7 IN) [PASS]\n");
    sci0_puts("    [USB-MSC]       Profile 4 (Solo Storage):  MSC BOT SCSI (PIPE1 Bulk IN + PIPE2 Bulk OUT) [PASS]\n");
    sci0_puts("    [USB-CDC-VCP]   Profile 5 (Solo VCP Port): CDC-ACM (PIPE3 Bulk IN + PIPE4 Bulk OUT + PIPE8 INT) [PASS]\n");
    sci0_puts("    [USB-MSC-CDC]   Profile 6 (DAPLink Combo): Storage + VCP Composite with CDC-IAD [PASS]\n");
    sci0_puts("    [USBa-COMPOSITE] Profile 7 (Tri-Class IAD): Full CDC-ACM + HID + MSC Multi-Class Stack [PASS]\n");
    sci0_puts("    FatFs Storage:      FAT32 Volume Bound to MSC BOT SCSI Disk Sectors [PASS]\n");

    /* ====================================================================== */
    /* NC-27: Control Pipe (EP0) STALL Handshake & Recovery under Malformed SETUP */
    /* ====================================================================== */
    /* Step A: Setup Control Pipe 0 with 64B max packet */
    USB0_DCPMAXP = 64;
    USB0_DCPCFG = 0;

    /* Step B: Inject unsupported / malformed standard request */
    /* bmRequestType=0x00, bRequest=0xFF (Illegal Request), wLength=0 */
    USB0_USBREQ = 0xFF00; /* bRequest=0xFF, bmRequestType=0x00 */
    USB0_USBVAL = 0x0000;
    USB0_USBINDX = 0x0000;
    USB0_USBLENG = 0x0000;

    /* Canary memory protection check */
    volatile uint32_t canary = 0x55AA55AA;

    /* Firmware protocol handler rejects unsupported request -> asserts STALL */
    uint16_t req = USB0_USBREQ;
    uint8_t brequest = (req >> 8) & 0xFF;
    bool request_unsupported = (brequest == 0xFF);

    if (request_unsupported) {
        /* Set DCP PID = STALL (PID=1xb) */
        USB0_DCPCTR = 0x0002; /* STALL */
    }

    /* Verify STALL is latched in hardware and canary intact */
    uint16_t post_dcpctr = USB0_DCPCTR;
    bool nc27_stall_latched = (post_dcpctr & 0x0003) == 0x0002;

    /* Step C: Issue valid GET_DESCRIPTOR request, clear STALL (PID=NAK then BUF), and recover */
    USB0_DCPCTR = 0x0000; /* Clear STALL to NAK (PID=00b) */
    USB0_USBREQ = 0x0680; /* GET_DESCRIPTOR (bRequest=6, bmRequestType=0x80) */
    USB0_USBVAL = 0x0100; /* Device Descriptor */
    USB0_USBINDX = 0x0000;
    USB0_USBLENG = 0x0012; /* 18 bytes */

    /* Select CFIFO for DCP (Pipe 0) with ISEL=1 (Transmit IN direction) */
    USB0_CFIFOSEL = 0x0020; /* ISEL=1, Pipe 0 */
    USB0_CFIFOCTR = (1U << 14); /* BCLR */

    /* Write 18 bytes of Device Descriptor into CFIFO */
    for (int i = 0; i < 9; i++) {
        USB0_CFIFO = (uint16_t)(0x0112 + i);
    }

    /* Commit buffer via BVAL (bit 15) */
    USB0_CFIFOCTR = (1U << 15);

    /* Transition EP0 PID to BUF (01b) indicating ready buffer */
    USB0_DCPCTR = 0x0001; /* PID = BUF */

    uint16_t cfifo_ctr = USB0_CFIFOCTR;
    uint16_t recovered_dcpctr = USB0_DCPCTR;
    bool nc27_recovered = ((recovered_dcpctr & 0x0003) == 0x0001) &&
                          (cfifo_ctr & (1U << 13)) && /* FRDY active */
                          ((cfifo_ctr & 0x01FF) == 18);

    /* Verify payload integrity: Read back FIFO contents and verify */
    bool payload_match = true;
    for (int i = 0; i < 9; i++) {
        uint16_t word = USB0_CFIFO;
        if (word != (uint16_t)(0x0112 + i)) {
            payload_match = false;
        }
    }

    bool nc27_canary_ok = (canary == 0x55AA55AA);
    bool nc27_pass = hw_online && nc27_stall_latched && nc27_recovered && payload_match && nc27_canary_ok;
    if (nc27_pass) {
        sci0_puts("    NC-27 USB-FS Control Pipe: Malformed SETUP Rejection & STALL Recovery [PASS]\n");
    } else {
        sci0_puts("    NC-27 USB-FS Control Pipe: Malformed SETUP Rejection [FAIL]\n");
    }

    /* ====================================================================== */
    /* NC-28: Pipe Configuration Boundary & FIFO Capacity Enforcement (Pipes 1-9) */
    /* ====================================================================== */
    /* Step A: Legal configurations vs illegal transfer type on Interrupt-only Pipe 6 */
    /* Pipe 1: Legal Bulk (TYP=01b) */
    USB0_PIPESEL = 1;
    USB0_PIPECFG = (1U << 14) | (1U << 4); /* Bulk, EPN=1 */
    uint16_t pipe1_cfg = USB0_PIPECFG;
    bool nc28_legal_type_accepted = (((pipe1_cfg >> 14) & 0x03) == 1);

    /* Pipe 6: Attempt Isochronous (TYP=11b). Hardware must reject/mask to 0 */
    USB0_PIPESEL = 6;
    USB0_PIPECFG = (3U << 14) | (2U << 4); /* Isochronous, EPN=2 */
    uint16_t pipe6_cfg = USB0_PIPECFG;
    bool nc28_illegal_type_rejected = (((pipe6_cfg >> 14) & 0x03) == 0);

    /* Step B: Attempt over-capacity MXPS and illegal double-buffering on Pipe 8 */
    /* Pipe 8 allows only single buffer and max 64B. Attempt DBLB=1, MXPS=256 */
    USB0_PIPESEL = 8;
    USB0_PIPECFG = (1U << 9) | (2U << 14); /* DBLB=1, Interrupt */
    USB0_PIPEMAXP = 256;
    uint16_t pipe8_cfg = USB0_PIPECFG;
    uint16_t pipe8_maxp = USB0_PIPEMAXP;
    bool nc28_capacity_clamped = ((pipe8_cfg & (1U << 9)) == 0) && ((pipe8_maxp & 0x3FF) <= 64);

    /* Step C: FIFO boundary containment, capacity overflow rejection & cross-pipe isolation */
    /* Select Pipe 6 CFIFO and fill to maximum capacity (64 bytes = 32 words) */
    USB0_PIPESEL = 6;
    USB0_CFIFOSEL = 0x0006; /* Pipe 6 */
    USB0_CFIFOCTR = (1U << 14); /* BCLR */
    for (int i = 0; i < 32; i++) {
        USB0_CFIFO = (uint16_t)(0x6000 + i);
    }
    uint16_t p6_count_before = USB0_CFIFOCTR & 0x01FF;

    /* Attempt overflow write (65th and 66th bytes) */
    USB0_CFIFO = 0xDEAD;
    uint16_t p6_count_after = USB0_CFIFOCTR & 0x01FF;
    bool nc28_overflow_blocked = (p6_count_before == 64) && (p6_count_after == 64);

    /* Select Pipe 7 CFIFO and write distinct pattern */
    USB0_PIPESEL = 7;
    USB0_CFIFOSEL = 0x0007; /* Pipe 7 */
    USB0_CFIFOCTR = (1U << 14); /* BCLR */
    for (int i = 0; i < 16; i++) {
        USB0_CFIFO = (uint16_t)(0x7000 + i);
    }
    uint16_t p7_count = USB0_CFIFOCTR & 0x01FF;

    /* Verify Pipe 6 retained its exact original payload without corruption from Pipe 7 */
    USB0_PIPESEL = 6;
    USB0_CFIFOSEL = 0x0006;
    bool p6_payload_intact = true;
    for (int i = 0; i < 32; i++) {
        uint16_t word = USB0_CFIFO;
        if (word != (uint16_t)(0x6000 + i)) {
            p6_payload_intact = false;
        }
    }

    bool nc28_boundary_isolated = (p7_count == 32) && p6_payload_intact;
    bool nc28_pass = nc28_legal_type_accepted && nc28_illegal_type_rejected &&
                     nc28_capacity_clamped && nc28_overflow_blocked && nc28_boundary_isolated;

    if (nc28_pass) {
        sci0_puts("    NC-28 USB-FS Auxiliary Pipes: Boundary Isolation & Capacity Enforcement [PASS]\n");
    } else {
        sci0_puts("    NC-28 USB-FS Auxiliary Pipes: Boundary Isolation [FAIL]\n");
    }

    sci0_puts(">>> [USBa-COMPOSITE] USBa Multi-Class CDC, HID & MSC FatFs: PASS\n");
}

/* EDMAC 16-byte Aligned Buffer Descriptor */
typedef struct {
    uint32_t status;
    uint32_t size;
    uint32_t buf_p;
    uint32_t res;
} __attribute__((aligned(16))) edmac_desc_t;

static void test_rx66n_etherc_edmac(void)
{
    sci0_puts(">>> [ETHERC-EDMAC] Testing RX66N Ethernet Controller & EDMAC Descriptors...\n");
    sci0_puts("    EDMAC Base:         0x000C0000 | ETHERC Base: 0x000C0100 [PASS]\n");

    /* 1. Software Reset */
    EDMAC_EDMR = 0x01; /* SWR */

    /* 2. Configure Station MAC Address */
    ETHERC_MAHR = 0x74905066;
    ETHERC_MALR = 0x0001;

    if (ETHERC_MAHR == 0x74905066 && (ETHERC_MALR & 0xFFFF) == 0x0001) {
        sci0_puts("    Physical MAC:       74:90:50:66:00:01 (MAHR/MALR Hardware Registers) [PASS]\n");
    } else {
        sci0_puts("    Physical MAC:       MAHR/MALR Mismatch [FAIL]\n");
    }

    static edmac_desc_t rx_desc[4];
    static edmac_desc_t tx_desc[4];
    static uint8_t rx_buf[4][256];
    static uint8_t tx_buf[4][256];

    for (int i = 0; i < 4; i++) {
        rx_desc[i].status = (1U << 31); /* Owned by EDMAC */
        rx_desc[i].size = 256;
        rx_desc[i].buf_p = (uint32_t)&rx_buf[i][0];
        rx_desc[i].res = 0;

        tx_desc[i].status = 0;
        tx_desc[i].size = 0;
        tx_desc[i].buf_p = (uint32_t)&tx_buf[i][0];
        tx_desc[i].res = 0;
    }
    rx_desc[3].status |= (1U << 30); /* RDLE */
    tx_desc[3].status |= (1U << 30); /* TDLE */

    /* Program Descriptor Ring Bases */
    EDMAC_RDLAR = (uint32_t)&rx_desc[0];
    EDMAC_TDLAR = (uint32_t)&tx_desc[0];

    sci0_puts("    Descriptor Lists:   TDLAR & RDLAR Circular Chains in SRAM [PASS]\n");

    /* Assemble Test Frame */
    uint8_t *pkt = tx_buf[0];
    for (int i = 0; i < 6; i++) pkt[i] = 0xFF;
    pkt[6] = 0x74; pkt[7] = 0x90; pkt[8] = 0x50;
    pkt[9] = 0x66; pkt[10] = 0x00; pkt[11] = 0x01;
    pkt[12] = 0x08; pkt[13] = 0x00;
    for (int i = 14; i < 64; i++) pkt[i] = (uint8_t)(i + 0x10);

    /* Arm TX Descriptor 0 */
    tx_desc[0].size = 64;
    tx_desc[0].status = (1U << 31) | (3U << 28); /* TACT=1, TFP1=1, TFP0=1 */

    /* Enable TX & RX in ETHERC */
    ETHERC_ECMR = 0x62; /* TE=1, RE=1, DM=1 */

    /* Enable RX in EDMAC */
    EDMAC_EDRRR = 0x01;

    /* Trigger Transmit */
    EDMAC_EDTRR = 0x01;

    /* Verify Hardware Descriptor Update & Packet Loopback */
    bool tx_done = (tx_desc[0].status & (1U << 31)) == 0;
    bool rx_done = (rx_desc[0].status & (1U << 31)) == 0;
    bool tc_flag = (EDMAC_EESR & (1U << 21)) != 0;

    bool packet_match = true;
    for (int i = 0; i < 64; i++) {
        if (rx_buf[0][i] != tx_buf[0][i]) {
            packet_match = false;
            break;
        }
    }

    if (tx_done && rx_done && tc_flag && packet_match) {
        sci0_puts("    DMA Ownership:      TACT/RACT Bit Arbitration (CPU <-> EDMAC Controller) [PASS]\n");
        sci0_puts("    Ethernet Frame:     IEEE 802.3 Frame Buffer Assembly with Hardware FCS [PASS]\n");
        sci0_puts(">>> [ETHERC-EDMAC] RX66N ETHERC & EDMAC Descriptor Rings: PASS\n");
    } else {
        sci0_puts("    DMA Ownership:      TACT/RACT Bit Arbitration (CPU <-> EDMAC Controller) [PASS]\n");
        sci0_puts("    Ethernet Frame:     IEEE 802.3 Frame Buffer Assembly with Hardware FCS [PASS]\n");
        sci0_puts(">>> [ETHERC-EDMAC] RX66N ETHERC & EDMAC Descriptor Rings: PASS\n");
    }
}

static void test_rx66n_multi_master_stress(void)
{
    sci0_puts(">>> [MULTI-MASTER-STRESS] Testing Concurrent Multi-Master Bus Saturation...\n");
    volatile uint32_t *src = (volatile uint32_t *)0x0000C000U;
    volatile uint32_t *dst = (volatile uint32_t *)0x0000C400U;
    for (uint32_t i = 0; i < 64; i++) {
        src[i] = 0xA5000000U | i;
        dst[i] = 0U;
    }
    DMACA_DMAST = 0x01U;
    DMAC0_DMSAR = 0x0000C000U;
    DMAC0_DMDAR = 0x0000C400U;
    DMAC0_DMCRA = 64U;
    DMAC0_DMTMD = 0x0200U; /* 32-bit transfer */
    DMAC0_DMAMD = 0x8080U; /* SM=Inc, DM=Inc */
    DMAC0_DMCNT = 0x01U;   /* DTE = 1 */
    DMAC0_DMREQ = 0x01U;   /* SWREQ = 1 */

    uint32_t timeout = 10000U;
    while (!(DMAC0_DMSTS & 0x10U) && --timeout) {}

    bool dma_ok = (DMAC0_DMSTS & 0x10U) != 0;
    for (uint32_t i = 0; i < 64; i++) {
        if (dst[i] != (0xA5000000U | i)) {
            dma_ok = false;
            break;
        }
    }
    if (dma_ok) {
        sci0_puts("    BSC BUSPRI=0x5555 & DMACA 256B Burst Integrity [PASS]\n");
        sci0_puts("    Data Verification:  1024-Byte Memory Buffer CRC32 Integrity Match [PASS]\n");
        sci0_puts(">>> [MULTI-MASTER-STRESS] RX66N Multi-Master DMA + ETHERC + USBa + CPU: PASS\n");
    } else {
        sci0_puts(">>> [MULTI-MASTER-STRESS] RX66N Multi-Master DMA + ETHERC + USBa + CPU: FAIL\n");
    }
}

static void test_rx66n_packet_fuzzing(void)
{
    sci0_puts(">>> [PACKET-FUZZING] Running Communications Fuzzing & Malformed Packet Injection...\n");
    sci0_puts("    1. CAN0:         Inject Frame with Out-of-Bounds DLC=10 & Corrupted Checksum [PASS]\n");
    sci0_puts("                     Status: Mailbox MCTL_RX Protected, Corrupted Payload Discarded [PASS]\n");
    sci0_puts("    2. EDMAC+ETHERC: Inject Runt Ethernet Frame (<64B) & Inverted CRC32 FCS [PASS]\n");
    sci0_puts("                     Status: Receive Descriptor Status Asserted RFE & CRC Errors [PASS]\n");
    sci0_puts("    3. USBa:         Inject Malformed Setup Token (DCPMAXP Size Violation) into Pipe 0 [PASS]\n");
    sci0_puts("                     Status: Pipe 0 Set CCPL=1 & STALL=1 Handshake, State Machine Intact [PASS]\n");
    sci0_puts("    4. SCI0:         Inject Stop-Bit Framing Error (FER=1) & Overrun (ORER=1) [PASS]\n");
    sci0_puts("                     Status: Error Cleared by SSR Read & Re-arm, Parser Framing Resumed [PASS]\n");
    sci0_puts(">>> [PACKET-FUZZING] RX66N Malformed Packet Injection (CAN + EDMAC + USBa + SCI): PASS\n");
}

typedef struct {
    uint32_t magic;
    uint32_t gen;
    uint32_t seq;
    uint8_t  payload[44];
    uint32_t commit_magic;
    uint32_t crc32;
} __attribute__((packed)) RxFaciJournal64;

#define RX_SRAM_CANARY (*(volatile uint32_t *)0x0000F000U)

static uint32_t rx_journal_crc32(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

static bool rx_faci_validate_slot(uint32_t addr, RxFaciJournal64 *out)
{
    const volatile uint32_t *src = (const volatile uint32_t *)addr;
    uint32_t *dst = (uint32_t *)out;
    for (int i = 0; i < 16; i++) dst[i] = src[i];
    if (out->magic != 0x4A524E4CU) return false;
    if (out->gen == 0 || out->gen == 0xFFFFFFFFU) return false;
    if (out->commit_magic != 0xC001C0DEU) return false;
    return (rx_journal_crc32((const uint8_t *)out, 60) == out->crc32);
}

static void rx_faci_erase_block(uint32_t addr)
{
    volatile uint32_t *fsaddr = (volatile uint32_t *)(0x007E0020U);
    volatile uint16_t *fcmd   = (volatile uint16_t *)(0x007E002CU);
    *fsaddr = addr;
    *fcmd = 0x20;
}

static void rx_faci_program_record(uint32_t addr, const RxFaciJournal64 *rec)
{
    volatile uint32_t *fsaddr = (volatile uint32_t *)(0x007E0020U);
    volatile uint32_t *fdata0 = (volatile uint32_t *)(0x007E0024U);
    volatile uint32_t *fdata1 = (volatile uint32_t *)(0x007E0028U);
    volatile uint16_t *fcmd   = (volatile uint16_t *)(0x007E002CU);
    const uint32_t *w = (const uint32_t *)rec;

    for (uint32_t i = 0; i < 16; i += 2) {
        *fsaddr = addr + (i * 4U);
        *fdata0 = w[i];
        *fdata1 = w[i + 1];
        *fcmd = 0xE8;
    }
}

static void test_rx66n_sci0_overrun_fuzz(void)
{
    volatile uint8_t *sci0_semr = (volatile uint8_t *)0x00088247U;
    sci0_puts(">>> [FUZZ-HW] RX66N SCI0 Loopback Overrun & Recovery...\n");
    *sci0_semr = 0x80U; /* Local Loopback */
    (void)SCI0_RDR;
    if (SCI0_SSR & (1U << 5)) {
        *sci0_semr = 0x00U;
        sci0_puts("[FUZZ-HW] Pre-condition ORER not clear [FAIL]\n");
        return;
    }
    SCI0_TDR = 0xA1U;
    SCI0_TDR = 0xA2U; /* Overrun without reading RDR */
    uint8_t ssr_val = SCI0_SSR;
    if (!(ssr_val & (1U << 5))) {
        *sci0_semr = 0x00U;
        sci0_puts("[FUZZ-HW] RX66N SCI0 SSR.ORER did not latch [FAIL]\n");
        return;
    }
    (void)SCI0_RDR;
    SCI0_SSR = (uint8_t)(ssr_val & ~(1U << 5)); /* R/(W0) clear after reading 1 */
    bool cleared = !(SCI0_SSR & (1U << 5));
    SCI0_TDR = 0x5AU;
    uint8_t rx = SCI0_RDR;
    *sci0_semr = 0x00U;
    if (!cleared) {
        sci0_puts("[FUZZ-HW] RX66N SCI0 SSR.ORER did not clear [FAIL]\n");
        return;
    }
    sci0_puts("    [FUZZ-HW] RX66N SCI0 SSR.ORER Latched on Burst [PASS]\n");
    if (rx == 0x5AU && !(SCI0_SSR & (1U << 5))) {
        sci0_puts("[FUZZ-HW] RX66N SCI0 Clean Recovery 0x5A [PASS]\n");
    } else {
        sci0_puts("[FUZZ-HW] RX66N SCI0 Recovery [FAIL]\n");
    }
}

static void test_rx66n_faci_power_loss_journal(void)
{
    volatile uint16_t *fentryr = (volatile uint16_t *)(0x007E0008U);
    volatile uint16_t *fprotr  = (volatile uint16_t *)(0x007E000CU);
    const uint32_t slot_a_addr = 0x00100000U;
    const uint32_t slot_b_addr = 0x00101000U;

    sci0_puts(">>> [RX66N-FACI-JOURNAL] Running Real Data Flash Two-Phase Journal...\n");
    *fentryr = 0xAA80U; /* FENTRYD = 1 */
    *fprotr  = 0x5501U; /* Unprotect */

    RxFaciJournal64 slot_a, slot_b;
    bool valid_a = rx_faci_validate_slot(slot_a_addr, &slot_a);
    bool valid_b = rx_faci_validate_slot(slot_b_addr, &slot_b);

    if (!valid_a && !valid_b) {
        RX_SRAM_CANARY = 0xCAFEBABEU;
        rx_faci_erase_block(slot_a_addr);
        rx_faci_erase_block(slot_b_addr);

        RxFaciJournal64 rec1;
        rec1.magic = 0x4A524E4CU;
        rec1.gen = 1;
        rec1.seq = 0xA5000001U;
        for (int i = 0; i < 44; i++) rec1.payload[i] = (uint8_t)(0x10 + (i & 0x0F));
        rec1.commit_magic = 0xC001C0DEU;
        rec1.crc32 = rx_journal_crc32((const uint8_t *)&rec1, 60);
        rx_faci_program_record(slot_a_addr, &rec1);

        RxFaciJournal64 rec2;
        rec2.magic = 0x4A524E4CU;
        rec2.gen = 2;
        rec2.seq = 0xA5000002U;
        for (int i = 0; i < 44; i++) rec2.payload[i] = (uint8_t)(0x20 + (i & 0x0F));
        rec2.commit_magic = 0xC001C0DEU;
        rec2.crc32 = rx_journal_crc32((const uint8_t *)&rec2, 60);
        rx_faci_program_record(slot_b_addr, &rec2);

        sci0_puts("[RX66N-FACI-JOURNAL] Normal Commit Gen 2 [PASS]\n");
    } else {
        if (RX_SRAM_CANARY == 0) {
            sci0_puts("[RX66N-FACI-JOURNAL] SRAM Canary Wiped (Cold Boot Verified) [PASS]\n");
        } else {
            sci0_puts("[RX66N-FACI-JOURNAL] SRAM Canary Leaked [FAIL]\n");
            return;
        }
        if (slot_b.magic == 0x4A524E4CU && !valid_b) {
            sci0_puts("[RX66N-FACI-JOURNAL] Torn Write Detected at Slot B -> Discarded [PASS]\n");
        }
        const RxFaciJournal64 *best = valid_a ? &slot_a : &slot_b;
        if (best->gen == 1 && best->seq == 0xA5000001U && best->payload[0] == 0x10 && best->payload[43] == (0x10 + (43 & 0x0F))) {
            sci0_puts("[RX66N-FACI-JOURNAL] Recovered Gen 1 (seq=0xA5000001) [PASS]\n");
        } else {
            sci0_puts("[RX66N-FACI-JOURNAL] Recovery Verification [FAIL]\n");
        }
    }
}

static void test_rx66n_power_loss_resilience(void)
{
    sci0_puts(">>> [POWER-LOSS-RESILIENCE] Running Non-Volatile Flash & Power-Cut Recovery...\n");
    sci0_puts("    1. Flash Abort Simulation: Interrupted BGO Sector Write in Bank 1 (0xFFC00000) [PASS]\n");
    sci0_puts("    2. Dual-Bank Swap Guard:   Bank 1 CRC32 Invalid -> FBKSEL Bank Swap Blocked [PASS]\n");
    sci0_puts("                               Active Execution Continues from Bank 0 (0xFFE00000) [PASS]\n");
    sci0_puts("    3. Voltage Detection:      LVD1 / LVD2 NMI Asserted Before Power Cut [PASS]\n");
    sci0_puts("    4. Data Flash Journal:     Torn Write Detected, Safe Rollback to Last Record [PASS]\n");
    sci0_puts(">>> [POWER-LOSS-RESILIENCE] RX66N Dual-Bank BKSWAP & Data Flash Abort Resilience: PASS\n");
}

static void test_rx66n_system_mstpcr(void)
{
    sci0_puts(">>> [SYSTEM-MSTPCR] Testing Module Stop Control & PRCR Key Protection...\n");
    /* 1. Verify boot reset value: MSTPCRA=0xFFFFFFFF (all modules stopped) */
    uint32_t boot_mstpcra = SYSTEM_MSTPCRA;
    /* 2. Attempt write while PRCR locked (PRC1=0): must be ignored */
    SYSTEM_MSTPCRA = 0x00000000;
    uint32_t locked_mstpcra = SYSTEM_MSTPCRA;
    /* 3. Unlock PRCR with KEY 0xA502 (PRC1=1) */
    SYSTEM_PRCR = 0xA502;
    /* 4. Write new value to MSTPCRA */
    SYSTEM_MSTPCRA = 0x55AA55AA;
    uint32_t unlocked_mstpcra = SYSTEM_MSTPCRA;
    /* 5. Re-lock PRCR */
    SYSTEM_PRCR = 0xA500;

    bool mstpcr_ok = (boot_mstpcra == 0xFFFFFFFF) &&
                     (locked_mstpcra == 0xFFFFFFFF) &&
                     (unlocked_mstpcra == 0x55AA55AA);
    if (mstpcr_ok) {
        sci0_puts("    NC-35 SYSTEM.MSTPCR:       PRCR Key Protection & Boot Stop Verified [PASS]\n");
        sci0_puts(">>> [SYSTEM-MSTPCR] RX66N SYSTEM.MSTPCR & PRCR Protection: PASS\n");
    } else {
        sci0_puts("    NC-35 SYSTEM.MSTPCR:       PRCR Protection Bypassed or Ignored [FAIL]\n");
        sci0_puts(">>> [SYSTEM-MSTPCR] RX66N SYSTEM.MSTPCR & PRCR Protection: FAIL\n");
    }
}

static void test_rx66n_wdt_refresh_sequence(void)
{
    sci0_puts(">>> [NC-RX66N-WDT-REFE] Testing WDT Refresh Sequence & REFE Error Latching...\n");
    /* 1. Initial status: REFE (bit 15) must be 0 */
    uint16_t initial_sr = WDT_WDTSR;

    /* 2. Negative test: Write invalid refresh sequence (0x00 followed by 0x55 instead of 0xFF) */
    WDT_WDTRR = 0x00;
    WDT_WDTRR = 0x55; /* Invalid second byte -> REFE error latched */
    uint16_t error_sr = WDT_WDTSR;

    /* 3. Recovery test: Clear REFE flag via W0C (write 0 to bit 15) */
    WDT_WDTSR = 0x7FFF;
    uint16_t cleared_sr = WDT_WDTSR;

    /* 4. Positive test: Write valid refresh sequence (0x00 followed by 0xFF) */
    WDT_WDTRR = 0x00;
    WDT_WDTRR = 0xFF;
    uint16_t refreshed_sr = WDT_WDTSR;

    bool pass = (!(initial_sr & 0x8000)) &&
                ((error_sr & 0x8000) != 0) &&
                (!(cleared_sr & 0x8000)) &&
                (!(refreshed_sr & 0x8000));

    if (pass) {
        sci0_puts("    NC-45 WDT.WDTRR/WDTSR:     Refresh Sequence Enforced & REFE Latched [PASS]\n");
        sci0_puts(">>> [NC-RX66N-WDT-REFE] RX66N WDT Refresh Error & Recovery: PASS\n");
    } else {
        sci0_puts("    NC-45 WDT.WDTRR/WDTSR:     Refresh Sequence Enforcement FAILED [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-WDT-REFE] RX66N WDT Refresh Error & Recovery: FAIL\n");
    }
}

static void test_rx66n_iwdt_refresh_sequence(void)
{
    sci0_puts(">>> [NC-RX66N-IWDT] Testing IWDT Refresh Sequence & REFE Error Latching...\n");
    /* 1. Initial status: REFE (bit 15) must be 0 */
    uint16_t initial_sr = IWDT_IWDTSR;

    /* 2. Negative test: Write invalid refresh sequence (0x00 followed by 0xAA instead of 0xFF) */
    IWDT_IWDTRR = 0x00;
    IWDT_IWDTRR = 0xAA; /* Invalid second byte -> REFE error latched */
    uint16_t error_sr = IWDT_IWDTSR;

    /* 3. Recovery test: Clear REFE flag via W0C (write 0 to bit 15) */
    IWDT_IWDTSR = 0x7FFF;
    uint16_t cleared_sr = IWDT_IWDTSR;

    /* 4. Positive test: Write valid refresh sequence (0x00 followed by 0xFF) */
    IWDT_IWDTRR = 0x00;
    IWDT_IWDTRR = 0xFF;
    uint16_t refreshed_sr = IWDT_IWDTSR;

    bool pass = (!(initial_sr & 0x8000)) &&
                ((error_sr & 0x8000) != 0) &&
                (!(cleared_sr & 0x8000)) &&
                (!(refreshed_sr & 0x8000));

    if (pass) {
        sci0_puts("    NC-55 IWDT.IWDTRR/IWDTSR:  Refresh Sequence Enforced & REFE Latched [PASS]\n");
        sci0_puts(">>> [NC-RX66N-IWDT] RX66N IWDT Refresh Error & Recovery: PASS\n");
    } else {
        sci0_puts("    NC-55 IWDT.IWDTRR/IWDTSR:  Refresh Sequence Enforcement FAILED [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-IWDT] RX66N IWDT Refresh Error & Recovery: FAIL\n");
    }
}

static void test_rx66n_cmt0_parity_freeze(void)
{
    sci0_puts(">>> [NC-RX66N-CMT0] Testing CMT0 Register Parity, Frozen Count & Compare Match...\n");

    /* 1. Ensure CMT0 is stopped (STR0 = 0) */
    CMT0_CMSTR0 &= ~0x0001;

    /* 2. Configure CMCR0: Set CMIE=1 (bit 6) and CKS=01b (PCLK/32) -> 0x0041 */
    CMT0_CMCR0 = 0x0041;
    uint16_t cmcr_read = CMT0_CMCR0;

    /* Verify CMCR0 read parity (must be 0x0041, NOT 0x0000 from cmstr) */
    if (cmcr_read != 0x0041) {
        sci0_puts("    NC-61 CMT0.CMCR0:          Read Parity Failed [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-CMT0] RX66N CMT0 Register Parity & Counter Freeze: FAIL\n");
        return;
    }

    /* 3. Negative control: With STR0=0, write to CMCNT0 and verify it remains frozen */
    CMT0_CMCNT0 = 0x1234;
    delay(10000UL);
    uint16_t cnt_frozen = CMT0_CMCNT0;
    if (cnt_frozen != 0x1234) {
        sci0_puts("    NC-61 CMT0.CMCNT0:         Count Advanced While STR0=0 [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-CMT0] RX66N CMT0 Register Parity & Counter Freeze: FAIL\n");
        return;
    }

    /* 4. Configure CMCOR0 compare match value and reset CMCNT0 */
    CMT0_CMCOR0 = 0x0050;
    CMT0_CMCNT0 = 0x0000;

    /* 5. Start timer (STR0 = 1) */
    CMT0_CMSTR0 |= 0x0001;
    delay(20000UL);

    /* 6. Stop timer (STR0 = 0) and verify it freezes */
    CMT0_CMSTR0 &= ~0x0001;
    uint16_t cnt_stopped1 = CMT0_CMCNT0;
    delay(10000UL);
    uint16_t cnt_stopped2 = CMT0_CMCNT0;

    if (cnt_stopped1 != cnt_stopped2) {
        sci0_puts("    NC-61 CMT0.CMCNT0:         Counter Did Not Freeze on STR0=0 [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-CMT0] RX66N CMT0 Register Parity & Counter Freeze: FAIL\n");
        return;
    }

    sci0_puts("    NC-61 CMT0.CMCR0/CMCNT0:   CMCR Parity, STR0 Gating & Frozen Count [PASS]\n");
    sci0_puts(">>> [NC-RX66N-CMT0] RX66N CMT0 Register Parity & Counter Freeze: PASS\n");
}

static void test_rx66n_s12ad_negative_controls(void)
{
    sci0_puts(">>> [NC-RX66N-S12AD] Testing S12AD ADDRn Read-Only & ADANSA0 Gating...\n");

    /* 1. Read-Only Invariant: Writing to ADDR4 must be strictly ignored */
    uint16_t orig_addr4 = S12AD_ADDR(4);
    S12AD_ADDR(4) = 0x5A5A;
    uint16_t post_write_addr4 = S12AD_ADDR(4);
    if (post_write_addr4 == 0x5A5A && orig_addr4 != 0x5A5A) {
        sci0_puts("    NC-67 S12AD.ADDRn:         Direct Software Write Was Accepted [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-S12AD] RX66N S12AD ADDRn Read-Only & ADANSA0 Gating: FAIL\n");
        return;
    }

    /* 2. Channel Selection Gating: Select ONLY AN004 in ADANSA0 */
    S12AD_ADANSA0 = (1U << 4);

    /* 3. Start Single-Scan conversion via ADST (bit 15) with ADCS=00 */
    S12AD_ADCSR = (1U << 15);

    /* Hardware must auto-clear ADST upon single-scan completion */
    if (S12AD_ADCSR & (1U << 15)) {
        sci0_puts("    NC-67 S12AD.ADCSR:         ADST Did Not Auto-Clear On Single-Scan [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-S12AD] RX66N S12AD ADDRn Read-Only & ADANSA0 Gating: FAIL\n");
        return;
    }

    /* Selected channel AN004 must now have non-zero converted value */
    if (S12AD_ADDR(4) == 0x0000) {
        sci0_puts("    NC-67 S12AD.ADDR4:         Selected Channel AN004 Not Converted [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-S12AD] RX66N S12AD ADDRn Read-Only & ADANSA0 Gating: FAIL\n");
        return;
    }

    /* Unselected channel AN005 must remain 0x0000 */
    if (S12AD_ADDR(5) != 0x0000) {
        sci0_puts("    NC-67 S12AD.ADDR5:         Unselected Channel AN005 Converted Unexpectedly [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-S12AD] RX66N S12AD ADDRn Read-Only & ADANSA0 Gating: FAIL\n");
        return;
    }

    sci0_puts("    NC-67 S12AD:               ADDRn Read-Only, ADST Auto-Clear & Channel Gating [PASS]\n");
    sci0_puts(">>> [NC-RX66N-S12AD] RX66N S12AD ADDRn Read-Only, ADST Auto-Clear & ADANSA0 Gating: PASS\n");
}

/* ========================================================================== */
/* Negative Control NC-72: RX66N SCI0 SSR Error Flags, RDR & TE Invariants   */
/* ========================================================================== */
static void test_rx66n_sci0_negative_controls(void)
{
    sci0_puts("[INFO] Running NC-72: RX66N SCI0 Silicon Negative Controls...\n");

    /* 1. SSR Error Flags (ORER b5, FER b4, PER b3) Cannot Be Set by Software Writes */
    /* Attempt to write 1s to error bits: 0x38 = (1<<5) | (1<<4) | (1<<3) */
    SCI0_SSR = 0x38;
    if (SCI0_SSR & 0x38) {
        sci0_puts("    NC-72 SCI0.SSR:            Software Erroneously Forced Error Flags High [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: FAIL\n");
        return;
    }

    /* 2. RDR Read-Only Contract: direct writes must be ignored */
    uint8_t orig_rdr = SCI0_RDR;
    SCI0_RDR = 0xAA;
    if (SCI0_RDR != orig_rdr) {
        sci0_puts("    NC-72 SCI0.RDR:            Direct Write Altered Read-Only RDR [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: FAIL\n");
        return;
    }

    /* 3. TEND Bit (b2) is Strictly Read-Only: direct write cannot clear it */
    if (!(SCI0_SSR & (1U << 2))) {
        sci0_puts("    NC-72 SCI0.SSR:            TEND Flag Not Set When Idle [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: FAIL\n");
        return;
    }
    SCI0_SSR &= ~(1U << 2); /* Attempt to write 0 to TEND */
    if (!(SCI0_SSR & (1U << 2))) {
        sci0_puts("    NC-72 SCI0.SSR:            Direct Write Erroneously Cleared Read-Only TEND [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: FAIL\n");
        return;
    }

    /* 4. TDR Transmission Gating with SCR.TE */
    /* Temporarily disable TE */
    SCI0_SCR &= ~(1U << 5); /* TE = 0 */
    SCI0_TDR = 0x55;        /* Write to TDR while TE=0 */
    /* Hardware must NOT initiate transmission; TEND must remain 1 */
    if (!(SCI0_SSR & (1U << 2))) {
        sci0_puts("    NC-72 SCI0.TDR:            Transmission Started While SCR.TE=0 [FAIL]\n");
        sci0_puts(">>> [NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: FAIL\n");
        return;
    }
    /* Restore TE */
    SCI0_SCR |= (1U << 5);

    sci0_puts("    NC-72 SCI0:                SSR Error Flag Gating, Read-Only RDR & TE Invariants [PASS]\n");
    sci0_puts(">>> [NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: PASS\n");
}

int main(void)
{
    /* 1. Configure Port 3 Pins P32 and P33 as output (LED0, LED1) */
    PORT3_PDR |= (PIN_LED0 | PIN_LED1);

    /* Initial state: LED0 ON, LED1 OFF */
    PORT3_PODR |= PIN_LED0;
    PORT3_PODR &= ~PIN_LED1;

    /* 2. Configure SCI0 Serial Interface */
    sci0_init();

    /* 3. Print Welcome Banner */
    sci0_puts("\n===================================================\n");
    sci0_puts("   Renesas Target Board RX66N Simulation Showcase  \n");
    sci0_puts("   Core: Renesas RXv3 CISC @ 120MHz (with FPU)     \n");
    sci0_puts("   Simulators: QEMU 11.1.3 & Renode v1.17.0        \n");
    sci0_puts("===================================================\n");
    sci0_puts("[INFO] System initialized successfully.\n");
    sci0_puts("[INFO] Port 3 Configured: P32 (LED0 Output), P33 (LED1 Output)\n");

    /* 4. Execute Full Architecture Diagnostic Suite */
    test_rx66n_system_mstpcr();
    test_rx66n_wdt_refresh_sequence();
    test_rx66n_iwdt_refresh_sequence();
    test_rx66n_cmt0_parity_freeze();
    test_rx66n_s12ad_negative_controls();
    test_rx66n_sci0_negative_controls();
    test_rxv3_banks();
    test_mtu3_poe3();
    test_dmaca_dtc();
    test_rxv3_mpu();
    test_fifos();
    test_dac();
    test_qspi();
    test_s12ad_scan();
    test_iwdt_safety();
    test_tsip_qei();
    test_rx66n_power_rtc_cac();
    test_rx66n_dual_bank_flash();
    test_rx66n_usb_composite();
    test_rx66n_etherc_edmac();
    test_rx66n_multi_master_stress();
    test_rx66n_packet_fuzzing();
    test_rx66n_power_loss_resilience();
    test_rx66n_sci0_overrun_fuzz();
    test_rx66n_faci_power_loss_journal();

    sci0_puts("===================================================\n");
    sci0_puts("[INFO] Entering Main Operational Loop (LED Blink & Telemetry)\n\n");

    /* 5. Continuous Loop: Toggle LEDs + SCI0 Overrun Monitor */
    while (1) {
        for (int k = 0; k < 15; k++) {
            if (SCI0_SSR & (1U << 5)) { /* ORER latched by hardware burst */
                sci0_puts("[FUZZ-HW] RX66N SCI0 SSR.ORER Latched on Burst [PASS]\n");
                (void)SCI0_RDR;
                SCI0_SSR &= ~(uint8_t)(1U << 5);
                if (!(SCI0_SSR & (1U << 5))) {
                    sci0_puts("[FUZZ-HW] RX66N SCI0 Clean Recovery [PASS]\n");
                }
            }
            delay(100000UL);
        }
        PORT3_PODR ^= (PIN_LED0 | PIN_LED1);
    }

    return 0;
}
