#include <stdint.h>

#define DSU_DID       (*(volatile uint32_t *)(0x41002018))
#define PORTC_DIRSET  (*(volatile uint32_t *)(0x41008108)) /* Port C offset 0x100 */
#define PORTC_OUTSET  (*(volatile uint32_t *)(0x41008118))
#define PORTC_IN      (*(volatile uint32_t *)(0x41008120))

#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

void sercom3_puts(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

void Reset_Handler(void) {
    SERCOM3_CTRLA = (1 << 1); /* ENABLE */
    SERCOM3_CTRLB = (1 << 16); /* TXEN */

    uint32_t did = DSU_DID;
    PORTC_DIRSET = (1 << 18); /* Pin 18 on Port C (128-pin P-package only) */
    PORTC_OUTSET = (1 << 18); /* Pin 18 HIGH */
    uint32_t port_in = PORTC_IN;

    if (did == 0x60060005 && (port_in & (1 << 18))) {
        sercom3_puts("\r\n[VERIFICATION PASS] ATSAMD51P19A DSU DID (0x60060005) & PORTC Pin 18 (128-pin package) Verified OK!\r\n");
    } else {
        sercom3_puts("\r\n[FAIL] DSU DID or PORT mismatch!\r\n");
    }

    while (1) { __asm__ volatile("wfi"); }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000,
    Reset_Handler,
};
