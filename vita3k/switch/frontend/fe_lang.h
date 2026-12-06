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

// The home screen in the Vita's languages. data/home/lang/<code>.json in the
// assets maps the English words, as the code writes them, to the language's.
// Text is looked up whole where it is drawn (Fonts::draw and measure,
// Frontend::wrap), so most of it needs nothing at its call; text made of parts
// goes through format(), whose {} take the parts in order. Words a language has
// no entry for are shown in English.

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vfe {

class Language {
public:
    // The Vita's language (SceSystemParamLang), from <dir>/<code>.json in each of
    // dirs. English has no file.
    void load(const std::vector<std::string> &dirs, int vita_language);
    int current() const { return m_language; }
    // The language's words for this English text, or the text itself.
    std::string_view operator()(std::string_view english) const;
    // english with its {} (or {0}..{9}) replaced by the parts, in the language's order.
    std::string format(std::string_view english, const std::vector<std::string> &parts) const;
    template <typename... Parts>
    std::string operator()(std::string_view english, const Parts &...parts) const {
        return format(english, { std::string(parts)... });
    }
    // The file's name for a language ("fr", "zh-Hans"), or nullptr for English.
    static const char *code(int vita_language);

private:
    struct Hash {
        using is_transparent = void;
        size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
    };
    using Words = std::unordered_map<std::string, std::string, Hash, std::equal_to<>>;
    Words m_words;
    int m_language = 1;
    std::vector<std::string> m_dirs;
    // Languages read before (setup's language card goes through them as the
    // cursor moves): kept, so going back to one is not another card read.
    std::unordered_map<int, Words> m_read;
};

} // namespace vfe
