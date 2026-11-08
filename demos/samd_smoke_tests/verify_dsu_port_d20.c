#include <stdint.h>

#define DSU_DID       (*(volatile uint32_t *)(0x41002018))
#define PORTA_DIRSET  (*(volatile uint32_t *)(0x41004408))
#define PORTA_OUTSET  (*(volatile uint32_t *)(0x41004418))
#define PORTA_IN      (*(volatile uint32_t *)(0x41004420))

#define SERCOM0_CTRLA (*(volatile uint32_t *)(0x42000800))
#define SERCOM0_CTRLB (*(volatile uint32_t *)(0x42000804))
#define SERCOM0_DATA  (*(volatile uint32_t *)(0x42000818))

void sercom0_puts(const char *s) {
    while (*s) {
        SERCOM0_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    SERCOM0_CTRLA = (1 << 1); /* ENABLE */
    SERCOM0_CTRLB = (1 << 16); /* TXEN */

    uint32_t did = DSU_DID;
    PORTA_DIRSET = (1 << 14); /* Pin 14 output */
    PORTA_OUTSET = (1 << 14); /* Pin 14 HIGH */
    uint32_t port_in = PORTA_IN;

    if (did == 0x10001400 && (port_in & (1 << 14))) {
        sercom0_puts("\r\n[VERIFICATION PASS] ATSAMD20E18A DSU DID (0x10001400) & PORTA Pin 14 Verified OK!\r\n");
    } else {
        sercom0_puts("\r\n[FAIL] DSU DID or PORT mismatch!\r\n");
    }

    while (1) { __asm__ volatile("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20008000,
    Reset_Handler,
};
