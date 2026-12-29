// SPDX-License-Identifier: GPL-3.0-or-later
// Which newer version there is to get, from GitHub's list of releases, and
// whether what came is what was published. The rules are those of the updater
// in Jim Smith's Demolition Hill (github.com/benzmac16v/demolition-hill).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dh::port {

// Where ours are published, among others: with a tag like "unreal-v0.4.0" or
// "unreal-v0.4.0-beta.1".
constexpr std::string_view kReleases = "https://api.github.com/repos/xerxeszh3/demolition-hill/releases?per_page=50";
constexpr std::string_view kDownloads = "https://github.com/xerxeszh3/demolition-hill/releases/download/";
constexpr std::string_view kReleasesPage = "https://github.com/xerxeszh3/demolition-hill/releases";
constexpr std::string_view kReleaseTag = "unreal-v";
constexpr std::string_view kInstaller = "-Windows-Setup.exe";  // what its name ends with
constexpr std::int64_t kMostDownload = std::int64_t{4} << 30;

// "1.2.3" or "1.2.3-beta.4", nothing else.
bool is_version(std::string_view version);
bool is_beta(std::string_view version);
// "1.2.3-beta.1" comes before "1.2.3-beta.2", and both before "1.2.3".
bool is_newer(std::string_view a, std::string_view b);

struct Download {
    std::string version, url, sha256;  // 64 small hexadecimal digits
    std::int64_t size = 0;
};

struct Channels {
    // `beta` only while it's ahead of what's finished.
    std::optional<Download> stable, beta;
};

// The newest installer of each in GitHub's list. A release is a beta if GitHub
// or its name says so. Whatever can't be trusted is left out: without a
// checksum, or from another place. Nothing if that's no list at all.
std::optional<Channels> pick_channels(std::string_view releases);

// What to install for whoever runs `running`, if anything. With betas it's the
// newest of all. Without, whoever still runs a beta goes back to what's finished.
std::optional<Download> offer(const Channels& all, bool betas, std::string_view running);

// Piece by piece, as it's a big file.
class Sha256 {
public:
    void add(const std::uint8_t* data, std::size_t size);
    std::string hex();  // once, at the end

private:
    void block(const std::uint8_t* data);
    std::array<std::uint32_t, 8> state_{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    std::array<std::uint8_t, 64> rest_{};
    std::size_t kept_ = 0;
    std::uint64_t total_ = 0;
};

}  // namespace dh::port
