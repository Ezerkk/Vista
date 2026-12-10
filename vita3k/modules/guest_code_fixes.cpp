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

// From Vita3K-Plus (nckstwrt), whose analysis the comments below are. Vista
// runs the guest's code natively, so the bytes are written with
// write_guest_code (code pages and the instruction cache).

#include <modules/guest_code_fixes.h>
#include <modules/module_parent.h>

#include <cpu/state.h>
#include <display/state.h>
#include <emuenv/state.h>
#include <kernel/state.h>
#include <kernel/types.h>
#include <mem/functions.h>
#include <module/module.h>
#include <util/log.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct GuestCodeFix {
    const char *module; // what SceKernelModuleInfo::module_name starts with
    const char *description;
    const char *pattern; // hex bytes to find; ?? matches any byte
    const char *replacement; // hex bytes written over the start of the match; ?? keeps the byte that is there
};

constexpr const char *NFS_MOST_WANTED = "Hawaii_VITA";
constexpr const char *EPIC_MICKEY_2 = "LaunchPSVita_Final";

// clang-format off
constexpr GuestCodeFix fixes[] = {
    // This is for libfios2 as shipped with Resistance: Burning Skies, Sonic & All-Stars Racing Transformed, Madden NFL 13 and
    // Need for Speed Most Wanted. "ExecuteChunk" drops the scheduler lock while it dispatches a chunk. On "would block" it puts
    // the chunk back and advances the scan cursor with cursor + 1. A kick that occurs in between (e.g. a zlib job finishing
    // sets the cursor to 0 and signals a scheduler that is not waiting yet) becomes 1, so the entry at queue position 0
    // is never looked at again. i.e. A finished decompression job stays queued holding the archive buffers and every later
    // read waits behind it. Later libfios2 builds guard the increment with a kick counter. Here the cursor only advances
    // while it is still non-zero.
    {
        "SceLibFios2",
        "scheduler no longer loses a kick while re-queueing a blocked chunk",
        "41 F2 7C 00 58 F8 00 20 40 46 39 1C ?? ?? ?? ?? " // movw r0,#0x107c; ldr.w r2,[r8,r0]; mov r0,r8; adds r1,r7,#0; bl insert
        "58 F8 04 00 01 30 48 F8 04 00 02 E0 28 1C ?? ?? ?? ?? " // ldr.w r0,[r8,r4]; adds r0,#1; str.w r0,[r8,r4]; b would_block; adds r0,r5,#0; bl lock
        "1E 20 C8 F2 82 00", // would_block: movs r0,#0x1e; movt r0,#0x8082
        "08 EB 04 06 B2 68 40 46 39 1C 00 BF ?? ?? ?? ?? " // add.w r6,r8,r4; ldr r2,[r6,#8]; mov r0,r8; adds r1,r7,#0; nop; bl insert
        "30 68 10 B1 01 30 30 60 00 BF", // ldr r0,[r6]; cbz r0,b; adds r0,#1; str r0,[r6]; nop (b would_block follows)
    },
    // This is for libsceavplayer as loaded from the firmware. sceAvPlayerJumpToTime reads the player state, posts the jump
    // to the controller thread and then sleeps in 100 us steps until the state differs from what it read, for as long as
    // it takes. The controller calls the game back when a jump completes, and Killzone Mercenary holds its own lock across
    // JumpToTime while its callback takes that same lock. If the callback for one jump arrives while the next JumpToTime
    // is waiting, the controller blocks on the lock, never takes the new jump and the wait never ends. On hardware the
    // callback lands within a few ms but here the controller can run late. The wait now gives up after 1000 checks and
    // returns success, so the game releases its lock, the callback finishes and the controller takes the queued jump. The
    // state getter the loop called (r0 + 0x50) is inlined to make room for the count.
    {
        "SceAvPlayer",
        "sceAvPlayerJumpToTime no longer waits forever for the player to take the jump",
        "DB F8 B0 00 DD E9 04 67 04 F0 BD FE 90 F9 00 40 " // ldr.w r0,[fp,#0xb0]; ldrd r6,r7,[sp,#0x10]; bl state; ldrsb.w r4,[r0]
        "3B 1C DB F8 B0 00 32 1C 05 21 05 F0 10 FF " // adds r3,r7,#0; ldr.w r0,[fp,#0xb0]; adds r2,r6,#0; movs r1,#5; bl post
        "00 28 02 DA 5F F0 FF 30 0C E0 " // cmp r0,#0; bge poll; movs.w r0,#-1; b epilogue
        "DB F8 B0 00 04 F0 AB FE 90 F9 00 00 A0 42 03 D1 " // poll: ldr.w r0,[fp,#0xb0]; bl state; ldrsb.w r0,[r0]; cmp r0,r4; bne done
        "64 20 0B F0 00 E8 F3 E7 06 98", // movs r0,#100; blx sceKernelDelayThread; b poll; done: ldr r0,[sp,#0x18]
        "DB F8 B0 00 DD E9 04 67 90 F9 50 40 " // ldr.w r0,[fp,#0xb0]; ldrd r6,r7,[sp,#0x10]; ldrsb.w r4,[r0,#0x50]
        "3B 1C 32 1C 05 21 05 F0 14 FF " // adds r3,r7,#0; adds r2,r6,#0; movs r1,#5; bl post
        "00 28 0D DB 40 F2 E8 35 " // cmp r0,#0; blt fail; movw r5,#1000
        "DB F8 B0 00 90 F9 50 00 A0 42 0A D1 01 3D 08 D0 " // poll: ldr.w r0,[fp,#0xb0]; ldrsb.w r0,[r0,#0x50]; cmp r0,r4; bne done; subs r5,#1; beq done
        "64 20 0B F0 04 E8 F3 E7 " // movs r0,#100; blx sceKernelDelayThread; b poll
        "5F F0 FF 30 02 E0 00 BF 00 BF 06 98", // fail: movs.w r0,#-1; b epilogue; nop; nop; done: ldr r0,[sp,#0x18]
    },
    // This is for Need for Speed Most Wanted. The colour of a picture of its menus goes through VZIP with the same register
    // twice, which ARM leaves undefined: the Vita keeps the upper half, the Switch the lower one, and the videos, the logo
    // and every other picture were drawn with the colour 0.
    {
        NFS_MOST_WANTED,
        "the pictures of the menus and the videos keep their colour",
        "01 BA 41 EC 11 1B B2 FF 81 11 B6 FF C0 01 A0 FF 50 0E 70 47", // rev r1,r0; vmov d1,r1,r1; vzip.8 d1,d1; vzip.16 q0,q0; vcvt.f32.u32 q0,q0,#32; bx lr
        "01 BA A0 EE 10 1B B2 FF 81 01 B6 FF 81 01 A0 FF 50 0E 70 47", // rev r1,r0; vdup.32 q0,r1; vzip.8 d0,d1; vzip.16 d0,d1; vcvt.f32.u32 q0,q0,#32; bx lr
    },
};
// clang-format on

// -1 stands for ??
std::vector<int> parse_bytes(std::string_view text) {
    std::vector<int> bytes;
    for (size_t pos = 0; pos + 1 < text.size(); pos += 3)
        bytes.push_back(text[pos] == '?' ? -1 : std::stoi(std::string(text.substr(pos, 2)), nullptr, 16));
    return bytes;
}

// Where the executable segments of a module hold a pattern
std::vector<Address> find_code(const MemState &mem, const SceKernelModuleInfo &module, const std::vector<int> &pattern) {
    std::vector<Address> sites;
    for (const SceKernelSegmentInfo &segment : module.segments) {
        // executable segments only (perms holds the ELF flags; 1 = X)
        if ((segment.perms & 1) == 0 || !segment.vaddr || segment.memsz < pattern.size())
            continue;
        const uint8_t *const code = segment.vaddr.cast<const uint8_t>().get(mem);
        const auto matches = [](uint8_t byte, int expected) { return expected < 0 || byte == expected; };
        for (const uint8_t *it = code; (it = std::search(it, code + segment.memsz, pattern.begin(), pattern.end(), matches)) != code + segment.memsz; ++it)
            sites.push_back(segment.vaddr.address() + static_cast<Address>(it - code));
    }
    return sites;
}

// The 16 bits that a Thumb movw or movt loads
uint32_t mov_immediate(const MemState &mem, Address address) {
    uint16_t code[2];
    std::memcpy(code, Ptr<const uint8_t>(address).get(mem), sizeof(code));
    return (code[0] & 0xF) << 12 | (code[0] >> 10 & 1) << 11 | (code[1] >> 12 & 7) << 8 | (code[1] & 0xFF);
}

// The 32 bits that a Thumb movw and a movt load
uint32_t mov_value(const MemState &mem, Address low, Address high) {
    return mov_immediate(mem, low) | mov_immediate(mem, high) << 16;
}

bool is_module(const SceKernelModuleInfo &module, std::string_view name) {
    return std::string_view(module.module_name).starts_with(name);
}

// The frame limiter of Need for Speed Most Wanted (CgsSystem::FrameRateManager), times in microseconds
struct NfsFrameLimiter {
    uint32_t mode;
    uint32_t pad;
    uint64_t last_time;
    uint64_t elapsed;
    uint64_t tolerance;
    uint64_t step;
    int32_t last_steps;
    int32_t steps;
    int32_t extra_steps;
};
static_assert(offsetof(NfsFrameLimiter, step) == 32 && offsetof(NfsFrameLimiter, extra_steps) == 48);

// Where this version of the game keeps its frame rate, read from its code
struct {
    Address modules = 0; // its table of modules
    uint32_t steps[2] = {}; // the length of a step, normal and catching up, in its system module
    uint32_t limiter = 0; // in the game object
    uint32_t most_steps = 0; // in a frame, in the game object
} nfs;

// The limiter waits for one step of the game, 1/30 s, on the clock, so a faster vblank alone changed nothing. The engine
// also takes steps of 1/60 s. With 2 of them a frame at most, it would run in slow motion below 30 fps.
void find_nfs_frame_rate(EmuEnvState &emuenv, const SceKernelModuleInfo &module) {
    MemState &mem = emuenv.mem;
    const auto find_one = [&](std::string_view pattern) {
        const std::vector<Address> sites = find_code(mem, module, parse_bytes(pattern));
        return sites.size() == 1 ? sites.front() : 0;
    };
    // movw r0,#0x8889; movt r0,#0x3d08; vmov s16,r0; movw r0,#0x8889; movt r0,#0x3d08; str.w r0,[r4,step]; movs r5,#1; str.w r0,[r4,step]
    const Address step = find_one("48 F6 89 00 C3 F6 08 50 08 EE 10 0A 48 F6 89 00 C3 F6 08 50 C4 F8 ?? ?? 01 25 C4 F8 ?? ??");
    // movw r0,x; movt r0,x; movs r1,#2; str.w r1,[r9,r0]; movw r0,most_steps; movt r0,most_steps; strb.w r1,[r9,r0]
    const Address most = find_one("?? ?? ?? ?? C0 F2 ?? 00 02 21 49 F8 00 10 ?? ?? ?? ?? C0 F2 ?? 00 09 F8 00 10");
    // movw r1,modules; adds.w r0,r0,x; movt r1,modules; str r0,[r1,#0x38]; movw r0,x; str r5,[r1,#0x70]; movt r0,x
    const Address modules = find_one("?? ?? ?? ?? 10 F5 ?? ?? ?? ?? ?? ?? 88 63 ?? ?? ?? ?? 0D 67 C0 F2 ?? 00");
    const uint32_t x = most ? mov_value(mem, most, most + 4) : 0;
    const uint32_t most_steps = most ? mov_value(mem, most + 14, most + 18) : 0;
    if (!step || !most || !modules || most_steps != x + 5) {
        LOG_WARN("{}: another version, it stays at 30 fps", module.module_name);
        return;
    }
    const auto stored_at = [&mem](Address store) { return *Ptr<const uint16_t>(store + 2).get(mem) & 0xFFFu; };
    nfs = { .modules = mov_value(mem, modules, modules + 8), .steps = { stored_at(step + 20), stored_at(step + 26) }, .limiter = x - 60, .most_steps = most_steps };
    // Each step waits for a vblank (sceTouchRead), and its videos keep to the clock: with the vblank at 60 Hz they fell to 20 fps
    emuenv.display.rest_in_videos = false;
    if (emuenv.display.vblank_rate <= 60)
        return;

    constexpr uint16_t one_60th = 0x4088; // movt r0,#0x3c88
    constexpr uint16_t three_steps[] = { 0x3005, 0x2103, 0xF809, 0x1000, 0xF3AF, 0x8000 }; // adds r0,#5; movs r1,#3; strb.w r1,[r9,r0]; nop.w
    if (write_guest_code(mem, most + 14, three_steps, sizeof(three_steps)) && write_guest_code(mem, step + 6, &one_60th, sizeof(one_60th))
        && write_guest_code(mem, step + 18, &one_60th, sizeof(one_60th)))
        LOG_INFO("{}: 60 fps (guest code fix at 0x{:08X})", module.module_name, step);
    else
        LOG_ERROR("{}: writing the guest code at 0x{:08X} failed", module.module_name, step);
}

// Where a Thumb bl goes
Address call_target(const MemState &mem, Address address) {
    uint16_t code[2];
    std::memcpy(code, Ptr<const uint8_t>(address).get(mem), sizeof(code));
    const uint32_t sign = code[0] >> 10 & 1;
    const uint32_t i1 = ~(code[1] >> 13 ^ sign) & 1;
    const uint32_t i2 = ~(code[1] >> 11 ^ sign) & 1;
    const uint32_t offset = (sign ? 0xFF000000 : 0) | i1 << 23 | i2 << 22 | (code[0] & 0x3FF) << 12 | (code[1] & 0x7FF) << 1;
    return address + 4 + offset;
}

// Whether a Thumb instruction at address is movw (opcode 0xF240) or movt (opcode 0xF2C0) into reg
bool is_mov(const MemState &mem, Address address, uint32_t opcode, uint32_t reg) {
    uint16_t code[2];
    std::memcpy(code, Ptr<const uint8_t>(address).get(mem), sizeof(code));
    return (code[0] & 0xFBF0) == opcode && (code[1] & 0x8F00) == (reg << 8);
}

// Thumb code that jumps to ARM code or calls it, through ip
std::array<uint16_t, 5> branch_code(Address target, bool call) {
    const auto mov = [](uint32_t opcode, uint32_t value) {
        return std::array{ static_cast<uint16_t>(opcode | (value >> 11 & 1) << 10 | value >> 12), static_cast<uint16_t>((value >> 8 & 7) << 12 | 12 << 8 | (value & 0xFF)) };
    };
    const auto low = mov(0xF240, target & 0xFFFF);
    const auto high = mov(0xF2C0, target >> 16);
    return { low[0], low[1], high[0], high[1], static_cast<uint16_t>(call ? 0x47E0 : 0x4760) }; // movw ip; movt ip; blx ip or bx ip
}

// Disney Epic Mickey 2 caps itself to 30 fps through NiApplication::SetMaxFrameRate(30.0f), which stores 1/fps in
// m_fMinFramePeriod, and steps Havok and its spring integrators at a fixed 30 Hz PhysicsUpdateRate without interpolating
// the character controller between physics steps. Switching m_fMinFramePeriod to 1/60 s and updating the physics world's
// fixed step, fixed-FPS global and spring step to 60 Hz when the vblank is above 60 Hz keeps both rendering and player
// movement smooth at 60 fps.
struct {
    Address app = 0; // NiApplication instance passed to SetMaxFrameRate
    uint32_t min_period = 0; // offset of m_fMinFramePeriod inside NiApplication
    Address game_world = 0; // pointer to the active game world
    uint32_t physics_off = 0; // offset of PhysicsWorldWrapper* inside the game world
    uint32_t step_off = 0; // offset of m_fFixedStep inside PhysicsWorldWrapper
    Address time_scale = 0; // current gameplay time scale (slow-motion / normal)
    Address fixed_fps = 0; // global uint32_t PhysicsUpdateRate (30 or 60)
    Address spring_step = 0; // global float fixed step for spring integrators
} epic_mickey;

void find_epic_mickey_frame_rate(EmuEnvState &emuenv, const SceKernelModuleInfo &module) {
    MemState &mem = emuenv.mem;
    const auto find_one = [&](std::string_view pattern) {
        const std::vector<Address> sites = find_code(mem, module, parse_bytes(pattern));
        return sites.size() == 1 ? sites.front() : 0;
    };
    // NiApplication::SetMaxFrameRate: movw r1,#0xc5ac; movt r1,#0x3727; vmov s1,r1; vcmp.f32 s0,s1; vmrs APSR_nzcv,fpscr; bmi +6; vmov.f32 s1,#1.0; vdiv.f32 s1,s1,s0; vstr s1,[r0,#imm]; bx lr
    const Address site = find_one(
        "4C F2 AC 51 C3 F2 27 71 00 EE 90 1A B4 EE 60 0A F1 EE 10 FA 03 D4 F7 EE 00 0A C0 EE 80 0A C0 ED ?? 0A 70 47");
    if (!site)
        return;
    const uint32_t min_period = static_cast<uint32_t>(*Ptr<const uint8_t>(site + 32).get(mem)) * 4u;
    const Address stub = create_hle_stub(mem, 0xB5060527, "epicMickeySetMaxFrameRate");
    const auto jump = branch_code(stub, false);
    if (!stub || !write_guest_code(mem, site, jump.data(), sizeof(jump)))
        return;

    epic_mickey = { .app = 0, .min_period = min_period };

    // Sole caller of PhysicsWorldWrapper::Update: loads *(game_world)->physics_off into r0 before stepping Havok
    const Address phys_site = find_one(
        "10 B5 82 B0 ?? ?? ?? ?? ?? ?? ?? ?? 00 68 D0 F8 ?? ?? 00 28 20 D0 ?? ?? ?? ?? ?? ?? ?? ?? "
        "09 68 C9 68 00 91 39 B1 04 31 51 E8 00 2F 01 32 41 E8 00 23 00 2B F8 D1 00 A9");
    // ApplyPendingTimeScale: updates physics->m_fFixedStep = pending / fixed_fps and stores pending to time_scale
    const Address ts_site = find_one(
        "00 21 90 ED ?? 0A 00 EE 90 1A B4 EE 60 0A F1 EE 10 FA 00 DC 1F E0 ?? ?? ?? ?? ?? ?? ?? ?? "
        "09 68 71 B1 00 EE 90 1A ?? ?? ?? ?? ?? ?? ?? ?? 09 68 F8 EE 60 0A D1 F8 ?? 10 C0 EE 20 0A "
        "C1 ED ?? 0A ?? ?? ?? ?? ?? ?? ?? ?? 81 ED 00 0A");
    if (phys_site && ts_site
        && is_mov(mem, phys_site + 4, 0xF240, 0) && is_mov(mem, phys_site + 8, 0xF2C0, 0)
        && is_mov(mem, ts_site + 22, 0xF240, 1) && is_mov(mem, ts_site + 26, 0xF2C0, 1)
        && is_mov(mem, ts_site + 38, 0xF240, 1) && is_mov(mem, ts_site + 42, 0xF2C0, 1)
        && is_mov(mem, ts_site + 64, 0xF240, 1) && is_mov(mem, ts_site + 68, 0xF2C0, 1)) {
        const Address game_world = mov_value(mem, phys_site + 4, phys_site + 8);
        const uint16_t phys_ldr = *Ptr<const uint16_t>(phys_site + 16).get(mem);
        const uint32_t physics_off = phys_ldr & 0xFFFu;
        const uint32_t ts_phys_off = *Ptr<const uint16_t>(ts_site + 54).get(mem) & 0xFFFu;
        const uint32_t step_off = static_cast<uint32_t>(*Ptr<const uint8_t>(ts_site + 62).get(mem)) * 4u;
        if ((phys_ldr >> 12) == 0 && mov_value(mem, ts_site + 38, ts_site + 42) == game_world && ts_phys_off == physics_off) {
            const Address fixed_fps = mov_value(mem, ts_site + 22, ts_site + 26);
            const Address time_scale = mov_value(mem, ts_site + 64, ts_site + 68);
            Address spring_step = 0;
            // PhysicsUpdateRate initialization: stores fixed_fps, physics->m_fFixedStep and calls set_spring_step(1/fps)
            const Address init_site = find_one(
                "F7 EE 00 0A BC EE C0 1A ?? ?? ?? ?? ?? ?? ?? ?? 00 68 ?? ?? ?? ?? 80 EE 80 0A ?? ?? ?? ?? "
                "11 EE 10 2A D0 F8 ?? 00 0A 60 80 ED ?? 0A ?? ?? ?? ??");
            if (init_site && is_mov(mem, init_site + 8, 0xF240, 0) && is_mov(mem, init_site + 12, 0xF2C0, 0)
                && mov_value(mem, init_site + 8, init_site + 12) == game_world) {
                const Address setter = call_target(mem, init_site + 44);
                constexpr uint16_t setter_tail[] = { 0xED80, 0x0A00, 0x4770 }; // vstr s0,[r0]; bx lr
                if (is_valid_addr_range_size(mem, setter, 14) && is_mov(mem, setter, 0xF240, 0) && is_mov(mem, setter + 4, 0xF2C0, 0)
                    && std::memcmp(Ptr<const uint8_t>(setter + 8).get(mem), setter_tail, sizeof(setter_tail)) == 0)
                    spring_step = mov_value(mem, setter, setter + 4);
            }
            const Address phys_stub = create_hle_stub(mem, 0xA73D9E21, "epicMickeyPhysicsWorld");
            const auto call = branch_code(phys_stub, true);
            const uint16_t hook_code[] = { call[0], call[1], call[2], call[3], call[4], 0xF3AF, 0x8000 }; // call; nop.w
            if (phys_stub && write_guest_code(mem, phys_site + 4, hook_code, sizeof(hook_code))) {
                epic_mickey.game_world = game_world;
                epic_mickey.physics_off = physics_off;
                epic_mickey.step_off = step_off;
                epic_mickey.time_scale = time_scale;
                epic_mickey.fixed_fps = fixed_fps;
                epic_mickey.spring_step = spring_step;
            }
        }
    }

    LOG_INFO("{}: 60 fps with the vblank above 60 Hz (guest code fix at 0x{:08X}{})", module.module_name, site,
        epic_mickey.game_world ? ", 60 Hz physics" : "");
}

constexpr auto TICK_60HZ = std::chrono::microseconds(16683);

// Ratchet & Clank 1 to 3 run 60 ticks a second and hide every second one, so a faster vblank also ran the games twice as
// fast. The end of a tick asks three times whether the next one is hidden: an even tick before it shows its picture, every
// tick that shows one, and an odd tick after it.
struct {
    Address hide = 0; // the flag of the game, off while it plays its videos
    Address decides = 0; // the second question, the answer holds until it comes again
    bool hidden = true;
    bool even = false;
    std::chrono::steady_clock::time_point due;
} ratchet;

void find_ratchet_ticks(EmuEnvState &emuenv, const SceKernelModuleInfo &module) {
    MemState &mem = emuenv.mem;
    const std::vector<Address> sites = find_code(mem, module, parse_bytes("70 69 10 F0 01 00 04 D1 ?? ?? ?? ?? 00 28 40 F0 ?? 80")); // ldr r0,[r6,#0x14]; ands.w r0,r0,#1; bne odd; bl hidden; cmp r0,#0; bne.w end
    if (sites.size() != 1)
        return;
    const Address hidden = call_target(mem, sites.front() + 8); // movw r0,flag; movt r0,flag; ldrb r0,[r0]; bx lr
    constexpr uint16_t end[] = { 0x7800, 0x4770 };
    if (!is_valid_addr_range_size(mem, hidden, 12) || std::memcmp(Ptr<const uint8_t>(hidden + 8).get(mem), end, sizeof(end)) != 0)
        return;
    const Address flag = mov_value(mem, hidden, hidden + 4);
    const Address stub = create_hle_stub(mem, 0x795231B8, "ratchetHideNextTick");
    const auto jump = branch_code(stub, false);
    if (!stub || !write_guest_code(mem, hidden, jump.data(), sizeof(jump)))
        return;
    ratchet = { .hide = flag, .decides = sites.front() + 22 };
    LOG_INFO("{}: 60 fps with the vblank above 60 Hz (guest code fix at 0x{:08X})", module.module_name, hidden);
}

// The time up to which Jak and Daxter 1 has counted its ticks
std::chrono::steady_clock::time_point jak_counted;

// Jak and Daxter 1 waits for 3 vblanks a frame and counts 3 ticks of 1/60 s for each, so a faster vblank also ran the game
// faster. It can count the ticks that went by. The result of the division that did so on the PS2 is not used any more.
bool find_jak_ticks(EmuEnvState &emuenv, const SceKernelModuleInfo &module) {
    MemState &mem = emuenv.mem;
    const std::vector<Address> sites = find_code(mem, module, parse_bytes("38 6B 39 6C 09 B1 ?? ?? ?? ?? C1 17 02 1C 0B 1C 57 F8 F0 2C")); // ldr r0,[r7,#0x30]; ldr r1,[r7,#0x40]; cbz r1,+4; bl divide; asrs r1,r0,#31; adds r2,r0,#0; adds r3,r1,#0; ldr.w r2,[r7,#-0xf0]
    const Address stub = sites.size() == 1 ? create_hle_stub(mem, 0xD765AAC8, "jakFrameTicks") : 0;
    const auto call = branch_code(stub, true);
    const uint16_t code[] = { 0xF857, 0x0CF0, call[0], call[1], call[2], call[3], call[4], 0x1C02, 0xF3AF, 0x8000 }; // ldr.w r0,[r7,#-0xf0]; the call; adds r2,r0,#0; nop.w
    return stub && write_guest_code(mem, sites.front(), code, sizeof(code));
}

} // namespace

EXPORT(Address, epicMickeyPhysicsWorld) {
    MemState &mem = emuenv.mem;
    if (!epic_mickey.game_world || !is_valid_addr_range_size(mem, epic_mickey.game_world, sizeof(Address)))
        return 0;
    const Address world = *Ptr<const Address>(epic_mickey.game_world).get(mem);
    if (!world || !is_valid_addr_range_size(mem, world + epic_mickey.physics_off, sizeof(Address)))
        return 0;
    const Address physics = *Ptr<const Address>(world + epic_mickey.physics_off).get(mem);
    if (!physics || !is_valid_addr_range_size(mem, physics + epic_mickey.step_off, sizeof(float)))
        return physics;

    const bool fast = emuenv.display.vblank_rate > 60;
    const float step = fast ? 1.f / 60.f : 1.f / 30.f;
    float scale = 1.f;
    if (epic_mickey.time_scale && is_valid_addr_range_size(mem, epic_mickey.time_scale, sizeof(float))) {
        const float current = *Ptr<const float>(epic_mickey.time_scale).get(mem);
        if (current > 0.f && std::isfinite(current))
            scale = current;
    }
    *Ptr<float>(physics + epic_mickey.step_off).get(mem) = scale * step;
    if (epic_mickey.fixed_fps && is_valid_addr_range_size(mem, epic_mickey.fixed_fps, sizeof(uint32_t))) {
        uint32_t &fps = *Ptr<uint32_t>(epic_mickey.fixed_fps).get(mem);
        if (fps == 30u || fps == 60u)
            fps = fast ? 60u : 30u;
    }
    if (epic_mickey.spring_step && is_valid_addr_range_size(mem, epic_mickey.spring_step, sizeof(float)))
        *Ptr<float>(epic_mickey.spring_step).get(mem) = step;
    return physics;
}

EXPORT(void, epicMickeySetMaxFrameRate, Address app) {
    if (!app || !is_valid_addr_range_size(emuenv.mem, app + epic_mickey.min_period, sizeof(float)))
        return;
    epic_mickey.app = app;
    const bool fast = emuenv.display.vblank_rate > 60;
    *Ptr<float>(app + epic_mickey.min_period).get(emuenv.mem) = fast ? 1.f / 60.f : 1.f / 30.f;
    LOG_INFO("Disney Epic Mickey 2: {} fps", fast ? 60 : 30);
}

EXPORT(int, jakFrameTicks, int ticks) {
    if (emuenv.display.vblank_rate <= 60)
        return ticks;
    const auto now = std::chrono::steady_clock::now();
    ticks = static_cast<int>(std::clamp<int64_t>((now - jak_counted + TICK_60HZ / 2) / TICK_60HZ, 1, 4)); // the game takes 4 at most
    jak_counted += ticks * TICK_60HZ;
    // After a load or a pause it goes on from now
    if (std::chrono::abs(now - jak_counted) > TICK_60HZ)
        jak_counted = now;
    return ticks;
}

EXPORT(int, ratchetHideNextTick) {
    const Address from = emuenv.kernel.get_thread(thread_id)->cpu->get_lr() & ~1u;
    if (from == ratchet.decides - 10) {
        ratchet.even = !ratchet.hidden;
    } else if (from == ratchet.decides) {
        const bool hide = *Ptr<const uint8_t>(ratchet.hide).get(emuenv.mem) != 0;
        const auto now = std::chrono::steady_clock::now();
        const auto late = now - ratchet.due;
        if (late > 4 * TICK_60HZ || late < -4 * TICK_60HZ)
            ratchet.due = now;
        // With a fast vblank every tick shows a picture, unless the game falls behind. Only an even tick can be hidden.
        ratchet.hidden = hide && (emuenv.display.vblank_rate <= 60 || (!ratchet.even && late > TICK_60HZ));
        ratchet.due += ratchet.hidden ? 2 * TICK_60HZ : TICK_60HZ;
        ratchet.even = false;
    }
    return ratchet.hidden;
}

void apply_guest_code_fixes(EmuEnvState &emuenv, const SceKernelModuleInfo &module) {
    if (is_module(module, NFS_MOST_WANTED))
        find_nfs_frame_rate(emuenv, module);
    if (is_module(module, EPIC_MICKEY_2))
        find_epic_mickey_frame_rate(emuenv, module);
    if (std::strcmp(module.module_name, "BootVita") == 0 || std::strcmp(module.module_name, "NetBootVita") == 0)
        find_ratchet_ticks(emuenv, module);
    // Jak 2 and 3 measure their frames against the vblank
    if (is_module(module, "Jak2_") || is_module(module, "Jak3_") || (is_module(module, "Jak1_") && find_jak_ticks(emuenv, module))) {
        emuenv.display.keep_60hz = true;
        LOG_INFO("{}: 60 fps with the vblank above 60 Hz", module.module_name);
    }

    for (const GuestCodeFix &fix : fixes) {
        if (!is_module(module, fix.module))
            continue;
        const std::vector<int> pattern = parse_bytes(fix.pattern);
        const std::vector<int> replacement = parse_bytes(fix.replacement);

        const std::vector<Address> sites = find_code(emuenv.mem, module, pattern);
        if (sites.empty())
            continue;
        if (sites.size() > 1) {
            LOG_WARN("{}: {}: code found {} times, not applied", module.module_name, fix.description, sites.size());
            continue;
        }

        // each run of replaced bytes is written front to back and read back
        const Address site = sites.front();
        bool applied = true;
        for (size_t start = 0; start < replacement.size() && applied;) {
            if (replacement[start] < 0) {
                start++;
                continue;
            }
            size_t end = start;
            std::vector<uint8_t> run;
            while (end < replacement.size() && replacement[end] >= 0)
                run.push_back(static_cast<uint8_t>(replacement[end++]));
            const Address at = site + static_cast<Address>(start);
            applied = write_guest_code(emuenv.mem, at, run.data(), static_cast<uint32_t>(run.size()))
                && std::memcmp(Ptr<const uint8_t>(at).get(emuenv.mem), run.data(), run.size()) == 0;
            start = end;
        }
        if (applied)
            LOG_INFO("{}: {} (guest code fix at 0x{:08X})", module.module_name, fix.description, site);
        else
            LOG_ERROR("{}: {}: writing the guest code at 0x{:08X} failed", module.module_name, fix.description, site);
    }
}

void update_guest_frame_rate(EmuEnvState &emuenv) {
    MemState &mem = emuenv.mem;
    bool has_nfs = false;
    bool has_epic_mickey = false;
    {
        const std::lock_guard<std::mutex> lock(emuenv.kernel.mutex);
        has_nfs = nfs.modules != 0 && std::ranges::any_of(emuenv.kernel.loaded_modules, [](const auto &module) { return is_module(module.second->info, NFS_MOST_WANTED); });
        has_epic_mickey = epic_mickey.app != 0 && std::ranges::any_of(emuenv.kernel.loaded_modules, [](const auto &module) { return is_module(module.second->info, EPIC_MICKEY_2); });
    }

    if (has_epic_mickey && is_valid_addr_range_size(mem, epic_mickey.app + epic_mickey.min_period, sizeof(float))) {
        const bool fast = emuenv.display.vblank_rate > 60;
        *Ptr<float>(epic_mickey.app + epic_mickey.min_period).get(mem) = fast ? 1.f / 60.f : 1.f / 30.f;
        LOG_INFO("Disney Epic Mickey 2: {} fps", fast ? 60 : 30);
    }

    if (!has_nfs)
        return;

    const auto read_address = [&mem](Address address) {
        return is_valid_addr_range_size(mem, address, sizeof(Address)) ? *Ptr<const Address>(address).get(mem) : 0;
    };
    const Address system_state = read_address(nfs.modules + 12);
    const Address system = system_state ? read_address(system_state + 4) : 0;
    const Address game = system - 16; // the system module is its first part
    if (!system || !is_valid_addr_range_size(mem, game, nfs.most_steps + 1))
        return;
    float &step = *Ptr<float>(system + nfs.steps[0]).get(mem);
    float &catching_up = *Ptr<float>(system + nfs.steps[1]).get(mem);
    NfsFrameLimiter &limiter = *Ptr<NfsFrameLimiter>(game + nfs.limiter).get(mem);
    if (step != catching_up || std::abs(step * 1e6f - static_cast<float>(limiter.step)) > 2.f) {
        LOG_WARN("Need for Speed Most Wanted: frame rate not found, the vblank rate counts from the next start");
        return;
    }

    const bool fast = emuenv.display.vblank_rate > 60;
    step = catching_up = fast ? 1.f / 60.f : 1.f / 30.f;
    *Ptr<uint8_t>(game + nfs.most_steps).get(mem) = fast ? 3 : 2;
    // It counts from zero again, as when the game starts
    limiter.step = fast ? 16666 : 33333;
    limiter.tolerance = limiter.step / 10;
    limiter.last_time = limiter.elapsed = 0;
    limiter.last_steps = limiter.steps = limiter.extra_steps = 0;
    LOG_INFO("Need for Speed Most Wanted: {} fps", fast ? 60 : 30);
}
