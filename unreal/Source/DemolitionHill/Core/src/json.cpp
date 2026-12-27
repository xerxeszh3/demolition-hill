// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dh::port {
namespace {

// Bytes of the letter that starts here, or 0 if it isn't a whole one.
std::size_t letter_at(std::string_view text, std::size_t i) {
    const auto lead = static_cast<unsigned char>(text[i]);
    const std::size_t size = lead < 0x80 ? 1 : lead >= 0xc2 && lead < 0xe0 ? 2 : lead >= 0xe0 && lead < 0xf0 ? 3 : lead >= 0xf0 && lead < 0xf5 ? 4 : 0;
    if (size == 0 || i + size > text.size()) {
        return 0;
    }
    for (std::size_t k = 1; k < size; ++k) {
        if ((static_cast<unsigned char>(text[i + k]) & 0xc0) != 0x80) {
            return 0;
        }
    }
    const auto next = size > 1 ? static_cast<unsigned char>(text[i + 1]) : 0;
    const bool other = (lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) || (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next >= 0x90);
    return other ? 0 : size;
}

void put(std::string& to, std::uint32_t letter) {
    const auto byte = [&](std::uint32_t value) { to.push_back(static_cast<char>(value)); };
    if (letter < 0x80) {
        byte(letter);
    } else if (letter < 0x800) {
        byte(0xc0 | letter >> 6);
        byte(0x80 | (letter & 63));
    } else if (letter < 0x10000) {
        byte(0xe0 | letter >> 12);
        byte(0x80 | (letter >> 6 & 63));
        byte(0x80 | (letter & 63));
    } else {
        byte(0xf0 | letter >> 18);
        byte(0x80 | (letter >> 12 & 63));
        byte(0x80 | (letter >> 6 & 63));
        byte(0x80 | (letter & 63));
    }
}

class Parser {
public:
    Parser(std::string_view text, std::string& trouble) : text_(text), trouble_(trouble) {}

    bool all(Json& to) {
        if (text_.substr(0, 3) == "\xef\xbb\xbf") {
            at_ = 3;
        }
        if (!value(to, 0)) {
            return false;
        }
        blanks();
        return at_ == text_.size() || wrong("there's something after the end");
    }

private:
    bool wrong(const char* what) {
        if (trouble_.empty()) {
            const auto line = std::count(text_.begin(), text_.begin() + static_cast<std::ptrdiff_t>(std::min(at_, text_.size())), '\n') + 1;
            trouble_ = "line " + std::to_string(line) + ": " + what;
        }
        return false;
    }
    void blanks() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\n' || text_[at_] == '\r')) {
            ++at_;
        }
    }
    bool next(char c) {
        blanks();
        if (at_ < text_.size() && text_[at_] == c) {
            ++at_;
            return true;
        }
        return false;
    }
    bool word(std::string_view is) {
        if (text_.substr(at_, is.size()) != is) {
            return false;
        }
        at_ += is.size();
        return true;
    }

    bool value(Json& to, int deep) {
        blanks();
        if (deep > kJsonDeep) {
            return wrong("it goes too deep");
        }
        if (++count_ > kJsonMost) {
            return wrong("there's too much in it");
        }
        if (at_ >= text_.size()) {
            return wrong("it ends too soon");
        }
        const char c = text_[at_];
        if (c == '{') {
            return map(to, deep);
        }
        if (c == '[') {
            return list(to, deep);
        }
        if (c == '"') {
            to.is = Json::Is::Text;
            return text(to.text);
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            to.is = Json::Is::Number;
            const char* const from = text_.data() + at_;
            const auto [end, error] = std::from_chars(from, text_.data() + text_.size(), to.number);
            if (error != std::errc() || !std::isfinite(to.number)) {
                return wrong("that isn't a number");
            }
            at_ += static_cast<std::size_t>(end - from);
            return true;
        }
        if (word("true") || word("false")) {
            to.is = Json::Is::Bool;
            to.yes = text_[at_ - 2] == 'u';
            return true;
        }
        return word("null") || wrong("a value is missing: text goes in \"quotes\"");
    }

    bool list(Json& to, int deep) {
        to.is = Json::Is::List;
        ++at_;
        if (next(']')) {
            return true;
        }
        do {
            if (!value(to.items.emplace_back(), deep + 1)) {
                return false;
            }
        } while (next(','));
        return next(']') || wrong("a , or ] is missing");
    }

    bool map(Json& to, int deep) {
        to.is = Json::Is::Map;
        ++at_;
        if (next('}')) {
            return true;
        }
        do {
            std::string key;
            blanks();
            if (at_ >= text_.size() || text_[at_] != '"') {
                return wrong("a \"name\" is missing");
            }
            if (!text(key)) {
                return false;
            }
            if (!next(':')) {
                return wrong("a : is missing");
            }
            if (to.keys.size() >= 1000) {
                return wrong("there's too much in it");
            }
            if (to.find(key) != nullptr) {
                return wrong("the same name twice");
            }
            to.keys.push_back(std::move(key));
            if (!value(to.items.emplace_back(), deep + 1)) {
                return false;
            }
        } while (next(','));
        return next('}') || wrong("a , or } is missing");
    }

    bool hex(std::uint32_t& to) {
        to = 0;
        for (int i = 0; i < 4; ++i, ++at_) {
            const char c = at_ < text_.size() ? text_[at_] : ' ';
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) {
                return wrong("\\u takes four digits");
            }
            to = to * 16 + static_cast<std::uint32_t>(digit);
        }
        return true;
    }

    bool text(std::string& to) {
        for (++at_; at_ < text_.size();) {
            const char c = text_[at_];
            if (c == '"') {
                ++at_;
                return true;
            }
            if (c == '\n') {
                return wrong("a \" is missing");
            }
            if (c != '\\') {
                const std::size_t size = letter_at(text_, at_);
                if (size == 0) {
                    return wrong("it isn't saved as UTF-8");
                }
                to.append(text_.substr(at_, size));
                at_ += size;
                continue;
            }
            ++at_;
            const char which = at_ < text_.size() ? text_[at_] : ' ';
            ++at_;
            constexpr std::string_view kSaid = "\"\\/bfnrt", kMeant = "\"\\/\b\f\n\r\t";
            if (const std::size_t i = kSaid.find(which); i != std::string_view::npos) {
                to.push_back(kMeant[i]);
                continue;
            }
            std::uint32_t letter = 0, low = 0;
            if (which != 'u') {
                return wrong("\\ stands before something it can't");
            }
            if (!hex(letter)) {
                return false;
            }
            if (letter >= 0xd800 && letter < 0xdc00) {
                if (!word("\\u")) {
                    return wrong("half a letter");
                }
                if (!hex(low)) {
                    return false;
                }
                if (low < 0xdc00 || low >= 0xe000) {
                    return wrong("half a letter");
                }
                letter = 0x10000 + ((letter - 0xd800) << 10) + (low - 0xdc00);
            } else if (letter >= 0xdc00 && letter < 0xe000) {
                return wrong("half a letter");
            }
            put(to, letter);
        }
        return wrong("a \" is missing");
    }

    std::string_view text_;
    std::string& trouble_;
    std::size_t at_ = 0;
    std::size_t count_ = 0;
};

}  // namespace

const Json* Json::find(std::string_view key) const {
    const auto at = std::find(keys.begin(), keys.end(), key);
    return at == keys.end() ? nullptr : &items[static_cast<std::size_t>(at - keys.begin())];
}

bool read_json(std::string_view from, Json& to, std::string& trouble) {
    to = {};
    trouble.clear();
    return Parser(from, trouble).all(to);
}

std::string clean_text(std::string_view raw, int most) {
    std::string clean;
    for (std::size_t i = 0; i < raw.size() && most > 0;) {
        const std::size_t size = letter_at(raw, i);
        const auto lead = static_cast<unsigned char>(raw[i]);
        const bool control = lead < 32 || lead == 127 || (size == 2 && lead == 0xc2 && static_cast<unsigned char>(raw[i + 1]) < 0xa0);
        if (size > 0 && !control && !(clean.empty() && lead == ' ')) {
            clean.append(raw.substr(i, size));
            --most;
        }
        i += std::max<std::size_t>(size, 1);
    }
    while (!clean.empty() && clean.back() == ' ') {
        clean.pop_back();
    }
    return clean;
}

}  // namespace dh::port
