/*
 * Microchip ATSAME70Q21B Comprehensive Demo
 *
 * Peripherals tested:
 *   - GPIO Output: User LED (PA5 - Active Low)
 *   - GPIO Input: User Button SW0 (PA11 - Active Low with Pull-Up)
 *   - UART: Serial console on UART0 (0x400E0800) and USART1 (0x40028000)
 *   - PWM: PWM0 Channel 0 (0x40020000) with dynamic duty cycle adjustment
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include <stdint.h>
#include <stdbool.h>

/* =========================================================================
 * Hardware Register Addresses
 * ========================================================================= */
#define PMC_BASE       0x400E0600
#define PMC_PCER0      (*(volatile uint32_t *)(PMC_BASE + 0x10))

#define WDT_BASE       0x400E1850
#define WDT_MR         (*(volatile uint32_t *)(WDT_BASE + 0x04))

#define PIOA_BASE      0x400E0E00
#define PIOA_PER       (*(volatile uint32_t *)(PIOA_BASE + 0x00))
#define PIOA_OER       (*(volatile uint32_t *)(PIOA_BASE + 0x10))
#define PIOA_ODR       (*(volatile uint32_t *)(PIOA_BASE + 0x14))
#define PIOA_SODR      (*(volatile uint32_t *)(PIOA_BASE + 0x30))
#define PIOA_CODR      (*(volatile uint32_t *)(PIOA_BASE + 0x34))
#define PIOA_ODSR      (*(volatile uint32_t *)(PIOA_BASE + 0x38))
#define PIOA_PDSR      (*(volatile uint32_t *)(PIOA_BASE + 0x3C))
#define PIOA_PUER      (*(volatile uint32_t *)(PIOA_BASE + 0x64))

#define LED_PIN        (1U << 5)   /* PA5: Active Low User LED */
#define BUTTON_PIN     (1U << 11)  /* PA11: Active Low User Button SW0 */

/* UART0 Registers (0x400E0800) */
#define UART0_BASE     0x400E0800
#define UART0_CR       (*(volatile uint32_t *)(UART0_BASE + 0x00))
#define UART0_MR       (*(volatile uint32_t *)(UART0_BASE + 0x04))
#define UART0_CSR      (*(volatile uint32_t *)(UART0_BASE + 0x14))
#define UART0_RHR      (*(volatile uint32_t *)(UART0_BASE + 0x18))
#define UART0_THR      (*(volatile uint32_t *)(UART0_BASE + 0x1C))
#define UART0_BRGR     (*(volatile uint32_t *)(UART0_BASE + 0x20))

/* USART1 Registers (0x40028000) */
#define USART1_BASE    0x40028000
#define USART1_CR      (*(volatile uint32_t *)(USART1_BASE + 0x00))
#define USART1_MR      (*(volatile uint32_t *)(USART1_BASE + 0x04))
#define USART1_CSR     (*(volatile uint32_t *)(USART1_BASE + 0x14))
#define USART1_RHR     (*(volatile uint32_t *)(USART1_BASE + 0x18))
#define USART1_THR     (*(volatile uint32_t *)(USART1_BASE + 0x1C))
#define USART1_BRGR    (*(volatile uint32_t *)(USART1_BASE + 0x20))

#define US_CR_RXEN     (1U << 4)
#define US_CR_TXEN     (1U << 6)
#define US_CSR_RXRDY   (1U << 0)
#define US_CSR_TXRDY   (1U << 1)

/* PWM0 Registers (0x40020000) */
#define PWM0_BASE      0x40020000
#define PWM0_CLK       (*(volatile uint32_t *)(PWM0_BASE + 0x00))
#define PWM0_ENA       (*(volatile uint32_t *)(PWM0_BASE + 0x04))
#define PWM0_DIS       (*(volatile uint32_t *)(PWM0_BASE + 0x08))
#define PWM0_SR        (*(volatile uint32_t *)(PWM0_BASE + 0x0C))
#define PWM0_CMR0      (*(volatile uint32_t *)(PWM0_BASE + 0x200))
#define PWM0_CDTY0     (*(volatile uint32_t *)(PWM0_BASE + 0x204))
#define PWM0_CPRD0     (*(volatile uint32_t *)(PWM0_BASE + 0x20C))

/* =========================================================================
 * Helper Functions
 * ========================================================================= */
static void delay_cycles(volatile uint32_t count)
{
    while (count--) {
        __asm__ volatile ("nop");
    }
}

/* Transmit character to both UART0 and USART1 */
static void uart_putc(char c)
{
    while (!(UART0_CSR & US_CSR_TXRDY));
    UART0_THR = (uint8_t)c;

    while (!(USART1_CSR & US_CSR_TXRDY));
    USART1_THR = (uint8_t)c;
}

static void uart_puts(const char *str)
{
    while (*str) {
        if (*str == '\n') {
            uart_putc('\r');
        }
        uart_putc(*str++);
    }
}

static bool uart_has_rx(void)
{
    return (UART0_CSR & US_CSR_RXRDY) || (USART1_CSR & US_CSR_RXRDY);
}

static char uart_getc(void)
{
    if (UART0_CSR & US_CSR_RXRDY) {
        return (char)(UART0_RHR & 0xFF);
    }
    if (USART1_CSR & US_CSR_RXRDY) {
        return (char)(USART1_RHR & 0xFF);
    }
    return 0;
}

static void uart_print_uint(uint32_t num)
{
    char buf[12];
    int i = 0;
    if (num == 0) {
        uart_putc('0');
        return;
    }
    while (num > 0) {
        buf[i++] = (num % 10) + '0';
        num /= 10;
    }
    while (i > 0) {
        uart_putc(buf[--i]);
    }
}

/* =========================================================================
 * Main Application
 * ========================================================================= */
int main(void)
{
    /* 1. Disable Watchdog */
    WDT_MR = (1U << 15); /* WDDIS = 1 */

    /* 2. Enable Peripheral Clocks in PMC */
    /* PID 7: UART0, PID 10: PIOA, PID 14: USART1, PID 31: PWM0 */
    PMC_PCER0 = (1U << 7) | (1U << 10) | (1U << 14) | (1U << 31);

    /* 3. Initialize UART0 & USART1 (115200 baud, 8N1) */
    UART0_CR = US_CR_RXEN | US_CR_TXEN;
    UART0_MR = 0x0800; /* Normal mode, no parity */
    UART0_BRGR = 162;  /* CD for ~115200 at 300MHz/16 */

    USART1_CR = US_CR_RXEN | US_CR_TXEN;
    USART1_MR = 0x0800;
    USART1_BRGR = 162;

    /* 4. Initialize PIOA: PA5 (LED) Out, PA11 (SW0 Button) In with Pull-Up */
    PIOA_PER  = LED_PIN | BUTTON_PIN;
    PIOA_OER  = LED_PIN;     /* PA5 Output */
    PIOA_ODR  = BUTTON_PIN;  /* PA11 Input */
    PIOA_PUER = BUTTON_PIN;  /* Enable internal pull-up on button */
    PIOA_SODR = LED_PIN;     /* Turn LED OFF initially (Active Low) */

    /* 5. Initialize PWM0 Channel 0 */
    PWM0_CLK   = 0x00000001; /* Prescaler DIVA = 1 */
    PWM0_CMR0  = 0;          /* CLKA, left-aligned */
    PWM0_CPRD0 = 1000;       /* Period = 1000 ticks */
    PWM0_CDTY0 = 250;        /* 25% Duty Cycle initially */
    PWM0_ENA   = (1U << 0);  /* Enable Channel 0 */

    /* Print Welcome Banner */
    uart_puts("\n===================================================\n");
    uart_puts("   Microchip ATSAME70Q21B Simulation Demo Suite     \n");
    uart_puts("   Core: ARM Cortex-M7 @ 300MHz                     \n");
    uart_puts("   Simulators: QEMU & Renode Supported              \n");
    uart_puts("===================================================\n");
    uart_puts("[INFO] System initialized successfully.\n");
    uart_puts("[INFO] PIOA Configured: PA5 (LED Output), PA11 (Button Input)\n");
    uart_puts("[INFO] PWM0 Channel 0 Active: Period=1000, Duty=250 (25%)\n");
    uart_puts("[INFO] Commands available via UART:\n");
    uart_puts("       'h' -> Print Help Menu\n");
    uart_puts("       't' -> Toggle LED manually\n");
    uart_puts("       '+' -> Increase PWM Duty (+25%)\n");
    uart_puts("       '-' -> Decrease PWM Duty (-25%)\n");
    uart_puts("       'b' -> Simulate User Button SW0 press\n");
    uart_puts("===================================================\n\n");

    uint32_t duty_step = 250;
    uint32_t current_duty = 250;
    bool last_btn_pressed = false;
    uint32_t loop_counter = 0;
    bool led_state = false;

    while (1) {
        /* Check Serial Input */
        if (uart_has_rx()) {
            char cmd = uart_getc();
            uart_puts("\n[UART-RX] Command Received: '");
            uart_putc(cmd);
            uart_puts("'\n");

            if (cmd == 'h' || cmd == 'H') {
                uart_puts("Available Commands: 't'=toggle LED, '+'=duty up, '-'=duty down, 'b'=button press\n");
            } else if (cmd == 't' || cmd == 'T') {
                led_state = !led_state;
                if (led_state) {
                    PIOA_CODR = LED_PIN; /* Active Low: ON */
                    uart_puts("[LED] User LED PA5 -> ON\n");
                } else {
                    PIOA_SODR = LED_PIN; /* Active Low: OFF */
                    uart_puts("[LED] User LED PA5 -> OFF\n");
                }
            } else if (cmd == '+' || cmd == 'b' || cmd == 'B') {
                current_duty += duty_step;
                if (current_duty > 1000) {
                    current_duty = 250;
                }
                PWM0_CDTY0 = current_duty;
                uart_puts("[PWM0] Duty Cycle updated to: ");
                uart_print_uint(current_duty / 10);
                uart_puts("% (");
                uart_print_uint(current_duty);
                uart_puts("/1000)\n");
            } else if (cmd == '-') {
                if (current_duty > 250) {
                    current_duty -= duty_step;
                } else {
                    current_duty = 1000;
                }
                PWM0_CDTY0 = current_duty;
                uart_puts("[PWM0] Duty Cycle updated to: ");
                uart_print_uint(current_duty / 10);
                uart_puts("% (");
                uart_print_uint(current_duty);
                uart_puts("/1000)\n");
            }
        }

        /* Check Physical Button SW0 (PA11 is active-low: 0 = pressed) */
        bool btn_pressed = ((PIOA_PDSR & BUTTON_PIN) == 0);
        if (btn_pressed && !last_btn_pressed) {
            uart_puts("\n[BUTTON] SW0 (PA11) PRESSED! Cycling PWM Duty...\n");
            current_duty += duty_step;
            if (current_duty > 1000) {
                current_duty = 250;
            }
            PWM0_CDTY0 = current_duty;
            uart_puts("[PWM0] New Duty Cycle: ");
            uart_print_uint(current_duty / 10);
            uart_puts("%\n");
        } else if (!btn_pressed && last_btn_pressed) {
            uart_puts("[BUTTON] SW0 (PA11) RELEASED.\n");
        }
        last_btn_pressed = btn_pressed;

        /* Periodic LED toggle based on loop count */
        loop_counter++;
        if (loop_counter % 50000 == 0) {
            led_state = !led_state;
            if (led_state) {
                PIOA_CODR = LED_PIN; /* LED ON */
            } else {
                PIOA_SODR = LED_PIN; /* LED OFF */
            }
        }

        delay_cycles(100);
    }

    return 0;
}
