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

#pragma once

#include <mem/util.h> // Address.
#include <util/types.h>

#include <cpu/common.h>

#include <cstdint>

struct MemState;

CPUStatePtr init_cpu(bool cpu_opt, SceUID thread_id, std::size_t processor_id, MemState &mem);
int run(CPUState &state);
int step(CPUState &state);
void stop(CPUState &state);
// Force a core out of translated code at its next block boundary. Callable from
// another thread; a no-op on cores that cannot be preempted.
void preempt(CPUState &state, bool release_core);
void set_thread_id(CPUState &state, SceUID thread_id);
SceUID get_thread_id(CPUState &state);
uint32_t read_reg(CPUState &state, size_t index);
float read_float_reg(CPUState &state, size_t index);
void write_float_reg(CPUState &state, size_t index, float value);
uint32_t read_sp(CPUState &state);
uint32_t read_pc(CPUState &state);
uint32_t read_lr(CPUState &state);
uint32_t read_tpidruro(CPUState &state);
void write_reg(CPUState &state, size_t index, uint32_t value);
void write_sp(CPUState &state, uint32_t value);
void write_pc(CPUState &state, uint32_t value);
void write_lr(CPUState &state, uint32_t value);
void write_tpidruro(CPUState &state, uint32_t value);
bool is_thumb_mode(CPUState &state);
CPUContext save_context(CPUState &state);
void load_context(CPUState &state, const CPUContext &ctx);
std::size_t get_processor_id(CPUState &state);
void invalidate_jit_cache(CPUState &state, Address start, size_t length);

uint32_t read_fpscr(CPUState &state);
void write_fpscr(CPUState &state, uint32_t value);
uint32_t read_cpsr(CPUState &state);
void write_cpsr(CPUState &state, uint32_t value);

uint32_t stack_alloc(CPUState &state, size_t size);
uint32_t stack_free(CPUState &state, size_t size);

void clear_exclusive(CPUState &state);

#ifdef __SWITCH__
// Statistics from releasing the shared libnx code-memory pool before handing
// the process back to hbloader.
struct SwitchJitPoolShutdownResult {
    std::size_t regions_closed = 0;
    std::size_t live_slices = 0;
    uint32_t close_result = 0;
};

SwitchJitPoolShutdownResult switch_shutdown_jit_code_pool();
#endif

#ifdef VITA3K_NATIVE_CPU
// Native execution (native_cpu.cpp): code placed in guest memory, ARM state.
// An import veneer reports a call to the import `nid` and resumes in the
// caller; import stubs branch to it. The halt code ends a guest function
// that returns to it.
inline constexpr std::size_t NATIVE_IMPORT_VENEER_SIZE = 5 * sizeof(uint32_t);
inline constexpr std::size_t NATIVE_HALT_CODE_SIZE = 2 * sizeof(uint32_t);
void native_make_import_veneer(uint32_t *veneer, uint32_t nid);
void native_make_halt_code(uint32_t *code);
// Turns the guest's reads of its TLS register into reads of the one native
// execution loads for it; returns how many were rewritten.
std::size_t native_patch_tls_reads(uint8_t *code, std::size_t size);
#endif

// Debugging helpers
std::string disassemble(CPUState &state, uint64_t at, bool thumb, uint16_t *insn_size = nullptr);
std::string disassemble(CPUState &state, uint64_t at, uint16_t *insn_size = nullptr);
bool hit_breakpoint(CPUState &state);
void trigger_breakpoint(CPUState &state);
void set_log_code(CPUState &state, bool log);

// Thread-local CPU state for signal handler access (exception handlers)
void set_current_cpu_state(CPUState *state);
CPUState *get_current_cpu_state();
void set_log_mem(CPUState &state, bool log);
bool get_log_code(CPUState &state);
bool get_log_mem(CPUState &state);
