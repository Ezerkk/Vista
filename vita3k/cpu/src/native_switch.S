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

// Functions of SceGxm that some games call tens of thousands of times a
// frame. They are copied before the import veneer of the function
// (native_import_code); what they leave out, such as the errors, goes on into
// the veneer and Vita3K.
    .macro native_import name
    .global native_import_\name
    .balign 4
native_import_\name:
    .endm

    .macro native_import_end name
    .global native_import_\name\()_end
native_import_\name\()_end:
    .endm

    // Not for a LINEAR_STRIDED texture
    .macro check_texture slow
    cmp     r0, #0
    beq     \slow
    ldr     r3, [r0, #4]
    lsr     r3, r3, #29
    cmp     r3, #6
    beq     \slow
    .endm

    // Puts r1 into bits of the first control word
    .macro set_texture_bits first, count
    ldr     r3, [r0]
    bfi     r3, r1, #\first, #\count
    str     r3, [r0]
    mov     r0, #0
    bx      lr
    .endm

    // CLAMP goes with every type, every mode with SWIZZLED, and REPEAT with
    // all types but the cubes
    .macro set_addr_mode first
    cmp     r0, #0
    beq     2f
    cmp     r1, #2
    beq     1f
    ldr     r3, [r0, #4]
    lsrs    r3, r3, #29
    beq     1f
    cmp     r1, #0
    bne     2f
    cmp     r3, #2
    cmpne   r3, #7
    beq     2f
1:
    set_texture_bits \first, 3
2:
    .endm

    native_import sceGxmTextureGetType
    ldr     r0, [r0, #4]
    and     r0, r0, #0xE0000000
    bx      lr
    native_import_end sceGxmTextureGetType

    native_import sceGxmTextureSetMinFilter
    check_texture 1f
    set_texture_bits 10, 2
1:
    native_import_end sceGxmTextureSetMinFilter

    native_import sceGxmTextureSetMagFilter
    cmp     r0, #0
    beq     1f
    set_texture_bits 12, 2
1:
    native_import_end sceGxmTextureSetMagFilter

    native_import sceGxmTextureSetMipFilter
    check_texture 1f
    ldr     r3, [r0]
    cmp     r1, #0
    biceq   r3, r3, #0x200
    orrne   r3, r3, #0x200
    str     r3, [r0]
    mov     r0, #0
    bx      lr
1:
    native_import_end sceGxmTextureSetMipFilter

    native_import sceGxmTextureSetLodMin
    check_texture 1f
    ldr     r3, [r0, #8]
    lsr     r12, r1, #2
    bfi     r3, r12, #0, #2
    str     r3, [r0, #8]
    ldr     r3, [r0, #12]
    bfi     r3, r1, #26, #2
    str     r3, [r0, #12]
    mov     r0, #0
    bx      lr
1:
    native_import_end sceGxmTextureSetLodMin

    native_import sceGxmTextureSetLodBias
    check_texture 1f
    cmp     r1, #63
    bhi     1f
    set_texture_bits 21, 6
1:
    native_import_end sceGxmTextureSetLodBias

    native_import sceGxmTextureSetUAddrMode
    set_addr_mode 6
    native_import_end sceGxmTextureSetUAddrMode

    native_import sceGxmTextureSetVAddrMode
    set_addr_mode 3
    native_import_end sceGxmTextureSetVAddrMode

    // The fields of a SceGxmProgramParameter
    .equ PARAM_CATEGORY_TYPE, 4 // 4 bits each
    .equ PARAM_COMPONENTS, 5    // the low 4 bits
    .equ PARAM_ARRAY_SIZE, 8
    .equ PARAM_RESOURCE, 12

    native_import sceGxmProgramParameterGetArraySize
    ldr     r0, [r0, #PARAM_ARRAY_SIZE]
    bx      lr
    native_import_end sceGxmProgramParameterGetArraySize

    native_import sceGxmProgramParameterGetComponentCount
    ldrb    r0, [r0, #PARAM_COMPONENTS]
    and     r0, r0, #15
    bx      lr
    native_import_end sceGxmProgramParameterGetComponentCount

    // (buffer, parameter, first component, count, [sp] = floats)
    // Only for floats that follow each other: not for an array of float3,
    // whose elements take 16 bytes
    native_import sceGxmSetUniformDataF
    push    {r4-r7}
    ldr     r12, [sp, #16]
    cmp     r0, #0
    cmpne   r1, #0
    cmpne   r12, #0
    beq     9f
    ldrb    r4, [r1, #PARAM_CATEGORY_TYPE]
    cmp     r4, #1                       // UNIFORM, F32
    bne     9f
    ldrb    r4, [r1, #PARAM_COMPONENTS]
    and     r4, r4, #15
    sub     r6, r4, #1
    cmp     r6, #3
    bhi     9f                           // not 1 to 4
    ldr     r5, [r1, #PARAM_ARRAY_SIZE]
    cmp     r5, #1
    movls   r5, #1
    bls     1f
    cmp     r4, #3
    beq     9f
    cmp     r5, #0x10000
    bhi     9f                           // the product could be too big
1:
    mul     r6, r4, r5
    adds    r7, r2, r3
    bcs     9f
    cmp     r7, r6
    bhi     9f                           // past the end of the parameter
    ldr     r4, [r1, #PARAM_RESOURCE]
    add     r2, r2, r4
    add     r0, r0, r2, lsl #2
    pop     {r4-r7}
    subs    r3, r3, #4
    blo     3f
2:
    vld1.8  {d16-d17}, [r12]!
    subs    r3, r3, #4
    vst1.8  {d16-d17}, [r0]!
    bhs     2b
3:
    adds    r3, r3, #4
    beq     5f
4:
    ldr     r1, [r12], #4
    subs    r3, r3, #1
    str     r1, [r0], #4
    bne     4b
5:
    mov     r0, #0
    bx      lr
9:
    pop     {r4-r7}
    native_import_end sceGxmSetUniformDataF

    // Checked in SceGxm.cpp
    .equ CONTEXT_PRECOMPUTED_VERTEX_STATE, 976
    .equ CONTEXT_PRECOMPUTED_FRAGMENT_STATE, 980
    .equ PRECOMPUTED_VERTEX_STATE_UNIFORM_BUFFERS, 12

    native_import sceGxmSetPrecomputedVertexState
    str     r1, [r0, #CONTEXT_PRECOMPUTED_VERTEX_STATE]
    bx      lr
    native_import_end sceGxmSetPrecomputedVertexState

    native_import sceGxmSetPrecomputedFragmentState
    str     r1, [r0, #CONTEXT_PRECOMPUTED_FRAGMENT_STATE]
    bx      lr
    native_import_end sceGxmSetPrecomputedFragmentState

    native_import sceGxmPrecomputedVertexStateGetDefaultUniformBuffer
    ldr     r0, [r0, #PRECOMPUTED_VERTEX_STATE_UNIFORM_BUFFERS]
    ldr     r0, [r0]
    bx      lr
    native_import_end sceGxmPrecomputedVertexStateGetDefaultUniformBuffer

    .section .note.GNU-stack, "", %progbits
