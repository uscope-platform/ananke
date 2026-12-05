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


#ifndef ANANKE_HDL_TYPE_BASE_HPP
#define ANANKE_HDL_TYPE_BASE_HPP

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

#include "data_model/HDL/types/resolved_type.hpp"
#include "data_model/HDL/parameters/common/dimension.hpp"
#include "data_model/HDL/parameters/common/resolved_parameter.hpp"
#include "data_model/HDL/parameters/common/qualified_identifier.hpp"

class parameter_deps_t;
struct resolved_type;


inline std::optional<std::map<qualified_identifier, resolved_parameter>> overlay_unambiguous_scope(
    const std::map<qualified_identifier, resolved_parameter> &context) {
    auto scope_key = [](const qualified_identifier &key) {
        std::string k;
        for (auto &inst : key.get_instance()) {
            k += inst;
            k += ".";
        }
        k += key.get_name();
        return k;
    };
    std::map<std::string, unsigned> providers;
    for (const auto &entry : context) {
        const auto &key = entry.first;
        if (key.get_package_prefix().empty()) continue;
        auto &count = providers[scope_key(key)];
        if (count < 2) ++count;
    }
    std::map<qualified_identifier, resolved_parameter> additions;
    for (const auto &entry : context) {
        const auto &key = entry.first;
        if (key.get_package_prefix().empty()) continue;
        auto prov = providers.find(scope_key(key));
        if (prov == providers.end() || prov->second != 1) continue;
        qualified_identifier bare(key.get_name());
        bare.set_instance_prefix(key.get_instance());
        if (context.contains(bare)) continue;
        additions.emplace(bare, entry.second);
    }
    if (additions.empty()) return std::nullopt;
    auto scoped = context;
    scoped.merge(additions);
    return scoped;
}

class hdl_type {
public:
    virtual ~hdl_type() = default;
    template<typename T>
      T& as() { return static_cast<T&>(*this); }

    template<typename T>
    bool is() const {
        // dynamic_cast with pointers returns nullptr if the cast fails
        return dynamic_cast<const T*>(this) != nullptr;
    }

    virtual parameter_deps_t get_dependencies() = 0;
    [[nodiscard]] virtual bool is_scalar()const = 0;
     virtual std::optional<resolved_type> evaluate_type(const std::map<qualified_identifier, resolved_parameter> &context) = 0;
    [[nodiscard]] virtual std::string to_print() const = 0;
    // structured description of the declared (unevaluated) type, used for AST dumps
    [[nodiscard]] virtual nlohmann::json dump() const = 0;
    [[nodiscard]] virtual bool is_equal(const hdl_type &other) const = 0;

    // Dimensions of the type, both lists outermost first
    [[nodiscard]] const std::vector<dimension_t> &get_packed_dimensions() const { return packed_dimensions; }
    [[nodiscard]] const std::vector<dimension_t> &get_unpacked_dimensions() const { return unpacked_dimensions; }
    void set_packed_dimensions(const std::vector<dimension_t> &d) { packed_dimensions = d; }
    void set_unpacked_dimensions(const std::vector<dimension_t> &d) { unpacked_dimensions = d; }

    [[nodiscard]] virtual std::shared_ptr<hdl_type> clone() const = 0;

    // Combines a type with the dimensions it is used with, e.g. `inner_t x [2]`:
    // the new dimensions go outside the ones the type already has
    void add_outer_dimensions(const std::vector<dimension_t> &packed, const std::vector<dimension_t> &unpacked) {
        packed_dimensions.insert(packed_dimensions.begin(), packed.begin(), packed.end());
        unpacked_dimensions.insert(unpacked_dimensions.begin(), unpacked.begin(), unpacked.end());
    }

    // Same, on a copy: types are shared between all their uses
    [[nodiscard]] std::shared_ptr<hdl_type> with_outer_dimensions(
        const std::vector<dimension_t> &packed, const std::vector<dimension_t> &unpacked) const {
        auto result = clone();
        result->add_outer_dimensions(packed, unpacked);
        return result;
    }

    // Adds dimensions inside the ones the type already has
    void append_dimensions(const std::vector<dimension_t> &packed, const std::vector<dimension_t> &unpacked) {
        packed_dimensions.insert(packed_dimensions.end(), packed.begin(), packed.end());
        unpacked_dimensions.insert(unpacked_dimensions.end(), unpacked.begin(), unpacked.end());
    }

protected:
    // Puts the packed dimensions outside the sizes already in the result, false if a bound has no value
    [[nodiscard]] bool prepend_packed_sizes(
        const std::map<qualified_identifier, resolved_parameter> &context, resolved_type &result) const {
        for (auto dim = packed_dimensions.rbegin(); dim != packed_dimensions.rend(); ++dim) {
            auto first = dim->first_bound->evaluate(context);
            auto second = dim->second_bound->evaluate(context);
            if (!first.has_value() || !second.has_value() || !first->is_integer() || !second->is_integer()) return false;
            const auto left = first->get_integer().get_value();
            const auto right = second->get_integer().get_value();
            result.packed_sizes.insert(result.packed_sizes.begin(),
                static_cast<uint64_t>(left > right ? left - right : right - left) + 1);
            result.packed_ascending.insert(result.packed_ascending.begin(), left < right);
        }
        return true;
    }

    [[nodiscard]] nlohmann::json with_packed_dimensions(nlohmann::json description) const {
        if (!packed_dimensions.empty()) description["packed_dimensions"] = dimensions_to_json(packed_dimensions);
        return description;
    }

    [[nodiscard]] bool same_dimensions(const hdl_type &other) const {
        return packed_dimensions == other.packed_dimensions && unpacked_dimensions == other.unpacked_dimensions;
    }

    std::vector<dimension_t> packed_dimensions;
    std::vector<dimension_t> unpacked_dimensions;
};

#endif //ANANKE_HDL_TYPE_BASE_HPP
