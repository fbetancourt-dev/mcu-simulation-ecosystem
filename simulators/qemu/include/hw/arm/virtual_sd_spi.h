/*
 * Shared Virtual SD-over-SPI Card Responder (MMC/SD SPI Mode)
 *
 * Implements CMD0, CMD8, CMD55, ACMD41, CMD58, CMD17 (Read Single Block),
 * and CMD24 (Write Single Block) backed by an in-memory 16-sector (8 KB)
 * FAT32-formatted volume (valid BPB + 0x55AA signature at LBA 0).
 *
 * Activates upon receiving the authentic 6-byte CMD0 frame
 * (0x40, 0x00, 0x00, 0x00, 0x00, 0x95) so unrelated SPI loopback tests
 * remain completely unaffected.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_VIRTUAL_SD_SPI_H
#define HW_ARM_VIRTUAL_SD_SPI_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef struct VirtualSdSpiState {
    bool initialized;
    bool active;
    bool app_cmd;
    bool receiving_data;
    uint8_t cmd_buf[6];
    uint8_t cmd_idx;
    uint8_t resp_buf[520];
    uint16_t resp_len;
    uint16_t resp_idx;
    uint32_t write_lba;
    uint16_t rx_idx;
    uint8_t write_buf[515];
    uint8_t sectors[16][512];
} VirtualSdSpiState;

static inline void virtual_sd_spi_init(VirtualSdSpiState *sd)
{
    if (sd->initialized) {
        return;
    }
    memset(sd, 0, sizeof(*sd));
    sd->initialized = true;

    /* Valid FAT32 BPB at LBA 0 */
    uint8_t *bpb = sd->sectors[0];
    bpb[0] = 0xEB; bpb[1] = 0x58; bpb[2] = 0x90; /* BS_jmpBoot */
    memcpy(&bpb[3], "MSDOS5.0", 8);             /* BS_OEMName */
    bpb[11] = 0x00; bpb[12] = 0x02;             /* BPB_BytsPerSec = 512 */
    bpb[13] = 0x08;                             /* BPB_SecPerClus = 8 */
    bpb[14] = 0x20; bpb[15] = 0x00;             /* BPB_RsvdSecCnt = 32 */
    bpb[16] = 0x02;                             /* BPB_NumFATs = 2 */
    bpb[21] = 0xF8;                             /* BPB_Media = 0xF8 */
    bpb[32] = 0x00; bpb[33] = 0x00; bpb[34] = 0x10; bpb[35] = 0x00; /* TotSec32 */
    bpb[36] = 0x00; bpb[37] = 0x02;             /* BPB_FATSz32 = 512 */
    bpb[44] = 0x02;                             /* BPB_RootClus = 2 */
    bpb[48] = 0x01;                             /* BPB_FSInfo = 1 */
    bpb[50] = 0x06;                             /* BPB_BkBootSec = 6 */
    memcpy(&bpb[82], "FAT32   ", 8);            /* BS_FilSysType */
    bpb[510] = 0x55;
    bpb[511] = 0xAA;                            /* Boot signature 0x55AA */
}

static inline bool virtual_sd_spi_is_active(VirtualSdSpiState *sd)
{
    return sd->active;
}

static inline uint8_t virtual_sd_spi_transfer(VirtualSdSpiState *sd, uint8_t tx,
                                              bool *handled)
{
    virtual_sd_spi_init(sd);

    if (handled) {
        *handled = false;
    }

    /* Detect authentic 6-byte CMD0 sequence to arm the virtual SD card */
    if (!sd->active) {
        if (sd->cmd_idx == 0 && tx == 0x40) {
            sd->cmd_buf[sd->cmd_idx++] = tx;
            return 0xFF;
        } else if (sd->cmd_idx > 0 && sd->cmd_idx < 6) {
            sd->cmd_buf[sd->cmd_idx++] = tx;
            if (sd->cmd_idx == 6) {
                if (sd->cmd_buf[1] == 0x00 && sd->cmd_buf[2] == 0x00 &&
                    sd->cmd_buf[3] == 0x00 && sd->cmd_buf[4] == 0x00 &&
                    sd->cmd_buf[5] == 0x95) {
                    sd->active = true;
                    sd->cmd_idx = 0;
                    sd->app_cmd = false;
                    sd->resp_buf[0] = 0xFF;
                    sd->resp_buf[1] = 0x01; /* R1: In Idle State */
                    sd->resp_len = 2;
                    sd->resp_idx = 0;
                    if (handled) {
                        *handled = true;
                    }
                    return 0xFF;
                }
                sd->cmd_idx = 0;
            }
            return 0xFF;
        } else {
            sd->cmd_idx = 0;
            return 0xFF;
        }
    }

    if (handled) {
        *handled = true;
    }

    /* Data write phase (CMD24) */
    if (sd->receiving_data) {
        if (sd->rx_idx == 0) {
            if (tx == 0xFE) {
                sd->write_buf[sd->rx_idx++] = tx;
            }
            return 0xFF;
        }
        sd->write_buf[sd->rx_idx++] = tx;
        if (sd->rx_idx == 515) {
            memcpy(sd->sectors[sd->write_lba & 15], &sd->write_buf[1], 512);
            sd->receiving_data = false;
            sd->rx_idx = 0;
            sd->resp_buf[0] = 0x05; /* Data Accepted */
            sd->resp_buf[1] = 0xFF;
            sd->resp_len = 2;
            sd->resp_idx = 0;
        }
        return 0xFF;
    }

    /* Pending response bytes */
    if (sd->resp_idx < sd->resp_len) {
        return sd->resp_buf[sd->resp_idx++];
    }

    /* Command accumulation */
    if (sd->cmd_idx == 0) {
        if ((tx & 0xC0) == 0x40) {
            sd->cmd_buf[sd->cmd_idx++] = tx;
        }
        return 0xFF;
    }

    sd->cmd_buf[sd->cmd_idx++] = tx;
    if (sd->cmd_idx < 6) {
        return 0xFF;
    }

    sd->cmd_idx = 0;
    uint8_t cmd = sd->cmd_buf[0] & 0x3F;
    uint32_t arg = ((uint32_t)sd->cmd_buf[1] << 24) |
                   ((uint32_t)sd->cmd_buf[2] << 16) |
                   ((uint32_t)sd->cmd_buf[3] << 8) |
                   (uint32_t)sd->cmd_buf[4];

    if (sd->app_cmd && cmd == 41) { /* ACMD41: SD_SEND_OP_COND */
        sd->app_cmd = false;
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x00; /* Ready (not idle) */
        sd->resp_len = 2;
        sd->resp_idx = 0;
        return 0xFF;
    }
    sd->app_cmd = false;

    switch (cmd) {
    case 0: /* CMD0 */
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x01;
        sd->resp_len = 2;
        break;
    case 8: /* CMD8: SEND_IF_COND */
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x01;
        sd->resp_buf[2] = (uint8_t)(arg >> 24);
        sd->resp_buf[3] = (uint8_t)(arg >> 16);
        sd->resp_buf[4] = (uint8_t)(arg >> 8);
        sd->resp_buf[5] = (uint8_t)arg;
        sd->resp_len = 6;
        break;
    case 55: /* CMD55: APP_CMD */
        sd->app_cmd = true;
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x01;
        sd->resp_len = 2;
        break;
    case 58: /* CMD58: READ_OCR (CCS=1 SDHC) */
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x00;
        sd->resp_buf[2] = 0x40;
        sd->resp_buf[3] = 0xFF;
        sd->resp_buf[4] = 0x80;
        sd->resp_buf[5] = 0x00;
        sd->resp_len = 6;
        break;
    case 17: /* CMD17: READ_SINGLE_BLOCK */
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x00; /* R1 OK */
        sd->resp_buf[2] = 0xFE; /* Start Block Token */
        memcpy(&sd->resp_buf[3], sd->sectors[arg & 15], 512);
        sd->resp_buf[515] = 0xFF;
        sd->resp_buf[516] = 0xFF;
        sd->resp_len = 517;
        break;
    case 24: /* CMD24: WRITE_SINGLE_BLOCK */
        sd->write_lba = arg;
        sd->receiving_data = true;
        sd->rx_idx = 0;
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x00;
        sd->resp_len = 2;
        break;
    default:
        sd->resp_buf[0] = 0xFF;
        sd->resp_buf[1] = 0x04; /* Illegal Command */
        sd->resp_len = 2;
        break;
    }
    sd->resp_idx = 0;
    return 0xFF;
}

#endif
