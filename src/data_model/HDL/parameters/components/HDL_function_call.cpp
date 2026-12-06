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

#include "data_model/HDL/parameters/components/HDL_function_call.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/parameters/components/token/Identifier_token.hpp"
#include "data_model/HDL/types/resolved_type.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"
#include "data_model/HDL/parameters/components/Replication.hpp"
#include "data_model/HDL/types/HDL_struct_type.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/types/HDL_external_type.hpp"
#include "data_model/HDL/types/HDL_enum_type.hpp"
#include "data_model/HDL/types/HDL_union_type.hpp"
#include "analysis/type_cast_engine.hpp"
#include "data_model/HDL/types/packed_select.hpp"

#include "analysis/loop_solver.hpp"
#include "analysis/parameter_solver.hpp"
#include "data_model/HDL/statement/hdl_while_statement.hpp"
#include "data_model/HDL/statement/hdl_repeat_statement.hpp"
#include "data_model/HDL/statement/hdl_do_while_statement.hpp"

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <set>
#include <sstream>

static constexpr int64_t MAX_SEQUENTIAL_ITERATIONS = 100'000;

namespace {
// Loop variables declared inside a function body (for-init names, including
// loops nested in other loops or conditionals): bound per evaluation in the
// call-local context, exactly like formals and locals.
void collect_body_loop_vars(
    const std::vector<std::shared_ptr<hdl_statement_base>> &stmts,
    std::set<std::string> &out) {
    for (const auto &s : stmts) {
        if (auto loop = std::dynamic_pointer_cast<hdl_loop_statement>(s)) {
            if (loop->get_init() && !loop->get_init()->get_name().empty())
                out.insert(loop->get_init()->get_name());
            collect_body_loop_vars(loop->get_body(), out);
        } else if (auto cond = std::dynamic_pointer_cast<hdl_conditional_statement>(s)) {
            for (const auto &br : cond->get_branches()) collect_body_loop_vars(br.body, out);
            collect_body_loop_vars(cond->get_else_body(), out);
        }
    }
}

bool returns_real(const std::shared_ptr<hdl_type> &return_type) {
    return return_type && return_type->is<HDL_simple_type>() && return_type->as<HDL_simple_type>().get_real();
}
}

// An integer assigned to a real variable becomes real; a real assigned to an
// integral one is rounded, then takes its width and signedness.
void HDL_function_call::convert_to_target(resolved_parameter &value, const variable_target &target, bool indexed) {
    if (target.is_real) {
        if (!indexed && value.is_integer()) value = resolved_parameter(value.get_integer().to_double());
    } else if (value.is_real()) {
        const auto rounded = type_cast_engine::to_int(value.get_real(), 64);
        value = resolved_parameter(target.is_signed
            ? type_cast_engine::to_signed(rounded, target.width)
            : type_cast_engine::to_unsigned(rounded, target.width));
    }
}

void HDL_function_call::truncate_to_target(resolved_parameter &value, const variable_target &target) {
    if (target.is_real || !target.exact_width || !value.is_integer()) return;
    auto result = value.get_integer();
    result = target.is_signed ? type_cast_engine::to_signed(result, target.width)
                              : type_cast_engine::to_unsigned(result, target.width);
    result.set_size(static_cast<int64_t>(target.width));
    result.set_signed(target.is_signed);
    value = resolved_parameter(result);
}

bool HDL_function_call::is_variable_result(
    const std::map<std::string, variable_target> &variable_targets, const std::string &fcn_name,
    const std::shared_ptr<hdl_type> &rt) {
    if (!rt || !rt->is<HDL_simple_type>() || rt->as<HDL_simple_type>().get_real()) return false;
    const auto result = variable_targets.find(fcn_name);
    return result != variable_targets.end() && result->second.shape && result->second.shape->unpacked_sizes.size() <= 1;
}

std::optional<int64_t> HDL_function_call::declared_packed_width(
    const std::map<std::string, variable_target> &variable_targets, const std::string &name) {
    const auto found = variable_targets.find(name);
    if (found == variable_targets.end() || !found->second.shape || found->second.shape->packed_sizes.empty())
        return std::nullopt;
    const auto width = packed_width(found->second.shape->packed_sizes);
    if (width == 0 || width > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return std::nullopt;
    return static_cast<int64_t>(width);
}

void HDL_function_call::write_selected(
    const qualified_identifier &target,
    const variable_target &variable,
    const std::vector<int64_t> &indices,
    const resolved_parameter &value,
    std::map<qualified_identifier, resolved_parameter> &ctx
) {
    if (variable.is_real) {
        // An element of a real array
        if (!variable.shape || variable.shape->unpacked_sizes.empty() || indices.size() != variable.shape->unpacked_sizes.size())
            return;
        double real_value = 0;
        if (value.is_real()) real_value = value.get_real();
        else if (value.is_integer()) real_value = value.get_integer().to_double();
        else return;
        array_value<double> reals;
        if (const auto it = ctx.find(target); it != ctx.end() && it->second.is_real_array() &&
                                              it->second.get_real_array().rank() == indices.size()) {
            reals = it->second.get_real_array();
        } else {
            std::vector<array_range> dimensions;
            for (size_t i = 0; i < indices.size(); ++i)
                dimensions.push_back({std::min(variable.shape->unpacked_left[i], variable.shape->unpacked_right[i]),
                                      std::max(variable.shape->unpacked_left[i], variable.shape->unpacked_right[i])});
            reals = array_value<double>(dimensions, 0.0);
        }
        if (!reals.set(std::span<const int64_t>(indices), real_value)) return;
        ctx[target] = resolved_parameter(reals);
        return;
    }
    if (!variable.shape || !value.is_integer()) return;
    const auto &shape = *variable.shape;
    const size_t unpacked = shape.unpacked_sizes.size();
    const auto width = static_cast<int64_t>(packed_width(shape));
    // An integer of the variable's own width and sign, 0 until written
    auto zero = [&] {
        hdl_integer result;
        result.set_size(width);
        result.set_signed(variable.is_signed);
        return result;
    };
    // The element with the part the indices pick replaced by the value
    auto merge = [&](const hdl_integer &current, std::span<const int64_t> part) -> std::optional<hdl_integer> {
        const auto field = select_packed(shape, part);
        if (!field) return std::nullopt;
        const wide_integer field_mask = hdl_integer::width_mask(field->width).to_wide();
        const wide_integer merged = (current.bits(width) & ~(field_mask << field->offset)) |
                                    ((value.get_integer().to_wide() & field_mask) << field->offset);
        hdl_integer result;
        result.set_value(merged);
        result.set_size(width);
        result.set_signed(variable.is_signed);
        resolved_parameter converted(result);
        truncate_to_target(converted, variable);
        return converted.get_integer();
    };

    if (unpacked == 0) {
        hdl_integer current = zero();
        if (const auto it = ctx.find(target); it != ctx.end() && it->second.is_integer())
            current = it->second.get_integer();
        if (const auto merged = merge(current, indices)) ctx[target] = resolved_parameter(*merged);
        return;
    }

    if (indices.size() < unpacked) return;
    array_value<hdl_integer> array;
    if (const auto it = ctx.find(target); it != ctx.end() && it->second.is_int_array() &&
                                          it->second.get_int_array().rank() == unpacked) {
        array = it->second.get_int_array();
    } else {
        // The elements stay in the order of their indices, whichever way the dimension is declared, as the
        // arrays of the other values do
        std::vector<array_range> dimensions;
        for (size_t i = 0; i < unpacked; ++i)
            dimensions.push_back({std::min(shape.unpacked_left[i], shape.unpacked_right[i]),
                                  std::max(shape.unpacked_left[i], shape.unpacked_right[i])});
        array = array_value<hdl_integer>(dimensions, zero());
    }
    const std::span<const int64_t> all(indices);
    const auto element = all.first(unpacked);
    const auto current = array.at(element);
    if (!current) return;
    if (indices.size() == unpacked) {
        array.set(element, value.get_integer());
    } else {
        const auto merged = merge(*current, all.subspan(unpacked));
        if (!merged) return;
        array.set(element, *merged);
    }
    ctx[target] = resolved_parameter(array);
}

// Applies one assignment target: the function-name, struct-field and
// general branches of the former inline chain (early `continue`s become
// early `return`s). Shared by single-target statements and, per member, by
// concatenation assignments below.
void HDL_function_call::apply_member_assignment(
    const std::string &fcn_name,
    const qualified_identifier &target,
    const std::vector<std::shared_ptr<Expression_base>> &indices,
    const std::shared_ptr<Expression_base> &value_expr,
    const std::expected<resolved_parameter, solver_errors> &val,
    std::map<qualified_identifier, resolved_parameter> &ctx,
    const std::shared_ptr<hdl_type> &rt,
    const std::optional<resolved_type> &expected_type,
    const std::map<std::string, variable_target> &variable_targets
) {
    // The slots of a result that is an array or a struct, and members, take the last select as their index
    const std::shared_ptr<Expression_base> index = indices.empty() ? nullptr : indices.back();
    // Values of the selects, nothing when one of them is not known
    auto select_values = [&]() -> std::optional<std::vector<int64_t>> {
        std::vector<int64_t> values;
        for (const auto &expression : indices) {
            auto value = expression ? expression->evaluate(ctx, expected_type)
                                    : std::unexpected{missing_value};
            if (!value.has_value() || !value.value().is_integer()) return std::nullopt;
            values.push_back(value.value().get_integer().get_value());
        }
        return values;
    };
    if (target.get_instance().empty() && target.get_name() == fcn_name &&
        is_variable_result(variable_targets, fcn_name, rt) && !indices.empty()) {
        // A part of the result is written like a part of any other variable
        if (!val.has_value()) return;
        if (const auto selected = select_values())
            write_selected(target, variable_targets.at(fcn_name), *selected, val.value(), ctx);
        return;
    }
    if (target.get_instance().empty() && target.get_name() == fcn_name && indices.empty() && val.has_value() &&
        val->is_int_array() && is_variable_result(variable_targets, fcn_name, rt) &&
        variable_targets.at(fcn_name).is_array) {
        // A whole array takes the type of the result, element by element
        const auto &variable = variable_targets.at(fcn_name);
        std::vector<hdl_integer> elements;
        for (const auto &element : val->get_int_array().first_row()) {
            resolved_parameter converted(element);
            truncate_to_target(converted, variable);
            elements.push_back(converted.get_integer());
        }
        ctx[target] = resolved_parameter(array_value<hdl_integer>::from_list(elements));
        return;
    }
    if (target.get_instance().empty() && target.get_name() == fcn_name) {
        if (returns_real(rt)) {
            // A real result has no bits: it is kept as a variable named after the function.
            if (!val.has_value() || index) return;
            if (val->is_real()) ctx[target] = val.value();
            else if (val->is_integer()) ctx[target] = resolved_parameter(val->get_integer().to_double());
            return;
        }
        if (!val.has_value()) {
            // return <struct-local>: the whole struct was never entered as one value, but its per-field
            // assigns live in ctx under instance keys, so the members of the result are taken from them
            // (direct funcname.field assigns win).
            if (!index && rt && rt->is<HDL_struct_type>() &&
                value_expr && value_expr->is<Identifier_token>()) {
                const auto &rid = value_expr->as<Identifier_token>().get_value();
                if (rid.is_bare() && rid.get_name() != fcn_name) {
                    for (const auto &member : rt->as<HDL_struct_type>().member) {
                        qualified_identifier result_key(member.name);
                        result_key.set_instance_prefix({fcn_name});
                        if (ctx.contains(result_key)) continue;
                        qualified_identifier local_key(member.name);
                        local_key.set_instance_prefix({rid.get_name()});
                        const auto field = ctx.find(local_key);
                        if (field == ctx.end()) continue;
                        if (field->second.is_integer()) {
                            auto value = field->second.get_integer();
                            value.set_size(declared_member_width(member.type, ctx, value.get_size()));
                            ctx[result_key] = resolved_parameter(value);
                        } else if (field->second.is_int_array()) {
                            const auto first = field->second.get_int_array().first_row();
                            if (!first.empty()) ctx[result_key] = resolved_parameter(first[0]);
                        }
                    }
                }
                return;
            }
            ctx.erase(target);
            return;
        }
        if (val->is_integer() && !index) {
            ctx[target] = val.value();
        } else if (val->is_int_array()) {
            const auto slice = val->get_int_array().first_row();
            if (slice.empty()) {
                spdlog::warn("Empty array value in function body assignment, defaulting to 0");
                return;
            }
            if (rt && rt->is<HDL_struct_type>()) {
                ctx[target] = resolved_parameter(slice[0]);
                return;
            }
            // Anything that is not a one dimensional array result is one packed value
            hdl_integer packed = 0;
            int64_t shift = 0;
            for (const auto &e : slice) {
                packed = packed | (e.truncate_to(e.get_size()) << hdl_integer(shift));
                shift += e.get_size();
            }
            ctx[target] = resolved_parameter(packed);
        } else if (val->is_integer()) {
            // An element of a result that has no declared shape: the result is an array that grows
            auto idx_res = index->evaluate(ctx, expected_type);
            if (!idx_res.has_value() || !idx_res.value().is_integer()) return;
            const auto position = idx_res.value().get_integer().get_value();
            constexpr int64_t MAX_FUNCTION_RETURN_INDEX = 1'000'000;
            if (position < 0 || position >= MAX_FUNCTION_RETURN_INDEX) return;
            std::vector<hdl_integer> elements;
            if (const auto current = ctx.find(target); current != ctx.end() && current->second.is_int_array())
                elements = current->second.get_int_array().first_row();
            elements.resize(std::max(elements.size(), static_cast<size_t>(position) + 1));
            elements[static_cast<size_t>(position)] = val->get_integer();
            ctx[target] = resolved_parameter(array_value<hdl_integer>::from_list(elements));
        }
    } else if (rt && rt->is<HDL_struct_type>() && target.get_instance().size() == 1 && target.get_instance().front() == fcn_name) {
        // A member of the struct result is a variable of its own, named after the function
        ctx.erase(qualified_identifier(fcn_name));
        if (!val.has_value()) return;
        for (const auto &member : rt->as<HDL_struct_type>().member) {
            if (member.name != target.get_name()) continue;
            if (val.value().is_integer()) {
                auto value = val.value().get_integer();
                // Packed at the declared member width so producer and consumer (extract_struct_fields) agree
                if (!index) value.set_size(declared_member_width(member.type, ctx, value.get_size()));
                ctx[target] = resolved_parameter(value);
            } else if (val.value().is_int_array()) {
                const auto slice = val.value().get_int_array().first_row();
                if (slice.empty()) {
                    spdlog::warn("Empty array value in function body assignment, defaulting to 0");
                    return;
                }
                ctx[target] = resolved_parameter(slice[0]);
            }
            break;
        }
    } else {
        if (!val.has_value()) return;
        if (!indices.empty() && target.get_instance().empty()) {
            if (const auto shape = variable_targets.find(target.get_name());
                shape != variable_targets.end() && shape->second.shape) {
                if (const auto selected = select_values())
                    write_selected(target, shape->second, *selected, val.value(), ctx);
                return;
            }
        }
        // An element of something that has no declared shape has nowhere to go
        if (index) return;
        ctx[target] = val.value();
    }
}

// Concatenation assignment (`{a[1:0], b} = X`): every member is written.
// Members with literal `[msb:lsb]` bounds are unpacked MSB-first out of the
// shared RHS with a read-modify-write merge into their current value
// (absent reads as 0, per the 2-state rule); everything else behaves exactly
// like the equivalent single assignment (whole-var, selects as today).
void HDL_function_call::apply_concat_assignment(
    const std::string &fcn_name,
    const std::vector<qualified_identifier> &targets,
    const std::vector<std::vector<std::shared_ptr<Expression_base>>> &indices,
    const std::vector<concat_member_select> &selects,
    const std::shared_ptr<Expression_base> &value_expr,
    const std::expected<resolved_parameter, solver_errors> &val,
    std::map<qualified_identifier, resolved_parameter> &ctx,
    const std::shared_ptr<hdl_type> &rt,
    const std::optional<resolved_type> &expected_type,
    const std::map<std::string, variable_target> &variable_targets
) {
    auto record_whole = [&](size_t i) {
        static const std::vector<std::shared_ptr<Expression_base>> no_indices;
        apply_member_assignment(fcn_name, targets[i], i < indices.size() ? indices[i] : no_indices, value_expr, val, ctx,
                                rt, expected_type, variable_targets);
    };
    bool warned = false;
    auto warn_once = [&](const std::string &what) {
        if (!warned) {
            warned = true;
            spdlog::warn("Concatenation assignment {} in function '{}', proceeding", what, fcn_name);
        }
    };
    if (!val.has_value()) return;
    // 1. Shared RHS as bits, masked to its native width and zero-filled
    // above it. Native width is the explicit size when carried, else
    // the declared width of a bare identifier RHS, else the 32-bit unsized
    // default. Non-integral values have no bits to split: record whole.
    wide_integer rhs_bits = 0;
    int64_t rhs_width = 0;
    if (val.value().is_integer()) {
        const auto &iv = val.value().get_integer();
        int64_t native = -1;
        if (iv.has_explicit_size() && iv.get_size() > 0) {
            native = static_cast<int64_t>(iv.get_size());
        } else if (value_expr && value_expr->is<Identifier_token>()) {
            const auto &rid = value_expr->as<Identifier_token>().get_value();
            if (rid.is_bare()) {
                if (const auto width = declared_packed_width(variable_targets, rid.get_name())) native = *width;
            }
        }
        if (native < 0) {
            // No declared width anywhere: computed values keep their minimal
            // width, everything else defaults to 32-bit unsized (house rule).
            uint64_t minimal = iv.get_size();
            if (minimal < 32) minimal = 32;
            native = minimal > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())
                         ? 32
                         : static_cast<int64_t>(minimal);
        }
        rhs_bits = iv.to_wide() & hdl_integer::width_mask(native).to_wide();
        rhs_width = native;
    } else if (val.value().is_int_array()) {
        auto packed = val.value().get_int_array().first_row();
        if (packed.empty()) return;
        int64_t shift = 0;
        for (const auto &e : packed) {
            rhs_bits = rhs_bits | (wide_integer(e.truncate_to(e.get_size()).to_wide()) << shift);
            shift += static_cast<int64_t>(e.get_size());
            rhs_width = shift;
        }
    } else {
        warn_once("has non-integral RHS value");
        for (size_t i = 0; i < targets.size(); ++i) record_whole(i);
        return;
    }
    // 2. Per-member measurability. Unpacking needs each member's width;
    // slicing additionally needs every previous width (offsets). Function
    // and struct members always take the whole value through their dedicated
    // paths, but a known width still advances the cursor for followers.
    struct measure {
        int64_t width = -1;
        int64_t lo = -1;
        bool slice = false;
        bool bare = false;
        bool routed_whole = false;
    };
    auto struct_field_width = [&](const qualified_identifier &target) -> int64_t {
        if (!rt || !rt->is<HDL_struct_type>() || target.get_instance().size() != 1 ||
            target.get_instance().front() != fcn_name)
            return -1;
        for (const auto &member : rt->as<HDL_struct_type>().member) {
            if (member.name == target.get_name())
                return declared_member_width(member.type, ctx, -1);
        }
        return -1;
    };
    std::vector<measure> measures(targets.size());
    for (size_t i = 0; i < targets.size(); ++i) {
        const auto &target = targets[i];
        const bool is_fcn = target.get_instance().empty() && target.get_name() == fcn_name;
        concat_member_select sel = i < selects.size() ? selects[i] : concat_member_select{};
        if (is_fcn) {
            measures[i].routed_whole = true;
            continue;
        }
        if (sel.dynamic_select) {
            // Present-but-non-literal select (part-selects, parametric
            // bounds): width is unknowable, and declaration lookup would give
            // a bogus whole-var width for a slice. Whole value + cursor stop.
            continue;
        }
        if (sel.has_bounds()) {
            measures[i].width = (sel.hi > sel.lo ? sel.hi - sel.lo : sel.lo - sel.hi) + 1;
            measures[i].lo = sel.hi > sel.lo ? sel.lo : sel.hi;
            // Struct fields keep their dedicated whole-value path; every
            // other bounded member (plain or hierarchical) slices.
            if (struct_field_width(target) >= 0 && !target.get_instance().empty()) {
                measures[i].routed_whole = true;
            } else {
                measures[i].slice = true;
            }
            continue;
        }
        if (i < indices.size() && !indices[i].empty()) {
            // Single-bit select: width 1 by language rule, recorded through
            // the existing index path exactly like a single assignment.
            measures[i].width = 1;
            continue;
        }
        if (!target.get_instance().empty()) {
            int64_t struct_width = struct_field_width(target);
            if (struct_width > 0) {
                measures[i].width = struct_width;
            } else {
                auto found = ctx.find(target);
                if (found != ctx.end() && found->second.is_integer() &&
                    found->second.get_integer().get_size() > 0)
                    measures[i].width = static_cast<int64_t>(found->second.get_integer().get_size());
            }
            continue;
        }
        if (const auto width = declared_packed_width(variable_targets, target.get_name())) {
            measures[i].width = *width;
            measures[i].bare = true;
            continue;
        }
        auto found = ctx.find(target);
        if (found != ctx.end() && found->second.is_integer() && found->second.get_integer().get_size() > 0) {
            measures[i].width = static_cast<int64_t>(found->second.get_integer().get_size());
            measures[i].bare = true;
        }
    }
    for (auto &m : measures) {
        if (m.width <= 0) m.width = -1;
    }
    // 3. Normalize once when every width is known (standard assignment
    // conversion: truncate excess top bits with a warning, zero-extend).
    bool all_known = true;
    int64_t total = 0;
    for (const auto &m : measures) {
        if (m.width < 0) { all_known = false; break; }
        total += m.width;
    }
    if (all_known && total != rhs_width) {
        if (total < rhs_width) {
            warn_once("has " + std::to_string(rhs_width) + "-bit RHS into " +
                      std::to_string(total) + " bits, truncating");
            rhs_bits = rhs_bits & hdl_integer::width_mask(total).to_wide();
        }
        rhs_width = total;
    }
    // 4. MSB-first walk. The first unmeasurable member (and everything after
    // it, whose offsets are unknowable) takes the whole value. Bare members
    // slice like everyone else and replace (whole variable, no merge).
    int64_t cursor = rhs_width;
    bool cursor_known = true;
    for (size_t i = 0; i < targets.size(); ++i) {
        const auto &target = targets[i];
        if (!cursor_known || measures[i].width < 0) {
            warn_once("has unmeasurable member '" + target.get_name() + "'");
            record_whole(i);
            cursor_known = false;
            continue;
        }
        int64_t take = std::min(measures[i].width, cursor);
        if (take <= 0) {
            warn_once("has " + std::to_string(rhs_width) + "-bit RHS exhausted, zero-padding");
            record_whole(i);
            cursor_known = false;
            continue;
        }
        if (take < measures[i].width) {
            warn_once("has " + std::to_string(rhs_width) + "-bit RHS exhausted, zero-padding");
            cursor_known = false;
        }
        if (!measures[i].slice) {
            if (measures[i].bare) {
                wide_integer part = (rhs_bits >> (cursor - take)) & hdl_integer::width_mask(take).to_wide();
                cursor -= take;
                hdl_integer result;
                result.set_value(part);
                result.set_size(take);
                ctx[target] = resolved_parameter(result);
                continue;
            }
            record_whole(i);
            cursor -= take;
            continue;
        }
        int64_t lo = measures[i].lo;
        wide_integer field_mask = hdl_integer::width_mask(take).to_wide() << lo;
        wide_integer slice = ((rhs_bits >> (cursor - take)) & hdl_integer::width_mask(take).to_wide()) << lo;
        cursor -= take;
        wide_integer current = 0;
        uint64_t current_size = 0;
        if (auto found = ctx.find(target); found != ctx.end() && found->second.is_integer()) {
            current = found->second.get_integer().to_wide();
            current_size = found->second.get_integer().get_size();
        }
        wide_integer merged = (current & ~field_mask) | slice;
        hdl_integer result;
        result.set_value(merged);
        uint64_t want_size = static_cast<uint64_t>(lo + take);
        if (current_size > want_size) want_size = current_size;
        result.set_size(static_cast<int64_t>(want_size));
        ctx[target] = resolved_parameter(result);
    }
}

int64_t HDL_function_call::declared_member_width(
    const std::shared_ptr<hdl_type> &member_type,
    const std::map<qualified_identifier, resolved_parameter> &context,
    int64_t fallback
) {
    if (!member_type) return fallback;
    auto resolved = member_type->evaluate_type(context);
    if (!resolved || resolved->packed_sizes.empty()) return fallback;
    uint64_t width = packed_width(*resolved);
    if (width == 0 || width > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return fallback;
    return static_cast<int64_t>(width);
}

CEREAL_REGISTER_TYPE(HDL_function_call)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Expression_base, HDL_function_call)

void HDL_function_call::add_argument(const std::shared_ptr<Expression_base> &p, const std::string &name) {
    arguments.push_back(p);
    argument_names.push_back(name);
}

std::vector<std::shared_ptr<Expression_base>> HDL_function_call::match_arguments() const {
    if (!linked_) return {};
    const auto arg_names = linked_->get_arguments_names();
    std::vector<std::shared_ptr<Expression_base>> matched(arg_names.size());
    for (size_t i = 0; i < arguments.size(); ++i) {
        size_t index = i;
        if (!argument_names[i].empty())
            index = std::ranges::find(arg_names, argument_names[i]) - arg_names.begin();
        if (index < matched.size()) matched[index] = arguments[i];
    }
    for (size_t i = 0; i < matched.size(); ++i) {
        if (!matched[i]) matched[i] = linked_->get_argument_default(arg_names[i]);
    }
    return matched;
}

parameter_deps_t HDL_function_call::get_dependencies() const {
    parameter_deps_t retval;
    for (auto &arg : arguments) {
        if (arg) retval.merge(arg->get_dependencies());
    }
    if (linked_) {

        const auto arg_names = linked_->get_arguments_names();
        std::set<std::string> function_scope_names(arg_names.begin(), arg_names.end());
        function_scope_names.insert(function_name);

        for (const auto &local : linked_->get_local_variables()) {
            if (local) function_scope_names.insert(local->get_name());
        }
        collect_body_loop_vars(linked_->get_body(), function_scope_names);
        const auto body_deps = linked_->get_dependencies();
        for (const auto &d : body_deps.data) {
            if (!d.get_package_prefix().empty()) {
                retval.data.insert(d);
                continue;
            }
            const auto inst = d.get_instance();
            const std::string &root = inst.empty() ? d.get_name() : inst.front();
            if (!function_scope_names.contains(root)) retval.data.insert(d);
        }
        retval.functions.insert(body_deps.functions.begin(), body_deps.functions.end());
        retval.types.insert(body_deps.types.begin(), body_deps.types.end());
    }
    retval.functions.insert(qualified_identifier(package_prefix, function_name));
    return retval;
}

void HDL_function_call::propagate_function(const hdl_function_def_ptr &def) {
    if (!def) return;
    // Forward into argument subtrees first (per-site nodes) so nested calls
    // visible from earlier rounds resolve. This writes nothing but
    // idempotent links (same shared_ptr value from every site).
    for (auto &arg : arguments) {
        if (arg) arg->propagate_function(def);
    }
    if (def->get_name() == function_name) {
        if (linked_ != def) {
            linked_ = def;
            // First link of this definition: cascade it into the shared
            // body so nested calls can link in later fixpoint rounds.
            // Nested nodes only record their own links — no values are
            // rewritten, so sharing stays safe by construction.
            for (const auto &stmt : linked_->get_body()) {
                if (stmt) stmt->propagate_function(def);
            }
            for (const auto &[argument, value] : linked_->get_argument_defaults()) {
                if (value) value->propagate_function(def);
            }
        }
        return;
    }
    if (linked_) {
        // A different function: cascade into the already-linked body so
        // nested calls keep resolving as the fixpoint delivers new defs.
        // Same-definition deliveries short-circuit inside nested calls
        // (linked_ == def skips the cascade), so directly recursive
        // functions still terminate.
        for (const auto &stmt : linked_->get_body()) {
            if (stmt) stmt->propagate_function(def);
        }
        for (const auto &[argument, value] : linked_->get_argument_defaults()) {
            if (value) value->propagate_function(def);
        }
    }
}

bool HDL_function_call::walk_body(
    const std::string &fcn_name,
    const std::vector<std::shared_ptr<hdl_statement_base>> &stmts,
    std::map<qualified_identifier, resolved_parameter> &ctx,
    const std::shared_ptr<hdl_type> &rt,
    const std::optional<resolved_type> &expected_type,
    const std::map<std::string, variable_target> &variable_targets
) {
    for (const auto &stmt : stmts) {
        if (auto asgn = std::dynamic_pointer_cast<hdl_assignment_statement>(stmt)) {
            if (!asgn->get_value()) continue;
            auto val = asgn->get_value()->evaluate(ctx, expected_type);

            // Single-target fast path (all existing producers): identical
            // behavior to the former scalar fields.
            static const qualified_identifier no_target;
            const auto &targets = asgn->get_targets();
            const auto &indices = asgn->get_index_lists();
            bool has_bounds = false;
            for (const auto &sel : asgn->get_member_selects()) {
                if (sel.has_bounds()) { has_bounds = true; break; }
            }
            if (targets.size() > 1 || has_bounds) {
                apply_concat_assignment(fcn_name, targets, indices, asgn->get_member_selects(), asgn->get_value(), val, ctx,
                                        rt, expected_type, variable_targets);
                continue;
            }
            const qualified_identifier &target = targets.empty() ? no_target : targets.front();
            const auto &index_list = asgn->get_index_list(0);
            const auto instance = target.get_instance();
            if (val.has_value() && instance.size() <= 1) {
                // Struct members are recorded as "variable.member"
                const auto key = instance.empty() ? target.get_name() : instance.front() + "." + target.get_name();
                if (auto shape = variable_targets.find(key); shape != variable_targets.end()) {
                    convert_to_target(val.value(), shape->second, !index_list.empty());
                    // A select picks an element only of an array, and then only with an index for each of its dimensions
                    const size_t element_selects = shape->second.shape ? shape->second.shape->unpacked_sizes.size() : 1;
                    if (index_list.empty() || (shape->second.is_array && index_list.size() == element_selects))
                        truncate_to_target(val.value(), shape->second);
                }
            }
            apply_member_assignment(fcn_name, target, index_list, asgn->get_value(), val, ctx,
                                    rt, expected_type, variable_targets);
            if (asgn->get_return()) return true;
        } else if (auto loop = std::dynamic_pointer_cast<hdl_loop_statement>(stmt)) {
            if (!loop->get_init()) {
                spdlog::warn("loop construct cannot be evaluated in constant function, it will be skipped");
                continue;
            }
            auto loop_var = loop->get_init()->get_identifier();
            auto indices = loop_solver::solve_loop(*loop, ctx);
            for (auto &idx : indices) {
                auto loop_ctx = ctx;
                loop_ctx[loop_var] = resolved_parameter(idx);
                const bool returned = walk_body(fcn_name, loop->get_body(), loop_ctx, rt, expected_type, variable_targets);
                // Scalar updates (locals, accumulators) must survive into
                // later iterations: loop_ctx is per-iteration scratch, while
                // return-target writes already persist in the call context. Only
                // the loop variable itself is iteration-scoped.
                for (const auto &[key, val] : loop_ctx) {
                    if (key == loop_var) continue;
                    ctx[key] = val;
                }
                const qualified_identifier result_variable(fcn_name);
                if (!loop_ctx.contains(result_variable)) ctx.erase(result_variable);
                if (returned) return true;
            }
        } else if (auto while_loop = std::dynamic_pointer_cast<hdl_while_statement>(stmt)) {
            if (!while_loop->get_end_condition()) continue;
            int64_t iteration_count = 0;
            while (true) {
                auto cond = while_loop->get_end_condition()->evaluate(ctx, expected_type);
                if (!cond.has_value() || !cond.value().is_integer() ||
                    cond.value().get_integer() == 0) break;
                if (iteration_count >= MAX_SEQUENTIAL_ITERATIONS) {
                    spdlog::warn("while loop exceeded the maximum number of iterations ({})",
                                 MAX_SEQUENTIAL_ITERATIONS);
                    break;
                }
                if (walk_body(fcn_name, while_loop->get_body(), ctx, rt, expected_type, variable_targets))
                    return true;
                iteration_count++;
            }
        } else if (auto repeat_loop = std::dynamic_pointer_cast<hdl_repeat_statement>(stmt)) {
            if (!repeat_loop->get_count()) continue;
            auto reps_val = repeat_loop->get_count()->evaluate(ctx, expected_type);
            if (!reps_val.has_value() || !reps_val.value().is_integer()) continue;
            int64_t reps = reps_val.value().get_integer().get_value();
            if (reps > MAX_SEQUENTIAL_ITERATIONS) {
                spdlog::warn("repeat count {} exceeds the maximum number of iterations ({})",
                             reps, MAX_SEQUENTIAL_ITERATIONS);
                reps = MAX_SEQUENTIAL_ITERATIONS;
            }
            for (int64_t i = 0; i < reps; i++) {
                if (walk_body(fcn_name, repeat_loop->get_body(), ctx, rt, expected_type, variable_targets))
                    return true;
            }
        } else if (auto do_loop = std::dynamic_pointer_cast<hdl_do_while_statement>(stmt)) {\
            int64_t iteration_count = 0;
            while (true) {
                if (iteration_count >= MAX_SEQUENTIAL_ITERATIONS) {
                    spdlog::warn("do-while loop exceeded the maximum number of iterations ({})",
                                 MAX_SEQUENTIAL_ITERATIONS);
                    break;
                }
                if (walk_body(fcn_name, do_loop->get_body(), ctx, rt, expected_type, variable_targets))
                    return true;
                iteration_count++;
                if (do_loop->get_end_condition()) {
                    auto cond = do_loop->get_end_condition()->evaluate(ctx, expected_type);
                    if (!cond.has_value() || !cond.value().is_integer() ||
                        cond.value().get_integer() == 0) break;
                } else {
                    break;
                }
            }
        } else if (auto cond = std::dynamic_pointer_cast<hdl_conditional_statement>(stmt)) {
            bool matched = false;
            for (auto &branch : cond->get_branches()) {
                if (branch.condition) {
                    auto result = branch.condition->evaluate(ctx, expected_type);
                    if (result.has_value() && result.value().is_integer() && result.value().get_integer() != 0) {
                        matched = true;
                        if (walk_body(fcn_name, branch.body, ctx, rt, expected_type, variable_targets))
                            return true;
                        break;
                    }
                }
            }
            if (!matched &&
                walk_body(fcn_name, cond->get_else_body(), ctx, rt, expected_type, variable_targets))
                return true;
        }
    }
    return false;
}

std::expected<resolved_parameter, solver_errors> HDL_function_call::evaluate(const std::map<qualified_identifier, resolved_parameter> &context, const std::optional<resolved_type> &expected_type) {
    if (!linked_) return std::unexpected{empty_body};

    const auto arg_names = linked_->get_arguments_names();

    const auto matched = match_arguments();

    // 1. Each actual is evaluated once in the caller context (the old
    // substitution re-evaluated a formal at every use). The call's own
    // expected type is threaded so actuals size exactly as the grafted
    // expressions did under the old per-site body sizing.
    std::vector<std::optional<resolved_parameter>> actual_vals;
    actual_vals.reserve(arg_names.size());
    for (size_t i = 0; i < arg_names.size(); ++i) {
        if (matched[i]) {
            // A literal such as '{1, 2} has no shape of its own: it takes the one of the argument it is passed to
            std::optional<resolved_type> actual_type = expected_type;
            if (const auto declared = linked_->get_argument_type(arg_names[i]); declared && declared->is<HDL_simple_type>()) {
                if (auto shape = declared->evaluate_type(context); shape && !shape->unpacked_sizes.empty())
                    actual_type = shape;
            }
            auto v = matched[i]->evaluate(context, actual_type);
            if (v.has_value() && v.value().is_integer()) {
                // Width lift: the old substitution grafted the actual NODE,
                // so body truncation saw the node's resolved width (unsized
                // literals resolve to at least 32). A bound VALUE read back
                // through an Identifier would otherwise fall back to the
                // parse-minimal size (e.g. 5+7 truncated to 3 bits = 4).
                // Widen-only: explicit small sizes are preserved.
                auto iv = v.value().get_integer();
                if (auto t = matched[i]->resolve_expression_type(context, expected_type);
                    t && !t->is_real && !t->packed_sizes.empty()) {
                    const auto w = packed_width(*t);
                    if (w > iv.get_size()) {
                        iv.set_size(static_cast<int64_t>(w));
                        v.value() = resolved_parameter(iv);
                    }
                }
                actual_vals.emplace_back(v.value());
            }
            else if (v.has_value()) actual_vals.emplace_back(v.value());
            else actual_vals.emplace_back(std::nullopt);
        } else {
            // No actual and no default: leave the formal unbound, exactly
            // like the old substitution (which simply skipped it), so reads
            // miss in the context and the assignment is skipped.
            actual_vals.emplace_back(std::nullopt);
        }
    }

    std::map<qualified_identifier, resolved_parameter> call_ctx = context;

    // 2. Enum members declared in the function scope are constants.
    // Bound before formals so formals win on name clashes (as before).
    for (const auto &local : linked_->get_local_variables()) {
        if (!local || !local->get_type() || !local->get_type()->is<HDL_enum_type>()) continue;
        for (const auto &member : local->get_type()->as<HDL_enum_type>().members) {
            if (!member.value.has_value()) continue;
            call_ctx[qualified_identifier(member.name)] =
                resolved_parameter(hdl_integer(static_cast<int64_t>(member.value.value())));
        }
    }

    // 3. Bind formals. A struct actual passed by identifier re-keys the
    // caller's already-split field entries (extract_struct_fields output)
    // under the formal name, so formal.field reads resolve with no type
    // info and no tree rewriting. Only the local call_ctx is written.
    for (size_t i = 0; i < arg_names.size(); ++i) {
        if (!actual_vals[i].has_value()) continue;
        call_ctx[qualified_identifier(arg_names[i])] = actual_vals[i].value();
        // An integer passed to a struct argument is read through its members
        if (const auto type = linked_->get_argument_type(arg_names[i]); type && actual_vals[i]->is_integer()) {
            const auto argument = std::make_shared<HDL_parameter>(arg_names[i]);
            argument->set_type(type);
            for (const auto &[member, value] : parameter_solver::extract_struct_fields(
                     argument, actual_vals[i].value(), qualified_identifier(arg_names[i]), call_ctx))
                call_ctx[member] = value;
        }
        if (matched[i] && matched[i]->is<Identifier_token>()) {
            const auto &actual_id = matched[i]->as<Identifier_token>().get_value();
            std::vector<std::string> actual_path = actual_id.get_instance();
            actual_path.push_back(actual_id.get_name());
            for (const auto &[key, val] : context) {
                const auto key_inst = key.get_instance();
                if (key_inst.size() < actual_path.size()) continue;
                if (!std::equal(actual_path.begin(), actual_path.end(), key_inst.begin())) continue;
                std::vector<std::string> new_inst;
                new_inst.push_back(arg_names[i]);
                new_inst.insert(new_inst.end(), key_inst.begin() + actual_path.size(), key_inst.end());
                // NOTE: the package prefix is deliberately dropped — the
                // formal is a call-local binding and the body reads it
                // package-less (CVA6Cfg.XLEN, not pkg::CVA6Cfg.XLEN).
                qualified_identifier rekeyed(key.get_name());
                rekeyed.set_instance_prefix(new_inst);
                call_ctx[rekeyed] = val;
            }

        }
    }

    // With an incoming container type the locals hold the sized member values;
    // otherwise the members are used unchanged.
    const bool packing_l = expected_type ? expected_type->unpacked_sizes.empty() : false;
    bool container_unpacked_ascending_l = false;
    bool has_return_unpacked_ascending_l = false;
    bool return_unpacked_ascending_l = false;
    if (expected_type) {
        const auto &s = *expected_type;
        container_unpacked_ascending_l = s.unpacked_ascending.empty() ? true : s.unpacked_ascending[0];
        if (s.return_unpacked_ascending.has_value()) {
            return_unpacked_ascending_l = s.return_unpacked_ascending.value();
            has_return_unpacked_ascending_l = true;
        }
    }

    // Scalar variables an assignment converts into, by name. Composite and
    // still unresolved types are left out.
    std::map<std::string, variable_target> variable_targets;
    auto record_variable = [&](const std::string &name, const std::shared_ptr<hdl_type> &type) {
        if (!type || !type->is<HDL_simple_type>()) return;
        if (type->as<HDL_simple_type>().get_real()) {
            variable_targets[name] = {0, true, true};
            // The elements of a real array are real
            if (const auto resolved = type->evaluate_type(call_ctx); resolved && !resolved->unpacked_sizes.empty()) {
                variable_targets[name].shape = *resolved;
                variable_targets[name].is_array = true;
            }
            return;
        }
        auto resolved = type->evaluate_type(call_ctx);
        if (!resolved) return;
        const auto &simple = type->as<HDL_simple_type>();
        uint64_t width = 0;
        if (!resolved->packed_sizes.empty()) width = packed_width(*resolved);
        else if (simple.get_packed_dimensions().empty()) width = 1;
        if (width == 0) return;
        // Any other name is a type that could not be resolved
        static const std::set<std::string> integral_names = {
            "", "implicit", "bit", "logic", "reg", "byte", "shortint", "int", "longint", "integer", "time"};
        auto &target = variable_targets[name];
        target = {width, simple.get_signed()};
        target.shape = *resolved;
        target.is_array = !resolved->unpacked_sizes.empty();
        target.exact_width = integral_names.contains(simple.get_type_name())
            && !(resolved->packed_sizes.empty() && simple.get_type_name().empty() && !simple.get_signed());
    };
    // Passing an argument is an assignment to it, so actuals convert too.
    for (const auto &arg : arg_names) {
        record_variable(arg, linked_->get_argument_type(arg));
        const auto shape = variable_targets.find(arg);
        const auto bound = call_ctx.find(qualified_identifier(arg));
        if (shape == variable_targets.end() || bound == call_ctx.end()) continue;
        convert_to_target(bound->second, shape->second, false);
        truncate_to_target(bound->second, shape->second);
    }
    for (const auto &local : linked_->get_local_variables()) {
        if (!local || !local->get_type()) continue;
        record_variable(local->get_name(), local->get_type());
        if (local->get_type()->is<HDL_struct_type>()) {
            for (const auto &member : local->get_type()->as<HDL_struct_type>().member)
                record_variable(local->get_name() + "." + member.name, member.type);
        }
    }
    // Without a recorded return type reals are still rounded, but the width is unknown.
    if (!linked_->get_return_type()) {
        variable_targets[function_name] = {64, true};
        variable_targets[function_name].exact_width = false;
    }
    else if (!returns_real(linked_->get_return_type())) record_variable(function_name, linked_->get_return_type());

    // 5. Walk the SHARED definition body read-only. Nothing here writes
    // through linked_: per-site state lives in call_ctx.
    const bool real_result = returns_real(linked_->get_return_type());
    // Only the body may define the result, never a caller name that matches.
    call_ctx.erase(qualified_identifier(function_name));
    walk_body(function_name, linked_->get_body(), call_ctx, linked_->get_return_type(), expected_type,
              variable_targets);

    if (real_result) {
        auto result = call_ctx.find(qualified_identifier(function_name));
        if (result == call_ctx.end()) return std::unexpected{missing_value};
        return result->second;
    }

    // The result is the variable named after the function, or for a struct the variables of its members.
    // `values` and `sizes` are the elements of the result, in order, when it is more than one value.
    std::vector<hdl_integer> values;
    std::vector<int64_t> sizes;
    const auto return_type = linked_->get_return_type();
    if (return_type && return_type->is<HDL_struct_type>()) {
        const auto &members = return_type->as<HDL_struct_type>().member;
        bool any = false;
        values.resize(members.size());
        sizes.assign(members.size(), 0);
        for (size_t i = 0; i < members.size(); ++i) {
            qualified_identifier key(members[i].name);
            key.set_instance_prefix({function_name});
            const auto field = call_ctx.find(key);
            if (field == call_ctx.end() || !field->second.is_integer()) continue;
            any = true;
            values[i] = field->second.get_integer();
            sizes[i] = declared_member_width(members[i].type, call_ctx, values[i].get_size());
        }
        if (!any) {
            values.clear();
            sizes.clear();
        }
    }
    if (values.empty()) {
        const auto result = call_ctx.find(qualified_identifier(function_name));
        if (result == call_ctx.end()) return std::unexpected{missing_value};
        if (result->second.is_integer()) return result->second;
        if (!result->second.is_int_array()) return std::unexpected{missing_value};
        values = result->second.get_int_array().first_row();
        for (const auto &element : values) sizes.push_back(element.get_size());
        if (values.empty()) return std::unexpected{missing_value};
    }

    if (values.size() == 1) {
        return resolved_parameter(values[0]);
    }

    apply_return_order_reversal(values, sizes, context, packing_l,
        has_return_unpacked_ascending_l, return_unpacked_ascending_l,
        container_unpacked_ascending_l);

    if (packing_l) {
        // Producer/consumer agreement (and SV packed layout: the first
        // declared member is most significant). walk_body keys slots by
        // member index, so reverse into MSB-first order before packing —
        // matching what struct literals produce and what
        // extract_struct_fields splits. Concatenation is unaffected (it
        // pre-reverses into pack_values itself); non-struct packed returns
        // keep their existing order.
        if (linked_ && linked_->get_return_type() && linked_->get_return_type()->is<HDL_struct_type>()) {
            std::reverse(values.begin(), values.end());
            std::reverse(sizes.begin(), sizes.end());
        }
        return resolved_parameter(pack_values(values, sizes));
    }

    return resolved_parameter(array_value<hdl_integer>::from_list(values));
}

void HDL_function_call::apply_return_order_reversal(
    std::vector<hdl_integer> &values,
    std::vector<int64_t> &value_sizes,
    const std::map<qualified_identifier, resolved_parameter> &context,
    bool packing,
    bool has_return_unpacked_ascending,
    bool return_unpacked_ascending,
    bool container_unpacked_ascending
) {
    (void)context;
    if (packing || !has_return_unpacked_ascending) return;
    if (return_unpacked_ascending != container_unpacked_ascending) {
        std::reverse(values.begin(), values.end());
        std::reverse(value_sizes.begin(), value_sizes.end());
    }
}

std::optional<resolved_type> HDL_function_call::resolve_expression_type(
    const std::map<qualified_identifier, resolved_parameter> &context, [[maybe_unused]] const std::optional<resolved_type> &expected_type) const {
    if (linked_ && linked_->get_return_type()) {
        return linked_->get_return_type()->evaluate_type(context);
    }
    return std::nullopt;
}

std::string HDL_function_call::print() const {
    std::ostringstream result;
    if (!package_prefix.empty()) result<< package_prefix << "::";
    result << function_name << "(";
    for(int i = 0; i< arguments.size(); i++) {
        // A null argument is a skipped position
        if (!argument_names[i].empty()) result << "." << argument_names[i] << "(" << arguments[i]->print() << ")";
        else if (arguments[i]) result << arguments[i]->print();
        if( arguments.size()>1 && i<arguments.size()-1) result << ", ";
    }
    result << ")";
    return result.str();
}

bool HDL_function_call::empty() const {
    return function_name.empty();
}

bool HDL_function_call::isEqual(const Expression_base &other) const {
    bool is_equal = true;

    const auto& rhs = static_cast<const HDL_function_call&>(other);
    is_equal &= function_name == rhs.function_name;
    if (arguments.size() != rhs.arguments.size()) return false;
    for (int i = 0; i< arguments.size(); i++) {
        if (arguments[i] && rhs.arguments[i]) is_equal &= *arguments[i] == *rhs.arguments[i];
        else is_equal &= arguments[i] == rhs.arguments[i];
    }
    is_equal &= argument_names == rhs.argument_names;
    // Deliberately link-insensitive: equality is structural on the call, so
    // it is stable across propagation (the old body compare flipped from
    // false to true as bodies filled in).
    is_equal &= package_prefix == rhs.package_prefix;
    return is_equal;
}
