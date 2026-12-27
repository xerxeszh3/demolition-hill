// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

namespace dh::port {

struct Flat {
    double x = 0.0, y = 0.0;
};

// A capital is 1 tall.
struct Letter {
    double wide = 0.0;
    std::vector<std::vector<Flat>> loops;  // y up; what's inside goes round more ways one way than the other
};
constexpr int kFonts = 2;  // slab, narrow
const Letter& letter(int font, char which);

}  // namespace dh::port
