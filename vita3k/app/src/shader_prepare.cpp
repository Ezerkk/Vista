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

// Shader preparation, the part that reads the game: the GXP programs a game ships,
// found without running it, so the boot step can translate them before its first frame
// (renderer::State::prepare_programs). Programs sit in the executables' segments
// (eboot.bin and the .suprx modules, which may be zlib-compressed) and in loose files.
// Programs a game keeps in its own compressed archives are not found here; the game
// translates those itself, as before.

#include <app/functions.h>

#include <gxm/types.h>
#include <util/elf.h>
#include <util/hash.h>
#include <util/log.h>

#include <fmt/format.h>

#include <miniz.h>
#include <self.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <set>

namespace app {

namespace {

constexpr uint64_t MAX_EXECUTABLE_BYTES = 96ull << 20;
constexpr uint64_t MAX_DATA_FILE_BYTES = 16ull << 20;
// Raw scans of other files stop here, so a game with gigabytes of data does not
// spend minutes reading files that almost never hold programs.
constexpr uint64_t DATA_SCAN_BUDGET = 512ull << 20;
constexpr uint32_t GXP_MAGIC = 0x00505847; // "GXP\0"
constexpr uint32_t SCE_MAGIC = 0x00454353; // "SCE\0"
constexpr uint32_t MAX_PROGRAM_BYTES = 4u << 20;

// What a scan saw, for the log: where programs were looked for and why candidates
// were turned down.
struct ScanStats {
    int files = 0, executables = 0, segments = 0, encrypted_segments = 0;
    uint64_t bytes = 0;
    int signatures = 0, accepted = 0, duplicates = 0, bad_version = 0, bad_size = 0, bad_offsets = 0;
};

struct Candidate {
    fs::path path;
    std::string relative;
    uint64_t size = 0;
    bool executable = false;
};

std::string lower_extension(const fs::path &path) {
    std::string ext = fs_utils::path_to_utf8(path.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::vector<fs::path> game_dirs(const fs::path &vita_fs_path, const std::string &app_path) {
    std::vector<fs::path> dirs;
    for (const char *root : { "ux0/app", "ux0/patch" }) {
        const fs::path dir = vita_fs_path / root / app_path;
        std::error_code ec;
        if (fs::is_directory(dir, ec))
            dirs.push_back(dir);
    }
    return dirs;
}

std::vector<Candidate> candidates(const fs::path &vita_fs_path, const std::string &app_path) {
    std::vector<Candidate> executables, data;
    for (const fs::path &dir : game_dirs(vita_fs_path, app_path)) {
        std::error_code ec;
        fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            const fs::directory_entry &entry = *it;
            std::error_code type_ec;
            if (entry.is_directory(type_ec)) {
                const std::string name = fs_utils::path_to_utf8(entry.path().filename());
                if (name == "sce_sys" || name == "sce_pfs")
                    it.disable_recursion_pending();
                continue;
            }
            if (!entry.is_regular_file(type_ec))
                continue;
            const uint64_t size = entry.file_size(type_ec);
            if (type_ec || size < sizeof(SceGxmProgram))
                continue;
            Candidate candidate;
            candidate.path = entry.path();
            candidate.relative = fs_utils::path_to_utf8(fs::relative(entry.path(), dir.parent_path().parent_path(), type_ec));
            candidate.size = size;
            const std::string ext = lower_extension(entry.path());
            candidate.executable = ext == ".bin" || ext == ".self" || ext == ".suprx" || ext == ".sprx";
            if (candidate.executable && size <= MAX_EXECUTABLE_BYTES)
                executables.push_back(std::move(candidate));
            else if (!candidate.executable && (ext == ".gxp" || size <= MAX_DATA_FILE_BYTES))
                data.push_back(std::move(candidate));
        }
    }

    const auto by_path = [](const Candidate &a, const Candidate &b) { return a.relative < b.relative; };
    std::sort(executables.begin(), executables.end(), by_path);
    // Loose .gxp files first, then the smallest files, within the budget.
    std::sort(data.begin(), data.end(), [](const Candidate &a, const Candidate &b) {
        const bool a_gxp = lower_extension(a.path) == ".gxp", b_gxp = lower_extension(b.path) == ".gxp";
        if (a_gxp != b_gxp)
            return a_gxp;
        return a.size != b.size ? a.size < b.size : a.relative < b.relative;
    });
    uint64_t budget = DATA_SCAN_BUDGET;
    std::vector<Candidate> chosen = std::move(executables);
    for (Candidate &candidate : data) {
        if (candidate.size > budget)
            break;
        budget -= candidate.size;
        chosen.push_back(std::move(candidate));
    }
    return chosen;
}

bool read_file(const fs::path &path, std::vector<uint8_t> &out) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        return false;
    const auto size = static_cast<std::streamoff>(file.tellg());
    if (size <= 0)
        return false;
    out.resize(static_cast<size_t>(size));
    file.seekg(0);
    return static_cast<bool>(file.read(reinterpret_cast<char *>(out.data()), size));
}

template <typename T>
bool read_at(const std::vector<uint8_t> &file, uint64_t offset, T &out) {
    if (offset > file.size() || file.size() - offset < sizeof(T))
        return false;
    std::memcpy(&out, file.data() + offset, sizeof(T));
    return true;
}

// The loadable segments of a SELF (plain segments only; zlib ones inflated) or an ELF.
bool executable_segments(const std::vector<uint8_t> &file, std::vector<std::vector<uint8_t>> &segments, ScanStats &stats) {
    uint32_t magic = 0;
    if (!read_at(file, 0, magic))
        return false;

    if (magic == SCE_MAGIC) {
        SCE_header header{};
        Elf32_Ehdr elf{};
        if (!read_at(file, 0, header) || header.version != 3 || header.header_type != 1 || !read_at(file, header.elf_offset, elf))
            return false;
        for (uint32_t i = 0; i < elf.e_phnum; ++i) {
            Elf32_Phdr phdr{};
            segment_info info{};
            if (!read_at(file, header.phdr_offset + i * sizeof(Elf32_Phdr), phdr) || !read_at(file, header.section_info_offset + i * sizeof(segment_info), info))
                return false;
            if (phdr.p_type != PT_LOAD || phdr.p_filesz == 0)
                continue;
            if (info.encryption != 2) {
                stats.encrypted_segments++;
                continue;
            }
            if (info.offset > file.size() || info.length > file.size() - info.offset)
                continue;
            if (info.compression == 2) {
                std::vector<uint8_t> segment(phdr.p_filesz);
                mz_ulong length = phdr.p_filesz;
                if (mz_uncompress(segment.data(), &length, file.data() + info.offset, static_cast<mz_ulong>(info.length)) == MZ_OK) {
                    segment.resize(length);
                    segments.push_back(std::move(segment));
                }
            } else {
                const uint64_t length = std::min<uint64_t>(info.length, phdr.p_filesz);
                segments.emplace_back(file.begin() + info.offset, file.begin() + info.offset + length);
            }
        }
        return true;
    }

    if (file.size() >= 4 && file[0] == 0x7F && file[1] == 'E' && file[2] == 'L' && file[3] == 'F') {
        Elf32_Ehdr elf{};
        if (!read_at(file, 0, elf))
            return false;
        for (uint32_t i = 0; i < elf.e_phnum; ++i) {
            Elf32_Phdr phdr{};
            if (!read_at(file, elf.e_phoff + i * sizeof(Elf32_Phdr), phdr))
                return false;
            if (phdr.p_type != PT_LOAD || phdr.p_filesz == 0 || phdr.p_offset > file.size() || phdr.p_filesz > file.size() - phdr.p_offset)
                continue;
            segments.emplace_back(file.begin() + phdr.p_offset, file.begin() + phdr.p_offset + phdr.p_filesz);
        }
        return true;
    }
    return false;
}

// A GXP program at p, with avail bytes after it: every offset its header gives stays
// inside the program, so the translator never reads past the copy made of it.
enum class Plausible { yes, no_magic, bad_version, bad_size, bad_offsets };

Plausible plausible_program(const uint8_t *p, size_t avail) {
    SceGxmProgram header{};
    if (avail < sizeof(header))
        return Plausible::no_magic;
    std::memcpy(&header, p, sizeof(header));
    if (header.magic != GXP_MAGIC)
        return Plausible::no_magic;
    if (header.major_version != 1 || header.minor_version < 4 || header.minor_version > 15)
        return Plausible::bad_version;
    if (header.size < sizeof(SceGxmProgram) || header.size > avail || header.size > MAX_PROGRAM_BYTES)
        return Plausible::bad_size;
    if (header.parameter_count > 4096 || header.literals_count > (1u << 16) || header.primary_program_instr_count > (1u << 20))
        return Plausible::bad_offsets;

    const uint64_t size = header.size;
    const auto within = [size](size_t field, uint32_t offset, uint64_t extent) {
        return offset == 0 || field + offset + extent <= size;
    };
    const bool inside = within(offsetof(SceGxmProgram, parameters_offset), header.parameters_offset, uint64_t(header.parameter_count) * sizeof(SceGxmProgramParameter))
        && within(offsetof(SceGxmProgram, varyings_offset), header.varyings_offset, 0)
        && within(offsetof(SceGxmProgram, primary_program_offset), header.primary_program_offset, uint64_t(header.primary_program_instr_count) * 8)
        && within(offsetof(SceGxmProgram, secondary_program_offset), header.secondary_program_offset, 0)
        && within(offsetof(SceGxmProgram, secondary_program_offset_end), header.secondary_program_offset_end, 0)
        && within(offsetof(SceGxmProgram, literals_offset), header.literals_offset, uint64_t(header.literals_count) * 8)
        && within(offsetof(SceGxmProgram, uniform_buffer_offset), header.uniform_buffer_offset, 0)
        && within(offsetof(SceGxmProgram, dependent_sampler_offset), header.dependent_sampler_offset, 0)
        && within(offsetof(SceGxmProgram, container_offset), header.container_offset, 0);
    // sampler_query_info_offset is not checked: nothing reads it, and real programs
    // carry values past their end there.
    return inside ? Plausible::yes : Plausible::bad_offsets;
}

void scan(const uint8_t *data, size_t length, std::vector<std::vector<uint32_t>> &programs, std::set<Sha256Hash> &seen, ScanStats &stats) {
    stats.bytes += length;
    size_t offset = 0;
    while (offset + sizeof(SceGxmProgram) <= length) {
        const auto *hit = static_cast<const uint8_t *>(std::memchr(data + offset, 'G', length - offset));
        if (!hit)
            return;
        const size_t position = hit - data;
        const Plausible verdict = plausible_program(hit, length - position);
        if (verdict != Plausible::no_magic)
            stats.signatures++;
        if (verdict != Plausible::yes) {
            stats.bad_version += verdict == Plausible::bad_version;
            stats.bad_size += verdict == Plausible::bad_size;
            stats.bad_offsets += verdict == Plausible::bad_offsets;
            offset = position + 1;
            continue;
        }
        stats.accepted++;
        uint32_t size = 0;
        std::memcpy(&size, hit + offsetof(SceGxmProgram, size), sizeof(size));
        if (!seen.insert(sha256(hit, size)).second)
            stats.duplicates++;
        else {
            // Word-aligned for SceGxmProgram, with zeroed slack after the program.
            std::vector<uint32_t> words((size + 3) / 4 + 4, 0);
            std::memcpy(words.data(), hit, size);
            programs.push_back(std::move(words));
        }
        offset = position + size;
    }
}

} // namespace

std::string game_shader_signature(const fs::path &vita_fs_path, const std::string &app_path) {
    const std::vector<Candidate> files = candidates(vita_fs_path, app_path);
    if (files.empty())
        return {};
    std::string text = "shader-prepare 1\n";
    for (const Candidate &candidate : files)
        text += candidate.relative + '\t' + std::to_string(candidate.size) + '\n';
    return hex_string(sha256(text.data(), text.size()));
}

std::vector<std::vector<uint32_t>> find_game_shaders(const fs::path &vita_fs_path, const std::string &app_path, std::string *report) {
    std::vector<std::vector<uint32_t>> programs;
    std::set<Sha256Hash> seen;
    std::vector<uint8_t> file;
    ScanStats stats;
    for (const Candidate &candidate : candidates(vita_fs_path, app_path)) {
        if (!read_file(candidate.path, file))
            continue;
        stats.files++;
        std::vector<std::vector<uint8_t>> segments;
        if (candidate.executable && executable_segments(file, segments, stats)) {
            stats.executables++;
            stats.segments += static_cast<int>(segments.size());
            for (const auto &segment : segments)
                scan(segment.data(), segment.size(), programs, seen, stats);
        } else {
            scan(file.data(), file.size(), programs, seen, stats);
        }
    }
    if (report)
        *report = fmt::format("{} files read ({} MiB; {} executables, {} segments, {} encrypted segments skipped); "
                              "{} GXP signatures: {} taken ({} repeats), {} bad version, {} bad size, {} offsets outside",
            stats.files, stats.bytes >> 20, stats.executables, stats.segments, stats.encrypted_segments,
            stats.signatures, stats.accepted, stats.duplicates, stats.bad_version, stats.bad_size, stats.bad_offsets);
    return programs;
}

} // namespace app
