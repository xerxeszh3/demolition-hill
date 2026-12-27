// SPDX-License-Identifier: GPL-3.0-or-later
// Reads JSON that anybody may have written: mods and what others send of them.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace dh::port {

struct Json {
    enum class Is { Nothing, Bool, Number, Text, List, Map };
    Is is = Is::Nothing;
    bool yes = false;
    double number = 0.0;  // finite
    std::string text;     // whole UTF-8
    std::vector<Json> items;        // of a list, or what the keys of a map stand for
    std::vector<std::string> keys;  // each once

    bool is_number() const { return is == Is::Number; }
    bool is_text() const { return is == Is::Text; }
    bool is_list() const { return is == Is::List; }
    bool is_map() const { return is == Is::Map; }
    const Json* find(std::string_view key) const;
};

constexpr int kJsonDeep = 16;
constexpr std::size_t kJsonMost = 40000;  // values in one file

// False with what's wrong, and in which line.
bool read_json(std::string_view from, Json& to, std::string& trouble);

// The most of it that is whole UTF-8 letters, without control characters, up
// to so many letters; and without blanks at either end.
std::string clean_text(std::string_view raw, int most);

}  // namespace dh::port
