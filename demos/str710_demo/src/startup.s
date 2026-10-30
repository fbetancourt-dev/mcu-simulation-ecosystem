/*
 * Startup code for STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

    .syntax unified
    .cpu arm7tdmi
    .arm

    .section .vectors, "ax"
    .global _start
    .global Reset_Handler

_start:
    ldr pc, =Reset_Handler     /* 0x00 Reset */
    ldr pc, =Undef_Handler     /* 0x04 Undefined Instruction */
    ldr pc, =SWI_Handler       /* 0x08 Software Interrupt */
    ldr pc, =PAbort_Handler    /* 0x0C Prefetch Abort */
    ldr pc, =DAbort_Handler    /* 0x10 Data Abort */
    nop                        /* 0x14 Reserved */
    ldr pc, =IRQ_Handler       /* 0x18 IRQ */
    ldr pc, =FIQ_Handler       /* 0x1C FIQ */

    .text
    .align 4

/* Mode and Interrupt Bit Masks in CPSR */
.equ MODE_USR, 0x10
.equ MODE_FIQ, 0x11
.equ MODE_IRQ, 0x12
.equ MODE_SVC, 0x13
.equ MODE_ABT, 0x17
.equ MODE_UND, 0x1B
.equ MODE_SYS, 0x1F

.equ I_BIT,    0x80
.equ F_BIT,    0x40

Reset_Handler:
    /* Initialize Banked Stack Pointers for each ARM CPU mode */
    msr cpsr_c, #(MODE_FIQ | I_BIT | F_BIT)
    ldr sp, =_stack_fiq_top

    msr cpsr_c, #(MODE_IRQ | I_BIT | F_BIT)
    ldr sp, =_stack_irq_top

    msr cpsr_c, #(MODE_ABT | I_BIT | F_BIT)
    ldr sp, =_stack_abt_top

    msr cpsr_c, #(MODE_UND | I_BIT | F_BIT)
    ldr sp, =_stack_und_top

    msr cpsr_c, #(MODE_SVC | I_BIT | F_BIT)
    ldr sp, =_stack_svc_top

    msr cpsr_c, #(MODE_SYS | I_BIT | F_BIT)
    ldr sp, =_stack_sys_top

    /* Copy initialized .data section from Flash to SRAM */
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
copy_data_loop:
    cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo copy_data_loop

    /* Clear .bss section */
    mov r0, #0
    ldr r1, =_sbss
    ldr r2, =_ebss
zero_bss_loop:
    cmp r1, r2
    strlo r0, [r1], #4
    blo zero_bss_loop

    /* Enable IRQs in CPSR (Clear I_BIT) in System Mode */
    msr cpsr_c, #MODE_SYS

    /* Jump to C main entrypoint */
    ldr r3, =main
    bx r3

loop_hang:
    b loop_hang

/* Common IRQ Exception Handler */
IRQ_Handler:
    sub lr, lr, #4
    stmfd sp!, {r0-r3, r12, lr}

    /* Call C interrupt dispatcher */
    ldr r3, =str71x_irq_handler
    mov lr, pc
    bx r3

    ldmfd sp!, {r0-r3, r12, pc}^

/* Default Handlers for Faults */
Undef_Handler:
    b Undef_Handler

SWI_Handler:
    movs pc, lr

PAbort_Handler:
    b PAbort_Handler

DAbort_Handler:
    b DAbort_Handler

FIQ_Handler:
    subs pc, lr, #4

