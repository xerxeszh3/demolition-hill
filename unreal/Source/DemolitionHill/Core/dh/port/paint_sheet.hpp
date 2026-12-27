// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a paint job on a flat sheet that the paint's material wraps round a
// car: its left side, right side and top, one above the other, nose to the
// left. As Jim Smith's paint_sheet.gd, without an engine to draw for it.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "dh/port/mods.hpp"

namespace dh::port {

// Where the bands begin, in shares of the sheet. The material knows them too.
constexpr double kSheetRight = 0.31, kSheetTop = 0.62;

struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;  // 4 bytes each, from the top left
    bool good() const { return width > 0 && height > 0 && rgba.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4; }
};

using FindPicture = std::function<const Picture*(const std::string& file)>;

// The first is the sheet, each next one half as wide and high. Where nothing's
// drawn it's see-through, in the colour of what's near.
std::vector<Picture> draw_job(const PaintJob& job, int number, int width, int height, const FindPicture& find);

}  // namespace dh::port
