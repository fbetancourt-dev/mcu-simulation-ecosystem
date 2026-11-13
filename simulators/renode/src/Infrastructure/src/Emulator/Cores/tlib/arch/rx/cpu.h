#pragma once

#include <stdint.h>
#include <stdbool.h>

#define TARGET_LONG_BITS            32
#define TARGET_PAGE_BITS            12 /* 4KB */
#define TARGET_PHYS_ADDR_SPACE_BITS 32
#define TARGET_PHYS_ADDR_BITS       32
#define NB_MMU_MODES                1

#include "cpu_registers.h"
#include "cpu-defs.h"
#include "softfloat-2.h"

#define NUM_REGS 16

/* PSW bit positions */
#define PSW_C_SHIFT   0
#define PSW_Z_SHIFT   1
#define PSW_S_SHIFT   2
#define PSW_O_SHIFT   3
#define PSW_I_SHIFT   16
#define PSW_U_SHIFT   17
#define PSW_PM_SHIFT  20
#define PSW_IPL_SHIFT 24

#define PSW_C   (1U << PSW_C_SHIFT)
#define PSW_Z   (1U << PSW_Z_SHIFT)
#define PSW_S   (1U << PSW_S_SHIFT)
#define PSW_O   (1U << PSW_O_SHIFT)
#define PSW_I   (1U << PSW_I_SHIFT)
#define PSW_U   (1U << PSW_U_SHIFT)
#define PSW_PM  (1U << PSW_PM_SHIFT)
#define PSW_IPL (0xFU << PSW_IPL_SHIFT)

/* Exception / vector definitions */
#define RX_EXCP_PRIVILEGE_VIOLATION 20
#define RX_EXCP_ACCESS_FAULT        21
#define RX_EXCP_UNDEFINED_INSN      23
#define RX_EXCP_FLOATING_POINT      25
#define RX_EXCP_NON_MASKABLE        30

typedef struct DisasContext {
    struct DisasContextBase base;
    uint32_t pc;
    uint32_t tb_flags;
} DisasContext;

typedef struct CPUState {
    /* CPU registers */
    uint32_t regs[NUM_REGS];    /* R0 to R15 */
    uint32_t psw_o;             /* O bit */
    uint32_t psw_s;             /* S bit */
    uint32_t psw_z;             /* Z bit */
    uint32_t psw_c;             /* C bit */
    uint32_t psw_u;             /* U bit */
    uint32_t psw_i;             /* I bit */
    uint32_t psw_pm;            /* PM bit */
    uint32_t psw_ipl;           /* IPL bits */
    uint32_t bpsw;              /* Backup PSW */
    uint32_t bpc;               /* Backup PC */
    uint32_t isp;               /* Interrupt Stack Pointer */
    uint32_t usp;               /* User Stack Pointer */
    uint32_t pc;                /* Program Counter */
    uint32_t intb;              /* Interrupt Vector Base */
    uint32_t fintv;             /* Fast Interrupt Vector */
    uint32_t fpsw;              /* Floating Point Status */
    uint64_t acc;               /* Accumulator (64-bit) */

    uint32_t in_sleep;
    uint32_t req_irq;
    uint32_t req_ipl;
    uint32_t ack_irq;
    uint32_t ack_ipl;
    float_status fp_status;

    /* Renode CPU_COMMON */
    CPU_COMMON
} CPUState;

typedef CPUState CPURXState;

static inline int cpu_mmu_index(CPUState *env)
{
    return 0;
}

static inline int cpu_interrupts_enabled(CPUState *env)
{
    return env->psw_i;
}

static inline bool cpu_has_work(CPUState *env)
{
    return !env->wfi;
}

uint32_t rx_cpu_pack_psw(CPUState *env);
void rx_cpu_unpack_psw(CPUState *env, uint32_t psw, int rte);
void rx_cpu_do_interrupt(CPUState *env);

#include "cpu-all.h"
#include "exec-all.h"

#define CPU_INTERRUPT_FIR CPU_INTERRUPT_TGT_INT_1

static inline void cpu_get_tb_cpu_state(CPUState *env, target_ulong *pc, target_ulong *cs_base, int *flags)
{
    *pc = env->pc;
    *cs_base = 0;
    *flags = env->psw_pm ? PSW_PM : 0;
}

static inline void cpu_pc_from_tb(CPUState *env, TranslationBlock *tb)
{
    env->pc = tb->pc;
}
