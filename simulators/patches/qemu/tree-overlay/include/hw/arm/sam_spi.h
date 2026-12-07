/*
 * Microchip SAME70 Standard SPI Controller Header for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_SAM_SPI_H
#define HW_SAM_SPI_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_SPI "sam-spi"
OBJECT_DECLARE_SIMPLE_TYPE(SamSpiState, SAM_SPI)

typedef enum {
    SAM_SPI_DEV_NONE = 0,
    SAM_SPI_DEV_W25Q128JV,   /* CS0: 16 MB Winbond SPI NOR Flash (EF 40 18) */
    SAM_SPI_DEV_SST26VF064B, /* CS1:  8 MB Microchip SPI NOR Flash (BF 26 43) */
    SAM_SPI_DEV_23LC1024,    /* CS2: 128 KB Microchip SPI Serial SRAM */
    SAM_SPI_DEV_APS6404L     /* CS3:  8 MB AP Memory SPI/QSPI PSRAM (0D 5D) */
} SamSpiMemType;

typedef struct {
    SamSpiMemType type;
    uint8_t *mem;
    uint32_t size;
    uint8_t cmd;
    uint8_t state;      /* 0=idle/cmd, 1..3=addr/dummy, 4=dummy, 5=data/id */
    uint32_t addr;
    uint32_t pos;
    uint8_t status;     /* SR1 (WEL=bit1) */
    uint8_t status2;    /* SR2 / SST26 CR */
    uint8_t status3;    /* SR3 */
    uint8_t mode_reg;   /* 23LC1024 mode reg (0x00 Byte, 0x40 Seq, 0x80 Page) */
    bool deep_pd;       /* W25Q128JV Deep Power-Down */
    bool reset_en;      /* APS6404L 0x66->0x99 Reset Enable */
} SamSpiMemSlot;

struct SamSpiState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t mr;
    uint32_t rdr;
    uint32_t sr;
    uint32_t imr;
    uint32_t csr[4];
    uint32_t wpmr;
    uint32_t wpsr;
    int active_cs;
    SamSpiMemSlot slots[4];
};

#endif
