// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/link.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {
constexpr double kResend = 0.15;     // s
constexpr double kKeepAlive = 0.25;  // s without anything to say
constexpr std::uint16_t kWindow = 64;  // messages on their way at once
constexpr std::size_t kHeader = 8 + 2 + 1;
}  // namespace

void Writer::u64(std::uint64_t v) {
    u32(static_cast<std::uint32_t>(v));
    u32(static_cast<std::uint32_t>(v >> 32));
}

void Writer::text(const std::string& v, std::size_t most) {
    const std::size_t size = std::min({v.size(), most, std::size_t{255}});
    u8(static_cast<std::uint8_t>(size));
    for (std::size_t i = 0; i < size; ++i) {
        u8(static_cast<std::uint8_t>(v[i]));
    }
}

void Writer::raw(const Bytes& v) {
    for (const std::uint8_t each : v) {
        u8(each);
    }
}

bool Reader::u64(std::uint64_t& v) {
    std::uint32_t low = 0, high = 0;
    if (!u32(low) || !u32(high)) {
        return false;
    }
    v = static_cast<std::uint64_t>(high) << 32 | low;
    return true;
}

bool Reader::half(double& v) {
    std::uint16_t packed = 0;
    if (!u16(packed)) {
        return false;
    }
    v = net::half_to_float(packed);
    return std::isfinite(v);
}

bool Reader::flag(bool& v) {
    std::uint8_t byte = 0;
    if (!u8(byte) || byte > 1) {
        return false;
    }
    v = byte == 1;
    return true;
}

bool Reader::text(std::string& v, std::size_t most) {
    std::uint8_t size = 0;
    if (!u8(size) || size > most || size > remaining()) {
        return false;
    }
    v.clear();
    for (int i = 0; i < size; ++i) {
        std::uint8_t c = 0;
        u8(c);
        v += static_cast<char>(c);
    }
    return true;
}

bool Reader::raw(Bytes& v, std::size_t size) {
    if (size > remaining()) {
        return false;
    }
    v.resize(size);
    for (std::uint8_t& each : v) {
        u8(each);
    }
    return true;
}

void Link::send(Bytes message) {
    if (message.size() <= kMessageMost) {
        waiting_.push_back({next_id_++, -1e9, std::move(message)});
    }
}

// token, first message still missing here, how many follow, each with its
// number and size, and the rest is loose.
std::vector<Bytes> Link::pack(double now, const Bytes& loose) {
    std::vector<Bytes> out;
    std::vector<const Message*> load;
    std::size_t room = 0;
    const auto flush = [&](bool with_loose) {
        Writer w;
        w.u64(token_);
        w.u16(expected_);
        w.u8(static_cast<std::uint8_t>(load.size()));
        for (const Message* each : load) {
            w.u16(each->id);
            w.u16(static_cast<std::uint16_t>(each->data.size()));
            w.raw(each->data);
        }
        if (with_loose) {
            w.raw(loose);
        }
        out.push_back(w.bytes());
        load.clear();
        room = kPacketMost - kHeader;
    };
    room = kPacketMost - kHeader;
    for (Message& each : waiting_) {
        if (static_cast<std::uint16_t>(each.id - waiting_.front().id) >= kWindow) {
            break;
        }
        if (now - each.sent < kResend) {
            continue;
        }
        if (each.data.size() + 4 > room) {
            flush(false);
        }
        each.sent = now;
        room -= each.data.size() + 4;
        load.push_back(&each);
    }
    const bool any = !loose.empty();
    if (any && loose.size() > room && !load.empty()) {
        flush(false);
    }
    if (any || !load.empty() || (owe_ack_ && out.empty()) || (out.empty() && now - sent_ > kKeepAlive)) {
        flush(any);
    }
    if (!out.empty()) {
        owe_ack_ = false;
        sent_ = now;
    }
    return out;
}

bool Link::unpack(Reader& in, double now, std::vector<Bytes>& messages, Bytes& loose) {
    std::uint64_t token = 0;
    std::uint16_t acked = 0;
    std::uint8_t count = 0;
    loose.clear();
    if (!in.u64(token) || token != token_ || !in.u16(acked) || !in.u8(count)) {
        return false;
    }
    heard_ = now;
    while (!waiting_.empty() && newer(acked, waiting_.front().id)) {
        waiting_.pop_front();
    }
    for (int i = 0; i < count; ++i) {
        std::uint16_t id = 0, size = 0;
        Bytes data;
        if (!in.u16(id) || !in.u16(size) || size > kMessageMost || !in.raw(data, size)) {
            return false;
        }
        owe_ack_ = true;
        if (static_cast<std::uint16_t>(id - expected_) < kWindow) {
            early_.emplace(id, std::move(data));
        }
    }
    for (auto next = early_.find(expected_); next != early_.end(); next = early_.find(expected_)) {
        messages.push_back(std::move(next->second));
        early_.erase(next);
        ++expected_;
    }
    return in.raw(loose, in.remaining());
}

}  // namespace dh::port
