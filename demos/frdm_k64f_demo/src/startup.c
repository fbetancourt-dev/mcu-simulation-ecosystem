/*
 * Startup code for NXP Kinetis MK64FN1M0VLL12 (FRDM-K64F)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _etext;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main(void);

void Reset_Handler(void);
void Default_Handler(void);

void NMI_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));
void UART0_RX_TX_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));

void I2C0_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void SPI0_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void CAN0_ORed_Message_buffer_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void CAN0_Bus_Off_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void WDOG_EWM_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));

/* Vector Table */
__attribute__((section(".vectors"), used))
void (* const g_pfnVectors[])(void) = {
    (void (*)(void))(&_estack), /* Initial Stack Pointer */
    Reset_Handler,              /* Reset Handler */
    NMI_Handler,                /* NMI Handler */
    HardFault_Handler,          /* Hard Fault Handler */
    MemManage_Handler,          /* MPU Fault Handler */
    BusFault_Handler,           /* Bus Fault Handler */
    UsageFault_Handler,         /* Usage Fault Handler */
    0, 0, 0, 0,                 /* Reserved */
    SVC_Handler,                /* SVCall Handler */
    0, 0,                       /* Debug Monitor / Reserved */
    PendSV_Handler,             /* PendSV Handler */
    SysTick_Handler,            /* SysTick Handler */

    /* External Interrupts (IRQs 0 to 31) */
    Default_Handler, Default_Handler, Default_Handler, Default_Handler, /* 0..3 */
    Default_Handler, Default_Handler, Default_Handler, Default_Handler, /* 4..7 */
    Default_Handler, Default_Handler, Default_Handler, Default_Handler, /* 8..11 */
    Default_Handler, Default_Handler, Default_Handler, Default_Handler, /* 12..15 */
    Default_Handler, Default_Handler, Default_Handler, Default_Handler, /* 16..19 */
    Default_Handler, WDOG_EWM_IRQHandler, Default_Handler, Default_Handler, /* 20..23 */
    I2C0_IRQHandler,                                                   /* IRQ 24: I2C0 */
    Default_Handler,                                                   /* IRQ 25: I2C1 */
    SPI0_IRQHandler,                                                   /* IRQ 26: DSPI0 */
    Default_Handler,                                                   /* IRQ 27: DSPI1 */
    Default_Handler,                                                   /* IRQ 28 */
    CAN0_ORed_Message_buffer_IRQHandler,                               /* IRQ 29: CAN0 MB 0-15 */
    CAN0_Bus_Off_IRQHandler,                                           /* IRQ 30: CAN0 Bus Off */
    UART0_RX_TX_IRQHandler                                             /* IRQ 31: UART0 Status & Error */
};

/*
 * Flash Configuration Field (FCF) at 0x00000400
 * Critical for Kinetis silicon boot:
 *  - FSEC = 0xFE (Unsecured)
 *  - FOPT = 0xFB (NMI pin PTA4 disabled at reset to prevent floating button trigger)
 */
__attribute__((section(".FlashConfig"), used))
const uint8_t FlashConfig[16] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, /* Backdoor Comparison Key */
    0xFF, 0xFF, 0xFF, 0xFF,                         /* FPROT0..3: Unprotected */
    0xFE,                                           /* FSEC: Unsecured */
    0xFB,                                           /* FOPT: NMI disabled, EzPort disabled */
    0xFF,                                           /* FEPROT: Unprotected */
    0xFF                                            /* FDPROT: Unprotected */
};

void Reset_Handler(void)
{
    /* 1. Copy initialized data from Flash to SRAM_U */
    uint32_t *pSrc = &_etext;
    uint32_t *pDest = &_sdata;
    while (pDest < &_edata) {
        *pDest++ = *pSrc++;
    }

    /* 2. Zero-fill the bss section */
    pDest = &_sbss;
    while (pDest < &_ebss) {
        *pDest++ = 0;
    }

    /* 3. Unlock and disable Watchdog (WDOG) */
    volatile uint16_t *wdog_unlock  = (volatile uint16_t *)0x4005200E;
    volatile uint16_t *wdog_stctrlh = (volatile uint16_t *)0x40052000;
    *wdog_unlock = 0xC520;
    *wdog_unlock = 0xD928;
    *wdog_stctrlh &= ~1U; /* Clear WDOGEN */

    /* 4. Enable FPU access (CP10 and CP11 Full Access) */
    volatile uint32_t *scb_cpacr = (volatile uint32_t *)0xE000ED88;
    *scb_cpacr |= (0xFU << 20);
    __asm volatile ("dsb");
    __asm volatile ("isb");

    /* 5. Enable Clock Gating for PORTA-PORTE, UART0, and FTM0 */
    volatile uint32_t *sim_scgc4 = (volatile uint32_t *)0x40048034;
    volatile uint32_t *sim_scgc5 = (volatile uint32_t *)0x40048038;
    volatile uint32_t *sim_scgc6 = (volatile uint32_t *)0x4004803C;

    /* PORTA (bit 9), PORTB (bit 10), PORTC (bit 11), PORTD (bit 12), PORTE (bit 13) */
    *sim_scgc5 |= (1U << 9) | (1U << 10) | (1U << 11) | (1U << 12) | (1U << 13);
    *sim_scgc4 |= (1U << 10); /* UART0 */
    *sim_scgc6 |= (1U << 24); /* FTM0 */

    /* 6. Jump to main */
    main();

    while (1) {
        __asm volatile ("wfi");
    }
}

void Default_Handler(void)
{
    while (1) {
        __asm volatile ("wfi");
    }
}
