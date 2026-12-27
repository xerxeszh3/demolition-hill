// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/paint_sheet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dh::port {
namespace {

constexpr int kFonts = 2;
constexpr int kFirstLetter = 32, kLetters = 95;
constexpr int kLetterTall = 1000;
const std::vector<int> kOutlines[kFonts] = {
#include "letters.inc"
};

constexpr double kEdge = 0.14;       // of an outlined letter's height, each side
constexpr int kLooks = 4;            // rows looked at in each row of dots
constexpr int kDiscCorners = 72, kEndCorners = 16;
constexpr int kMostChecksLong = 256, kMostChecksHigh = 64;

struct Letter {
    double wide = 0.0;  // of its height
    std::vector<std::vector<Flat>> loops;  // y up
};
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

// Out of one flat space into another.
struct Turn {
    Flat x{1.0, 0.0}, y{0.0, 1.0}, origin;
    Flat on(const Flat& p) const { return {x.x * p.x + y.x * p.y + origin.x, x.y * p.x + y.y * p.y + origin.y}; }
    Turn after(const Turn& first) const {
        const auto way = [&](const Flat& v) { return Flat{x.x * v.x + y.x * v.y, x.y * v.x + y.y * v.y}; };
        return {way(first.x), way(first.y), on(first.origin)};
    }
    Turn back() const {
        const double size = x.x * y.y - x.y * y.x;
        Turn out{{y.y / size, -x.y / size}, {-y.x / size, x.x / size}, {}};
        const Flat at = out.on(origin);
        out.origin = {-at.x, -at.y};
        return out;
    }
};

using Loop = std::vector<Flat>;

class Canvas {
public:
    Canvas(Picture& picture, int top, int bottom) : picture_(picture), top_(top), bottom_(bottom) {}

    void blend(int x, int y, const Rgba& color, double share) {
        std::uint8_t* const dot = picture_.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture_.width) + static_cast<std::size_t>(x)) * 4;
        const double over = share * color.a / 255.0, under = dot[3] / 255.0 * (1.0 - over), all = over + under;
        if (over <= 0.0) {
            return;
        }
        const auto mix = [&](std::uint8_t was, std::uint8_t is) { return static_cast<std::uint8_t>(std::lround((was * under + is * over) / all)); };
        dot[0] = mix(dot[0], color.r);
        dot[1] = mix(dot[1], color.g);
        dot[2] = mix(dot[2], color.b);
        dot[3] = static_cast<std::uint8_t>(std::lround(all * 255.0));
    }

    // Everything the loops go round, in one go: overlaps don't show.
    void fill(const std::vector<Loop>& loops, const Turn& to, const Rgba& color) {
        struct Side {
            double top, bottom, x, slope;  // x at y = 0
            int way;
        };
        std::vector<Side> sides;
        for (const Loop& loop : loops) {
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const Flat a = to.on(loop[i]), b = to.on(loop[(i + 1) % loop.size()]);
                if (a.y == b.y) {
                    continue;
                }
                const double slope = (b.x - a.x) / (b.y - a.y);
                sides.push_back({std::min(a.y, b.y), std::max(a.y, b.y), a.x - a.y * slope, slope, a.y < b.y ? 1 : -1});
            }
        }
        std::sort(sides.begin(), sides.end(), [](const Side& a, const Side& b) { return a.top < b.top; });
        std::vector<const Side*> here;
        std::vector<std::pair<double, int>> crossings;
        std::vector<float> covered(static_cast<std::size_t>(picture_.width) + 2);
        std::size_t next = 0;
        const double wide = picture_.width;
        for (int row = top_; row < bottom_ && (next < sides.size() || !here.empty()); ++row) {
            double from = wide, until = 0.0;
            for (int look = 0; look < kLooks; ++look) {
                const double y = row + (look + 0.5) / kLooks;
                for (; next < sides.size() && sides[next].top <= y; ++next) {
                    here.push_back(&sides[next]);
                }
                std::erase_if(here, [y](const Side* each) { return each->bottom <= y; });
                crossings.clear();
                for (const Side* each : here) {
                    crossings.emplace_back(each->x + each->slope * y, each->way);
                }
                std::sort(crossings.begin(), crossings.end());
                int round = 0;
                double began = 0.0;
                for (const auto& [x, way] : crossings) {
                    if (round == 0) {
                        began = x;
                    }
                    round += way;
                    if (round == 0) {
                        const double a = std::clamp(began, 0.0, wide), b = std::clamp(x, 0.0, wide);
                        if (b > a) {
                            cover(covered, a, b);
                            from = std::min(from, a);
                            until = std::max(until, b);
                        }
                    }
                }
            }
            // `covered` holds the changes from dot to dot.
            double sum = 0.0;
            for (int x = static_cast<int>(from); x < std::min(static_cast<int>(until) + 2, picture_.width + 2); ++x) {
                float& change = covered[static_cast<std::size_t>(x)];
                sum += change;
                change = 0.0F;
                if (x < picture_.width && sum > 0.001) {
                    blend(x, row, color, std::min(sum / kLooks, 1.0));
                }
            }
        }
    }

    // It fills the square from 0, 0 to 1, 1.
    void print(const Picture& what, const Turn& to, const Rgba& tint) {
        double left = picture_.width, right = 0.0, top = bottom_, bottom = top_;
        for (const Flat corner : {Flat{0, 0}, Flat{1, 0}, Flat{0, 1}, Flat{1, 1}}) {
            const Flat at = to.on(corner);
            left = std::min(left, at.x), right = std::max(right, at.x);
            top = std::min(top, at.y), bottom = std::max(bottom, at.y);
        }
        const double size = std::abs(to.x.x * to.y.y - to.x.y * to.y.x);  // dots
        if (size < 0.01) {
            return;
        }
        // Small pictures are smoothed and big ones averaged.
        const int looks = std::clamp(static_cast<int>(std::ceil(std::sqrt(static_cast<double>(what.width) * what.height / size))), 2, 8);
        const Turn back = to.back();
        for (int y = std::max(static_cast<int>(top), top_); y < std::min(static_cast<int>(bottom) + 1, bottom_); ++y) {
            for (int x = std::max(static_cast<int>(left), 0); x < std::min(static_cast<int>(right) + 1, picture_.width); ++x) {
                std::array<double, 4> sum{};
                for (int i = 0; i < looks * looks; ++i) {
                    const Flat at = back.on({x + (i % looks + 0.5) / looks, y + (i / looks + 0.5) / looks});
                    if (at.x >= 0.0 && at.x < 1.0 && at.y >= 0.0 && at.y < 1.0) {
                        add(sum, what, at.x * what.width - 0.5, at.y * what.height - 0.5);
                    }
                }
                const double solid = sum[3] / (looks * looks);
                if (solid > 0.002) {
                    const auto channel = [&](std::size_t i, std::uint8_t by) { return static_cast<std::uint8_t>(std::lround(std::clamp(sum[i] / sum[3] * by, 0.0, 255.0))); };
                    blend(x, y, {channel(0, tint.r), channel(1, tint.g), channel(2, tint.b), tint.a}, std::min(solid, 1.0));
                }
            }
        }
    }

private:
    static void cover(std::vector<float>& changes, double a, double b) {
        // How much of each dot lies right of x, as changes.
        const auto step = [&](double x, float by) {
            const auto dot = static_cast<std::size_t>(x);
            const auto part = static_cast<float>(x - static_cast<double>(dot));
            changes[dot] += by * (1.0F - part);
            changes[dot + 1] += by * part;
        };
        step(a, 1.0F);
        step(b, -1.0F);
    }
    static void add(std::array<double, 4>& sum, const Picture& from, double x, double y) {
        const double left = std::floor(x), top = std::floor(y);
        for (int i = 0; i < 4; ++i) {
            const double share = (i % 2 ? x - left : left + 1.0 - x) * (i / 2 ? y - top : top + 1.0 - y);
            const auto at_x = static_cast<std::size_t>(std::clamp(static_cast<int>(left) + i % 2, 0, from.width - 1));
            const auto at_y = static_cast<std::size_t>(std::clamp(static_cast<int>(top) + i / 2, 0, from.height - 1));
            const std::uint8_t* const dot = from.rgba.data() + (at_y * static_cast<std::size_t>(from.width) + at_x) * 4;
            const double solid = share * dot[3] / 255.0;
            for (std::size_t k = 0; k < 3; ++k) {
                sum[k] += solid * dot[k] / 255.0;
            }
            sum[3] += solid;
        }
    }

    Picture& picture_;
    int top_, bottom_;
};

Loop disc(const Flat& middle, double radius, int corners) {
    Loop out;
    for (int i = 0; i < corners; ++i) {
        const double turn = 2.0 * kPi * i / corners;
        out.push_back({middle.x + radius * std::cos(turn), middle.y + radius * std::sin(turn)});
    }
    return out;
}

// Round the same way, or they'd cancel out where they meet.
void add_stroke(std::vector<Loop>& to, const std::vector<Flat>& along, bool closed, double width) {
    for (std::size_t i = 0; i < along.size(); ++i) {
        to.push_back(disc(along[i], width * 0.5, kEndCorners));
        if (i + 1 == along.size() && !closed) {
            break;
        }
        const Flat a = along[i], b = along[(i + 1) % along.size()];
        const double long_ = std::hypot(b.x - a.x, b.y - a.y);
        if (long_ > 1e-9) {
            const Flat out{(b.y - a.y) / long_ * width * 0.5, -(b.x - a.x) / long_ * width * 0.5};
            to.push_back({{a.x + out.x, a.y + out.y}, {b.x + out.x, b.y + out.y}, {b.x - out.x, b.y - out.y}, {a.x - out.x, a.y - out.y}});
        }
    }
}

void draw_part(Canvas& canvas, PaintPart::On band, const Turn& to_sheet, const PaintPart& part, bool other, int number, const FindPicture& find) {
    // From the recipe's metres to those of somebody who looks at that side, y down.
    const auto seen = [&](const Flat& at) -> Flat {
        const double x = other ? -at.x : at.x;
        return band == PaintPart::On::Top ? Flat{x, at.y} : Flat{band == PaintPart::On::Left ? x : kPaintLong - x, -at.y};
    };
    const auto all_seen = [&] {
        Loop out;
        for (const Flat& each : part.points) {
            out.push_back(seen(each));
        }
        return out;
    };
    const auto turned = [&](const Flat& at) {
        const double c = std::cos(part.turn), s = std::sin(part.turn);
        return Turn{{c, s}, {-s, c}, seen(at)};
    };
    std::vector<Loop> loops;
    switch (part.is) {
        case PaintPart::Is::Shape: canvas.fill({all_seen()}, to_sheet, part.color); break;
        case PaintPart::Is::Line:
            add_stroke(loops, all_seen(), false, part.width);
            canvas.fill(loops, to_sheet, part.color);
            break;
        case PaintPart::Is::Disc: canvas.fill({disc(seen(part.at), part.radius, kDiscCorners)}, to_sheet, part.color); break;
        case PaintPart::Is::Checks: {
            const Flat from{std::min(part.at.x, part.to.x), std::min(part.at.y, part.to.y)}, until{std::max(part.at.x, part.to.x), std::max(part.at.y, part.to.y)};
            const int along = std::min(static_cast<int>(std::ceil((until.x - from.x) / part.step - 1e-6)), kMostChecksLong);
            const int up = std::min(static_cast<int>(std::ceil((until.y - from.y) / part.step - 1e-6)), kMostChecksHigh);
            for (int i = 0; i < along; ++i) {
                for (int k = i % 2; k < up; k += 2) {
                    const double x = from.x + i * part.step, y = from.y + k * part.step;
                    const double x2 = std::min(x + part.step, until.x), y2 = std::min(y + part.step, until.y);
                    loops.push_back({seen({x, y}), seen({x2, y}), seen({x2, y2}), seen({x, y2})});
                }
            }
            canvas.fill(loops, to_sheet, part.color);
            break;
        }
        case PaintPart::Is::Text:
        case PaintPart::Is::Number: {
            std::string words = part.is == PaintPart::Is::Number ? "{number}" : part.say;
            const std::string holds = "{number}";
            for (std::size_t at = words.find(holds); at != std::string::npos; at = words.find(holds, at)) {
                words.replace(at, holds.size(), std::to_string(number));
            }
            double wide = 0.0;
            for (const char each : words) {
                // A letter of several bytes is one ? here.
                if ((static_cast<unsigned char>(each) & 0xc0) == 0x80) {
                    continue;
                }
                const Letter& it = letter(part.font, each);
                for (const Loop& loop : it.loops) {
                    Loop& here = loops.emplace_back(loop);
                    for (Flat& corner : here) {
                        corner = {corner.x + wide, 0.5 - corner.y};
                    }
                }
                wide += it.wide;
            }
            for (Loop& loop : loops) {
                for (Flat& corner : loop) {
                    corner.x -= wide * 0.5;
                }
            }
            Turn at = turned(part.at);
            at.x = {at.x.x * part.height, at.x.y * part.height};
            at.y = {at.y.x * part.height, at.y.y * part.height};
            const Turn to = to_sheet.after(at);
            if (part.edged) {
                std::vector<Loop> edges;
                for (const Loop& loop : loops) {
                    add_stroke(edges, loop, true, kEdge * 2.0);
                }
                canvas.fill(edges, to, part.edge);
            }
            canvas.fill(loops, to, part.color);
            break;
        }
        case PaintPart::Is::Picture: {
            const Picture* const what = find ? find(part.file) : nullptr;
            if (what != nullptr && what->good()) {
                const Turn whole{{part.size.x, 0.0}, {0.0, part.size.y}, {-part.size.x * 0.5, -part.size.y * 0.5}};
                canvas.print(*what, to_sheet.after(turned(part.at)).after(whole), part.color);
            }
            break;
        }
    }
}

Picture halved(const Picture& from) {
    Picture out;
    out.width = std::max(from.width / 2, 1);
    out.height = std::max(from.height / 2, 1);
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            std::array<int, 4> sum{}, plain{};
            for (int i = 0; i < 4; ++i) {
                const auto at_x = static_cast<std::size_t>(std::min(x * 2 + i % 2, from.width - 1)), at_y = static_cast<std::size_t>(std::min(y * 2 + i / 2, from.height - 1));
                const std::uint8_t* const dot = from.rgba.data() + (at_y * static_cast<std::size_t>(from.width) + at_x) * 4;
                for (std::size_t k = 0; k < 3; ++k) {
                    sum[k] += dot[k] * dot[3];
                    plain[k] += dot[k];
                }
                sum[3] += dot[3];
            }
            std::uint8_t* const to = out.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(x)) * 4;
            for (std::size_t k = 0; k < 3; ++k) {
                to[k] = static_cast<std::uint8_t>(sum[3] > 0 ? (sum[k] + sum[3] / 2) / sum[3] : plain[k] / 4);
            }
            to[3] = static_cast<std::uint8_t>((sum[3] + 2) / 4);
        }
    }
    return out;
}

}  // namespace

std::vector<Picture> draw_job(const PaintJob& job, int number, int width, int height, const FindPicture& find) {
    std::vector<Picture> all(1);
    Picture& sheet = all.front();
    sheet.width = width;
    sheet.height = height;
    sheet.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    const auto row = [height](double share) { return static_cast<int>(std::lround(share * height)); };
    struct Band {
        PaintPart::On on;
        int from, to;
    };
    for (const Band& band : {Band{PaintPart::On::Left, 0, row(kSheetRight)}, Band{PaintPart::On::Right, row(kSheetRight), row(kSheetTop)}, Band{PaintPart::On::Top, row(kSheetTop), height}}) {
        const double along = width / kPaintLong, tall = band.to - band.from;
        Turn to_sheet;
        if (band.on == PaintPart::On::Left) {
            to_sheet = {{along, 0.0}, {0.0, tall / kPaintHigh}, {0.0, static_cast<double>(band.to)}};
        } else if (band.on == PaintPart::On::Right) {
            // The nose is on the reader's right.
            to_sheet = {{-along, 0.0}, {0.0, tall / kPaintHigh}, {static_cast<double>(width), static_cast<double>(band.to)}};
        } else {
            // From behind, looking down: across the sheet is along the car.
            to_sheet = {{0.0, tall / kPaintWide}, {along, 0.0}, {0.0, band.from + tall * 0.5}};
        }
        Canvas canvas(sheet, band.from, band.to);
        for (const PaintPart& part : job.parts) {
            if (part.on != band.on && !(part.on == PaintPart::On::Sides && band.on != PaintPart::On::Top)) {
                continue;
            }
            draw_part(canvas, band.on, to_sheet, part, false, number, find);
            if (part.mirror && band.on == PaintPart::On::Top) {
                draw_part(canvas, band.on, to_sheet, part, true, number, find);
            }
        }
    }
    while (all.back().width > 1 || all.back().height > 1) {
        all.push_back(halved(all.back()));
    }
    // What's see-through takes its colour from the next one down, or its black
    // would darken the edges of what's drawn.
    for (std::size_t i = all.size() - 1; i-- > 0;) {
        Picture& here = all[i];
        const Picture& coarse = all[i + 1];
        for (int y = 0; y < here.height; ++y) {
            for (int x = 0; x < here.width; ++x) {
                std::uint8_t* const dot = here.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(here.width) + static_cast<std::size_t>(x)) * 4;
                if (dot[3] == 0) {
                    const std::size_t from = (static_cast<std::size_t>(std::min(y / 2, coarse.height - 1)) * static_cast<std::size_t>(coarse.width) + static_cast<std::size_t>(std::min(x / 2, coarse.width - 1))) * 4;
                    std::copy_n(coarse.rgba.data() + from, 3, dot);
                }
            }
        }
    }
    return all;
}

}  // namespace dh::port
