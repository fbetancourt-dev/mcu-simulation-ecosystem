/*
 * NXP FRDM-K66F Interactive Testbench Firmware
 * Target: Kinetis MK66FN2M0VMD18 / MK65 (ARM Cortex-M4F @ 180MHz)
 * Tested on QEMU 11.1.3 and Renode
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* Pin Mux Registers */
#define PORTA_PCR10  (*(volatile uint32_t *)0x40049028) /* SW3 */
#define PORTA_PCR11  (*(volatile uint32_t *)0x4004902C) /* Blue LED */
#define PORTC_PCR9   (*(volatile uint32_t *)0x4004B024) /* Red LED */
#define PORTD_PCR11  (*(volatile uint32_t *)0x4004C02C) /* SW2 */
#define PORTE_PCR6   (*(volatile uint32_t *)0x4004D018) /* Green LED */

/* GPIO Registers */
#define GPIOA_PDOR   (*(volatile uint32_t *)0x400FF000)
#define GPIOA_PSOR   (*(volatile uint32_t *)0x400FF004)
#define GPIOA_PCOR   (*(volatile uint32_t *)0x400FF008)
#define GPIOA_PTOR   (*(volatile uint32_t *)0x400FF00C)
#define GPIOA_PDIR   (*(volatile uint32_t *)0x400FF010)
#define GPIOA_PDDR   (*(volatile uint32_t *)0x400FF014)

#define GPIOC_PDOR   (*(volatile uint32_t *)0x400FF080)
#define GPIOC_PSOR   (*(volatile uint32_t *)0x400FF084)
#define GPIOC_PCOR   (*(volatile uint32_t *)0x400FF088)
#define GPIOC_PTOR   (*(volatile uint32_t *)0x400FF08C)
#define GPIOC_PDIR   (*(volatile uint32_t *)0x400FF090)
#define GPIOC_PDDR   (*(volatile uint32_t *)0x400FF094)

#define GPIOD_PDIR   (*(volatile uint32_t *)0x400FF0D0)
#define GPIOD_PDDR   (*(volatile uint32_t *)0x400FF0D4)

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

static void delay_cycles(volatile uint32_t cycles)
{
    while (cycles--) {
        __asm volatile ("nop");
    }
}

static void uart0_putc(char c)
{
    while (!(UART0_S1 & (1U << 7))) {}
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

static void print_banner(void)
{
    uart0_puts("\n=======================================================\n");
    uart0_puts(" 🚀 NXP FRDM-K66F Simulation Testbench (QEMU / Renode)\n");
    uart0_puts("=======================================================\n");
    uart0_puts(" MCU:         Kinetis MK66FN2M0VMD18 / MK65 (Cortex-M4F)\n");
    uart0_puts(" Frequency:   180 MHz\n");
    uart0_puts(" Flash:       2048 KB (2MB) @ 0x00000000\n");
    uart0_puts(" SRAM_L:      64 KB @ 0x1FFF0000\n");
    uart0_puts(" SRAM_U:      256 KB @ 0x20000000\n");
    uart0_puts(" UART0:       115200 baud, 8N1\n");
    uart0_puts(" FlexTimer:   FTM0 PWM Active\n");
    uart0_puts(" RGB LED:     Red (PTC9), Green (PTE6), Blue (PTA11)\n");
    uart0_puts(" Buttons:     SW2 (PTD11), SW3 (PTA10)\n");
    uart0_puts("-------------------------------------------------------\n");
    uart0_puts(" Commands:\n");
    uart0_puts("   [1] Toggle RED LED    (PTC9)\n");
    uart0_puts("   [2] Toggle GREEN LED  (PTE6)\n");
    uart0_puts("   [3] Toggle BLUE LED   (PTA11)\n");
    uart0_puts("   [b] Read SW2 & SW3 Buttons\n");
    uart0_puts("   [p] Cycle FTM0 PWM Duty Cycle\n");
    uart0_puts("   [s] Print Status Telemetry\n");
    uart0_puts("   [h] Help Menu\n");
    uart0_puts("=======================================================\n");
    uart0_puts("FRDM-K66F> ");
}

int main(void)
{
    /* 1. Configure Pin Muxing (Alt 1: GPIO) */
    PORTC_PCR9 = (1U << 8);  /* Red LED */
    PORTE_PCR6 = (1U << 8);  /* Green LED */
    PORTA_PCR11 = (1U << 8); /* Blue LED */

    /* Buttons with pull-up (Alt 1 + PE + PS) */
    PORTD_PCR11 = (1U << 8) | (1U << 1) | (1U << 0); /* SW2 */
    PORTA_PCR10 = (1U << 8) | (1U << 1) | (1U << 0); /* SW3 */

    /* 2. Configure Directions: LEDs as outputs, Buttons as inputs */
    GPIOC_PDDR |= (1U << 9);
    GPIOE_PDDR |= (1U << 6);
    GPIOA_PDDR |= (1U << 11);

    GPIOD_PDDR &= ~(1U << 11);
    GPIOA_PDDR &= ~(1U << 10);

    /* 3. Turn off all LEDs (Active Low -> 1 = OFF) */
    GPIOC_PSOR = (1U << 9);
    GPIOE_PSOR = (1U << 6);
    GPIOA_PSOR = (1U << 11);

    /* 4. Configure UART0 (115200 8N1) with RX Interrupt (RIE) */
    UART0_C2 = 0;
    UART0_BDH = 0;
    UART0_BDL = 4;
    UART0_C1 = 0;
    UART0_C2 = (1U << 5) | (1U << 3) | (1U << 2); /* RIE | TE | RE */

    /* Enable NVIC IRQ 31 (UART0) & Cortex-M interrupts */
    NVIC_ISER0 = (1U << 31);
    __asm volatile ("cpsie i");

    /* 5. Configure FTM0 PWM */
    FTM0_SC = 0;
    FTM0_CNT = 0;
    FTM0_MOD = 1000;
    FTM0_C0SC = (1U << 3) | (1U << 5);
    FTM0_C0V = 500;
    FTM0_SC = (1U << 3) | 1;

    /* Boot blink */
    GPIOC_PCOR = (1U << 9); delay_cycles(100000); GPIOC_PSOR = (1U << 9);
    GPIOE_PCOR = (1U << 6); delay_cycles(100000); GPIOE_PSOR = (1U << 6);
    GPIOA_PCOR = (1U << 11); delay_cycles(100000); GPIOA_PSOR = (1U << 11);

    print_banner();

    uint32_t current_duty = 500;

    while (1) {
        if (uart0_has_data()) {
            char cmd = uart0_getc();
            uart0_putc(cmd);
            uart0_puts("\n");

            switch (cmd) {
            case '1':
                GPIOC_PTOR = (1U << 9);
                uart0_puts(!(GPIOC_PDOR & (1U << 9)) ? ">>> RED LED: ON\n" : ">>> RED LED: OFF\n");
                break;
            case '2':
                GPIOE_PTOR = (1U << 6);
                uart0_puts(!(GPIOE_PDOR & (1U << 6)) ? ">>> GREEN LED: ON\n" : ">>> GREEN LED: OFF\n");
                break;
            case '3':
                GPIOA_PTOR = (1U << 11);
                uart0_puts(!(GPIOA_PDOR & (1U << 11)) ? ">>> BLUE LED: ON\n" : ">>> BLUE LED: OFF\n");
                break;
            case 'b':
            case 'B': {
                bool sw2_pressed = !(GPIOD_PDIR & (1U << 11));
                bool sw3_pressed = !(GPIOA_PDIR & (1U << 10));
                uart0_puts(">>> Buttons Telemetry:\n");
                uart0_puts(sw2_pressed ? "    SW2 (PTD11):    PRESSED\n" : "    SW2 (PTD11):    RELEASED\n");
                uart0_puts(sw3_pressed ? "    SW3 (PTA10):    PRESSED\n" : "    SW3 (PTA10):    RELEASED\n");
                break;
            }
            case 'p':
            case 'P':
                current_duty += 250;
                if (current_duty > 1000) current_duty = 250;
                FTM0_C0V = current_duty;
                uart0_puts(">>> FTM0 PWM Duty Cycle updated -> ");
                if (current_duty == 250) uart0_puts("25%\n");
                else if (current_duty == 500) uart0_puts("50%\n");
                else if (current_duty == 750) uart0_puts("75%\n");
                else if (current_duty == 1000) uart0_puts("100%\n");
                break;
            case 's':
            case 'S':
                uart0_puts(">>> System Status (FRDM-K66F):\n");
                uart0_puts("    RED LED   (PTC9):  "); uart0_puts(!(GPIOC_PDOR & (1U << 9)) ? "ON\n" : "OFF\n");
                uart0_puts("    GREEN LED (PTE6):  "); uart0_puts(!(GPIOE_PDOR & (1U << 6)) ? "ON\n" : "OFF\n");
                uart0_puts("    BLUE LED  (PTA11): "); uart0_puts(!(GPIOA_PDOR & (1U << 11)) ? "ON\n" : "OFF\n");
                uart0_puts("    SW2       (PTD11): "); uart0_puts(!(GPIOD_PDIR & (1U << 11)) ? "PRESSED\n" : "RELEASED\n");
                uart0_puts("    SW3       (PTA10): "); uart0_puts(!(GPIOA_PDIR & (1U << 10)) ? "PRESSED\n" : "RELEASED\n");
                uart0_puts("    FTM0 Duty:         ");
                uint32_t pct = (FTM0_C0V * 100) / FTM0_MOD;
                if (pct == 25) uart0_puts("25%\n");
                else if (pct == 50) uart0_puts("50%\n");
                else if (pct == 75) uart0_puts("75%\n");
                else if (pct == 100) uart0_puts("100%\n");
                break;
            case 'h':
            case 'H':
                print_banner();
                break;
            default:
                uart0_puts(">>> Unknown command. Press 'h' for help.\n");
                break;
            }
            uart0_puts("FRDM-K66F> ");
        }
    }
    return 0;
}
