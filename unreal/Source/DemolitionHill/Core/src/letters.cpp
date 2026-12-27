// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/letters.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace dh::port {
namespace {

constexpr int kFirstLetter = 32, kLetters = 95;
constexpr int kLetterTall = 1000;
const std::vector<int> kOutlines[kFonts] = {
#include "letters.inc"
};

}  // namespace

const Letter& letter(int font, char which) {
    static const auto all = [] {
        std::array<std::array<Letter, kLetters>, kFonts> out;
        for (int f = 0; f < kFonts; ++f) {
            std::size_t i = 0;
            const std::vector<int>& from = kOutlines[f];
            for (Letter& each : out[static_cast<std::size_t>(f)]) {
                each.wide = static_cast<double>(from[i++]) / kLetterTall;
                each.loops.resize(static_cast<std::size_t>(from[i++]));
                for (auto& loop : each.loops) {
                    loop.resize(static_cast<std::size_t>(from[i++]));
                    for (Flat& corner : loop) {
                        corner.x = static_cast<double>(from[i++]) / kLetterTall;
                        corner.y = static_cast<double>(from[i++]) / kLetterTall;
                    }
                }
            }
        }
        return out;
    }();
    const int index = static_cast<int>(static_cast<unsigned char>(which)) - kFirstLetter;
    return all[static_cast<std::size_t>(std::clamp(font, 0, kFonts - 1))][static_cast<std::size_t>(index >= 0 && index < kLetters ? index : '?' - kFirstLetter)];
}

}  // namespace dh::port
