// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/updates.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

#include "dh/port/json.hpp"

namespace dh::port {
namespace {
constexpr std::string_view kBeta = "-beta.";

// Three numbers, and which beta; none comes after them all.
using Parts = std::array<std::uint32_t, 4>;
constexpr std::uint32_t kFinished = 0xffffffffu;

bool take_number(std::string_view& from, std::uint32_t& to) {
    std::size_t digits = 0;
    to = 0;
    while (digits < from.size() && from[digits] >= '0' && from[digits] <= '9') {
        to = to * 10u + static_cast<std::uint32_t>(from[digits] - '0');
        ++digits;
    }
    from.remove_prefix(digits);
    return digits > 0 && digits <= 6;
}

std::optional<Parts> parts_of(std::string_view version) {
    if (version.size() > 40) {
        return std::nullopt;
    }
    Parts out{};
    for (std::size_t i = 0; i < 3; ++i) {
        if (i > 0) {
            if (!version.starts_with('.')) {
                return std::nullopt;
            }
            version.remove_prefix(1);
        }
        if (!take_number(version, out[i])) {
            return std::nullopt;
        }
    }
    out[3] = kFinished;
    if (version.starts_with(kBeta)) {
        version.remove_prefix(kBeta.size());
        if (!take_number(version, out[3])) {
            return std::nullopt;
        }
    }
    return version.empty() ? std::optional(out) : std::nullopt;
}

bool says(const Json& map, std::string_view key) {
    const Json* it = map.find(key);
    return it && it->is == Json::Is::Bool && it->yes;
}
std::string_view text(const Json& map, std::string_view key) {
    const Json* it = map.find(key);
    return it && it->is_text() ? std::string_view(it->text) : std::string_view();
}

std::optional<Download> installer_of(const Json& release) {
    std::string_view version = text(release, "tag_name");
    if (!version.starts_with(kReleaseTag)) {
        return std::nullopt;
    }
    version.remove_prefix(kReleaseTag.size());
    const Json* assets = release.find("assets");
    if (!is_version(version) || !assets || !assets->is_list()) {
        return std::nullopt;
    }
    for (const Json& asset : assets->items) {
        if (!asset.is_map() || !text(asset, "name").ends_with(kInstaller)) {
            continue;
        }
        constexpr std::string_view kKind = "sha256:";
        std::string_view digest = text(asset, "digest");
        const std::string_view url = text(asset, "browser_download_url");
        const Json* size = asset.find("size");
        if (!url.starts_with(kDownloads) || !digest.starts_with(kKind) || !size || !size->is_number() || size->number < 1.0 || size->number > static_cast<double>(kMostDownload)) {
            return std::nullopt;
        }
        digest.remove_prefix(kKind.size());
        if (digest.size() != 64 || digest.find_first_not_of("0123456789abcdef") != std::string_view::npos) {
            return std::nullopt;
        }
        return Download{std::string(version), std::string(url), std::string(digest), static_cast<std::int64_t>(size->number)};
    }
    return std::nullopt;
}

constexpr std::array<std::uint32_t, 64> kRounds = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
}  // namespace

bool is_version(std::string_view version) { return parts_of(version).has_value(); }

bool is_beta(std::string_view version) {
    const std::optional<Parts> parts = parts_of(version);
    return parts && (*parts)[3] != kFinished;
}

bool is_newer(std::string_view a, std::string_view b) {
    const std::optional<Parts> left = parts_of(a), right = parts_of(b);
    return left && (!right || *left > *right);
}

std::optional<Channels> pick_channels(std::string_view releases) {
    Json all;
    std::string trouble;
    if (!read_json(releases, all, trouble) || !all.is_list()) {
        return std::nullopt;
    }
    Channels found;
    for (const Json& release : all.items) {
        if (!release.is_map() || says(release, "draft")) {
            continue;
        }
        std::optional<Download> it = installer_of(release);
        if (!it) {
            continue;
        }
        std::optional<Download>& channel = says(release, "prerelease") || is_beta(it->version) ? found.beta : found.stable;
        if (!channel || is_newer(it->version, channel->version)) {
            channel = std::move(it);
        }
    }
    if (found.beta && found.stable && !is_newer(found.beta->version, found.stable->version)) {
        found.beta.reset();  // finished since
    }
    return found;
}

std::optional<Download> offer(const Channels& all, bool betas, std::string_view running) {
    const std::optional<Download>& best = betas && all.beta ? all.beta : all.stable;
    if (!best || best->version == running) {
        return std::nullopt;
    }
    const bool going_back = !betas && is_beta(running);
    return going_back || is_newer(best->version, running) ? best : std::nullopt;
}

void Sha256::block(const std::uint8_t* data) {
    std::array<std::uint32_t, 64> w;
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = std::uint32_t{data[4 * i]} << 24 | std::uint32_t{data[4 * i + 1]} << 16 | std::uint32_t{data[4 * i + 2]} << 8 | data[4 * i + 3];
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t a = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t b = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    auto [a, b, c, d, e, f, g, h] = state_;
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t one = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) + ((e & f) ^ (~e & g)) + kRounds[i] + w[i];
        const std::uint32_t two = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + one;
        d = c;
        c = b;
        b = a;
        a = one + two;
    }
    const std::array<std::uint32_t, 8> more = {a, b, c, d, e, f, g, h};
    for (std::size_t i = 0; i < 8; ++i) {
        state_[i] += more[i];
    }
}

void Sha256::add(const std::uint8_t* data, std::size_t size) {
    total_ += size;
    while (size > 0) {
        if (kept_ == 0 && size >= rest_.size()) {
            block(data);
            data += rest_.size();
            size -= rest_.size();
            continue;
        }
        const std::size_t part = std::min(size, rest_.size() - kept_);
        std::memcpy(rest_.data() + kept_, data, part);
        kept_ += part;
        data += part;
        size -= part;
        if (kept_ == rest_.size()) {
            block(rest_.data());
            kept_ = 0;
        }
    }
}

std::string Sha256::hex() {
    const std::uint64_t bits = total_ * 8u;
    const std::uint8_t end = 0x80, nothing = 0;
    add(&end, 1);
    while (kept_ != 56) {
        add(&nothing, 1);
    }
    std::array<std::uint8_t, 8> length;
    for (std::size_t i = 0; i < 8; ++i) {
        length[i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
    }
    add(length.data(), length.size());
    std::string out;
    for (const std::uint32_t part : state_) {
        for (int shift = 28; shift >= 0; shift -= 4) {
            out += "0123456789abcdef"[(part >> shift) & 15u];
        }
    }
    return out;
}

}  // namespace dh::port
