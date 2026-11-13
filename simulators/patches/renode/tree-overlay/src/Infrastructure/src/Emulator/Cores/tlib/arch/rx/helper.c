#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "cpu.h"
#include "infrastructure.h"
#include "arch_callbacks.h"
#include "callbacks.h"

uint32_t rx_cpu_pack_psw(CPUState *env)
{
    uint32_t psw = 0;
    psw |= (env->psw_c & 1) << PSW_C_SHIFT;
    psw |= (env->psw_z == 0 ? 1 : 0) << PSW_Z_SHIFT;
    psw |= ((env->psw_s >> 31) & 1) << PSW_S_SHIFT;
    psw |= ((env->psw_o >> 31) & 1) << PSW_O_SHIFT;
    psw |= (env->psw_i & 1) << PSW_I_SHIFT;
    psw |= (env->psw_u & 1) << PSW_U_SHIFT;
    psw |= (env->psw_pm & 1) << PSW_PM_SHIFT;
    psw |= (env->psw_ipl & 0xf) << PSW_IPL_SHIFT;
    return psw;
}

void rx_cpu_unpack_psw(CPUState *env, uint32_t psw, int rte)
{
    if (env->psw_pm == 0) {
        env->psw_ipl = (psw >> PSW_IPL_SHIFT) & 0xf;
        if (rte) {
            env->psw_pm = (psw >> PSW_PM_SHIFT) & 1;
        }
        env->psw_u = (psw >> PSW_U_SHIFT) & 1;
        env->psw_i = (psw >> PSW_I_SHIFT) & 1;
    }
    env->psw_o = ((psw >> PSW_O_SHIFT) & 1) << 31;
    env->psw_s = ((psw >> PSW_S_SHIFT) & 1) << 31;
    env->psw_z = 1 - ((psw >> PSW_Z_SHIFT) & 1);
    env->psw_c = (psw >> PSW_C_SHIFT) & 1;
}

void do_interrupt(CPUState *env)
{
    uint32_t save_psw;

    env->in_sleep = 0;

    if (env->psw_u) {
        env->usp = env->regs[0];
    } else {
        env->isp = env->regs[0];
    }
    save_psw = rx_cpu_pack_psw(env);
    env->psw_pm = env->psw_i = env->psw_u = 0;

    if (env->interrupt_request & CPU_INTERRUPT_FIR) {
        env->bpc = env->pc;
        env->bpsw = save_psw;
        env->pc = env->fintv;
        env->psw_ipl = 15;
        env->interrupt_request &= ~CPU_INTERRUPT_FIR;
        tlib_acknowledge_interrupt(env->ack_irq);
    } else if (env->interrupt_request & CPU_INTERRUPT_HARD) {
        env->isp -= 4;
        tlib_write_double_word(env->isp, save_psw, 0);
        env->isp -= 4;
        tlib_write_double_word(env->isp, env->pc, 0);
        env->pc = tlib_read_double_word(env->intb + env->ack_irq * 4, 0);
        env->psw_ipl = env->ack_ipl;
        env->interrupt_request &= ~CPU_INTERRUPT_HARD;
        tlib_acknowledge_interrupt(env->ack_irq);
    } else {
        uint32_t vec = env->exception_index;
        env->isp -= 4;
        tlib_write_double_word(env->isp, save_psw, 0);
        env->isp -= 4;
        tlib_write_double_word(env->isp, env->pc, 0);

        if (vec < 0x100) {
            env->pc = tlib_read_double_word(0xffffff80 + vec * 4, 0);
        } else {
            env->pc = tlib_read_double_word(env->intb + (vec & 0xff) * 4, 0);
        }
    }
    env->regs[0] = env->isp;
}

void rx_cpu_do_interrupt(CPUState *env)
{
    do_interrupt(env);
}

int cpu_handle_mmu_fault(CPUState *env, target_ulong address, int rw, int mmu_idx, int is_softmmu, int no_page_fault,
                         target_phys_addr_t *paddr)
{
    *paddr = address;
    tlb_set_page(env, address & TARGET_PAGE_MASK, address & TARGET_PAGE_MASK, PAGE_READ | PAGE_WRITE | PAGE_EXEC,
                 mmu_idx, TARGET_PAGE_SIZE);
    return 0;
}

void translate_init(void);

void cpu_reset(CPUState *env)
{
    memset(env, 0, RESET_OFFSET);
    env->exception_index = -1;
    env->pc = 0xFFFFFFFC;
}

int cpu_init(const char *cpu_model)
{
    cpu_reset(cpu);
    return 0;
}

void tlib_arch_dispose(void)
{
}

target_phys_addr_t cpu_get_phys_page_debug(CPUState *env, target_ulong addr)
{
    return addr;
}

uint64_t cpu_get_state_for_memory_transaction(CPUState *env, target_ulong addr, int access_type)
{
    return 0;
}

int arch_tlb_fill(CPUState *env, target_ulong addr, int access_type, int mmu_idx, void *retaddr, int no_page_fault,
                  int access_width, target_phys_addr_t *paddr)
{
    return cpu_handle_mmu_fault(env, addr, access_type, mmu_idx, 0, no_page_fault, paddr);
}

void arch_raise_mmu_fault_exception(CPUState *env, int errcode, int access_type, target_ulong address, void *retaddr)
{
    cpu_loop_exit_restore(env, (uintptr_t)retaddr, access_type != ACCESS_INST_FETCH);
}

void cpu_exec_prologue(CPUState *env)
{
}

void cpu_exec_epilogue(CPUState *env)
{
}

void restore_state_to_opc(CPUState *env, struct TranslationBlock *tb, target_ulong *data)
{
    env->pc = data[0];
}

int process_interrupt(int interrupt_request, CPUState *env)
{
    if (interrupt_request & CPU_INTERRUPT_FIR) {
        if (env->psw_ipl < 15) {
            do_interrupt(env);
            return 1;
        }
    }
    if (interrupt_request & CPU_INTERRUPT_HARD) {
        if (env->psw_i && (env->psw_ipl < env->ack_ipl)) {
            do_interrupt(env);
            return 1;
        }
    }
    return 0;
}
