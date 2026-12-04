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

#include "frontend/analysis/system_verilog/type_engine.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"
#include "data_model/HDL/types/HDL_external_type.hpp"

void Type_engine::start_composite_type_declaration(type_kind k) {
    pending_enum_base.reset();
    composite_type_stack.push_back(k);
    if (k == struct_type) {
        struct_stack.emplace_back();
    } else if (k == enum_type) {
        enum_stack.emplace_back();
    } else if (k == union_type) {
        union_stack.emplace_back();
    }
}

std::shared_ptr<hdl_type> Type_engine::get_current_enum_base() const {
    if (composite_type_stack.empty() || composite_type_stack.back() != enum_type) return nullptr;
    if (enum_stack.empty()) return nullptr;
    return enum_stack.back().base_type;
}

void Type_engine::open_composite_member() {    if (composite_type_stack.empty()) return;
    if (composite_type_stack.back() == enum_type && current_enum().members.empty() &&
        pending_enum_base) {
        auto [packed, unpacked] = r_factory.get_dimensions();
        if (pending_enum_base->is<HDL_simple_type>()) {
            auto &base = pending_enum_base->as<HDL_simple_type>();
            base.set_packed_dimensions(packed);
            base.set_unpacked_dimensions(unpacked);
        }
        // Assign unconditionally: a non-simple pending base is an external
        // (unresolvable typedef) reference, which must survive so the
        // semantic checker skips the enum instead of defaulting to int.
        current_enum().base_type = pending_enum_base;
        pending_enum_base.reset();
        r_factory.stop();
        r_factory.clear();
    }
    r_factory.start();
    if (composite_type_stack.back() == struct_type) {
        current_struct().member.emplace_back();
    } else if (composite_type_stack.back() == enum_type) {
        current_enum().members.emplace_back();
    } else if (composite_type_stack.back() == union_type) {
        current_union().members.emplace_back();
    }
}

void Type_engine::close_composite_member(const std::string &name) {
    if (composite_type_stack.empty()) return;
    r_factory.stop();
    auto [packed, unpacked] = r_factory.get_dimensions();
    r_factory.clear();

    if (composite_type_stack.back() == enum_type) {
        current_enum().members.back().name = name;
        return;
    }

    auto set_dimensions = [&](struct_member &cmember) {
        cmember.name = name;
        if (cmember.type) {
            if (cmember.type->is<HDL_struct_type>() || cmember.type->is<HDL_enum_type>()
                || cmember.type->is<HDL_union_type>())
                return;
            auto &old = cmember.type->as<HDL_simple_type>();
            HDL_simple_type t;
            t.set_signed(old.get_signed());
            t.set_implicit(old.get_implicit());
            t.set_real(old.get_real());
            t.set_packed_dimensions(packed);
            t.set_unpacked_dimensions(unpacked);
            if (packed.empty()) t.set_packed_dimensions(old.get_packed_dimensions());
            if (unpacked.empty()) t.set_unpacked_dimensions(old.get_unpacked_dimensions());
            cmember.type = std::make_shared<HDL_simple_type>(t);
        } else {
            HDL_simple_type t;
            t.set_packed_dimensions(packed);
            t.set_unpacked_dimensions(unpacked);
            cmember.type = std::make_shared<HDL_simple_type>(t);
        }
    };

    if (composite_type_stack.back() == struct_type) {
        set_dimensions(current_struct().member.back());
    } else if (composite_type_stack.back() == union_type) {
        set_dimensions(current_union().members.back());
    }
}

void Type_engine::set_member_signed(bool s) {
    if (composite_type_stack.empty()) return;
    type_kind kind = composite_type_stack.back();
    if (kind == struct_type) {
        if (!current_struct().member.empty() && current_struct().member.back().type)
            current_struct().member.back().type->as<HDL_simple_type>().set_signed(s);
    } else if (kind == union_type) {
        if (!current_union().members.empty() && current_union().members.back().type)
            current_union().members.back().type->as<HDL_simple_type>().set_signed(s);
    }
}

void Type_engine::set_operation(Expression_v2::expression_operator op) {
    expr_factory.set_operation(op);
}

void Type_engine::set_current_member_type(const std::shared_ptr<hdl_type> &t) {
    if (composite_type_stack.empty()) return;
    type_kind kind = composite_type_stack.back();
    if (kind == struct_type) {
        current_struct().member.back().type = t;
    } else if (kind == union_type) {
        current_union().members.back().type = t;
    }
}

void Type_engine::set_current_enum_value(uint64_t v) {
    if (composite_type_stack.empty() || composite_type_stack.back() != enum_type) return;
    current_enum().members.back().value = v;
}

std::shared_ptr<hdl_type> Type_engine::stop_composite_type_declaration(const std::string &name, bool anonymous) {
    type_kind kind = composite_type_stack.back();
    composite_type_stack.pop_back();

    std::shared_ptr<hdl_type> result;
    if (kind == enum_type) {
        uint64_t next_val = 0;
        for (auto &m : current_enum().members) {
            if (!m.value.has_value()) m.value = next_val;
            next_val = m.value.value() + 1;
        }
        result = std::make_shared<HDL_enum_type>(current_enum());
        enum_stack.pop_back();
    } else if (kind == union_type) {
        result = std::make_shared<HDL_union_type>(current_union());
        union_stack.pop_back();
    } else {
        result = std::make_shared<HDL_struct_type>(current_struct());
        struct_stack.pop_back();
    }
    if (!anonymous) type_registry[name] = result;
    return result;
}

void Type_engine::set_type(const std::string &type_name) {
    if (composite_type_stack.empty()) return;
    type_kind kind = composite_type_stack.back();
    std::shared_ptr<hdl_type> *target = nullptr;
    if (kind == struct_type) target = &current_struct().member.back().type;
    else if (kind == union_type) target = &current_union().members.back().type;
    if (!target) return;
    if (has_type(type_name))
        *target = get_type(type_name);
    else
        *target = create_primitive_type(type_name);
}

void Type_engine::set_packed() {
    if (composite_type_stack.empty()) return;
    type_kind kind = composite_type_stack.back();
    if (kind == struct_type) {
        current_struct().packed = true;
    } else if (kind == union_type) {
        current_union().packed = true;
    }
}

void Type_engine::start_simple_type_declaration() {
    r_factory.start();
}

std::shared_ptr<hdl_type> Type_engine::stop_type_declaration(
    const std::string &name, const std::shared_ptr<hdl_type> &base) {
    r_factory.stop();
    auto [packed, unpacked] = r_factory.get_dimensions();
    r_factory.clear();
    // typedef-of-typedef (e.g. `typedef fmt_t [0:3] opgrp`): trailing dims
    // fuse onto a copy of the visible base instead of orphaning its shape.
    // A null base (unresolvable or qualified name) keeps today's behavior.
    std::shared_ptr<hdl_type> result;
    if (base && base->is<HDL_simple_type>()) {
        // NB: simple setters append; the copy already carries the base dims.
        auto fused = base->as<HDL_simple_type>();
        fused.set_packed_dimensions(packed);
        fused.set_unpacked_dimensions(unpacked);
        result = std::make_shared<HDL_simple_type>(fused);
    } else if (base && base->is<HDL_struct_type>()) {
        auto fused = base->as<HDL_struct_type>();
        auto trailing = fused.get_unpacked_dimensions();
        trailing.insert(trailing.end(), unpacked.begin(), unpacked.end());
        fused.set_unpacked_dimensions(trailing);
        result = std::make_shared<HDL_struct_type>(fused);
    } else if (base && base->is<HDL_enum_type>()) {
        // Enum-base typedef chain (e.g. unit_type_t [0:4] fmt_unit_types):
        // clone the enum and keep its kind, appending the trailing unpacked
        // dims — otherwise the chain silently degrades to a plain simple
        // type and element types (and their members) are lost downstream.
        auto fused = base->as<HDL_enum_type>();
        auto trailing = fused.get_unpacked_dimensions();
        trailing.insert(trailing.end(), unpacked.begin(), unpacked.end());
        fused.set_unpacked_dimensions(trailing);
        result = std::make_shared<HDL_enum_type>(fused);
    } else {
        HDL_simple_type t;
        t.set_packed_dimensions(packed);
        t.set_unpacked_dimensions(unpacked);
        result = std::make_shared<HDL_simple_type>(t);
    }
    type_registry[name] = result;
    return type_registry.at(name);
}


void Type_engine::close_packed_dimensions() {
    r_factory.advance_stage();
}

void Type_engine::start_unpacked_dimension_declaration() {
    r_factory.advance_stage();
}

void Type_engine::start_range() {
    r_factory.start();
}

void Type_engine::stop_range() {
    r_factory.stop();
}

void Type_engine::open_range() {
    r_factory.open_range();
}

void Type_engine::close_range() {
    r_factory.close_range();
}

void Type_engine::advance_range() {
    r_factory.advance_range();
}

void Type_engine::start_expression() {
    expr_factory.start_expression(false);
}

void Type_engine::add_component(const std::shared_ptr<Expression_base> &c) {
    expr_factory.add_component(c);
}

void Type_engine::stop_expression() {
    expr_factory.stop_expression(false);
    if (expr_factory.get_level() == 0) {
        auto expr = expr_factory.get_expression_v2();
        if (expr.has_value()) {
            std::shared_ptr<Expression_base> value;
            if (expr->get_operation() == Expression_v2::none) value = expr->get_lhs();
            if (!value) value = Expression_v2::unwrap(expr.value());
            // Inside a call a completed expression is one of its arguments
            if (in_function_call()) call_stack.back()->consume(value);
            else r_factory.add_expression(value);
        }
        expr_factory.clear_expression();
    }
}

void Type_engine::start_function_call(const std::string &name) {
    auto call = std::make_unique<function_calls_factory>();
    call->set_language(hdl_language::system_verilog);
    call->start_function(name);
    call_stack.push_back(std::move(call));
    expr_factory.pause();
    expr_factory.push_level();
}

void Type_engine::add_call_argument(const std::shared_ptr<Expression_base> &arg) {
    if (in_function_call() && arg) call_stack.back()->consume(arg);
}

void Type_engine::stop_function_call() {
    if (!in_function_call()) return;
    auto call = call_stack.back()->result();
    call_stack.pop_back();
    expr_factory.pop_level();
    expr_factory.consume(call);
}

void Type_engine::set_base_type(const std::shared_ptr<hdl_type>  &t) {
    current_type = t;
}

std::shared_ptr<hdl_type> Type_engine::finalize_type() {
    if (!current_type) return nullptr;
    if (current_type->is<HDL_simple_type>()) {
        auto result = current_type->as<HDL_simple_type>();
        auto [packed, unpacked] = r_factory.get_dimensions();
        result.set_packed_dimensions(packed);
        result.set_unpacked_dimensions(unpacked);
        r_factory.stop();
        r_factory.clear();
        return std::make_shared<HDL_simple_type>(result);
    }
    if (current_type->is<HDL_external_type>()) {
        auto &result = current_type->as<HDL_external_type>();
        auto [packed, unpacked] = r_factory.get_dimensions();
        result.set_unpacked_dimensions(unpacked);
        r_factory.stop();
        r_factory.clear();
        return std::make_shared<HDL_external_type>(result);
    }
    if (current_type->is<HDL_struct_type>() || current_type->is<HDL_union_type>()) {
        auto [packed, unpacked] = r_factory.get_dimensions();
        if (!unpacked.empty()) {
            if (current_type->is<HDL_struct_type>()) {
                auto result = current_type->as<HDL_struct_type>();
                auto existing = result.get_unpacked_dimensions();
                existing.insert(existing.end(), unpacked.begin(), unpacked.end());
                result.set_unpacked_dimensions(existing);
                r_factory.stop();
                r_factory.clear();
                return std::make_shared<HDL_struct_type>(result);
            }
        }
        r_factory.stop();
        r_factory.clear();
        return current_type;
    }
    r_factory.stop();
    r_factory.clear();
    return current_type;

}

std::shared_ptr<hdl_type> Type_engine::finalize_dimensions() {
    auto [packed, unpacked] = r_factory.get_dimensions();
    HDL_simple_type result;
    result.set_packed_dimensions(packed);
    result.set_unpacked_dimensions(unpacked);
    r_factory.stop();
    r_factory.clear();
    return std::make_shared<HDL_simple_type>(result);
}

bool Type_engine::has_type(const std::string &name) const {
    return type_registry.contains(name);
}

std::shared_ptr<hdl_type> Type_engine::get_type(const std::string &name) const {
    return type_registry.at(name);
}

std::shared_ptr<hdl_type> Type_engine::create_primitive_type(const std::string &type_name) {
    HDL_simple_type t;
    if (type_name == "implicit") {
        t.set_implicit(true);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("31"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    // The eight bit width of a byte comes from HDL_simple_type::evaluate_type
    if (type_name == "byte") {
        t.set_signed(true);
    }
    if (type_name == "shortint") {
        t.set_signed(true);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("15"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    if (type_name == "int" || type_name == "integer") {
        t.set_signed(true);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("31"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    if (type_name == "longint") {
        t.set_signed(true);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("63"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    if (type_name == "time") {
        t.set_signed(false);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("63"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    if (type_name == "real" || type_name == "realtime") {
        t.set_real(true);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("63"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    if (type_name == "shortreal") {
        t.set_real(true);
        t.set_packed_dimensions({
            {
                std::make_shared<Numeric_token>("31"),
                std::make_shared<Numeric_token>("0"),
                true
            }
        });
    }
    t.set_type_name(type_name);
    return std::make_shared<HDL_simple_type>(t);
}

std::shared_ptr<hdl_type> Type_engine::resolve_type(const std::string &type_name) {
    if (has_type(type_name)) {
        return get_type(type_name);
    }
    return create_primitive_type(type_name);
}

void Type_engine::add_type_param(const std::string &name, const std::shared_ptr<hdl_type> &t) {
    type_registry[name] = t;
    type_param_names.insert(name);
}

void Type_engine::clear_type_params() {
    for (const auto &n : type_param_names) {
        type_registry.erase(n);
    }
    type_param_names.clear();
}
