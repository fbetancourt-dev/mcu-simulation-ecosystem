#include <stdint.h>
#include "cpu.h"
#include "cpu_registers.h"

uint32_t *get_reg_pointer_32(int reg)
{
    switch(reg) {
        case R_0_32 ... R_15_32:
            return &(cpu->regs[reg]);
        case PC_32:
            return &(cpu->pc);
        case USP_32:
            return &(cpu->usp);
        case ISP_32:
            return &(cpu->isp);
        case INTB_32:
            return &(cpu->intb);
        case BPC_32:
            return &(cpu->bpc);
        case BPSW_32:
            return &(cpu->bpsw);
        case FINTV_32:
            return &(cpu->fintv);
        case FPSW_32:
            return &(cpu->fpsw);
        case ACC0_LO_32:
            return (uint32_t *)&(cpu->acc);
        case ACC0_HI_32:
            return ((uint32_t *)&(cpu->acc)) + 1;
        default:
            return NULL;
    }
}

CPU_REGISTER_ACCESSOR(32)
