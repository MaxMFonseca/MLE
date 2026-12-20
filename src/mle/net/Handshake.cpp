#include "Handshake.h"

#include <algorithm>
#include <bit>
#include <random>

namespace mle::net {
u64 secret() {
    std::random_device device;
    u64 ret = 0;
    while (ret == 0) {
        ret = (as<u64>(device()) << 32U) | device();
    }
    return ret;
}

u64 AddressProof::make(const NetAddress& address, u64 client, i64 slot) const {
    Writer writer;
    std::ranges::for_each(address.ip, [&](u8 byte) { writer(byte); });
    writer(address.port, address.scope, client, slot);
    return sipHash(key_, writer.bytes());
}

u64 AddressProof::sipHash(const std::array<u64, 2>& key, std::span<const u8> bytes) {
    // By Jean-Philippe Aumasson and Daniel J. Bernstein
    u64 a = key[0] ^ 0x736f6d6570736575U;
    u64 b = key[1] ^ 0x646f72616e646f6dU;
    u64 c = key[0] ^ 0x6c7967656e657261U;
    u64 d = key[1] ^ 0x7465646279746573U;
    const auto mix = [&](int rounds) {
        for (int i = 0; i < rounds; ++i) {
            a += b;
            b = std::rotl(b, 13) ^ a;
            a = std::rotl(a, 32);
            c += d;
            d = std::rotl(d, 16) ^ c;
            a += d;
            d = std::rotl(d, 21) ^ a;
            c += b;
            b = std::rotl(b, 17) ^ c;
            c = std::rotl(c, 32);
        }
    };
    for (usize start = 0; start <= bytes.size(); start += 8) {
        const auto part = bytes.subspan(start, std::min<usize>(bytes.size() - start, 8));
        u64 word = part.size() < 8 ? as<u64>(bytes.size()) << 56U : 0;
        for (usize i = 0; i < part.size(); ++i) {
            word |= as<u64>(part[i]) << (8 * i);
        }
        d ^= word;
        mix(2);
        a ^= word;
    }
    c ^= 0xffU;
    mix(4);
    return a ^ b ^ c ^ d;
}

Bytes makeMessage(MessageKind kind, std::span<const u8> content) {
    Bytes ret;
    ret.reserve(content.size() + 1);
    ret.push_back(std::to_underlying(kind));
    ret.insert(ret.end(), content.begin(), content.end());
    return ret;
}

Bytes makeMessage(MessageKind kind, std::string_view text) {
    return makeMessage(kind, std::span{rAs<const u8*>(text.data()), text.size()});
}
}  // namespace mle::net
