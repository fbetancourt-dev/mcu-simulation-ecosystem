#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "cpu.h"
#include "exec-all.h"
#include "infrastructure.h"
#include "arch_callbacks.h"
#include "tb-helper.h"
#include "debug.h"
#include "bit_helper.h"
#include "helper.h"

#define DISAS_EXIT     DISAS_UPDATE
#define DISAS_NORETURN DISAS_JUMP

/* Registers */
static TCGv_i32 cpu_regs[16];
static TCGv_i32 cpu_psw_o, cpu_psw_s, cpu_psw_z, cpu_psw_c;
static TCGv_i32 cpu_psw_i, cpu_psw_pm, cpu_psw_u, cpu_psw_ipl;
static TCGv_i32 cpu_usp, cpu_fpsw, cpu_bpsw, cpu_bpc, cpu_isp;
static TCGv_i32 cpu_fintv, cpu_intb, cpu_pc;
static TCGv_i64 cpu_acc;

#define cpu_sp cpu_regs[0]

typedef struct DisasCompare {
    TCGv_i32 value;
    TCGv_i32 temp;
    TCGCond cond;
} DisasCompare;

const char *rx_crname(uint8_t cr)
{
    static const char *cr_names[] = {
        "psw", "pc", "usp", "fpsw", "", "", "", "",
        "bpsw", "bpc", "isp", "fintv", "intb", "", "", ""
    };
    if (cr >= 16) {
        return "illegal";
    }
    return cr_names[cr];
}

void translate_init(void)
{
    int i;
    static const char *const regnames[16] = {
        "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"
    };

    for (i = 0; i < 16; i++) {
        cpu_regs[i] = tcg_global_mem_new_i32(TCG_AREG0,
                                             offsetof(CPUState, regs[i]),
                                             regnames[i]);
    }
    cpu_psw_o = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_o), "psw_o");
    cpu_psw_s = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_s), "psw_s");
    cpu_psw_z = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_z), "psw_z");
    cpu_psw_c = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_c), "psw_c");
    cpu_psw_i = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_i), "psw_i");
    cpu_psw_pm = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_pm), "psw_pm");
    cpu_psw_u = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_u), "psw_u");
    cpu_psw_ipl = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, psw_ipl), "psw_ipl");

    cpu_usp = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, usp), "usp");
    cpu_isp = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, isp), "isp");
    cpu_bpsw = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, bpsw), "bpsw");
    cpu_bpc = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, bpc), "bpc");
    cpu_fintv = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, fintv), "fintv");
    cpu_intb = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, intb), "intb");
    cpu_fpsw = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, fpsw), "fpsw");
    cpu_pc = tcg_global_mem_new_i32(TCG_AREG0, offsetof(CPUState, pc), "pc");
    cpu_acc = tcg_global_mem_new_i64(TCG_AREG0, offsetof(CPUState, acc), "acc");
}

static inline uint8_t cpu_ldub_code(CPUState *env, target_ulong addr)
{
    return ldub_code(addr);
}

static inline uint16_t cpu_lduw_code(CPUState *env, target_ulong addr)
{
    return lduw_code(addr);
}

static inline uint32_t cpu_ldl_code(CPUState *env, target_ulong addr)
{
    return ldl_code(addr);
}

static uint32_t decode_load_bytes(DisasContext *ctx, uint32_t insn, int i, int n)
{
    while (++i <= n) {
        uint8_t b = cpu_ldub_code(cpu, ctx->base.pc);
        ctx->base.pc++;
        insn |= (uint32_t)b << (32 - i * 8);
    }
    return insn;
}

static uint32_t li(DisasContext *ctx, int sz)
{
    uint32_t addr = ctx->base.pc;
    uint32_t tmp;

    switch (sz) {
    case 1:
        ctx->base.pc += 1;
        return (int8_t)cpu_ldub_code(cpu, addr);
    case 2:
        ctx->base.pc += 2;
        return (int16_t)cpu_lduw_code(cpu, addr);
    case 3:
        ctx->base.pc += 3;
        tmp = (int8_t)cpu_ldub_code(cpu, addr + 2);
        tmp <<= 16;
        tmp |= cpu_lduw_code(cpu, addr);
        return tmp;
    case 0:
        ctx->base.pc += 4;
        return cpu_ldl_code(cpu, addr);
    default:
        return 0;
    }
}

static int bdsp_s(DisasContext *ctx, int d)
{
    if (d < 3) {
        d += 8;
    }
    return d;
}

static inline TCGMemOp mo_endian(DisasContext *dc)
{
    return MO_LE;
}

static inline void gen_goto_tb(DisasContext *s, int tb_num, target_ulong pc)
{
    TranslationBlock *tb = s->base.tb;
    if ((pc & TARGET_PAGE_MASK) == (tb->pc & TARGET_PAGE_MASK)) {
        tcg_gen_goto_tb(tb_num);
        tcg_gen_movi_i32(cpu_pc, pc);
        gen_exit_tb(tb, tb_num);
    } else {
        tcg_gen_movi_i32(cpu_pc, pc);
        gen_exit_tb_no_chaining(tb);
    }
}

#include "decode-insns.c.inc"
#include "rx-trans.c.inc"

void setup_disas_context(DisasContextBase *base, CPUState *env)
{
    DisasContext *dc = (DisasContext *)base;
    dc->base.pc = dc->base.tb->pc;
    dc->pc = dc->base.tb->pc;
    dc->tb_flags = dc->base.tb->flags;
}

uint32_t get_disas_flags(CPUState *env)
{
    return env->psw_pm ? PSW_PM : 0;
}

int gen_breakpoint(DisasContextBase *base, CPUBreakpoint *bp)
{
    DisasContext *dc = (DisasContext *)base;
    tcg_gen_movi_i32(cpu_pc, dc->base.pc);
    gen_helper_wait(cpu_env);
    gen_exit_tb_no_chaining(dc->base.tb);
    dc->base.is_jmp = DISAS_JUMP;
    return 1;
}

void gen_sync_pc(DisasContext *dc)
{
    tcg_gen_movi_i32(cpu_pc, dc->base.pc);
}

int gen_intermediate_code(CPUState *env, DisasContextBase *base)
{
    DisasContext *dc = (DisasContext *)base;
    uint32_t insn_pc = base->pc;
    uint32_t insn;

    tcg_gen_insn_start(insn_pc);
    dc->pc = insn_pc;
    insn = decode_load(dc);
    if (!decode(dc, insn)) {
        gen_helper_raise_illegal_instruction(cpu_env);
        dc->base.is_jmp = DISAS_JUMP;
    }

    base->tb->size = dc->base.pc - base->tb->pc;

    if (dc->base.is_jmp != DISAS_NEXT) {
        return 0;
    }

    if ((base->pc & (TARGET_PAGE_SIZE - 1)) == 0) {
        return 0;
    }

    return 1;
}

void gen_intermediate_code_epilogue(CPUState *env, DisasContextBase *base)
{
    DisasContext *dc = (DisasContext *)base;
    switch (dc->base.is_jmp) {
    case DISAS_NEXT:
    case DISAS_UPDATE:
        tcg_gen_movi_i32(cpu_pc, dc->base.pc);
        gen_exit_tb_no_chaining(dc->base.tb);
        break;
    case DISAS_JUMP:
        /* The target PC was already written to cpu_pc by the branch/jump/pop/rts */
        gen_exit_tb_no_chaining(dc->base.tb);
        break;
    default:
        break;
    }
}
