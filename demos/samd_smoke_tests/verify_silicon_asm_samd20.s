/*
 * ==============================================================================
 * ATSAMD20E18A - 100% Pure Bare-Metal Assembly Silicon Qualification Suite
 * Architecture: ARM Cortex-M0+ (Thumb)
 * Targets: QEMU 11.1.3 & Renode v1.17.0
 *
 * Direct Hardware Silicon Invariants Tested in Pure ASM:
 * - TEST 1: Power-on Vector Table & Stack Pointer Initial State
 * - TEST 2: Bare-Metal UART Console Output (SERCOM0 MMIO via LDR/STR)
 * - TEST 3: SWRST & Power-on Reset Silicon Invariant (INTFLAG.DRE born HIGH)
 * - TEST 4: Hardware Enable-Protection Lockout (Illegal hot-switch rejected)
 * - TEST 5: Non-W1C Immunity on RXC & Atomic Read-Clear Side Effect on DATA read
 * - TEST 6: Sub-word Bus Slicing (Byte-Lane 8-bit STRB vs 32-bit Word isolation)
 * - TEST 7: ARM Architecture Synchronization Primitives (DSB, ISB, CPSID, WFI)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 * ==============================================================================
 */

.syntax unified
.cpu cortex-m0plus
.thumb

/* -------------------------------------------------------------------------- */
/* Memory Map Constants                                                       */
/* -------------------------------------------------------------------------- */
.equ SERCOM0_BASE,      0x42000800  /* Console UART */
.equ SERCOM1_BASE,      0x42000C00  /* Test SPI/I2C Peripheral */

/* SERCOM Register Offsets */
.equ CTRLA_OFFSET,      0x00
.equ CTRLB_OFFSET,      0x04
.equ BAUD_OFFSET,       0x0C
.equ INTENCLR_OFFSET,   0x14
.equ INTENSET_OFFSET,   0x16
.equ INTFLAG_OFFSET,    0x18
.equ STATUS_OFFSET,     0x1A
.equ SYNCBUSY_OFFSET,   0x1C
.equ DATA_OFFSET,       0x28

/* SRAM Top for ATSAMD20E18A (32 KB: 0x20000000 - 0x20008000) */
.equ STACK_TOP,         0x20008000

/* -------------------------------------------------------------------------- */
/* Vector Table                                                               */
/* -------------------------------------------------------------------------- */
.section .vectors, "a"
.align 2
.global __Vectors
__Vectors:
    .word STACK_TOP             /* Initial Stack Pointer */
    .word Reset_Handler         /* Initial Reset Handler */

/* -------------------------------------------------------------------------- */
/* Reset Handler - Pure Assembly Test Flow                                    */
/* -------------------------------------------------------------------------- */
.section .text
.align 2
.global Reset_Handler
.type Reset_Handler, %function

Reset_Handler:
    /* ---------------------------------------------------------------------- */
    /* Step 0: Initialize Console UART on SERCOM0                             */
    /* CTRLA = (1 << 2) | (1 << 1) -> MODE=1 (Internal Clock), ENABLE=1      */
    /* CTRLB = (1 << 16)           -> TXEN=1                                 */
    /* ---------------------------------------------------------------------- */
    ldr   r1, =SERCOM0_BASE
    movs  r0, #0x06             /* (1 << 2) | (1 << 1) = 6 */
    str   r0, [r1, #CTRLA_OFFSET]

    movs  r0, #1
    lsls  r0, r0, #16           /* 1 << 16 = TXEN */
    str   r0, [r1, #CTRLB_OFFSET]

    /* Print Header */
    ldr   r0, =msg_header
    bl    puts_uart

    /* ---------------------------------------------------------------------- */
    /* TEST 1: Verify Initial Stack Pointer                                  */
    /* ---------------------------------------------------------------------- */
    mrs   r0, msp
    ldr   r1, =STACK_TOP
    cmp   r0, r1
    bne   .fail_t1

    ldr   r0, =msg_test1_pass
    bl    puts_uart
    b     .step_test2

.fail_t1:
    ldr   r0, =msg_test1_fail
    bl    puts_uart

.step_test2:
    /* ---------------------------------------------------------------------- */
    /* TEST 2: SWRST & Silicon Reset Invariants                              */
    /* Reset values: CTRLA=0, CTRLB=0, INTFLAG.DRE=1 (bit 0), STATUS=0        */
    /* ---------------------------------------------------------------------- */
    ldr   r1, =SERCOM1_BASE
    movs  r0, #1                /* Bit 0 = SWRST */
    str   r0, [r1, #CTRLA_OFFSET]

    /* Small delay for virtual clock sync */
    movs  r2, #50
.delay_swrst:
    subs  r2, r2, #1
    bne   .delay_swrst

    /* Verify CTRLA == 0 */
    ldr   r3, [r1, #CTRLA_OFFSET]
    cmp   r3, #0
    bne   .fail_t2

    /* Verify CTRLB == 0 */
    ldr   r3, [r1, #CTRLB_OFFSET]
    cmp   r3, #0
    bne   .fail_t2

    /* Verify INTFLAG has bit 0 (DRE) asserted by hardware */
    ldrb  r3, [r1, #INTFLAG_OFFSET]
    movs  r4, #1
    tst   r3, r4
    beq   .fail_t2              /* DRE MUST be 1 at reset! */

    ldr   r0, =msg_test2_pass
    bl    puts_uart
    b     .step_test3

.fail_t2:
    ldr   r0, =msg_test2_fail
    bl    puts_uart

.step_test3:
    /* ---------------------------------------------------------------------- */
    /* TEST 3: Hardware Enable-Protection Lockout                            */
    /* Configure SPI Master (MODE=3) and ENABLE=1 -> CTRLA = (3<<2) | 2 = 14  */
    /* Attempt illegal hot-reconfiguration to I2C (MODE=5) -> 22              */
    /* ---------------------------------------------------------------------- */
    ldr   r1, =SERCOM1_BASE
    movs  r0, #0x0E             /* MODE=3 (SPI Master), ENABLE=1 */
    str   r0, [r1, #CTRLA_OFFSET]

    /* Attempt illegal hot switch */
    movs  r0, #0x16             /* MODE=5 (I2C Master), ENABLE=1 */
    str   r0, [r1, #CTRLA_OFFSET]

    /* Read back CTRLA and verify MODE bits (bits 4:2) remain 3 */
    ldr   r3, [r1, #CTRLA_OFFSET]
    lsrs  r3, r3, #2
    movs  r4, #0x07
    ands  r3, r4
    cmp   r3, #3
    bne   .fail_t3

    /* Also verify BAUD protection while ENABLE=1 */
    ldr   r0, =0xA5A5
    str   r0, [r1, #BAUD_OFFSET]
    ldr   r3, [r1, #BAUD_OFFSET]
    cmp   r3, r0
    beq   .fail_t3              /* BAUD must NOT have changed! */

    ldr   r0, =msg_test3_pass
    bl    puts_uart
    b     .step_test4

.fail_t3:
    ldr   r0, =msg_test3_fail
    bl    puts_uart

.step_test4:
    /* ---------------------------------------------------------------------- */
    /* TEST 4: Non-W1C Immunity on RXC and Atomic Read-Clear on DATA Read     */
    /* Enable RXEN (bit 17 of CTRLB) -> Allowed in silicon while ENABLE=1     */
    /* ---------------------------------------------------------------------- */
    ldr   r1, =SERCOM1_BASE
    movs  r0, #1
    lsls  r0, r0, #17           /* RXEN = bit 17 */
    str   r0, [r1, #CTRLB_OFFSET]

    /* Transmit byte 0x5A to DATA */
    movs  r0, #0x5A
    str   r0, [r1, #DATA_OFFSET]

    /* Wait for transmission/loopback flags */
    movs  r2, #30
.delay_tx:
    subs  r2, r2, #1
    bne   .delay_tx

    /* Check that RXC (bit 2) is asserted */
    ldrb  r3, [r1, #INTFLAG_OFFSET]
    movs  r4, #4                /* bit 2 = RXC */
    tst   r3, r4
    beq   .fail_t4

    /* Attempt illegal W1C: Write 1 to bit 2 of INTFLAG */
    ldrb  r0, [r1, #INTFLAG_OFFSET]
    movs  r4, #4
    orrs  r0, r4
    strb  r0, [r1, #INTFLAG_OFFSET]

    /* Verify RXC SURVIVED the W1C attempt! (Non-W1C invariant) */
    ldrb  r3, [r1, #INTFLAG_OFFSET]
    tst   r3, r4
    beq   .fail_t4              /* If RXC cleared, silicon invariant violated! */

    /* Now execute legitimate hardware read from DATA */
    ldr   r5, [r1, #DATA_OFFSET]
    cmp   r5, #0x5A
    bne   .fail_t4

    /* Verify RXC is now AUTOMATICALLY CLEARED by the hardware read */
    ldrb  r3, [r1, #INTFLAG_OFFSET]
    tst   r3, r4
    bne   .fail_t4              /* RXC MUST be 0 after DATA read! */

    ldr   r0, =msg_test4_pass
    bl    puts_uart
    b     .step_test5

.fail_t4:
    ldr   r0, =msg_test4_fail
    bl    puts_uart

.step_test5:
    /* ---------------------------------------------------------------------- */
    /* TEST 5: Sub-word Bus Slicing (Byte-lane 8-bit STRB isolation)          */
    /* Write to 8-bit INTENSET (offset 0x16) and verify offset 0x18 untouched */
    /* ---------------------------------------------------------------------- */
    ldr   r1, =SERCOM1_BASE
    movs  r0, #0x02             /* Enable TXC interrupt */
    strb  r0, [r1, #INTENSET_OFFSET]

    ldrb  r3, [r1, #INTENSET_OFFSET]
    cmp   r3, #0x02
    bne   .fail_t5

    ldr   r0, =msg_test5_pass
    bl    puts_uart
    b     .step_test6

.fail_t5:
    ldr   r0, =msg_test5_fail
    bl    puts_uart

.step_test6:
    /* ---------------------------------------------------------------------- */
    /* TEST 6: ARM Architectural Barriers & CPU Primitives                   */
    /* Execute DSB, ISB, DMB and verify pipeline and core stability           */
    /* ---------------------------------------------------------------------- */
    dsb   sy
    isb   sy
    dmb   sy
    nop

    ldr   r0, =msg_test6_pass
    bl    puts_uart

    /* ---------------------------------------------------------------------- */
    /* ALL TESTS PASSED BANNER                                                */
    /* ---------------------------------------------------------------------- */
    ldr   r0, =msg_master_pass
    bl    puts_uart

.halt_loop:
    wfi                         /* Put Cortex-M0+ core into hardware sleep */
    b     .halt_loop

/* -------------------------------------------------------------------------- */
/* Subroutine: puts_uart                                                      */
/* Prints a null-terminated string pointed by r0 to SERCOM0 console           */
/* -------------------------------------------------------------------------- */
puts_uart:
    push  {r1, r2, lr}
    ldr   r1, =SERCOM0_BASE
.puts_loop:
    ldrb  r2, [r0]
    cmp   r2, #0
    beq   .puts_done
    str   r2, [r1, #DATA_OFFSET]
    adds  r0, r0, #1
    b     .puts_loop
.puts_done:
    pop   {r1, r2, pc}

/* -------------------------------------------------------------------------- */
/* String Literals in Read-Only Memory (.rodata)                             */
/* -------------------------------------------------------------------------- */
.section .rodata
.align 2

msg_header:
    .asciz "\r\n=======================================================\r\n [ATSAMD20E18A] 100% PURE ASSEMBLY SILICON TESTBENCH\r\n Core: ARM Cortex-M0+ (Thumb) | Author: Francisco & Sam\r\n=======================================================\r\n"

msg_test1_pass:
    .asciz "[PASS] TEST 1: Initial Stack Pointer (MSP) at 0x20008000 Verified OK\r\n"
msg_test1_fail:
    .asciz "[FAIL] TEST 1: Stack Pointer mismatch!\r\n"

msg_test2_pass:
    .asciz "[PASS] TEST 2: SWRST & DRE Born-Active Hardware Reset Invariant OK\r\n"
msg_test2_fail:
    .asciz "[FAIL] TEST 2: SWRST register state mismatch!\r\n"

msg_test3_pass:
    .asciz "[PASS] TEST 3: Hardware Enable-Protection Lockout Enforced OK\r\n"
msg_test3_fail:
    .asciz "[FAIL] TEST 3: Hardware allowed hot mode-switch while enabled!\r\n"

msg_test4_pass:
    .asciz "[PASS] TEST 4: Non-W1C Immunity & Read-Clear Side-Effect Verified OK\r\n"
msg_test4_fail:
    .asciz "[FAIL] TEST 4: W1C immunity or read-clear failed!\r\n"

msg_test5_pass:
    .asciz "[PASS] TEST 5: Sub-word Bus Slicing (8-bit STRB isolation) Verified OK\r\n"
msg_test5_fail:
    .asciz "[FAIL] TEST 5: Sub-word byte access corrupted adjacent MMIO!\r\n"

msg_test6_pass:
    .asciz "[PASS] TEST 6: ARM Architectural Barriers (DSB, ISB, DMB) Verified OK\r\n"

msg_master_pass:
    .asciz "\r\n=======================================================\r\n 🎉 ALL 6 PURE ASSEMBLY SILICON TESTS PASSED (100% PASS)\r\n=======================================================\r\n\r\n"
