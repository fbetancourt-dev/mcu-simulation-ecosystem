/*
 * Microchip SAMD NVMCTRL (Flash Memory Controller) QEMU Model
 *
 * Implements:
 * - NVMCTRL v1 (ATSAMD20): 256KB, 64-byte pages, 256-byte rows, 16 regions, CTRLA cmd
 * - NVMCTRL v2 (ATSAMD51): 512KB, 512-byte pages, 8KB blocks, 32 regions, CTRLB cmd
 *
 * Silicon Invariants Enforced:
 * 1. CMDEX 0xA5 key enforcement (silent no-op if mismatch per DeepSeek R1 audit)
 * 2. Address scaling: SAMD20 ADDR is halfwords (addr << 1), SAMD51 ADDR is direct bytes
 * 3. Region locking: writes/erases to locked regions rejected with LOCKE assertion
 * 4. Page Buffer: write loads buffer (STATUS.LOAD = 1), WP commits to flash and clears LOAD
 * 5. W1C semantics on INTFLAG registers
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_nvmctrl.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static inline uint32_t samd_nvmctrl_get_region_size(SAMDNVMCtrlState *s)
{
    uint32_t num_regions = (s->version == SAMD_NVMCTRL_VERSION_V1) ? 16 : 32;
    return s->flash_size ? (s->flash_size / num_regions) : 0x4000;
}

static void samd_nvmctrl_update_irq(SAMDNVMCtrlState *s)
{
    bool level = ((s->intflag & s->inten) != 0);
    qemu_set_irq(s->irq, level);
}

static uint32_t samd_nvmctrl_get_effective_addr(SAMDNVMCtrlState *s)
{
    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        /* SAMD20 ADDR is in 16-bit half-words */
        return (s->addr << 1) & (s->flash_size - 1);
    }
    /* SAMD51 ADDR is direct byte address */
    return s->addr & (s->flash_size - 1);
}

static bool samd_nvmctrl_is_region_locked(SAMDNVMCtrlState *s, uint32_t byte_addr)
{
    uint32_t reg_size = samd_nvmctrl_get_region_size(s);
    unsigned region = reg_size ? (byte_addr / reg_size) : 0;
    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        if (region >= 16) return false;
        /* bit = 0 means locked, bit = 1 means unlocked */
        return (s->lock_or_runlock & (1U << region)) == 0;
    } else {
        if (region >= 32) return false;
        /* bit = 0 means locked, bit = 1 means unlocked */
        return (s->lock_or_runlock & (1U << region)) == 0;
    }
}

static void samd_nvmctrl_persist_region(SAMDNVMCtrlState *s)
{
    if (!s->backing_path || !s->flash_data || s->flash_size < s->backing_size) {
        return;
    }
    uint32_t base = s->flash_size - s->backing_size;
    int fd = open(s->backing_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        ssize_t w = write(fd, s->flash_data + base, s->backing_size);
        (void)w;
        fsync(fd);
        close(fd);
    }
}

static void samd_nvmctrl_load_region(SAMDNVMCtrlState *s)
{
    if (!s->backing_path || !s->flash_data || s->flash_size < s->backing_size) {
        return;
    }
    uint32_t base = s->flash_size - s->backing_size;
    int fd = open(s->backing_path, O_RDONLY);
    if (fd >= 0) {
        ssize_t r = read(fd, s->flash_data + base, s->backing_size);
        (void)r;
        close(fd);
    }
}

static void samd_nvmctrl_maybe_power_cut(SAMDNVMCtrlState *s, uint32_t page_base, uint32_t page_len)
{
    s->write_op_count++;
    if (s->fault_on_write_n > 0 && s->write_op_count == s->fault_on_write_n) {
        uint32_t tear_len = s->fault_tear_bytes;
        if (tear_len == 0 || tear_len >= page_len) {
            tear_len = page_len / 4;
            if (tear_len == 0) {
                tear_len = 16;
            }
        }
        if (s->flash_data && page_base + page_len <= s->flash_size) {
            for (unsigned i = 0; i < tear_len; i++) {
                s->flash_data[page_base + i] &= s->page_buffer[i];
            }
        }
        samd_nvmctrl_persist_region(s);
        fprintf(stderr, "[SAMD-NVM-POWER-CUT] Injected torn write at 0x%08x (%u/%u bytes) on write #%u\n",
                page_base, tear_len, page_len, s->write_op_count);
        fflush(stderr);
        _exit(0);
    }
}

static void samd_nvmctrl_execute_cmd(SAMDNVMCtrlState *s, uint8_t cmd)
{
    uint32_t eff_addr = samd_nvmctrl_get_effective_addr(s);
    uint32_t reg_size = samd_nvmctrl_get_region_size(s);

    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        switch (cmd) {
        case 0x02: { /* ER: Erase Row (256 bytes) */
            if (samd_nvmctrl_is_region_locked(s, eff_addr)) {
                s->status |= (1U << 3); /* LOCKE */
                s->intflag |= (1U << 1); /* ERROR */
                break;
            }
            uint32_t row_base = eff_addr & ~(256U - 1);
            if (s->flash_data && row_base + 256 <= s->flash_size) {
                memset(s->flash_data + row_base, 0xFF, 256);
                samd_nvmctrl_persist_region(s);
            }
            s->intflag |= (1U << 0); /* READY */
            break;
        }
        case 0x04: { /* WP: Write Page (64 bytes) */
            if (samd_nvmctrl_is_region_locked(s, eff_addr)) {
                s->status |= (1U << 3); /* LOCKE */
                s->intflag |= (1U << 1); /* ERROR */
                break;
            }
            uint32_t page_base = eff_addr & ~(64U - 1);
            samd_nvmctrl_maybe_power_cut(s, page_base, 64);
            if (s->flash_data && page_base + 64 <= s->flash_size) {
                /* Silicon Flash physics: NOR write is bitwise AND (1 -> 0) */
                for (unsigned i = 0; i < 64; i++) {
                    s->flash_data[page_base + i] &= s->page_buffer[i];
                }
                samd_nvmctrl_persist_region(s);
            }
            memset(s->page_buffer, 0xFF, sizeof(s->page_buffer));
            s->buffer_loaded = false;
            s->status &= ~(1U << 1); /* Clear LOAD */
            s->intflag |= (1U << 0); /* READY */
            break;
        }
        case 0x40: { /* LR: Lock Region */
            unsigned region = reg_size ? (eff_addr / reg_size) : 0;
            if (region < 16) {
                s->lock_or_runlock &= ~(1U << region); /* Lock region */
            }
            s->intflag |= (1U << 0); /* READY */
            break;
        }
        case 0x41: { /* UR: Unlock Region */
            unsigned region = reg_size ? (eff_addr / reg_size) : 0;
            if (region < 16) {
                s->lock_or_runlock |= (1U << region); /* Unlock region */
            }
            s->intflag |= (1U << 0); /* READY */
            break;
        }
        case 0x44: { /* PBC: Page Buffer Clear */
            memset(s->page_buffer, 0xFF, sizeof(s->page_buffer));
            s->buffer_loaded = false;
            s->status &= ~(1U << 1); /* Clear LOAD */
            s->intflag |= (1U << 0); /* READY */
            break;
        }
        default:
            s->status |= (1U << 2); /* PROGE */
            s->intflag |= (1U << 1); /* ERROR */
            break;
        }
    } else {
        /* NVMCTRL v2 (ATSAMD51) */
        switch (cmd) {
        case 0x01: { /* EB: Erase Block (8192 bytes) */
            if (samd_nvmctrl_is_region_locked(s, eff_addr)) {
                s->intflag |= (1U << 3); /* LOCKE */
                break;
            }
            uint32_t block_base = eff_addr & ~(8192U - 1);
            if (s->flash_data && block_base + 8192 <= s->flash_size) {
                memset(s->flash_data + block_base, 0xFF, 8192);
                samd_nvmctrl_persist_region(s);
            }
            s->intflag |= (1U << 0); /* DONE */
            break;
        }
        case 0x03: { /* WP: Write Page (512 bytes) */
            if (samd_nvmctrl_is_region_locked(s, eff_addr)) {
                s->intflag |= (1U << 3); /* LOCKE */
                break;
            }
            uint32_t page_base = eff_addr & ~(512U - 1);
            samd_nvmctrl_maybe_power_cut(s, page_base, 512);
            if (s->flash_data && page_base + 512 <= s->flash_size) {
                /* Silicon Flash physics: NOR write is bitwise AND (1 -> 0) */
                for (unsigned i = 0; i < 512; i++) {
                    s->flash_data[page_base + i] &= s->page_buffer[i];
                }
                samd_nvmctrl_persist_region(s);
            }
            memset(s->page_buffer, 0xFF, sizeof(s->page_buffer));
            s->buffer_loaded = false;
            s->status &= ~(1U << 2); /* Clear LOAD */
            s->intflag |= (1U << 0); /* DONE */
            break;
        }
        case 0x11: { /* LR: Lock Region */
            unsigned region = reg_size ? (eff_addr / reg_size) : 0;
            if (region < 32) {
                s->lock_or_runlock &= ~(1U << region); /* Lock region */
            }
            s->intflag |= (1U << 0); /* DONE */
            break;
        }
        case 0x12: { /* UR: Unlock Region */
            unsigned region = reg_size ? (eff_addr / reg_size) : 0;
            if (region < 32) {
                s->lock_or_runlock |= (1U << region); /* Unlock region */
            }
            s->intflag |= (1U << 0); /* DONE */
            break;
        }
        case 0x15: { /* PBC: Page Buffer Clear */
            memset(s->page_buffer, 0xFF, sizeof(s->page_buffer));
            s->buffer_loaded = false;
            s->status &= ~(1U << 2); /* Clear LOAD */
            s->intflag |= (1U << 0); /* DONE */
            break;
        }
        default:
            s->intflag |= (1U << 2); /* PROGE */
            break;
        }
    }

    samd_nvmctrl_update_irq(s);
}

void samd_nvmctrl_flash_write(SAMDNVMCtrlState *s, hwaddr offset, uint32_t val, unsigned size)
{
    if (offset >= s->flash_size) {
        return;
    }

    /*
     * Auto-capture ADDR:
     * Silicon automatically latches the address of the AHB write to the page buffer.
     * SAMD20 ADDR is half-words (offset >> 1), SAMD51 is direct byte address.
     */
    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        s->addr = (offset >> 1) & 0x003FFFFFU;
    } else {
        s->addr = offset & 0xFFFFFF;
    }

    /* Compute offset within page */
    uint32_t page_offset = offset % s->page_size;

    /* Write data into page buffer */
    for (unsigned i = 0; i < size; i++) {
        if (page_offset + i < s->page_size) {
            s->page_buffer[page_offset + i] = (val >> (i * 8)) & 0xFF;
        }
    }

    s->buffer_loaded = true;
    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        s->status |= (1U << 1); /* LOAD */

        /*
         * DS60001504 §20.6.3.3: Automatic Page Write mode (CTRLB.MANW = 0).
         * If MANW is 0, writing to the final word of the page buffer
         * triggers an automatic page write (WP) operation.
         */
        if ((s->ctrlb & (1U << 7)) == 0) {
            if (page_offset + size >= s->page_size) {
                samd_nvmctrl_execute_cmd(s, 0x04); /* Automatic WP */
            }
        }
    } else {
        s->status |= (1U << 2); /* LOAD */
    }
}

static uint64_t samd_nvmctrl_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMDNVMCtrlState *s = opaque;

    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        switch (addr) {
        case 0x00: /* CTRLA (16-bit) */
            return s->ctrla;
        case 0x04: /* CTRLB (32-bit) */
            return s->ctrlb;
        case 0x08: /* PARAM (32-bit) */
            return s->param;
        case 0x0C: /* INTENCLR (8-bit per CMSIS) */
            return s->inten & 0x03;
        case 0x10: /* INTENSET (8-bit per CMSIS) */
            return s->inten & 0x03;
        case 0x14: /* INTFLAG (8-bit per CMSIS) */
            return s->intflag & 0x03;
        case 0x18: /* STATUS (16-bit per CMSIS) */
            return s->status;
        case 0x1C: /* ADDR (32-bit, 22-bit halfwords mask 0x3FFFFF per CMSIS) */
            return s->addr & 0x003FFFFFU;
        case 0x20: /* LOCK (16-bit per CMSIS) */
            return s->lock_or_runlock & 0xFFFF;
        default:
            return 0;
        }
    } else {
        /* NVMCTRL v2 (ATSAMD51) */
        switch (addr) {
        case 0x00: /* CTRLA */
            return s->ctrla;
        case 0x04: /* CTRLB (write-only) */
            return 0;
        case 0x08: /* PARAM */
            return s->param;
        case 0x0C: /* INTENCLR */
            return s->inten;
        case 0x0E: /* INTENSET */
            return s->inten;
        case 0x10: /* INTFLAG */
            return s->intflag;
        case 0x12: /* STATUS */
            return s->status;
        case 0x14: /* ADDR */
            return s->addr & 0xFFFFFF;
        case 0x18: /* RUNLOCK */
            return s->lock_or_runlock;
        default:
            return 0;
        }
    }
}

static void samd_nvmctrl_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    SAMDNVMCtrlState *s = opaque;

    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        switch (addr) {
        case 0x00: { /* CTRLA: CMD[6:0] + CMDEX[15:8] */
            uint8_t cmdex = (val >> 8) & 0xFF;
            uint8_t cmd = val & 0x7F;
            if (cmdex == 0xA5) {
                samd_nvmctrl_execute_cmd(s, cmd);
            } else {
                /* DS60001504 §20.8.1: If CMDEX is different from 0xA5, command aborts and PROGE is set */
                s->status |= (1U << 2);  /* PROGE */
                s->intflag |= (1U << 1); /* ERROR */
                samd_nvmctrl_update_irq(s);
            }
            break;
        }
        case 0x04: /* CTRLB */
            s->ctrlb = val & 0x00070B9EU;
            break;
        case 0x08: /* PARAM (Read-only) */
            qemu_log_mask(LOG_GUEST_ERROR, "SAMD NVMCTRL: PARAM is read-only\n");
            break;
        case 0x0C: /* INTENCLR (8-bit per CMSIS) */
            s->inten &= ~(val & 0x03);
            samd_nvmctrl_update_irq(s);
            break;
        case 0x10: /* INTENSET (8-bit per CMSIS) */
            s->inten |= (val & 0x03);
            samd_nvmctrl_update_irq(s);
            break;
        case 0x14: /* INTFLAG (8-bit W1C per CMSIS) */
            s->intflag &= ~(val & 0x03);
            samd_nvmctrl_update_irq(s);
            break;
        case 0x18: /* STATUS (16-bit W1C on error bits per CMSIS) */
            s->status &= ~(val & 0x1C);
            break;
        case 0x1C: /* ADDR (32-bit, 22-bit halfwords mask 0x3FFFFF per CMSIS) */
            s->addr = val & 0x003FFFFFU;
            break;
        case 0x20: /* LOCK (Read-only per §20.8.8 and CMSIS) */
            qemu_log_mask(LOG_GUEST_ERROR, "SAMD NVMCTRL: LOCK is read-only per §20.8.8\n");
            break;
        default:
            break;
        }
    } else {
        /* NVMCTRL v2 (ATSAMD51) */
        switch (addr) {
        case 0x00: /* CTRLA */
            s->ctrla = val & 0xFFFF;
            break;
        case 0x04: { /* CTRLB: CMD[6:0] + CMDEX[15:8] */
            uint8_t cmdex = (val >> 8) & 0xFF;
            uint8_t cmd = val & 0x7F;
            if (cmdex == 0xA5) {
                samd_nvmctrl_execute_cmd(s, cmd);
            } else {
                /*
                 * DS60001507 §25.8.2: If CMDEX != 0xA5, command is rejected
                 * and INTFLAG.PROGE (bit 2) is latched.
                 */
                s->intflag |= (1U << 2); /* PROGE */
                samd_nvmctrl_update_irq(s);
            }
            break;
        }
        case 0x0C: /* INTENCLR */
            s->inten &= ~(val & 0xFFFF);
            samd_nvmctrl_update_irq(s);
            break;
        case 0x0E: /* INTENSET */
            s->inten |= (val & 0xFFFF);
            samd_nvmctrl_update_irq(s);
            break;
        case 0x10: /* INTFLAG (W1C) */
            s->intflag &= ~(val & 0xFFFF);
            samd_nvmctrl_update_irq(s);
            break;
        case 0x12: /* STATUS (Read-only) */
            break;
        case 0x14: /* ADDR */
            s->addr = val & 0xFFFFFF;
            break;
        default:
            break;
        }
    }
}

static const MemoryRegionOps samd_nvmctrl_ops = {
    .read = samd_nvmctrl_read,
    .write = samd_nvmctrl_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_nvmctrl_reset(DeviceState *dev)
{
    SAMDNVMCtrlState *s = SAMD_NVMCTRL(dev);

    memset(s->page_buffer, 0xFF, sizeof(s->page_buffer));
    s->buffer_loaded = false;

    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        s->ctrla = 0x0000;
        s->ctrlb = 0x00000000; /* MANW = 0 (Automatic Page Write default per DS60001504 §20.8.2) */
        s->param = 0x00031000; /* 4096 pages (256KB), PSZ=3 (64B) */
        s->inten = 0x00;
        s->intflag = 0x01; /* READY = 1 */
        s->status = 0x0000;
        s->addr = 0x00000000;
        s->lock_or_runlock = 0xFFFF; /* 16 regions unlocked */
    } else {
        s->ctrla = 0x0004; /* AUTOWS = 1 */
        s->ctrlb = 0x0000;
        s->param = 0x80060000U | ((s->flash_size / 512U) & 0xFFFFU); /* SEE=1, PSZ=6 (512B), dynamic NVMP */
        s->inten = 0x0000;
        s->intflag = 0x0000;
        s->status = 0x0001; /* READY = 1 */
        s->addr = 0x00000000;
        s->lock_or_runlock = 0xFFFFFFFF; /* 32 regions unlocked */
    }

    samd_nvmctrl_load_region(s);
    samd_nvmctrl_update_irq(s);
}

static void samd_nvmctrl_realize(DeviceState *dev, Error **errp)
{
    SAMDNVMCtrlState *s = SAMD_NVMCTRL(dev);

    s->backing_path = getenv("SAMD_NVM_BACKING");
    s->backing_size = 16384; /* Last 16KB reserved for persistent NV journal */
    s->write_op_count = 0;
    const char *env_n = getenv("SAMD_NVM_FAULT_WRITE_N");
    s->fault_on_write_n = env_n ? (uint32_t)strtoul(env_n, NULL, 0) : 0;
    const char *env_tear = getenv("SAMD_NVM_FAULT_TEAR_BYTES");
    s->fault_tear_bytes = env_tear ? (uint32_t)strtoul(env_tear, NULL, 0) : 0;

    if (s->version == SAMD_NVMCTRL_VERSION_V1) {
        s->page_size = 64;
        s->row_or_block_size = 256;
        s->total_pages = s->flash_size / 64;
        memory_region_init_io(&s->iomem, OBJECT(s), &samd_nvmctrl_ops, s,
                              "samd-nvmctrl-v1", 0x30);
    } else {
        s->page_size = 512;
        s->row_or_block_size = 8192;
        s->total_pages = s->flash_size / 512;
        memory_region_init_io(&s->iomem, OBJECT(s), &samd_nvmctrl_ops, s,
                              "samd-nvmctrl-v2", 0x30);
    }

    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
    if (s->version == SAMD_NVMCTRL_VERSION_V2) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq_smee);
    }
}

static const Property samd_nvmctrl_properties[] = {
    DEFINE_PROP_UINT8("version", SAMDNVMCtrlState, version, SAMD_NVMCTRL_VERSION_V1),
    DEFINE_PROP_UINT32("flash-size", SAMDNVMCtrlState, flash_size, 256 * 1024),
};

static const VMStateDescription vmstate_samd_nvmctrl = {
    .name = "samd_nvmctrl",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrla, SAMDNVMCtrlState),
        VMSTATE_UINT32(ctrlb, SAMDNVMCtrlState),
        VMSTATE_UINT32(param, SAMDNVMCtrlState),
        VMSTATE_UINT16(inten, SAMDNVMCtrlState),
        VMSTATE_UINT16(intflag, SAMDNVMCtrlState),
        VMSTATE_UINT16(status, SAMDNVMCtrlState),
        VMSTATE_UINT32(addr, SAMDNVMCtrlState),
        VMSTATE_UINT32(lock_or_runlock, SAMDNVMCtrlState),
        VMSTATE_BUFFER(page_buffer, SAMDNVMCtrlState),
        VMSTATE_BOOL(buffer_loaded, SAMDNVMCtrlState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_nvmctrl_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_nvmctrl_realize;
    device_class_set_legacy_reset(dc, samd_nvmctrl_reset);
    device_class_set_props(dc, samd_nvmctrl_properties);
    dc->vmsd = &vmstate_samd_nvmctrl;
}

static const TypeInfo samd_nvmctrl_info = {
    .name          = TYPE_SAMD_NVMCTRL,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDNVMCtrlState),
    .class_init    = samd_nvmctrl_class_init,
};

static void samd_nvmctrl_register_types(void)
{
    type_register_static(&samd_nvmctrl_info);
}

type_init(samd_nvmctrl_register_types)
