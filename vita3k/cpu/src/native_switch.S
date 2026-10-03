// Vita3K emulator project
// Copyright (C) 2026 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, write to the Free Software Foundation, Inc.,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

// Switching between Vita3K and guest code running natively (the 32-bit
// Switch build, see native_cpu.cpp). The guest's registers live in a
// NativeContext; the offsets below match native_cpu.h.
//
// native_cpu_enter(ctx) saves the host's callee-saved state, loads the guest
// state and branches to the guest pc. Guest code comes back through one of
// two entries, which save the guest state and return from native_cpu_enter:
//   native_import_entry  from an import veneer, r12 = where to resume
//   native_halt_entry    when a guest function returns to the halt address
// Both find the context through a libnx TLS slot (the host thread's TLS
// block is still in TPIDRURO; the guest's TLS pointer is in TPIDRURW).

    .syntax unified
    .arch armv8-a
    .fpu neon-fp-armv8
    .arm

    .equ CTX_R0,        0x00
    .equ CTX_R2,        0x08
    .equ CTX_SP,        0x34
    .equ CTX_LR,        0x38
    .equ CTX_PC,        0x3C
    .equ CTX_CPSR,      0x40
    .equ CTX_FPSCR,     0x44
    .equ CTX_TPIDRURW,  0x48
    .equ CTX_EXIT,      0x4C
    .equ CTX_D0,        0x50
    .equ CTX_HOST_SP,   0x150
    .equ CTX_HOST_FPSCR, 0x154
    .equ CTX_HOST_TPIDRURW, 0x158

    .equ EXIT_IMPORT,   1
    .equ EXIT_HALT,     2
    .equ EXIT_FAULT,    3

    .text

// uint32_t native_cpu_enter(NativeContext *ctx)
    .global native_cpu_enter
    .type native_cpu_enter, %function
    .balign 4
native_cpu_enter:
    push    {r4-r11, lr}
    vpush   {d8-d15}
    vmrs    r1, fpscr
    str     r1, [r0, #CTX_HOST_FPSCR]
    mrc     p15, 0, r1, c13, c0, 2
    str     r1, [r0, #CTX_HOST_TPIDRURW]
    str     sp, [r0, #CTX_HOST_SP]

    // Guest TLS pointer, FP state and registers.
    ldr     r1, [r0, #CTX_TPIDRURW]
    mcr     p15, 0, r1, c13, c0, 2
    ldr     r1, [r0, #CTX_FPSCR]
    vmsr    fpscr, r1
    add     r1, r0, #CTX_D0
    vldmia  r1!, {d0-d15}
    vldmia  r1, {d16-d31}

    // The branch target (Thumb bit from the saved T flag) goes in a scratch
    // word just below the guest stack: every register is the guest's by the
    // time of the branch.
    ldr     r1, [r0, #CTX_CPSR]
    ldr     r2, [r0, #CTX_PC]
    tst     r1, #0x20
    orrne   r2, r2, #1
    ldr     sp, [r0, #CTX_SP]
    str     r2, [sp, #-4]
    msr     APSR_nzcvqg, r1
    ldr     lr, [r0, #CTX_LR]
    ldm     r0, {r0-r12}
    ldr     pc, [sp, #-4]
    .size native_cpu_enter, . - native_cpu_enter

// From an import veneer (ARM), r12 = the address to resume at (the veneer's
// "mov pc, lr"; the import's NID is the word after it). r12 is free here: it
// is the intra-procedure-call scratch register, which every stub clobbers.
    .global native_import_entry
    .type native_import_entry, %function
    .balign 4
native_import_entry:
    push    {r0, r1}
    mrc     p15, 0, r0, c13, c0, 3
    ldr     r1, 1f
    ldr     r1, [r1]
    ldr     r0, [r0, r1]
    str     r12, [r0, #CTX_PC]
    add     r1, r0, #CTX_R2
    stmia   r1, {r2-r11}
    mov     r1, #0
    str     r1, [r0, #(CTX_R0 + 12 * 4)]
    pop     {r1, r2}
    str     r1, [r0, #CTX_R0]
    str     r2, [r0, #(CTX_R0 + 4)]
    mrs     r1, APSR
    bic     r1, r1, #0x20                // resumes in ARM state, at the veneer
    mov     r2, #EXIT_IMPORT
    b       native_save_and_exit
    .balign 4
1:  .word   native_cpu_tls_offset
    .size native_import_entry, . - native_import_entry

// From the halt address: a guest function returned to Vita3K. The pc is
// meaningless afterwards, so r12 is saved as it was.
    .global native_halt_entry
    .type native_halt_entry, %function
    .balign 4
native_halt_entry:
    push    {r0, r1}
    mrc     p15, 0, r0, c13, c0, 3
    ldr     r1, 2f
    ldr     r1, [r1]
    ldr     r0, [r0, r1]
    add     r1, r0, #CTX_R2
    stmia   r1, {r2-r12}
    pop     {r1, r2}
    str     r1, [r0, #CTX_R0]
    str     r2, [r0, #(CTX_R0 + 4)]
    mov     r1, #0
    str     r1, [r0, #CTX_PC]
    mrs     r1, APSR
    bic     r1, r1, #0x20
    mov     r2, #EXIT_HALT
    b       native_save_and_exit
    .balign 4
2:  .word   native_cpu_tls_offset
    .size native_halt_entry, . - native_halt_entry

// Where the exception handler (native_cpu.cpp) sends a guest thread that
// faulted: every register is still the guest's at the fault, except pc and
// the T flag (ARM state here). The fault itself is in the context already.
    .global native_fault_entry
    .type native_fault_entry, %function
    .balign 4
native_fault_entry:
    push    {r0, r1}
    mrc     p15, 0, r0, c13, c0, 3
    ldr     r1, 3f
    ldr     r1, [r1]
    ldr     r0, [r0, r1]
    add     r1, r0, #CTX_R2
    stmia   r1, {r2-r12}
    pop     {r1, r2}
    str     r1, [r0, #CTX_R0]
    str     r2, [r0, #(CTX_R0 + 4)]
    mrs     r1, APSR
    mov     r2, #EXIT_FAULT
    b       native_save_and_exit
    .balign 4
3:  .word   native_cpu_tls_offset
    .size native_fault_entry, . - native_fault_entry

// r0 = ctx, r1 = cpsr to record, r2 = exit reason; r0-r12 already saved.
    .type native_save_and_exit, %function
    .balign 4
native_save_and_exit:
    str     r1, [r0, #CTX_CPSR]
    str     sp, [r0, #CTX_SP]
    str     lr, [r0, #CTX_LR]
    str     r2, [r0, #CTX_EXIT]
    vmrs    r1, fpscr
    str     r1, [r0, #CTX_FPSCR]
    mrc     p15, 0, r1, c13, c0, 2
    str     r1, [r0, #CTX_TPIDRURW]
    add     r1, r0, #CTX_D0
    vstmia  r1!, {d0-d15}
    vstmia  r1, {d16-d31}

    // Back to the host.
    ldr     r1, [r0, #CTX_HOST_TPIDRURW]
    mcr     p15, 0, r1, c13, c0, 2
    ldr     r1, [r0, #CTX_HOST_FPSCR]
    vmsr    fpscr, r1
    ldr     sp, [r0, #CTX_HOST_SP]
    mov     r0, r2
    vpop    {d8-d15}
    pop     {r4-r11, pc}
    .size native_save_and_exit, . - native_save_and_exit

    .section .note.GNU-stack, "", %progbits
