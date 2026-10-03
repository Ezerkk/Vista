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

#include <cpu/impl/interface.h>

#include <atomic>
#include <cstddef>
#include <cstdint>

struct CPUState;

/*! \brief The guest's registers while it is not running, and the host state
 * native_cpu_enter restores when the guest leaves (offsets: native_switch.S). */
struct alignas(8) NativeContext {
    uint32_t r[16]; // r0-r12, sp, lr, pc (pc without the Thumb bit)
    uint32_t cpsr; // the T flag (0x20) selects Thumb
    uint32_t fpscr;
    uint32_t tpidrurw; // the guest's TPIDRURO (see below)
    uint32_t exit_reason;
    uint64_t d[32];
    uint32_t host_sp;
    uint32_t host_fpscr;
    uint32_t host_tpidrurw;
    uint32_t pad;
    // Privileged system registers a guest kernel module reads back (emulated
    // by the exception handler, as the recompiler's CP15 does).
    uint32_t sctlr;
    uint32_t dacr;
    // A fault in guest code, filled in by the exception handler.
    uint32_t fault_type;
    uint32_t fault_esr;
    uint32_t fault_pc; // with the Thumb bit
    uint32_t fault_address;
    uint32_t fault_instruction;
};

static_assert(offsetof(NativeContext, cpsr) == 0x40);
static_assert(offsetof(NativeContext, tpidrurw) == 0x48);
static_assert(offsetof(NativeContext, d) == 0x50);
static_assert(offsetof(NativeContext, host_sp) == 0x150);
static_assert(offsetof(NativeContext, host_tpidrurw) == 0x158);

/*! \brief Runs guest code on the CPU itself (the 32-bit Switch build, where
 * guest addresses are host addresses).
 *
 * run() switches to the guest's registers and branches to its pc. Guest code
 * returns to Vita3K in two ways, both set up by the loader and the kernel:
 * an import stub branches to an import veneer (native_make_import_veneer),
 * which reports an import call the way Vita3K's svc stubs do (pc after the
 * call, NID at pc + 4); and a function returning to the halt address
 * (native_make_halt_code) ends run() with 1.
 *
 * Guest code that traps (privileged instructions in the kernel modules Vita3K
 * loads, or a real fault) reaches the libnx exception handler in
 * native_cpu.cpp, which emulates what the recompiler emulated or ends the
 * guest run with the fault (run() returns -1).
 *
 * The guest's TLS pointer is TPIDRURO on a Vita, but on Horizon that register
 * holds the host thread's TLS block and cannot be set from user mode, so the
 * loader rewrites the guest's reads of it into reads of TPIDRURW
 * (native_patch_tls_reads), which run() loads with the guest's value. */
class NativeCPU final : public CPUInterface {
public:
    NativeCPU(CPUState *state, std::size_t processor_id);

    int run() override;
    void stop() override;

    uint32_t get_reg(uint8_t idx) override { return ctx.r[idx]; }
    void set_reg(uint8_t idx, uint32_t val) override;

    uint32_t get_sp() override { return ctx.r[13]; }
    void set_sp(uint32_t val) override { ctx.r[13] = val; }

    uint32_t get_pc() override { return ctx.r[15]; }
    void set_pc(uint32_t val) override;

    uint32_t get_lr() override { return ctx.r[14]; }
    void set_lr(uint32_t val) override { ctx.r[14] = val; }

    uint32_t get_cpsr() override { return ctx.cpsr; }
    void set_cpsr(uint32_t val) override { ctx.cpsr = val; }

    uint32_t get_tpidruro() override { return ctx.tpidrurw; }
    void set_tpidruro(uint32_t val) override { ctx.tpidrurw = val; }

    float get_float_reg(uint8_t idx) override;
    void set_float_reg(uint8_t idx, float val) override;

    uint32_t get_fpscr() override { return ctx.fpscr; }
    void set_fpscr(uint32_t val) override { ctx.fpscr = val; }

    CPUContext save_context() override;
    void load_context(const CPUContext &new_ctx) override;
    void invalidate_jit_cache(Address, size_t) override {}

    bool is_thumb_mode() override { return (ctx.cpsr & 0x20) != 0; }
    int step() override;

    bool hit_breakpoint() override { return false; }
    void trigger_breakpoint() override {}
    void set_log_code(bool) override {}
    void set_log_mem(bool) override {}
    bool get_log_code() override { return false; }
    bool get_log_mem() override { return false; }

    void clear_exclusive() override;
    std::size_t processor_id() const override { return core; }

private:
    CPUState *parent;
    std::size_t core;
    NativeContext ctx{};
    std::atomic<bool> stop_requested{ false };
};
