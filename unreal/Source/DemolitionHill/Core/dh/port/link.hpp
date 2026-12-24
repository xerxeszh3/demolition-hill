// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "dh/net/snapshot_codec.hpp"

namespace dh::port {

using Bytes = std::vector<std::uint8_t>;

// Fits what's left of a packet on every road there is, VPNs included.
constexpr std::size_t kPacketMost = 1200;
constexpr std::size_t kMessageMost = 1100;

// Bytes out and in, on top of native/core's: nothing here trusts what comes
// in, so every read may fail.
class Writer : public net::ByteWriter {
public:
    void u64(std::uint64_t v);
    void half(double v) { u16(net::float_to_half(static_cast<float>(v))); }
    void text(const std::string& v, std::size_t most = 200);
    void raw(const Bytes& v);
};
class Reader : public net::ByteReader {
public:
    using net::ByteReader::ByteReader;
    explicit Reader(const Bytes& from) : net::ByteReader(from.data(), from.size()) {}
    bool u64(std::uint64_t& v);
    bool half(double& v);  // false for what isn't a number
    bool flag(bool& v);
    bool text(std::string& v, std::size_t most = 200);
    bool raw(Bytes& v, std::size_t size);
};

// One connection over UDP. Messages arrive once each and in order, however
// often they have to be sent; whatever is `loose` arrives or it doesn't.
class Link {
public:
    explicit Link(std::uint64_t token = 0, double now = 0.0) : token_(token), heard_(now), sent_(now) {}

    void send(Bytes message);
    // What should leave now: call it every frame, and with whatever is loose.
    std::vector<Bytes> pack(double now, const Bytes& loose = {});
    // False if it isn't from the other end, or broken.
    bool unpack(Reader& in, double now, std::vector<Bytes>& messages, Bytes& loose);

    std::uint64_t token() const { return token_; }
    double silent_for(double now) const { return now - heard_; }
    // The other end has stopped taking messages.
    bool clogged() const { return waiting_.size() > 600; }
    std::size_t waiting() const { return waiting_.size(); }

private:
    struct Message {
        std::uint16_t id = 0;
        double sent = -1e9;
        Bytes data;
    };
    std::uint64_t token_ = 0;
    std::deque<Message> waiting_;  // not known to have arrived
    std::uint16_t next_id_ = 0;
    std::uint16_t expected_ = 0;           // the first we don't have
    std::map<std::uint16_t, Bytes> early_;  // came before one that's still missing
    bool owe_ack_ = false;
    double heard_ = 0.0;
    double sent_ = 0.0;
};

// `a` comes after `b`, for numbers that start over at 65536.
constexpr bool newer(std::uint16_t a, std::uint16_t b) {
    const auto diff = static_cast<std::uint16_t>(a - b);
    return diff != 0 && diff < 0x8000;
}

}  // namespace dh::port
