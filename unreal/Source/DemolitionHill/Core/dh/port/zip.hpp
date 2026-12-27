// SPDX-License-Identifier: GPL-3.0-or-later
// What's in a .zip that somebody made. Its bytes are only looked at here: who
// has an inflater unpacks them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dh::port {

struct ZipEntry {
    std::string name;  // with / between folders, and never out of the zip's own
    std::size_t packed = 0, unpacked = 0;
    std::size_t from = 0;  // of its bytes in the zip
    bool deflated = false;
};

// False, with what's wrong, if it isn't one or holds more than so many files.
// Folders and files that can't be had, locked ones say, are left out.
bool read_zip(const std::uint8_t* data, std::size_t size, std::size_t most_files, std::vector<ZipEntry>& files, std::string& trouble);

}  // namespace dh::port
