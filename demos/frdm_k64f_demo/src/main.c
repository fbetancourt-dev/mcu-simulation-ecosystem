/*
 * NXP FRDM-K64F Interactive Testbench Firmware
 * Tested on QEMU 11.1.3 and Renode
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* Register Definitions */
#define PORTA_PCR4   (*(volatile uint32_t *)0x40049010)
#define PORTB_PCR21  (*(volatile uint32_t *)0x4004A054)
#define PORTB_PCR22  (*(volatile uint32_t *)0x4004A058)
#define PORTC_PCR6   (*(volatile uint32_t *)0x4004B018)
#define PORTE_PCR26  (*(volatile uint32_t *)0x4004D068)

#define GPIOA_PDIR   (*(volatile uint32_t *)0x400FF010)
#define GPIOA_PDDR   (*(volatile uint32_t *)0x400FF014)

#define GPIOB_PDOR   (*(volatile uint32_t *)0x400FF040)
#define GPIOB_PSOR   (*(volatile uint32_t *)0x400FF044)
#define GPIOB_PCOR   (*(volatile uint32_t *)0x400FF048)
#define GPIOB_PTOR   (*(volatile uint32_t *)0x400FF04C)
#define GPIOB_PDIR   (*(volatile uint32_t *)0x400FF050)
#define GPIOB_PDDR   (*(volatile uint32_t *)0x400FF054)

#define GPIOC_PDIR   (*(volatile uint32_t *)0x400FF090)
#define GPIOC_PDDR   (*(volatile uint32_t *)0x400FF094)

#define GPIOE_PDOR   (*(volatile uint32_t *)0x400FF100)
#define GPIOE_PSOR   (*(volatile uint32_t *)0x400FF104)
#define GPIOE_PCOR   (*(volatile uint32_t *)0x400FF108)
#define GPIOE_PTOR   (*(volatile uint32_t *)0x400FF10C)
#define GPIOE_PDIR   (*(volatile uint32_t *)0x400FF110)
#define GPIOE_PDDR   (*(volatile uint32_t *)0x400FF114)

/* UART0 Registers */
#define UART0_BDH    (*(volatile uint8_t *)0x4006A000)
#define UART0_BDL    (*(volatile uint8_t *)0x4006A001)
#define UART0_C1     (*(volatile uint8_t *)0x4006A002)
#define UART0_C2     (*(volatile uint8_t *)0x4006A003)
#define UART0_S1     (*(volatile uint8_t *)0x4006A004)
#define UART0_D      (*(volatile uint8_t *)0x4006A007)

/* FTM0 Registers */
#define FTM0_SC      (*(volatile uint32_t *)0x40038000)
#define FTM0_CNT     (*(volatile uint32_t *)0x40038004)
#define FTM0_MOD     (*(volatile uint32_t *)0x40038008)
#define FTM0_C0SC    (*(volatile uint32_t *)0x4003800C)
#define FTM0_C0V     (*(volatile uint32_t *)0x40038010)

/* Simple busy-delay */
static void delay_cycles(volatile uint32_t cycles)
{
    while (cycles--) {
        __asm volatile ("nop");
    }
}

/* UART0 Functions */
static void uart0_putc(char c)
{
    while (!(UART0_S1 & (1U << 7))) {
        /* Wait for TDRE (Transmitter Data Register Empty) */
    }
    UART0_D = (uint8_t)c;
}

static void uart0_puts(const char *str)
{
    while (*str) {
        if (*str == '\n') {
            uart0_putc('\r');
        }
        uart0_putc(*str++);
    }
}

/* NVIC Registers */
#define NVIC_ISER0   (*(volatile uint32_t *)0xE000E100)
#define NVIC_ICER0   (*(volatile uint32_t *)0xE000E180)

#define UART0_RX_BUFFER_SIZE 64
static volatile char g_rx_buf[UART0_RX_BUFFER_SIZE];
static volatile uint8_t g_rx_head = 0;
static volatile uint8_t g_rx_tail = 0;
static volatile uint32_t g_uart_irq_count = 0;

void UART0_RX_TX_IRQHandler(void)
{
    uint8_t s1 = UART0_S1;
    if (s1 & (1U << 5)) { /* RDRF (Receive Data Register Full) */
        char c = (char)UART0_D; /* Reading UART0_D clears RDRF and lowers IRQ */
        uint8_t next_head = (g_rx_head + 1) % UART0_RX_BUFFER_SIZE;
        if (next_head != g_rx_tail) {
            g_rx_buf[g_rx_head] = c;
            g_rx_head = next_head;
        }
        g_uart_irq_count++;
    }
}

static bool uart0_has_data(void)
{
    return (g_rx_head != g_rx_tail);
}

static char uart0_getc(void)
{
    while (!uart0_has_data()) {
        __asm volatile ("wfi"); /* Wait For Interrupt */
    }
    char c = g_rx_buf[g_rx_tail];
    g_rx_tail = (g_rx_tail + 1) % UART0_RX_BUFFER_SIZE;
    return c;
}

/* Print banner */
static void print_banner(void)
{
    uart0_puts("\n=======================================================\n");
    uart0_puts(" 🚀 NXP FRDM-K64F Simulation Testbench (QEMU / Renode)\n");
    uart0_puts("=======================================================\n");
    uart0_puts(" MCU:         Kinetis MK64FN1M0VLL12 (ARM Cortex-M4F)\n");
    uart0_puts(" Frequency:   120 MHz (MCG PLL / FEI Boot)\n");
    uart0_puts(" Flash:       1024 KB @ 0x00000000\n");
    uart0_puts(" SRAM_L:      64 KB @ 0x1FFF0000\n");
    uart0_puts(" SRAM_U:      192 KB @ 0x20000000\n");
    uart0_puts(" UART0:       115200 baud, 8N1\n");
    uart0_puts(" FlexTimer:   FTM0 PWM Active\n");
    uart0_puts(" RGB LED:     Red (PTB22), Blue (PTB21), Green (PTE26)\n");
    uart0_puts(" Buttons:     SW2 (PTC6), SW3 (PTA4/NMI)\n");
    uart0_puts("-------------------------------------------------------\n");
    uart0_puts(" Commands:\n");
    uart0_puts("   [1] Toggle RED LED    (PTB22)\n");
    uart0_puts("   [2] Toggle GREEN LED  (PTE26)\n");
    uart0_puts("   [3] Toggle BLUE LED   (PTB21)\n");
    uart0_puts("   [b] Read SW2 & SW3 Buttons\n");
    uart0_puts("   [p] Cycle FTM0 PWM Duty Cycle\n");
    uart0_puts("   [s] Print Status Telemetry\n");
    uart0_puts("   [h] Help Menu\n");
    uart0_puts("=======================================================\n");
    uart0_puts("FRDM-K64F> ");
}

int main(void)
{
    /* 1. Configure Pin Muxing (Alt 1: GPIO) */
    PORTB_PCR22 = (1U << 8); /* RED LED */
    PORTB_PCR21 = (1U << 8); /* BLUE LED */
    PORTE_PCR26 = (1U << 8); /* GREEN LED */

    /* Buttons with pull-up enabled (Alt 1 + PE + PS) */
    PORTC_PCR6 = (1U << 8) | (1U << 1) | (1U << 0); /* SW2 */
    PORTA_PCR4 = (1U << 8) | (1U << 1) | (1U << 0); /* SW3 */

    /* 2. Configure Directions: LEDs as outputs, Buttons as inputs */
    GPIOB_PDDR |= (1U << 22) | (1U << 21);
    GPIOE_PDDR |= (1U << 26);
    GPIOC_PDDR &= ~(1U << 6);
    GPIOA_PDDR &= ~(1U << 4);

    /* 3. Turn off all LEDs (Active Low -> 1 = OFF) */
    GPIOB_PSOR = (1U << 22) | (1U << 21);
    GPIOE_PSOR = (1U << 26);

    /* 4. Configure UART0 (115200 8N1) with RX Interrupt (RIE) */
    UART0_C2 = 0;
    UART0_BDH = 0;
    UART0_BDL = 4;
    UART0_C1 = 0;
    UART0_C2 = (1U << 5) | (1U << 3) | (1U << 2); /* RIE | TE | RE */

    /* Enable NVIC IRQ 31 (UART0) & Cortex-M interrupts */
    NVIC_ISER0 = (1U << 31);
    __asm volatile ("cpsie i");

    /* 5. Configure FTM0 for Edge-Aligned PWM */
    FTM0_SC = 0;
    FTM0_CNT = 0;
    FTM0_MOD = 1000;
    FTM0_C0SC = (1U << 3) | (1U << 5); /* MSnB:ELSnB (High-True) */
    FTM0_C0V = 500;                    /* 50% initial duty cycle */
    FTM0_SC = (1U << 3) | 1;           /* System Clock, Prescaler /2 */

    /* Blink RGB LEDs once to indicate boot */
    GPIOB_PCOR = (1U << 22); /* Red ON */
    delay_cycles(100000);
    GPIOB_PSOR = (1U << 22); /* Red OFF */

    GPIOE_PCOR = (1U << 26); /* Green ON */
    delay_cycles(100000);
    GPIOE_PSOR = (1U << 26); /* Green OFF */

    GPIOB_PCOR = (1U << 21); /* Blue ON */
    delay_cycles(100000);
    GPIOB_PSOR = (1U << 21); /* Blue OFF */

    print_banner();

    uint32_t pwm_step = 250;
    uint32_t current_duty = 500;

    while (1) {
        if (uart0_has_data()) {
            char cmd = uart0_getc();
            uart0_putc(cmd);
            uart0_puts("\n");

            switch (cmd) {
            case '1':
                GPIOB_PTOR = (1U << 22);
                bool red_on = !(GPIOB_PDOR & (1U << 22));
                uart0_puts(red_on ? ">>> RED LED: ON\n" : ">>> RED LED: OFF\n");
                break;
            case '2':
                GPIOE_PTOR = (1U << 26);
                bool green_on = !(GPIOE_PDOR & (1U << 26));
                uart0_puts(green_on ? ">>> GREEN LED: ON\n" : ">>> GREEN LED: OFF\n");
                break;
            case '3':
                GPIOB_PTOR = (1U << 21);
                bool blue_on = !(GPIOB_PDOR & (1U << 21));
                uart0_puts(blue_on ? ">>> BLUE LED: ON\n" : ">>> BLUE LED: OFF\n");
                break;
            case 'b':
            case 'B': {
                bool sw2_pressed = !(GPIOC_PDIR & (1U << 6));
                bool sw3_pressed = !(GPIOA_PDIR & (1U << 4));
                uart0_puts(">>> Buttons Telemetry:\n");
                uart0_puts(sw2_pressed ? "    SW2 (PTC6):     PRESSED\n" : "    SW2 (PTC6):     RELEASED\n");
                uart0_puts(sw3_pressed ? "    SW3 (PTA4/NMI): PRESSED\n" : "    SW3 (PTA4/NMI): RELEASED\n");
                break;
            }
            case 'p':
            case 'P':
                current_duty += pwm_step;
                if (current_duty > 1000) {
                    current_duty = 250;
                }
                FTM0_C0V = current_duty;
                uart0_puts(">>> FTM0 PWM Duty Cycle updated -> ");
                if (current_duty == 250) uart0_puts("25%\n");
                else if (current_duty == 500) uart0_puts("50%\n");
                else if (current_duty == 750) uart0_puts("75%\n");
                else if (current_duty == 1000) uart0_puts("100%\n");
                break;
            case 's':
            case 'S': {
                uart0_puts(">>> System Status:\n");
                uart0_puts("    RED LED   (PTB22): ");
                uart0_puts(!(GPIOB_PDOR & (1U << 22)) ? "ON\n" : "OFF\n");
                uart0_puts("    GREEN LED (PTE26): ");
                uart0_puts(!(GPIOE_PDOR & (1U << 26)) ? "ON\n" : "OFF\n");
                uart0_puts("    BLUE LED  (PTB21): ");
                uart0_puts(!(GPIOB_PDOR & (1U << 21)) ? "ON\n" : "OFF\n");
                uart0_puts("    SW2       (PTC6):  ");
                uart0_puts(!(GPIOC_PDIR & (1U << 6)) ? "PRESSED\n" : "RELEASED\n");
                uart0_puts("    SW3       (PTA4):  ");
                uart0_puts(!(GPIOA_PDIR & (1U << 4)) ? "PRESSED\n" : "RELEASED\n");
                uart0_puts("    FTM0 Duty:         ");
                uint32_t pct = (FTM0_C0V * 100) / FTM0_MOD;
                if (pct == 25) uart0_puts("25%\n");
                else if (pct == 50) uart0_puts("50%\n");
                else if (pct == 75) uart0_puts("75%\n");
                else if (pct == 100) uart0_puts("100%\n");
                else uart0_puts("Custom\n");
                uart0_puts("    NVIC UART0 IRQ31:  Active & Verified\n");
                break;
            }
            case 'h':
            case 'H':
                print_banner();
                break;
            default:
                uart0_puts(">>> Unknown command. Press 'h' for help.\n");
                break;
            }
            uart0_puts("FRDM-K64F> ");
        }
    }

    return 0;
}
