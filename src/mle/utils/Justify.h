#pragma once

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

#include "mle/utils/Utils.h"

namespace mle {
template <typename T>
    requires std::is_arithmetic_v<T>
struct Justify {
    enum class LineMode : u8 { START, CENTER, END, SPACE_BETWEEN, SPACE_AROUND, SPACE_EVENLY };

    using Line = std::vector<T>;
    using Lines = std::vector<Line>;

    static std::pair<Line, T> noWrap(std::span<T> sizes, T gap) {
        if (sizes.empty()) {
            return {{}, 0};
        }

        Line ret;
        T total_size = 0;
        for (const T& s : sizes) {
            ret.push_back(total_size);
            total_size += s + gap;
        }
        return {ret, total_size - gap};
    }

    static Lines wrap(std::span<T> sizes, T min_gap, LineMode mode, LineMode mode_last_line, T line_max_size) {
        Lines lines;
        if (sizes.empty()) {
            return lines;
        }

        usize start_index = 0;
        while (start_index < sizes.size()) {
            auto line = justifyUntilOverflow(sizes.subspan(start_index), min_gap, mode, mode_last_line, line_max_size);
            lines.push_back(line);
            start_index += line.size();
        }

        return lines;
    }

    static Line justifyUntilOverflow(std::span<T> sizes, T min_gap, LineMode mode, LineMode mode_last_line, T line_max_size) {
        if (sizes.empty()) {
            return {};
        }
        if (sizes[0] >= line_max_size) {
            return {0};
        }

        auto acc_size = T{0};
        auto acc_min_gap = T{0};
        usize count = 0;

        if (mode == LineMode::SPACE_AROUND || mode == LineMode::SPACE_EVENLY) {
            acc_min_gap += 2 * min_gap;
        }

        for (usize i = 0; i < sizes.size(); ++i) {
            const auto size = sizes[i];

            if (acc_size + acc_min_gap + size > line_max_size) {
                break;
            }

            acc_size += size;
            count++;

            if (acc_size + acc_min_gap + min_gap <= line_max_size) {
                acc_min_gap += min_gap;
            } else {
                break;
            }
        }

        if (count == 0) {
            return {0};
        }

        bool is_last_line = (count == sizes.size());
        auto chosen_mode = is_last_line ? mode_last_line : mode;
        auto sub = sizes.subspan(0, count);

        return justifyLine(sub, chosen_mode, line_max_size, acc_size, min_gap * (sub.size() - 1), min_gap);
    }

    static Line justifyLine(std::span<T> sizes, LineMode mode, T line_size, T total_size, T acc_min_gap, T min_gap) {
        if (sizes.empty()) {
            return {};
        }

        const T count = as<T>(sizes.size());
        T pos = 0;
        T gap = min_gap;
        switch (mode) {
            case LineMode::START:
                break;
            case LineMode::CENTER:
                pos = (line_size - (total_size + acc_min_gap)) / 2;
                break;
            case LineMode::END:
                pos = line_size - (total_size + acc_min_gap);
                break;
            case LineMode::SPACE_BETWEEN:
                gap = (line_size - total_size) / std::max<T>(count - 1, 1);
                break;
            case LineMode::SPACE_AROUND:
                gap = (line_size - total_size) / count;
                pos = gap / 2;
                break;
            case LineMode::SPACE_EVENLY:
                gap = (line_size - total_size) / (count + 1);
                pos = gap;
                break;
        }

        Line line;
        for (const T& s : sizes) {
            line.push_back(pos);
            pos += s + gap;
        }
        return line;
    }

    static Line justifyLineStart(std::span<T> sizes, T min_gap) {
        Line line;
        T pos = 0;
        for (const T& s : sizes) {
            line.push_back(pos);
            pos += s + min_gap;
        }
        return line;
    }
};

using JustifyInt = Justify<int>;
using JustifyF32 = Justify<f32>;
}  // namespace mle
