#pragma once

#include "cpu-defs.h"

typedef enum {
    R_0_32 = 0,
    R_1_32 = 1,
    R_2_32 = 2,
    R_3_32 = 3,
    R_4_32 = 4,
    R_5_32 = 5,
    R_6_32 = 6,
    R_7_32 = 7,
    R_8_32 = 8,
    R_9_32 = 9,
    R_10_32 = 10,
    R_11_32 = 11,
    R_12_32 = 12,
    R_13_32 = 13,
    R_14_32 = 14,
    R_15_32 = 15,
    PSW_32 = 16,
    PC_32 = 17,
    USP_32 = 18,
    ISP_32 = 19,
    INTB_32 = 20,
    BPC_32 = 21,
    BPSW_32 = 22,
    FINTV_32 = 23,
    FPSW_32 = 24,
    ACC0_LO_32 = 25,
    ACC0_HI_32 = 26
} Registers;

#define FP_32 14
#define SP_32 0
#define RA R_0_32
#define RETURN_ADDRESS_OFFSET 4
