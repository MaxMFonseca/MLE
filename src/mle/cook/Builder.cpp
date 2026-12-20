#include "Builder.h"

#include "mle/utils/Archive.h"
#include "mle/utils/Hash.h"

namespace mle::cook {
u64 hashOf(const PartInfo& info, std::span<const u8> data) {
    Writer facts;
    facts(info);
    return hash64(data, hash64(facts.bytes()));
}

u64 hashOf(Header header, std::span<const u8> behind_header) {
    header.content_hash = 0;
    return hash64(behind_header, hash64({rAs<const u8*>(&header), sizeof(Header)}));
}

u32 Builder::add(std::string name, PartInfo info, Bytes data) {
    auto unique = name;
    int& number = numbers_[{info.index(), name}];
    for (++number; number > 1; ++number) {
        unique = fmt::format("{}.{}", name, number);
        if (numbers_.try_emplace({info.index(), unique}, 1).second) {
            break;
        }
    }
    const u64 hash = hashOf(info, data);
    parts_.push_back({.name = std::move(unique), .hash = hash, .size = data.size(), .info = std::move(info)});
    data_.push_back(std::move(data));
    return as<u32>(parts_.size() - 1);
}

Bytes Builder::finish(u64 source_hash, Quality quality, const std::vector<File::Source>& sources, const ShareFn& share) {
    const auto front = [&] {
        Writer writer;
        for (const u16 version : KIND_VERSIONS) {
            writer(version);
        }
        writer(sources, parts_);
        return writer.bytes();
    };
    // The offsets do not change its size.
    Header header{.source_hash = source_hash, .front_size = as<u32>(sizeof(Header) + front().size()), .quality = as<u32>(quality)};
    header.size = header.front_size;
    for (usize i = 0; i < parts_.size(); ++i) {
        if (auto& part = parts_[i]; share && part.kind() == Kind::TEXTURE) {
            share(part, data_[i]);
        } else {
            part.offset = aligned(header.size);
            header.size = part.offset + part.size;
        }
    }
    const auto behind_header = front();
    header.content_hash = hashOf(header, behind_header);

    Bytes ret;
    ret.reserve(as<usize>(header.size));
    ret.insert(ret.end(), rAs<const u8*>(&header), rAs<const u8*>(&header + 1));
    ret.insert(ret.end(), behind_header.begin(), behind_header.end());
    for (usize i = 0; i < parts_.size(); ++i) {
        if (!parts_[i].isShared()) {
            ret.resize(as<usize>(parts_[i].offset));
            ret.insert(ret.end(), data_[i].begin(), data_[i].end());
        }
        data_[i] = {};
    }
    return ret;
}
}  // namespace mle::cook
