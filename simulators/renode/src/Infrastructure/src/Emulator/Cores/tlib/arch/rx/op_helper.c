#include "cpu.h"
#include "infrastructure.h"
#include "softmmu_exec.h"
#include "helper.h"
#include "arch_callbacks.h"

static inline void raise_exception(CPUState *env, int index, uintptr_t retaddr)
{
    env->exception_index = index;
    cpu_loop_exit(env);
}

static void _set_psw(CPUState *env, uint32_t psw, uint32_t rte)
{
    uint32_t prev_u = env->psw_u;
    rx_cpu_unpack_psw(env, psw, rte);
    if (prev_u != env->psw_u) {
        if (env->psw_u) {
            env->isp = env->regs[0];
            env->regs[0] = env->usp;
        } else {
            env->usp = env->regs[0];
            env->regs[0] = env->isp;
        }
    }
}

void HELPER(set_psw)(CPUState *env, uint32_t psw)
{
    _set_psw(env, psw, 0);
}

void HELPER(set_psw_rte)(CPUState *env, uint32_t psw)
{
    _set_psw(env, psw, 1);
}

uint32_t HELPER(pack_psw)(CPUState *env)
{
    return rx_cpu_pack_psw(env);
}

void HELPER(raise_illegal_instruction)(CPUState *env)
{
    raise_exception(env, RX_EXCP_UNDEFINED_INSN, 0);
}

void HELPER(raise_access_fault)(CPUState *env)
{
    raise_exception(env, RX_EXCP_ACCESS_FAULT, 0);
}

void HELPER(raise_privilege_violation)(CPUState *env)
{
    raise_exception(env, RX_EXCP_PRIVILEGE_VIOLATION, 0);
}

void HELPER(wait)(CPUState *env)
{
    env->wfi = 1;
    tlib_on_cpu_halted();
    cpu_loop_exit(env);
}

void HELPER(rxint)(CPUState *env, uint32_t vec)
{
    env->exception_index = vec;
    rx_cpu_do_interrupt(env);
}

void HELPER(rxbrk)(CPUState *env)
{
    env->exception_index = 0;
    rx_cpu_do_interrupt(env);
}

int32_t HELPER(div)(CPUState *env, int32_t num, int32_t den)
{
    int32_t ret = num;
    if (den == 0 || (num == INT32_MIN && den == -1)) {
        env->psw_o = 1U << 31;
        return ret;
    }
    ret = num / den;
    env->psw_o = 0;
    return ret;
}

uint32_t HELPER(divu)(CPUState *env, uint32_t num, uint32_t den)
{
    uint32_t ret = num;
    if (den == 0) {
        env->psw_o = 1U << 31;
        return ret;
    }
    ret = num / den;
    env->psw_o = 0;
    return ret;
}

void HELPER(satr)(CPUState *env)
{
    /* Saturate R64 to R32 */
    if ((int64_t)env->acc > 0x000000007fffffffLL) {
        env->regs[6] = 0x7fffffff;
    } else if ((int64_t)env->acc < -0x0000000080000000LL) {
        env->regs[6] = 0x80000000;
    } else {
        env->regs[6] = (int32_t)env->acc;
    }
}

void HELPER(racw)(CPUState *env, uint32_t imm)
{
    int64_t acc = (int64_t)env->acc << (imm + 1);
    if (acc > 0x00007fff00000000LL) {
        env->acc = 0x00007fff00000000LL;
    } else if (acc < -0x0000800000000000LL) {
        env->acc = -0x0000800000000000LL;
    } else {
        env->acc = (uint64_t)acc;
    }
}

/* String operations */
void HELPER(smovf)(CPUState *env)
{
    while (env->regs[3] != 0) {
        uint8_t v = ldub_data(env->regs[2]);
        stb_data(env->regs[1], v);
        env->regs[1]++;
        env->regs[2]++;
        env->regs[3]--;
    }
}

void HELPER(smovb)(CPUState *env)
{
    while (env->regs[3] != 0) {
        uint8_t v = ldub_data(env->regs[2]);
        stb_data(env->regs[1], v);
        env->regs[1]--;
        env->regs[2]--;
        env->regs[3]--;
    }
}

void HELPER(smovu)(CPUState *env)
{
    while (env->regs[3] != 0) {
        uint8_t v = ldub_data(env->regs[2]);
        stb_data(env->regs[1], v);
        env->regs[1]++;
        env->regs[2]++;
        env->regs[3]--;
        if (v == 0) break;
    }
}

void HELPER(sstr)(CPUState *env, uint32_t sz)
{
    while (env->regs[3] != 0) {
        switch (sz) {
        case 0:
            stb_data(env->regs[1], (uint8_t)env->regs[2]);
            env->regs[1] += 1;
            break;
        case 1:
            stw_data(env->regs[1], (uint16_t)env->regs[2]);
            env->regs[1] += 2;
            break;
        case 2:
            stl_data(env->regs[1], env->regs[2]);
            env->regs[1] += 4;
            break;
        }
        env->regs[3]--;
    }
}

void HELPER(scmpu)(CPUState *env)
{
    while (env->regs[3] != 0) {
        uint8_t v1 = ldub_data(env->regs[1]);
        uint8_t v2 = ldub_data(env->regs[2]);
        env->regs[1]++;
        env->regs[2]++;
        env->regs[3]--;
        if (v1 != v2 || v1 == 0) {
            env->psw_z = (v1 == v2) ? 0 : 1;
            env->psw_c = (v1 >= v2) ? 1 : 0;
            return;
        }
    }
    env->psw_z = 0;
    env->psw_c = 1;
}

void HELPER(swhile)(CPUState *env, uint32_t sz)
{
    /* Search while equal */
    env->psw_z = 1;
    env->psw_c = 1;
}

void HELPER(suntil)(CPUState *env, uint32_t sz)
{
    /* Search until equal */
    env->psw_z = 1;
    env->psw_c = 1;
}

void HELPER(rmpa)(CPUState *env, uint32_t sz)
{
    /* Repeat multiply-accumulate */
}

/* Float dummy helpers */
float32 HELPER(fadd)(CPUState *env, float32 a, float32 b) { return float32_add(a, b, &env->fp_status); }
float32 HELPER(fsub)(CPUState *env, float32 a, float32 b) { return float32_sub(a, b, &env->fp_status); }
float32 HELPER(fmul)(CPUState *env, float32 a, float32 b) { return float32_mul(a, b, &env->fp_status); }
float32 HELPER(fdiv)(CPUState *env, float32 a, float32 b) { return float32_div(a, b, &env->fp_status); }
void HELPER(fcmp)(CPUState *env, float32 a, float32 b) {}
uint32_t HELPER(ftoi)(CPUState *env, float32 a) { return float32_to_int32(a, &env->fp_status); }
uint32_t HELPER(round)(CPUState *env, float32 a) { return float32_to_int32_round_to_zero(a, &env->fp_status); }
float32 HELPER(itof)(CPUState *env, uint32_t a) { return int32_to_float32(a, &env->fp_status); }
void HELPER(set_fpsw)(CPUState *env, uint32_t a) { env->fpsw = a; }
