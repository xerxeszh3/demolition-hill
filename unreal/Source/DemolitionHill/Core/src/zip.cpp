// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/zip.hpp"

#include <algorithm>

namespace dh::port {
namespace {

constexpr std::uint32_t kEnd = 0x06054b50, kCentral = 0x02014b50, kLocal = 0x04034b50;
constexpr std::size_t kEndSize = 22, kCentralSize = 46, kLocalSize = 30, kMostComment = 65535;

std::uint32_t number(const std::uint8_t* at, int bytes) {
    std::uint32_t out = 0;
    for (int i = bytes - 1; i >= 0; --i) {
        out = out << 8 | at[i];
    }
    return out;
}

// Empty if it leads out of the folder it's unpacked in.
std::string tidy_path(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name.empty() || name.front() == '/' || name.back() == '/' || name.find(':') != std::string::npos || name.find('\0') != std::string::npos) {
        return "";
    }
    for (std::size_t from = 0; from <= name.size();) {
        const std::size_t to = std::min(name.find('/', from), name.size());
        const std::string part = name.substr(from, to - from);
        if (part.empty() || part == "." || part == "..") {
            return "";
        }
        from = to + 1;
    }
    return name;
}

}  // namespace

bool read_zip(const std::uint8_t* data, std::size_t size, std::size_t most_files, std::vector<ZipEntry>& files, std::string& trouble) {
    files.clear();
    std::size_t end = 0;
    bool found = false;
    for (std::size_t back = kEndSize; back <= std::min(size, kEndSize + kMostComment) && !found; ++back) {
        end = size - back;
        found = number(data + end, 4) == kEnd;
    }
    if (!found) {
        trouble = "it isn't a zip";
        return false;
    }
    const std::size_t count = number(data + end + 10, 2);
    std::size_t at = number(data + end + 16, 4);
    if (count > most_files) {
        trouble = "it holds more than " + std::to_string(most_files) + " files";
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (at > end || end - at < kCentralSize || number(data + at, 4) != kCentral) {
            trouble = "it's damaged";
            return false;
        }
        const std::uint8_t* const head = data + at;
        const std::uint32_t flags = number(head + 8, 2), method = number(head + 10, 2);
        const std::size_t name = number(head + 28, 2), rest = name + number(head + 30, 2) + number(head + 32, 2);
        if (end - at - kCentralSize < rest) {
            trouble = "it's damaged";
            return false;
        }
        ZipEntry file;
        file.name = tidy_path(std::string(reinterpret_cast<const char*>(head + kCentralSize), name));
        file.packed = number(head + 20, 4);
        file.unpacked = number(head + 24, 4);
        file.deflated = method == 8;
        at += kCentralSize + rest;
        const std::size_t local = number(head + 42, 4);
        const bool locked = (flags & 1U) != 0;
        if (file.name.empty() || locked || (method != 0 && method != 8) || (method == 0 && file.packed != file.unpacked)) {
            continue;
        }
        if (local > end || end - local < kLocalSize || number(data + local, 4) != kLocal) {
            trouble = "it's damaged";
            return false;
        }
        file.from = local + kLocalSize + number(data + local + 26, 2) + number(data + local + 28, 2);
        if (file.from > end || end - file.from < file.packed) {
            trouble = "it's damaged";
            return false;
        }
        files.push_back(std::move(file));
    }
    return true;
}

}  // namespace dh::port
