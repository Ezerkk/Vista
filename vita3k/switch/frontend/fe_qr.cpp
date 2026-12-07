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

// QR codes (ISO/IEC 18004) for the web addresses the home screen shows: byte
// mode, error correction level M, versions 1 to 10. The steps follow the standard:
// the bit stream, Reed-Solomon blocks interleaved, the function patterns, the
// zigzag placement, the mask with the lowest penalty, then format and version bits.

#include "fe_qr.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>

namespace vfe {

namespace {

constexpr int MAX_VERSION = 10;
// Level M, versions 1-10: error correction codewords in each block, and blocks.
constexpr int EC_PER_BLOCK[MAX_VERSION + 1] = { 0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26 };
constexpr int BLOCKS[MAX_VERSION + 1] = { 0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5 };
// Alignment pattern centres (rows and columns), versions 2-10.
constexpr int ALIGN[MAX_VERSION + 1][3] = { {}, {}, { 6, 18 }, { 6, 22 }, { 6, 26 }, { 6, 30 }, { 6, 34 }, { 6, 22, 38 },
    { 6, 24, 42 }, { 6, 26, 46 }, { 6, 28, 50 } };

int align_count(int version) { return version == 1 ? 0 : version < 7 ? 2 : 3; }

// Modules for data and error correction (all but the function patterns).
int raw_modules(int version) {
    int n = (16 * version + 128) * version + 64;
    if (version >= 2) {
        const int align = version / 7 + 2;
        n -= (25 * align - 10) * align - 55;
        if (version >= 7)
            n -= 36;
    }
    return n;
}

int data_codewords(int version) { return raw_modules(version) / 8 - EC_PER_BLOCK[version] * BLOCKS[version]; }

// GF(256) with the polynomial x^8 + x^4 + x^3 + x^2 + 1.
uint8_t gf_mul(uint8_t a, uint8_t b) {
    int z = 0;
    for (int i = 7; i >= 0; i--) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((b >> i) & 1) * a;
    }
    return static_cast<uint8_t>(z);
}

std::vector<uint8_t> rs_divisor(int degree) {
    std::vector<uint8_t> result(degree, 0);
    result[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; i++) {
        for (int j = 0; j < degree; j++) {
            result[j] = gf_mul(result[j], root);
            if (j + 1 < degree)
                result[j] ^= result[j + 1];
        }
        root = gf_mul(root, 0x02);
    }
    return result;
}

std::vector<uint8_t> rs_remainder(const std::vector<uint8_t> &data, const std::vector<uint8_t> &divisor) {
    std::vector<uint8_t> result(divisor.size(), 0);
    for (const uint8_t b : data) {
        const uint8_t factor = b ^ result.front();
        result.erase(result.begin());
        result.push_back(0);
        for (size_t i = 0; i < result.size(); i++)
            result[i] ^= gf_mul(divisor[i], factor);
    }
    return result;
}

struct Grid {
    int size;
    std::vector<uint8_t> dark, function;
    explicit Grid(int s)
        : size(s)
        , dark(s * s, 0)
        , function(s * s, 0) {}
    void set(int x, int y, bool on) {
        dark[y * size + x] = on;
        function[y * size + x] = 1;
    }
    bool at(int x, int y) const { return dark[y * size + x] != 0; }
};

void finder(Grid &g, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            const int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= g.size || y >= g.size)
                continue;
            const int dist = std::max(std::abs(dx), std::abs(dy));
            g.set(x, y, dist != 2 && dist != 4);
        }
}

void format_bits(Grid &g, int mask) {
    const int data = (0 /* level M */ << 3) | mask;
    int rem = data;
    for (int i = 0; i < 10; i++)
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = ((data << 10) | rem) ^ 0x5412;
    const auto bit = [bits](int i) { return ((bits >> i) & 1) != 0; };
    const int s = g.size;
    for (int i = 0; i <= 5; i++)
        g.set(8, i, bit(i));
    g.set(8, 7, bit(6));
    g.set(8, 8, bit(7));
    g.set(7, 8, bit(8));
    for (int i = 9; i < 15; i++)
        g.set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; i++)
        g.set(s - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; i++)
        g.set(8, s - 15 + i, bit(i));
    g.set(8, s - 8, true); // the dark module
}

void version_bits(Grid &g, int version) {
    if (version < 7)
        return;
    int rem = version;
    for (int i = 0; i < 12; i++)
        rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    const long bits = (static_cast<long>(version) << 12) | rem;
    for (int i = 0; i < 18; i++) {
        const bool on = ((bits >> i) & 1) != 0;
        const int a = g.size - 11 + i % 3, b = i / 3;
        g.set(a, b, on);
        g.set(b, a, on);
    }
}

bool masked(int mask, int x, int y) {
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

void apply_mask(Grid &g, int mask) {
    for (int y = 0; y < g.size; y++)
        for (int x = 0; x < g.size; x++)
            if (!g.function[y * g.size + x] && masked(mask, x, y))
                g.dark[y * g.size + x] ^= 1;
}

// The standard's four penalties: runs of one colour, 2x2 blocks, finder-like
// runs, and the balance of dark and light.
long penalty(const Grid &g) {
    const int s = g.size;
    long score = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int a = 0; a < s; a++) {
            int run = 0;
            bool last = false;
            uint32_t window = 0; // the last 11 modules of the line, newest in bit 0
            for (int b = 0; b < s; b++) {
                const bool on = pass == 0 ? g.at(b, a) : g.at(a, b);
                if (b > 0 && on == last) {
                    run++;
                    if (run == 5)
                        score += 3;
                    else if (run > 5)
                        score++;
                } else {
                    run = 1;
                    last = on;
                }
                window = ((window << 1) | (on ? 1u : 0u)) & 0x7FF;
                if (b >= 10 && (window == 0x5D0 || window == 0x05D)) // 1011101 0000, 0000 1011101
                    score += 40;
            }
        }
    for (int y = 0; y + 1 < s; y++)
        for (int x = 0; x + 1 < s; x++) {
            const bool c = g.at(x, y);
            if (c == g.at(x + 1, y) && c == g.at(x, y + 1) && c == g.at(x + 1, y + 1))
                score += 3;
        }
    long dark = 0;
    for (const uint8_t d : g.dark)
        dark += d;
    const long total = static_cast<long>(s) * s;
    const long k = (std::labs(dark * 20 - total * 10) + total - 1) / total - 1;
    score += std::max(0L, k) * 10;
    return score;
}

} // namespace

std::vector<uint8_t> qr_encode(const std::string &text, int &size) {
    size = 0;
    const int length = static_cast<int>(text.size());
    int version = 0;
    for (int v = 1; v <= MAX_VERSION; v++) {
        const int count_bits = v < 10 ? 8 : 16;
        if (4 + count_bits + 8 * length <= data_codewords(v) * 8) {
            version = v;
            break;
        }
    }
    if (!version)
        return {};

    // The bit stream: byte mode, the count, the bytes, the terminator, padding.
    const int capacity = data_codewords(version);
    std::vector<uint8_t> data;
    uint32_t acc = 0;
    int acc_bits = 0, total_bits = 0;
    const auto put = [&](uint32_t value, int bits) {
        for (int i = bits - 1; i >= 0; i--) {
            acc = (acc << 1) | ((value >> i) & 1);
            acc_bits++;
            total_bits++;
            if (acc_bits == 8) {
                data.push_back(static_cast<uint8_t>(acc));
                acc = 0;
                acc_bits = 0;
            }
        }
    };
    put(0x4, 4);
    put(static_cast<uint32_t>(length), version < 10 ? 8 : 16);
    for (const char c : text)
        put(static_cast<uint8_t>(c), 8);
    put(0, std::min(4, capacity * 8 - total_bits));
    if (acc_bits)
        put(0, 8 - acc_bits);
    for (uint8_t pad = 0xEC; static_cast<int>(data.size()) < capacity; pad ^= 0xEC ^ 0x11)
        data.push_back(pad);

    // Blocks with their error correction, interleaved.
    const int blocks = BLOCKS[version], ec_len = EC_PER_BLOCK[version];
    const int raw = raw_modules(version) / 8;
    const int short_blocks = blocks - raw % blocks, short_len = raw / blocks;
    const std::vector<uint8_t> divisor = rs_divisor(ec_len);
    std::vector<std::vector<uint8_t>> parts;
    for (int i = 0, k = 0; i < blocks; i++) {
        const int n = short_len - ec_len + (i < short_blocks ? 0 : 1);
        std::vector<uint8_t> block(data.begin() + k, data.begin() + k + n);
        k += n;
        const std::vector<uint8_t> ec = rs_remainder(block, divisor);
        if (i < short_blocks)
            block.push_back(0); // a gap where the long blocks have one more
        block.insert(block.end(), ec.begin(), ec.end());
        parts.push_back(std::move(block));
    }
    std::vector<uint8_t> codewords;
    for (size_t i = 0; i < parts[0].size(); i++)
        for (int j = 0; j < blocks; j++)
            if (i != static_cast<size_t>(short_len - ec_len) || j >= short_blocks)
                codewords.push_back(parts[j][i]);

    // Function patterns.
    const int s = version * 4 + 17;
    Grid g(s);
    for (int i = 0; i < s; i++) {
        g.set(6, i, i % 2 == 0);
        g.set(i, 6, i % 2 == 0);
    }
    finder(g, 3, 3);
    finder(g, s - 4, 3);
    finder(g, 3, s - 4);
    const int n_align = align_count(version);
    for (int i = 0; i < n_align; i++)
        for (int j = 0; j < n_align; j++) {
            if ((i == 0 && j == 0) || (i == 0 && j == n_align - 1) || (i == n_align - 1 && j == 0))
                continue;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                    g.set(ALIGN[version][i] + dx, ALIGN[version][j] + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
        }
    format_bits(g, 0); // its places, for now
    version_bits(g, version);

    // The codewords in the zigzag, two columns at a time from the right.
    size_t bit = 0;
    for (int right = s - 1; right >= 1; right -= 2) {
        if (right == 6)
            right = 5;
        for (int vert = 0; vert < s; vert++)
            for (int j = 0; j < 2; j++) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? s - 1 - vert : vert;
                if (!g.function[y * s + x] && bit < codewords.size() * 8) {
                    g.dark[y * s + x] = (codewords[bit >> 3] >> (7 - (bit & 7))) & 1;
                    bit++;
                }
            }
    }

    // The mask that reads best.
    int best = 0;
    long best_score = LONG_MAX;
    for (int mask = 0; mask < 8; mask++) {
        apply_mask(g, mask);
        format_bits(g, mask);
        const long score = penalty(g);
        if (score < best_score) {
            best_score = score;
            best = mask;
        }
        apply_mask(g, mask); // undone (XOR)
    }
    apply_mask(g, best);
    format_bits(g, best);
    size = s;
    return g.dark;
}

} // namespace vfe
