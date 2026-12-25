#pragma once

#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

// The header of this library has it only as code.
extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int size, int* packed_size, int quality);  // NOLINT(readability-identifier-naming)

/// A zip file in memory, with everything a test needs to break it.
struct Zip {
    struct File {
        std::string name;
        std::string content{};
        bool is_packed = true;
    };

    // Places of numbers in an entry of the list of files. They have 4 bytes, except for the first two.
    static constexpr usize FLAGS = 8;
    static constexpr usize METHOD = 10;
    static constexpr usize SUM = 16;
    static constexpr usize PACKED_SIZE = 20;
    static constexpr usize SIZE = 24;
    static constexpr usize OFFSET = 42;
    // And in the end of the file
    static constexpr usize LIST_SIZE = 12;
    static constexpr usize LIST_OFFSET = 16;

    std::string bytes;
    std::vector<usize> entries;  // Where each of them begins in the list
    usize end = 0;

    explicit Zip(const std::vector<File>& files) {
        std::string list;
        for (const auto& file : files) {
            const auto packed = file.is_packed ? pack(file.content) : file.content;
            const auto offset = as<u32>(bytes.size());
            const auto add_facts = [&](std::string& to) {
                add<u16>(to, 20);  // Version
                add<u16>(to, 0);   // Flags
                add<u16>(to, file.is_packed ? 8 : 0);
                add<u32>(to, 0);  // Time
                add<u32>(to, sum(file.content));
                add(to, as<u32>(packed.size()));
                add(to, as<u32>(file.content.size()));
                add(to, as<u16>(file.name.size()));
                add<u16>(to, 0);  // Size of more facts
            };
            add<u32>(bytes, 0x04034B50);
            add_facts(bytes);
            bytes += file.name + packed;

            entries.push_back(list.size());
            add<u32>(list, 0x02014B50);
            add<u16>(list, 20);  // Version of the program
            add_facts(list);
            list += std::string(10, '\0');  // Comment, disk and rights
            add(list, offset);
            list += file.name;
        }
        const auto list_offset = as<u32>(bytes.size());
        for (auto& entry : entries) {
            entry += list_offset;
        }
        bytes += list;
        end = bytes.size();
        add<u32>(bytes, 0x06054B50);
        add<u32>(bytes, 0);  // Disks
        add(bytes, as<u16>(files.size()));
        add(bytes, as<u16>(files.size()));
        add(bytes, as<u32>(list.size()));
        add(bytes, list_offset);
        add<u16>(bytes, 0);  // Size of a comment
    }

    /// Writes another number: zip.set<u32>(zip.entries[0] + Zip::SIZE, 5)
    template <typename T>
    Zip& set(usize place, T number) {
        std::memcpy(bytes.data() + place, &number, sizeof(T));
        return *this;
    }

    /// The checksum of a content
    static u32 sum(std::string_view content) {
        u32 ret = ~0U;
        for (const char c : content) {
            ret ^= as<u8>(c);
            for (int bit = 0; bit < 8; ++bit) {
                ret = (ret >> 1U) ^ ((ret & 1U) != 0 ? 0xEDB88320U : 0U);
            }
        }
        return ~ret;
    }

    // What the program zip 3.0 makes of a folder on Linux, with options that a program without random access to its output needs. It has
    // mod.txt with "id = bob" and lines.txt with "line 0" to "line 49", both in the folder Bob.
    static std::string real() {
        constexpr std::string_view HEX =
            "504b03040a00000000008318225c00000000000000000000000004001c00426f622f5554090003a6355769b8392d6b75780b000104000000000400000000504b030414000800"
            "08008318225c0000000000000000860100000d001c00426f622f6c696e65732e7478745554090003a6355769a635576975780b00010400000000040000000035d03b0ec2500c"
            "05d13eab6009dc0f812c880229cafe4b14795e35958f6c9fbfebfb786ee71d4d3cc9a493d7649fbc279fc9c1f8627004242441094b6042139cf08ce7b5179ef18c673ce319cf"
            "78c60b5ef0b20ec50b5ef08217bce005af78c52b5ed7e7f08a57bce215afc7f607504b0708b5882a7f6e00000086010000504b03041400080008008318225c00000000000000"
            "00090000000b001c00426f622f6d6f642e7478745554090003a6355769a635576975780b000104000000000400000000cb4c51b05548ca4fe20200504b070855dc4a910b0000"
            "0009000000504b01021e030a00000000008318225c000000000000000000000000040018000000000000001000ed4100000000426f622f5554050003a635576975780b000104"
            "000000000400000000504b01021e031400080008008318225cb5882a7f6e000000860100000d0018000000000001000000a4813e000000426f622f6c696e65732e7478745554"
            "050003a635576975780b000104000000000400000000504b01021e031400080008008318225c55dc4a910b000000090000000b0018000000000001000000a48103010000426f"
            "622f6d6f642e7478745554050003a635576975780b000104000000000400000000504b05060000000003000300ee000000630100000000";
        const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
        std::string ret;
        for (usize i = 0; i < HEX.size(); i += 2) {
            ret += as<char>((digit(HEX[i]) * 16) + digit(HEX[i + 1]));
        }
        return ret;
    }

  private:
    template <typename T>
    static void add(std::string& to, T number) {
        to.append(rAs<const char*>(&number), sizeof(T));
    }

    static std::string pack(std::string content) {
        int size = 0;
        unsigned char* packed = stbi_zlib_compress(rAs<unsigned char*>(content.data()), as<int>(content.size()), &size, 8);
        const std::string ret{packed + 2, packed + size - 4};  // Without the two parts around it that zip files do not have
        std::free(packed);                                     // It comes from C.
        return ret;
    }
};
