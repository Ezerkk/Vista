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

#include "fe_lang.h"

#include <cstdio>

namespace vfe {

namespace {

// A flat JSON object of strings (all a language file holds), with its escapes.
bool read_json_strings(const std::string &text, std::unordered_map<std::string, std::string> &out) {
    size_t i = 0;
    const auto space = [&] {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\n' || text[i] == '\r' || text[i] == '\t'))
            i++;
    };
    const auto put_utf8 = [](std::string &s, uint32_t cp) {
        if (cp < 0x80) {
            s += static_cast<char>(cp);
        } else if (cp < 0x800) {
            s += static_cast<char>(0xC0 | (cp >> 6));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            s += static_cast<char>(0xE0 | (cp >> 12));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            s += static_cast<char>(0xF0 | (cp >> 18));
            s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        }
    };
    const auto hex4 = [&](uint32_t &cp) {
        if (i + 4 > text.size())
            return false;
        cp = 0;
        for (int k = 0; k < 4; k++) {
            const char c = text[i++];
            cp <<= 4;
            if (c >= '0' && c <= '9')
                cp |= c - '0';
            else if (c >= 'a' && c <= 'f')
                cp |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                cp |= c - 'A' + 10;
            else
                return false;
        }
        return true;
    };
    const auto read_string = [&](std::string &s) {
        if (i >= text.size() || text[i] != '"')
            return false;
        i++;
        while (i < text.size() && text[i] != '"') {
            char c = text[i++];
            if (c != '\\') {
                s += c;
                continue;
            }
            if (i >= text.size())
                return false;
            c = text[i++];
            switch (c) {
            case 'n': s += '\n'; break;
            case 't': s += '\t'; break;
            case 'r': s += '\r'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'u': {
                uint32_t cp = 0;
                if (!hex4(cp))
                    return false;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < text.size() && text[i] == '\\' && text[i + 1] == 'u') {
                    i += 2;
                    uint32_t low = 0;
                    if (!hex4(low) || low < 0xDC00 || low > 0xDFFF)
                        return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                }
                put_utf8(s, cp);
                break;
            }
            default: s += c; break; // \" \\ \/
            }
        }
        if (i >= text.size())
            return false;
        i++;
        return true;
    };
    space();
    if (i >= text.size() || text[i++] != '{')
        return false;
    for (;;) {
        space();
        if (i < text.size() && text[i] == '}')
            return true;
        std::string key, value;
        if (!read_string(key))
            return false;
        space();
        if (i >= text.size() || text[i++] != ':')
            return false;
        space();
        if (!read_string(value))
            return false;
        out[key] = value;
        space();
        if (i < text.size() && text[i] == ',') {
            i++;
            continue;
        }
        space();
        return i < text.size() && text[i] == '}';
    }
}

} // namespace

const char *Language::code(int vita_language) {
    static const char *const CODES[] = { "ja", nullptr, "fr", "es", "de", "it", "nl", "pt", "ru", "ko", "zh-Hant", "zh-Hans", "fi", "sv",
        "da", "no", "pl", "pt-BR", nullptr, "tr" };
    return vita_language >= 0 && vita_language < static_cast<int>(sizeof(CODES) / sizeof(CODES[0])) ? CODES[vita_language] : nullptr;
}

void Language::load(const std::vector<std::string> &dirs, int vita_language) {
    const bool same_dirs = dirs == m_dirs;
    if (same_dirs && vita_language == m_language && (!m_words.empty() || !code(vita_language)))
        return;
    if (!same_dirs) {
        m_read.clear();
        m_dirs = dirs;
    } else if (!m_words.empty()) {
        m_read[m_language] = std::move(m_words);
    }
    m_language = vita_language;
    m_words.clear();
    const char *name = code(vita_language);
    if (!name)
        return;
    if (const auto it = m_read.find(vita_language); it != m_read.end()) {
        m_words = it->second;
        return;
    }
    // The screen's own words, then the Store's descriptions (data/store/lang).
    for (const std::string &dir : dirs) {
        std::string text;
        if (FILE *f = dir.empty() ? nullptr : std::fopen((dir + "/" + name + ".json").c_str(), "rb")) {
            char buffer[16384];
            size_t got;
            while ((got = std::fread(buffer, 1, sizeof(buffer), f)) > 0)
                text.append(buffer, got);
            std::fclose(f);
        }
        std::unordered_map<std::string, std::string> words;
        if (read_json_strings(text, words))
            for (auto &[english, translated] : words)
                if (!translated.empty())
                    m_words.emplace(english, std::move(translated));
    }
}

std::string_view Language::operator()(std::string_view english) const {
    if (m_words.empty())
        return english;
    const auto it = m_words.find(english);
    return it == m_words.end() ? english : std::string_view(it->second);
}

// {} takes the next part; {0}..{9} a part by its place, so a language can order
// them its own way (a date's day before its month).
std::string Language::format(std::string_view english, const std::vector<std::string> &parts) const {
    const std::string_view pattern = (*this)(english);
    std::string out;
    size_t next = 0;
    for (size_t i = 0; i < pattern.size(); i++) {
        if (pattern[i] == '{' && i + 1 < pattern.size() && pattern[i + 1] == '}') {
            if (next < parts.size())
                out += parts[next++];
            i++;
        } else if (pattern[i] == '{' && i + 2 < pattern.size() && pattern[i + 1] >= '0' && pattern[i + 1] <= '9' && pattern[i + 2] == '}') {
            const size_t at = static_cast<size_t>(pattern[i + 1] - '0');
            if (at < parts.size())
                out += parts[at];
            i += 2;
        } else {
            out += pattern[i];
        }
    }
    return out;
}

} // namespace vfe
