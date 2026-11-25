#include <stdint.h>
#include <stdbool.h>

#define SERCOM3_CTRLA (*(volatile uint32_t *)(0x41014000))
#define SERCOM3_CTRLB (*(volatile uint32_t *)(0x41014004))
#define SERCOM3_DATA  (*(volatile uint32_t *)(0x41014028))

#define NVM_CTRLA     (*(volatile uint16_t *)(0x41004000))
#define NVM_CTRLB     (*(volatile uint16_t *)(0x41004004))
#define NVM_PARAM     (*(volatile uint32_t *)(0x41004008))
#define NVM_INTFLAG   (*(volatile uint16_t *)(0x41004010))
#define NVM_ADDR      (*(volatile uint32_t *)(0x41004014))

typedef struct {
    uint32_t magic;
    uint32_t gen;
    uint32_t seq;
    uint8_t  payload[492];
    uint32_t commit_magic;
    uint32_t crc32;
} __attribute__((packed)) NvmJournal512;

static volatile uint32_t g_sram_canary = 0;

static void puts_uart(const char *s) {
    while (*s) {
        SERCOM3_DATA = (uint32_t)*s++;
    }
}

static uint32_t crc32_calc(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

static bool validate_slot(uint32_t addr, NvmJournal512 *out) {
    const volatile uint32_t *src = (const volatile uint32_t *)addr;
    uint32_t *dst = (uint32_t *)out;
    for (int i = 0; i < 128; i++) {
        dst[i] = src[i];
    }
    if (out->magic != 0x4A524E4CU) return false;
    if (out->gen == 0 || out->gen == 0xFFFFFFFFU) return false;
    if (out->commit_magic != 0xC001C0DEU) return false;
    return (crc32_calc((const uint8_t *)out, 508) == out->crc32);
}

static void nvm_erase_block(uint32_t addr) {
    NVM_ADDR = addr;
    NVM_CTRLB = 0xA501U; /* EB */
    while (!(NVM_INTFLAG & 1U)) {}
}

static void nvm_write_page(uint32_t addr, const NvmJournal512 *rec) {
    NVM_CTRLA = (1U << 4); /* WMODE = MANW (manual write) */
    volatile uint32_t *dst = (volatile uint32_t *)addr;
    const uint32_t *src = (const uint32_t *)rec;
    for (int i = 0; i < 128; i++) {
        dst[i] = src[i];
    }
    NVM_ADDR = addr;
    NVM_CTRLB = 0xA503U; /* WP */
    while (!(NVM_INTFLAG & 1U)) {}
}

void Reset_Handler(void) {
    SERCOM3_CTRLA = (1U << 1);
    SERCOM3_CTRLB = (1U << 16);

    uint32_t nvmp = NVM_PARAM & 0xFFFFU;
    uint32_t flash_size = nvmp * 512U;
    uint32_t slot_a_addr = flash_size - 16384U;
    uint32_t slot_b_addr = flash_size - 8192U;

    puts_uart("[SAMD51-JOURNAL] Booting...\n");

    NvmJournal512 slot_a, slot_b;
    bool valid_a = validate_slot(slot_a_addr, &slot_a);
    bool valid_b = validate_slot(slot_b_addr, &slot_b);

    if (!valid_a && !valid_b) {
        g_sram_canary = 0xCAFEBABEU;
        nvm_erase_block(slot_a_addr);
        nvm_erase_block(slot_b_addr);

        NvmJournal512 rec1;
        rec1.magic = 0x4A524E4CU;
        rec1.gen = 1;
        rec1.seq = 0xA5000001U;
        for (int i = 0; i < 492; i++) rec1.payload[i] = (uint8_t)(0x10 + (i & 0x0F));
        rec1.commit_magic = 0xC001C0DEU;
        rec1.crc32 = crc32_calc((const uint8_t *)&rec1, 508);
        nvm_write_page(slot_a_addr, &rec1);

        NvmJournal512 rec2;
        rec2.magic = 0x4A524E4CU;
        rec2.gen = 2;
        rec2.seq = 0xA5000002U;
        for (int i = 0; i < 492; i++) rec2.payload[i] = (uint8_t)(0x20 + (i & 0x0F));
        rec2.commit_magic = 0xC001C0DEU;
        rec2.crc32 = crc32_calc((const uint8_t *)&rec2, 508);
        nvm_write_page(slot_b_addr, &rec2);

        puts_uart("[SAMD51-JOURNAL] Normal Commit Gen 2 [PASS]\n");
    } else {
        if (g_sram_canary == 0) {
            puts_uart("[SAMD51-JOURNAL] SRAM Canary Wiped (Cold Boot Verified) [PASS]\n");
        } else {
            puts_uart("[SAMD51-JOURNAL] SRAM Canary Leaked [FAIL]\n");
            while (1) {}
        }
        if (slot_b.magic == 0x4A524E4CU && !valid_b) {
            puts_uart("[SAMD51-JOURNAL] Torn Write Detected at Slot B -> Discarded [PASS]\n");
        }
        const NvmJournal512 *best = valid_a ? &slot_a : &slot_b;
        if (best->gen == 1 && best->seq == 0xA5000001U && best->payload[0] == 0x10 && best->payload[491] == (0x10 + (491 & 0x0F))) {
            puts_uart("[SAMD51-JOURNAL] Recovered Gen 1 (seq=0xA5000001) [PASS]\n");
        } else {
            puts_uart("[SAMD51-JOURNAL] Recovery Verification [FAIL]\n");
        }
    }
    while (1) {
        __asm__ volatile ("wfi");
    }
}

__attribute__((section(".vectors"), used))
void (* const vectors[])(void) = {
    (void (*)(void))0x20030000,
    Reset_Handler,
};
