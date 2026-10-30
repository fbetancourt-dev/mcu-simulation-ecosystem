#include <stdint.h>

/* Watchdog Timer (WDT) Base Address & Registers */
#define WDT_BASE            (0x400E1850U)
#define WDT_MR              (*(volatile uint32_t *)(WDT_BASE + 0x04U))
#define WDT_MR_WDDIS        (1U << 15)

/* Power Management Controller (PMC) Base Address & Registers */
#define PMC_BASE            (0x400E0600U)
#define PMC_PCER0           (*(volatile uint32_t *)(PMC_BASE + 0x10U))
#define ID_PIOA             (10U)

/* Parallel I/O Controller A (PIOA) Base Address & Registers */
#define PIOA_BASE           (0x400E0E00U)
#define PIOA_PER            (*(volatile uint32_t *)(PIOA_BASE + 0x00U))
#define PIOA_OER            (*(volatile uint32_t *)(PIOA_BASE + 0x10U))
#define PIOA_SODR           (*(volatile uint32_t *)(PIOA_BASE + 0x30U))
#define PIOA_CODR           (*(volatile uint32_t *)(PIOA_BASE + 0x34U))
#define PIOA_ODSR           (*(volatile uint32_t *)(PIOA_BASE + 0x38U))

/* User LED Pin on SAM E70 Xplained: PA5 (Active Low: 0=ON, 1=OFF) */
#define LED_PIN             (1U << 5)

/* Simple software delay */
static void delay_cycles(volatile uint32_t count)
{
    while (count--) {
        __asm__ volatile ("nop");
    }
}

/* Vector table declarations */
extern uint32_t _estack;
void Reset_Handler(void);
void Default_Handler(void) { while (1); }

__attribute__((section(".vectors")))
const void *vector_table[] = {
    &_estack,               /* Initial Stack Pointer */
    Reset_Handler,          /* Reset Handler */
    Default_Handler,        /* NMI Handler */
    Default_Handler,        /* Hard Fault Handler */
    Default_Handler,        /* MPU Fault Handler */
    Default_Handler,        /* Bus Fault Handler */
    Default_Handler,        /* Usage Fault Handler */
    0, 0, 0, 0,             /* Reserved */
    Default_Handler,        /* SVCall Handler */
    Default_Handler,        /* Debug Monitor Handler */
    0,                      /* Reserved */
    Default_Handler,        /* PendSV Handler */
    Default_Handler         /* SysTick Handler */
};

void Reset_Handler(void)
{
    /* 1. Copy initialized data from Flash to SRAM */
    extern uint32_t _sidata, _sdata, _edata;
    uint32_t *pSrc = &_sidata;
    uint32_t *pDest = &_sdata;
    while (pDest < &_edata) {
        *pDest++ = *pSrc++;
    }

    /* 2. Zero-out BSS */
    extern uint32_t _sbss, _ebss;
    pDest = &_sbss;
    while (pDest < &_ebss) {
        *pDest++ = 0;
    }

    /* 3. Disable Watchdog Timer (WDT_MR_WDDIS = 1) */
    WDT_MR |= WDT_MR_WDDIS;

    /* 4. Enable Peripheral Clock for PIOA in PMC */
    PMC_PCER0 = (1U << ID_PIOA);

    /* 5. Configure PA5 as Output (PIO Enable & Output Enable) */
    PIOA_PER = LED_PIN;
    PIOA_OER = LED_PIN;

    /* 6. Blink loop (Active Low LED) */
    while (1) {
        /* Turn LED ON (drive LOW) */
        PIOA_CODR = LED_PIN;
        delay_cycles(200000);

        /* Turn LED OFF (drive HIGH) */
        PIOA_SODR = LED_PIN;
        delay_cycles(200000);
    }
}
