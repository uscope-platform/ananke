//  Copyright 2026 Filippo Savi
//  Author: Filippo Savi <filssavi@gmail.com>
//
//  Licensed under the Apache License, Version 2.0 (the "License");
//  you may not use this file except in compliance with the License.
//  You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
//  Unless required by applicable law or agreed to in writing, software
//  distributed under the License is distributed on an "AS IS" BASIS,
//  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
//  See the License for the specific language governing permissions and
//  limitations under the License.

#ifndef ANANKE_PACKED_SELECT_HPP
#define ANANKE_PACKED_SELECT_HPP

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

#include "data_model/HDL/types/resolved_type.hpp"

// The bits of a packed value picked by a list of indices, one for each packed
// dimension from the outermost in. The first declared dimension is the most
// significant, so `logic [3:0][7:0] Q; Q[1]` is bits 15:8 and Q[1][0] is bit 8.
struct packed_field {
    int64_t offset = 0; // distance of the lowest bit from bit 0
    int64_t width = 0;
};

// Nothing is selected when an index is outside its dimension or there are more
// indices than packed dimensions. A type without packed dimensions is a single bit.
inline std::optional<packed_field> select_packed(const resolved_type &type, std::span<const int64_t> indices) {
    std::vector<uint64_t> sizes = type.packed_sizes;
    std::vector<int64_t> left = type.packed_left;
    std::vector<int64_t> right = type.packed_right;
    if (sizes.empty()) {
        sizes = {1};
        left = {0};
        right = {0};
    }
    if (indices.size() > sizes.size() || left.size() != sizes.size() || right.size() != sizes.size())
        return std::nullopt;
    packed_field field{0, static_cast<int64_t>(packed_width(sizes))};
    for (size_t i = 0; i < indices.size(); ++i) {
        const bool ascending = left[i] <= right[i];
        if (indices[i] < std::min(left[i], right[i]) || indices[i] > std::max(left[i], right[i]))
            return std::nullopt;
        const int64_t position = ascending ? indices[i] - left[i] : left[i] - indices[i];
        const int64_t size = static_cast<int64_t>(sizes[i]);
        const int64_t inner = field.width / size;
        field.offset += (size - 1 - position) * inner;
        field.width = inner;
    }
    return field;
}

#endif //ANANKE_PACKED_SELECT_HPP
