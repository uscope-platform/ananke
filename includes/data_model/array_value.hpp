//  Copyright 2026 University of Nottingham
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

#ifndef ANANKE_ARRAY_VALUE_HPP
#define ANANKE_ARRAY_VALUE_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <cereal/types/vector.hpp>

// Bounds of one array dimension, as declared: [3:0] is {3, 0}.
struct array_range {
    int64_t left = 0;
    int64_t right = 0;

    [[nodiscard]] size_t size() const {
        return static_cast<size_t>(left <= right ? right - left : left - right) + 1;
    }

    // Distance of a declared index from the left bound, nullopt when outside.
    [[nodiscard]] std::optional<size_t> position(int64_t index) const {
        const bool ascending = left <= right;
        if (index < (ascending ? left : right) || index > (ascending ? right : left)) return std::nullopt;
        return static_cast<size_t>(ascending ? index - left : left - index);
    }

    template<class Archive>
    void serialize(Archive &ar) {
        ar(left, right);
    }
};

// Value of an unpacked array of any number of dimensions. The elements are kept
// in a single vector, left to right as declared with the last dimension changing
// fastest. A default constructed value is an empty array, with no dimensions.
template<typename T>
class array_value {
public:
    array_value() = default;

    // dims are listed outermost first
    explicit array_value(std::vector<array_range> dims, const T &fill = T{}) : dimensions(std::move(dims)) {
        if (dimensions.empty()) return;
        size_t count = 1;
        for (const auto &d : dimensions) count *= d.size();
        values.assign(count, fill);
    }

    // One dimensional array, indexed [0:n-1]
    static array_value from_list(std::vector<T> items) {
        array_value result;
        if (items.empty()) return result;
        result.dimensions = {{0, static_cast<int64_t>(items.size()) - 1}};
        result.values = std::move(items);
        return result;
    }

    // Every dimension indexed [0:n-1], empty if any of the sizes is zero
    static array_value zero_based(const std::vector<uint64_t> &sizes, const T &fill = T{}) {
        std::vector<array_range> dims;
        for (const auto s : sizes) {
            if (s == 0) return {};
            dims.push_back({0, static_cast<int64_t>(s) - 1});
        }
        return array_value(std::move(dims), fill);
    }

    // Appends b after a along the outermost dimension. The inner dimensions must
    // have the same sizes. The result is indexed [0:n-1] in the outer dimension.
    static std::optional<array_value> join(const array_value &a, const array_value &b) {
        if (a.empty()) return b;
        if (b.empty()) return a;
        if (a.rank() != b.rank()) return std::nullopt;
        for (size_t i = 1; i < a.rank(); ++i) {
            if (a.dimensions[i].size() != b.dimensions[i].size()) return std::nullopt;
        }
        array_value result = a;
        result.dimensions[0] = {0, static_cast<int64_t>(a.dimensions[0].size() + b.dimensions[0].size()) - 1};
        result.values.insert(result.values.end(), b.values.begin(), b.values.end());
        return result;
    }

    // Adds an outer dimension, indexed [0:n-1], with one entry per row.
    // All rows must have the same dimension sizes.
    static std::optional<array_value> wrap(const std::vector<array_value> &rows) {
        if (rows.empty()) return array_value{};
        const auto &first = rows.front();
        array_value result;
        result.dimensions.push_back({0, static_cast<int64_t>(rows.size()) - 1});
        result.dimensions.insert(result.dimensions.end(), first.dimensions.begin(), first.dimensions.end());
        for (const auto &row : rows) {
            if (row.empty() || row.rank() != first.rank()) return std::nullopt;
            for (size_t i = 0; i < first.rank(); ++i) {
                if (row.dimensions[i].size() != first.dimensions[i].size()) return std::nullopt;
            }
            result.values.insert(result.values.end(), row.values.begin(), row.values.end());
        }
        return result;
    }

    [[nodiscard]] bool empty() const { return values.empty(); }
    [[nodiscard]] size_t rank() const { return dimensions.size(); }
    [[nodiscard]] const std::vector<array_range> &dims() const { return dimensions; }
    // All the elements, in storage order
    [[nodiscard]] const std::vector<T> &elements() const { return values; }

    // Element at the given declared indices, one per dimension
    [[nodiscard]] std::optional<T> at(std::span<const int64_t> index) const {
        const auto offset = offset_of(index);
        if (!offset) return std::nullopt;
        return values[*offset];
    }

    [[nodiscard]] std::optional<T> at(std::initializer_list<int64_t> index) const {
        return at(std::span<const int64_t>(index.begin(), index.size()));
    }

    // Overwrites one element, false (and no change) if the indices are outside the array
    bool set(std::span<const int64_t> index, const T &value) {
        const auto offset = offset_of(index);
        if (!offset) return false;
        values[*offset] = value;
        return true;
    }

    bool set(std::initializer_list<int64_t> index, const T &value) {
        return set(std::span<const int64_t>(index.begin(), index.size()), value);
    }

    // Sub array selected by an index of the outermost dimension
    [[nodiscard]] std::optional<array_value> slice(int64_t index) const {
        if (rank() < 2) return std::nullopt;
        const auto pos = dimensions.front().position(index);
        if (!pos) return std::nullopt;
        const size_t stride = values.size() / dimensions.front().size();
        array_value result;
        result.dimensions.assign(dimensions.begin() + 1, dimensions.end());
        const auto begin = values.begin() + static_cast<std::ptrdiff_t>(*pos * stride);
        result.values.assign(begin, begin + static_cast<std::ptrdiff_t>(stride));
        return result;
    }

    // The same elements under other bounds: the first element goes to the left bound of every dimension, the
    // way arrays are copied. Nothing when the sizes differ.
    [[nodiscard]] std::optional<array_value> with_bounds(const std::vector<array_range> &bounds) const {
        if (bounds.size() != dimensions.size()) return std::nullopt;
        for (size_t i = 0; i < bounds.size(); ++i) {
            if (bounds[i].size() != dimensions[i].size()) return std::nullopt;
        }
        array_value result = *this;
        result.dimensions = bounds;
        return result;
    }

    // The same array with every element converted
    template<typename U, typename Convert>
    [[nodiscard]] array_value<U> transform(Convert convert) const {
        array_value<U> result(dimensions);
        result.values.clear();
        for (const auto &item : values) result.values.push_back(convert(item));
        return result;
    }

    // First run of the innermost dimension; for a one dimensional array, all of it
    [[nodiscard]] std::vector<T> first_row() const {
        if (empty()) return {};
        return {values.begin(), values.begin() + static_cast<std::ptrdiff_t>(dimensions.back().size())};
    }

    // First run of the innermost dimension listed by ascending index, however the dimension is declared.
    // For a one dimensional array, all of it.
    [[nodiscard]] std::vector<T> by_index() const {
        if (empty()) return {};
        const auto &inner = dimensions.back();
        std::vector<T> result;
        const int64_t low = std::min(inner.left, inner.right);
        const int64_t high = std::max(inner.left, inner.right);
        for (int64_t index = low; index <= high; ++index) result.push_back(values[*inner.position(index)]);
        return result;
    }

    // Nested lists, with at least min_depth levels of nesting
    [[nodiscard]] nlohmann::json dump(size_t min_depth = 3) const {
        if (empty()) return nlohmann::json::array();
        nlohmann::json result = dump_level(0, 0);
        for (size_t i = rank(); i < min_depth; ++i) result = nlohmann::json::array({result});
        return result;
    }

    [[nodiscard]] std::string to_string() const {
        if (empty()) return "{}";
        return print_level(0, 0);
    }

    // Arrays are equal when they have the same shape and the same element at every index counted from the
    // lowest one, whatever their bounds
    friend bool operator==(const array_value &lhs, const array_value &rhs) {
        if (lhs.rank() != rhs.rank()) return false;
        for (size_t i = 0; i < lhs.rank(); ++i) {
            if (lhs.dimensions[i].size() != rhs.dimensions[i].size()) return false;
        }
        return lhs.all_by_index() == rhs.all_by_index();
    }

    friend void PrintTo(const array_value &value, std::ostream *os) {
        *os << value.to_string();
    }

    template<class Archive>
    void serialize(Archive &ar) {
        ar(dimensions, values);
    }

private:
    template<typename U> friend class array_value;
    [[nodiscard]] std::optional<size_t> offset_of(std::span<const int64_t> index) const {
        if (empty() || index.size() != rank()) return std::nullopt;
        size_t offset = 0;
        for (size_t i = 0; i < rank(); ++i) {
            const auto pos = dimensions[i].position(index[i]);
            if (!pos) return std::nullopt;
            offset = offset * dimensions[i].size() + *pos;
        }
        return offset;
    }

    // The elements listed by ascending index, whichever way the dimensions are declared
    nlohmann::json dump_level(size_t level, size_t base) const {
        auto result = nlohmann::json::array();
        size_t stride = 1;
        for (size_t i = level + 1; i < rank(); ++i) stride *= dimensions[i].size();
        const auto &range = dimensions[level];
        for (int64_t index = std::min(range.left, range.right); index <= std::max(range.left, range.right); ++index) {
            const size_t offset = base + *range.position(index) * stride;
            if (level + 1 == rank()) result.push_back(values[offset]);
            else result.push_back(dump_level(level + 1, offset));
        }
        return result;
    }

    std::string print_level(size_t level, size_t base) const {
        std::string result = "{";
        size_t stride = 1;
        for (size_t i = level + 1; i < rank(); ++i) stride *= dimensions[i].size();
        const auto &range = dimensions[level];
        bool first = true;
        for (int64_t index = std::min(range.left, range.right); index <= std::max(range.left, range.right); ++index) {
            if (!first) result += ", ";
            first = false;
            const size_t offset = base + *range.position(index) * stride;
            if (level + 1 == rank()) result += stringify(values[offset]);
            else result += print_level(level + 1, offset);
        }
        return result + "}";
    }

    // Every element, each dimension listed by ascending index
    [[nodiscard]] std::vector<T> all_by_index() const {
        std::vector<T> result;
        if (!empty()) collect_by_index(0, 0, result);
        return result;
    }

    void collect_by_index(size_t level, size_t base, std::vector<T> &out) const {
        size_t stride = 1;
        for (size_t i = level + 1; i < rank(); ++i) stride *= dimensions[i].size();
        const auto &range = dimensions[level];
        for (int64_t index = std::min(range.left, range.right); index <= std::max(range.left, range.right); ++index) {
            const size_t offset = base + *range.position(index) * stride;
            if (level + 1 == rank()) out.push_back(values[offset]);
            else collect_by_index(level + 1, offset, out);
        }
    }

    static std::string stringify(const T &item) {
        if constexpr (std::is_same_v<T, std::string>) {
            return item;
        } else if constexpr (requires { item.to_string(); }) {
            return item.to_string();
        } else {
            return std::to_string(item);
        }
    }

    std::vector<array_range> dimensions;
    std::vector<T> values;
};

#endif //ANANKE_ARRAY_VALUE_HPP
