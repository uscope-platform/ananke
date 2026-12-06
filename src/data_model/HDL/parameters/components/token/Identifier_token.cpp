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

#include "data_model/HDL/parameters/components/token/Identifier_token.hpp"
#include "data_model/HDL/types/hdl_type.hpp"
#include "data_model/HDL/types/packed_select.hpp"

#include <spdlog/spdlog.h>

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_TYPE(Identifier_token)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Expression_base, Identifier_token)

Identifier_token::Identifier_token(const Identifier_token &c) {
    id = c.id;
    array_index = c.array_index;
    type_placeholder = c.type_placeholder;
    range_hi = c.range_hi;
    range_lo = c.range_lo;
    variable_type = c.variable_type;
}

Identifier_token::Identifier_token(const qualified_identifier &q_i) {
    id =q_i;
}

parameter_deps_t Identifier_token::get_dependencies() const {
    parameter_deps_t result;
    if (!type_placeholder) {
        result.data.insert(id);
    } else if (expression_type) {
        result.merge(expression_type->get_dependencies());
    }
    for (const auto &idx : array_index) {
        result.merge(idx->get_dependencies());
    }
    if (has_range()) {
        result.merge(range_hi->get_dependencies());
        result.merge(range_lo->get_dependencies());
    }
    return result;
}

void Identifier_token::propagate_function(const hdl_function_def_ptr &def) {
    for (auto &component : array_index) {
        component->propagate_function(def);
    }
    if (has_range()) {
        range_hi->propagate_function(def);
        range_lo->propagate_function(def);
    }
}

namespace {
    // One index per dimension reads an element, fewer indices read a sub array
    template<typename T>
    std::optional<resolved_parameter> read_array(array_value<T> values, const std::vector<int64_t> &indices) {
        if (indices.size() >= values.rank()) {
            auto element = values.at(indices);
            if (!element) return std::nullopt;
            return resolved_parameter(*element);
        }
        for (const auto index : indices) {
            auto row = values.slice(index);
            if (!row) return std::nullopt;
            values = std::move(*row);
        }
        return resolved_parameter(values);
    }

    // A select on a variable with a known type. Returns nothing when the value does not have the shape of the
    // type, which is then read without it.
    std::optional<resolved_parameter> read_declared(
        const resolved_parameter &value, const resolved_type &type, const std::vector<int64_t> &indices) {
        const size_t unpacked = type.unpacked_sizes.size();
        const size_t element_indices = std::min(indices.size(), unpacked);
        hdl_integer element;
        if (value.is_int_array() && unpacked > 0) {
            const std::vector<int64_t> head(indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(element_indices));
            auto read = read_array(value.get_int_array(), head);
            if (indices.size() <= unpacked) return read ? *read : resolved_parameter(hdl_integer(0));
            if (!read || !read->is_integer()) return resolved_parameter(hdl_integer(0));
            element = read->get_integer();
        } else if (value.is_integer() && unpacked == 0) {
            element = value.get_integer();
        } else {
            return std::nullopt;
        }
        const std::vector<int64_t> tail(indices.begin() + static_cast<std::ptrdiff_t>(element_indices), indices.end());
        const auto field = select_packed(type, tail);
        if (!field) return resolved_parameter(hdl_integer(0));
        wide_integer slice = (element.bits(field->offset + field->width) >> field->offset) &
                             hdl_integer::width_mask(field->width).to_wide();
        hdl_integer result;
        result.set_value(slice);
        if (field->width > 1) result.set_size(field->width);
        return resolved_parameter(result);
    }
}

std::expected<resolved_parameter, solver_errors> Identifier_token::evaluate(
    const std::map<qualified_identifier, resolved_parameter> &context, [[maybe_unused]] const std::optional<resolved_type> &expected_type) {
    auto it = context.find(id);
    if (it != context.end()) {
        const auto &resolved = it->second;
        if (resolved.is_undefined()) {
            spdlog::warn("Parameter {} is undefined, using 0 as a default", id.print());
        }
        // Ranges over a whole array are not sliced: the array reads whole.
        if (array_index.empty() && (!has_range() || !resolved.is_integer())) return resolved;

        std::vector<int64_t> indices;
        for (const auto &idx_expr : array_index) {
            auto idx_val = idx_expr->evaluate(context);
            if (!idx_val.has_value()) return std::unexpected{missing_value};
            if (!idx_val.value().is_integer()) return std::unexpected{wrong_type};
            indices.push_back(idx_val.value().get_integer().get_value());
        }

        std::optional<resolved_parameter> current;
        std::optional<resolved_parameter> declared;
        // The declared type tells what the selects pick: the one of a variable of a function, else the one of the
        // parameter the name was matched with
        std::shared_ptr<hdl_type> declared_type = variable_type;
        if (!declared_type && !type_placeholder) declared_type = expression_type;
        if (declared_type && !indices.empty()) {
            if (auto type = declared_type->evaluate_type(context)) declared = read_declared(resolved, *type, indices);
        }
        if (declared) {
            current = *declared;
        } else if (resolved.is_int_array()) {
            auto element = read_array(resolved.get_int_array(), indices);
            if (element.has_value()) current = element.value();
            else current = static_cast<hdl_integer>(0);
        } else if (resolved.is_real_array()) {
            auto element = read_array(resolved.get_real_array(), indices);
            if (element.has_value()) current = element.value();
            else current = resolved_parameter(0.0);
        } else if (resolved.is_string_array()) {
            auto element = read_array(resolved.get_string_array(), indices);
            if (element.has_value()) current = element.value();
            else current = resolved_parameter("");
        } else if (resolved.is_integer() && !indices.empty()) {
            int64_t bit = indices[0];
            if (bit < 0 || bit >= hdl_integer::MAX_BIT_WIDTH) return static_cast<hdl_integer>(0);
            auto shifted = resolved.get_integer() >> hdl_integer(bit);
            auto b = shifted & hdl_integer(1);
            current = b;
        } else if (resolved.is_integer() && has_range()) {
            current = resolved;
        }
        if (!current.has_value()) return std::unexpected{wrong_type};
        if (has_range()) {
            // `[msb:lsb]` read: slice the resolved bits, which read true for
            // negatives as well; anything non-integral here is user error.
            if (!current->is_integer()) return std::unexpected{wrong_type};
            auto bounds = solve_range(context);
            if (!bounds.has_value()) return std::unexpected{bounds.error()};
            const auto [hi, lo] = bounds.value();
            int64_t width = hi - lo + 1;
            wide_integer slice = (current->get_integer().bits(hi + 1) >> lo) &
                                 hdl_integer::width_mask(width).to_wide();
            hdl_integer result;
            result.set_value(slice);
            result.set_size(width);
            return result;
        }
        return current.value();
    }
    return std::unexpected{missing_value};
}

std::expected<std::pair<int64_t, int64_t>, solver_errors> Identifier_token::solve_range(
    const std::map<qualified_identifier, resolved_parameter> &context) const {
    auto hi_val = range_hi->evaluate(context);
    auto lo_val = range_lo->evaluate(context);
    if (!hi_val.has_value() || !lo_val.has_value()) return std::unexpected{missing_value};
    if (!hi_val->is_integer() || !lo_val->is_integer()) return std::unexpected{wrong_type};
    int64_t hi = hi_val->get_integer().get_value();
    int64_t lo = lo_val->get_integer().get_value();
    if (hi < lo) std::swap(hi, lo);
    if (lo < 0 || hi >= hdl_integer::MAX_BIT_WIDTH) return std::unexpected{wrong_type};
    return std::make_pair(hi, lo);
}

std::string Identifier_token::print() const {

    if(!array_index.empty() || has_range()){
        std::string ret = id.print();
        if (!array_index.empty()) ret += print_index(array_index);
        if (has_range()) ret += "[" + range_hi->print() + ":" + range_lo->print() + "]";
        return ret;
    } else {
        return id.print();
    }
}

bool operator==(const Identifier_token &lhs, const Identifier_token &rhs) {
    bool ret_val = true;
    ret_val &= lhs.id == rhs.id;
    ret_val &= lhs.array_index == rhs.array_index;
    ret_val &= lhs.has_range() == rhs.has_range();
    if (lhs.has_range() && rhs.has_range()) {
        ret_val &= *lhs.range_hi == *rhs.range_hi;
        ret_val &= *lhs.range_lo == *rhs.range_lo;
    }
    return ret_val;
}

std::optional<resolved_type> Identifier_token::resolve_expression_type(
    const std::map<qualified_identifier, resolved_parameter> &context, [[maybe_unused]] const std::optional<resolved_type> &expected_type) const {
    if (has_range()) {
        // A range read is as wide as the range, whatever the variable is.
        auto bounds = solve_range(context);
        if (!bounds.has_value()) return std::nullopt;
        const auto [hi, lo] = bounds.value();
        resolved_type result;
        result.packed_sizes.push_back(hi - lo + 1);
        result.packed_ascending.push_back(false);
        result.packed_left.push_back(hi - lo);
        result.packed_right.push_back(0);
        return result;
    }
    // A variable read whole has the type it was declared with
    if (variable_type && array_index.empty()) return variable_type->evaluate_type(context);
    if (expression_type) {
        return expression_type->evaluate_type(context);
    }
    return std::nullopt;
}

std::string Identifier_token::print_index(const std::vector<std::shared_ptr<Expression_base>> &index) const {
    std::string ret_val;
    for(const auto &item:index){
        ret_val += "[" + item->print() + "]";
    }
    return ret_val;
}

bool Identifier_token::isEqual(const Expression_base &other) const {
    const auto& rhs = static_cast<const Identifier_token&>(other);
    bool res = id == rhs.id;
    res &= type_placeholder == rhs.type_placeholder;
    if (array_index.size() != rhs.array_index.size()) return false;
    for (size_t i = 0; i < array_index.size(); i++) {
        res &= *array_index[i] == *rhs.array_index[i];
    }
    if (has_range() != rhs.has_range()) return false;
    if (has_range()) res &= *range_hi == *rhs.range_hi && *range_lo == *rhs.range_lo;
    return res;
}
