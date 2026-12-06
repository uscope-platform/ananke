//  Copyright 2025 Filippo Savi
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

#include "data_model/HDL/factories/HDL_functions_factory.hpp"
#include "data_model/HDL/factories/parameters/cast_factory.hpp"
#include "data_model/HDL/parameters/components/token/Identifier_token.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/factories/parameters/concatenation_factory.hpp"
#include "data_model/HDL/factories/parameters/replication_factory.hpp"
#include "data_model/HDL/factories/parameters/function_calls_factory.hpp"
#include "data_model/HDL/factories/parameters/ternary_factory.hpp"
#include "data_model/HDL/factories/parameters/ranges_factory.hpp"
#include "data_model/HDL/factories/parameters/streaming_factory.hpp"
#include "data_model/HDL/factories/parameters/call_argument_frame.hpp"

void HDL_functions_factory::start_assignment(const qualified_identifier &n) {
    compound_operator = Expression_v2::none;
    // A fresh lvalue supersedes any frame left open by an aborted statement.
    pending_concat_targets.clear();
    in_concat = false;
    pending_lhs_indices.clear();
    current_assigned_variable = n;
    pending_return = false;
    pending_lhs_select = false;
    current_lhs_select = false;
    lvalue_open = true;
}

void HDL_functions_factory::start_concat_lvalue() {
    compound_operator = Expression_v2::none;
    pending_concat_targets.clear();
    pending_lhs_indices.clear();
    pending_return = false;
    in_concat = true;
}

void HDL_functions_factory::add_concat_target(const qualified_identifier &n, concat_member_select select) {
    pending_lhs_indices.clear();
    pending_concat_targets.push_back({n, {}, select});
    lvalue_open = true;
}

void HDL_functions_factory::start_return() {
    compound_operator = Expression_v2::none;
    pending_concat_targets.clear();
    in_concat = false;
    current_assigned_variable = qualified_identifier(f.get_name());
    pending_return = true;
    lvalue_open = false;
}

void HDL_functions_factory::add_argument(const std::string &a, std::optional<std::shared_ptr<hdl_type>> type) {
    const auto previous = f.get_arguments_names();
    f.add_argument(a, type.value_or(previous.empty() ? nullptr : f.get_argument_type(previous.back())));
}

void HDL_functions_factory::start_default_value() {
    phase_before_default = phase;
    value_before_default = assignment_value;
    assignment_value = nullptr;
    phase = body;
}

std::shared_ptr<Expression_base> HDL_functions_factory::take_default_value() {
    auto value = assignment_value;
    assignment_value = value_before_default;
    value_before_default = nullptr;
    phase = phase_before_default;
    return value;
}

void HDL_functions_factory::set_operation(Expression_v2::expression_operator op) {
    if (phase == body) {
        // Selections build in a pushed expression context (see
        // start_bit_selection), so no special-casing here: index operators
        // nest exactly like statement operators.
        expr_factory_.set_operation(op);
    }
}
void HDL_functions_factory::add_component(const std::shared_ptr<Expression_base> &c) {
    if (phase == body) {
        // A read of a variable of the function carries its declared type, which tells what its selects pick
        if (c && c->is<Identifier_token>()) annotate_read(c->as<Identifier_token>());
        expr_factory_.add_component(c);
    }
}

void HDL_functions_factory::annotate_read(Identifier_token &read) const {
    if (!read.get_value().is_bare()) return;
    const auto &name = read.get_value().get_name();
    std::shared_ptr<hdl_type> type;
    for (const auto &local : f.get_local_variables()) {
        if (local && local->get_name() == name) type = local->get_type();
    }
    if (!type) type = f.get_argument_type(name);
    if (!type && name == f.get_name()) type = f.get_return_type();
    if (type && type->is<HDL_simple_type>()) read.set_variable_type(type);
}

void HDL_functions_factory::sink_value(const std::shared_ptr<Expression_base> &v) {
    if (top_as<ranges_factory>() && expr_factory_.active()) {
        // Part of a larger bound expression (e.g. `$clog2(W)-1`).
        expr_factory_.consume(v);
    } else if (!consumer_stack.empty()) {
        consumer_stack.top()->consume(v);
    } else if (selection_depth > 0 || expr_factory_.active()) {
        expr_factory_.consume(v);
    } else {
        assignment_value = v;
    }
}

void HDL_functions_factory::add_value(const std::shared_ptr<Expression_base> &v) {
    sink_value(v);
}

void HDL_functions_factory::close_lvalue() {
    if (in_concat) {
        // Stash this member's `[...]` (if any) into its own slot. The top
        // node's own exit-close finds nothing pending and is a safe no-op.
        if (!pending_lhs_indices.empty() && !pending_concat_targets.empty()) {
            pending_concat_targets.back().indices = std::move(pending_lhs_indices);
            pending_lhs_indices.clear();
        }
        lvalue_open = false;
        return;
    }
    lvalue_open = false;
    current_lhs_indices = std::move(pending_lhs_indices);
    pending_lhs_indices.clear();
    current_lhs_select = pending_lhs_select;
    pending_lhs_select = false;
}

void HDL_functions_factory::finish_assignment() {
    if (!assignment_value) {
        // Aborted RHS: drop any open concat frame so a later statement
        // cannot inherit stale members.
        pending_concat_targets.clear();
        in_concat = false;
        pending_return = false;
        return;
    }
    lvalue_open = false;

    auto val = assignment_value;
    if (val->is<Expression_v2>()) {
        auto &e = val->as<Expression_v2>();
        if (e.get_operation() != Expression_v2::none) {
            // keep as-is
        } else if (auto lhs = e.get_lhs()) {
            val = lhs;
        }
    }

    if (compound_operator != Expression_v2::none) {
        const auto operand = read_target();
        auto combined = std::make_shared<Expression_v2>();
        combined->set_lhs(operand);
        combined->set_operation(compound_operator);
        combined->set_rhs(val);
        val = combined;
        compound_operator = Expression_v2::none;
        if (!operand) {
            // Dropped rather than recorded as a plain assignment of the operand.
            pending_concat_targets.clear();
            in_concat = false;
            current_lhs_indices.clear();
            current_lhs_select = false;
            return;
        }
    }

    auto stmt = std::make_shared<hdl_assignment_statement>();
    if (in_concat) {
        std::vector<qualified_identifier> targets;
        std::vector<std::vector<std::shared_ptr<Expression_base>>> indices;
        std::vector<concat_member_select> selects;
        targets.reserve(pending_concat_targets.size());
        indices.reserve(pending_concat_targets.size());
        selects.reserve(pending_concat_targets.size());
        for (auto &entry : pending_concat_targets) {
            targets.push_back(entry.target);
            indices.push_back(entry.indices);
            selects.push_back(entry.select);
        }
        stmt->set_targets(targets);
        stmt->set_index_lists(indices);
        stmt->set_member_selects(selects);
        pending_concat_targets.clear();
        in_concat = false;
    } else {
        stmt->set_target(current_assigned_variable);
        if (!current_lhs_indices.empty()) stmt->set_index_lists({current_lhs_indices});
        // A select without a recorded index (range select, non-literal bounds)
        // is flagged so the write is not mistaken for the whole variable.
        else if (current_lhs_select) stmt->set_member_selects({concat_member_select{-1, -1, true}});
    }
    stmt->set_value(val);
    stmt->set_return(pending_return);
    pending_return = false;
    f.add_statement(stmt);
    current_lhs_indices.clear();
    current_lhs_select = false;
}

std::shared_ptr<Expression_base> HDL_functions_factory::read_target() const {
    if (in_concat) {
        // Only a single target with literal range bounds is one value to read.
        if (pending_concat_targets.size() != 1 || !pending_concat_targets.front().select.has_bounds()) return nullptr;
        const auto &member = pending_concat_targets.front();
        auto operand = std::make_shared<Identifier_token>(member.target);
        operand->set_range(std::make_shared<Numeric_token>(std::to_string(member.select.hi)),
                           std::make_shared<Numeric_token>(std::to_string(member.select.lo)));
        return operand;
    }
    if (current_lhs_select && current_lhs_indices.empty()) return nullptr;
    auto operand = std::make_shared<Identifier_token>(current_assigned_variable);
    for (const auto &index : current_lhs_indices) operand->add_array_index(index);
    annotate_read(*operand);
    return operand;
}

void HDL_functions_factory::finish_increment(Expression_v2::expression_operator op) {
    compound_operator = op;
    assignment_value = std::make_shared<Numeric_token>("1");
    finish_assignment();
}

hdl_function_statement HDL_functions_factory::get_function() {
    auto current_function = f;
    current_function.set_language(language);
    f = hdl_function_statement();
    return_type_name.clear();
    active = false;
    return current_function;
}

void HDL_functions_factory::start_replication() {
    auto repl = std::make_unique<replication_factory>();
    repl->start_replication(true);
    consumer_stack.push(std::move(repl));
    expr_factory_.push_level();
}

void HDL_functions_factory::stop_replication() {
    if (top_as<replication_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        sink_value(result);
        expr_factory_.pop_level();
    }
}

void HDL_functions_factory::start_concat() {
    auto concat = std::make_unique<concatenation_factory>();
    concat->start_concatenation();
    consumer_stack.push(std::move(concat));
    expr_factory_.push_level();
}

void HDL_functions_factory::stop_concat() {
    if (top_as<concatenation_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        sink_value(result);
        expr_factory_.pop_level();
    }
}

void HDL_functions_factory::start_cast(bool expression_size) {
    auto cast = std::make_unique<cast_factory>();
    cast->start();
    auto pending = expr_factory_.get_expression_v2();
    if (pending.has_value() && pending->get_operation() != Expression_v2::none &&
        !pending->get_rhs() && expr_factory_.active()) {
        expr_factory_.start_expression(true);
        cast->set_outer_suspended(true);
        }
    consumer_stack.push(std::move(cast));
    if (expression_size) {
        start_expression();
    } else {
        expr_factory_.decrease_level();
    }
}

void HDL_functions_factory::stop_cast() {
    if (top_as<cast_factory>()) {
        auto expr = expr_factory_.get_expression_v2();
        expr_factory_.clear_expression();
        if (expr.has_value()) {
            if (expr->get_operation() != Expression_v2::none) {
                consumer_stack.top()->consume(Expression_v2::unwrap(std::move(*expr)));
            } else if (auto lhs = expr->get_lhs()) {
                consumer_stack.top()->consume(lhs);
            }
        }
        expr_factory_.increase_level();

        auto cast_value = consumer_stack.top()->result();
        const bool resume_outer = top_as<cast_factory>()->is_outer_suspended();
        consumer_stack.pop();

        if (resume_outer) {
            // Resume an outer `A op` suspended in advance_cast: it continues
            // as the pending expression (completing at statement end like
            // any other) instead of assigning the bare cast.
            expr_factory_.consume(cast_value);
            expr_factory_.stop_expression(true);
        } else {
            sink_value(cast_value);
        }
    }
}

void HDL_functions_factory::set_cast_type(const std::string &t) {
    auto* cast = top_as<cast_factory>();
    if (cast) {
        cast->set_type(t);
    }
}

void HDL_functions_factory::advance_cast() {
    auto* cast = top_as<cast_factory>();
    if (cast) {
        auto expr = expr_factory_.get_expression_v2();
        if (expr.has_value()) {
            if (expr->get_operation() != Expression_v2::none) {
                cast->consume(Expression_v2::unwrap(std::move(*expr)));
            } else if (auto lhs = expr->get_lhs()) {
                cast->consume(lhs);
            }
            expr_factory_.clear_expression();
        }
        cast->advance_cast();
    }
}

void HDL_functions_factory::start_expression(bool new_expr) {
    expr_factory_.start_expression(new_expr);
}

void HDL_functions_factory::start_function_call(const std::string &name) {
    auto calls = std::make_unique<function_calls_factory>();
    calls->set_language(language);
    calls->start_function(name);
    consumer_stack.push(std::move(calls));
    expr_factory_.pause();
    expr_factory_.push_level();
}

void HDL_functions_factory::stop_function_call() {
    if (top_as<function_calls_factory>()) {
        auto call = consumer_stack.top()->result();
        consumer_stack.pop();
        expr_factory_.pop_level();
        sink_value(call);
    }
}

void HDL_functions_factory::skip_to_call_argument(size_t position) {
    if (auto *call = top_as<function_calls_factory>()) call->skip_to_argument(position);
}

void HDL_functions_factory::set_call_argument_name(const std::string &name) {
    if (auto *call = top_as<function_calls_factory>()) call->set_next_argument_name(name);
}

void HDL_functions_factory::start_call_argument() {
    auto frame = std::make_unique<call_argument_frame>(expr_factory_);
    consumer_stack.push(std::move(frame));
}

void HDL_functions_factory::stop_call_argument() {
    // Pops the argument frame opened by start_call_argument and delivers the
    // accumulated argument expression. Interior completions were diverted
    // into the argument expression (never into the call), so exactly one
    // value is delivered per argument no matter how many composites it
    // contains.
    if (!top_as<call_argument_frame>()) return;
    consumer_stack.pop();
    auto expr = expr_factory_.get_expression_v2();
    std::shared_ptr<Expression_base> value;
    if (expr.has_value()) {
        if (expr->get_operation() != Expression_v2::none) {
            value = Expression_v2::unwrap(std::move(*expr));
        } else if (auto lhs = expr->get_lhs()) {
            value = lhs;
        }
    }
    expr_factory_.clear_expression();
    if (!value) return;
    sink_value(value);
}

void HDL_functions_factory::set_function_package_prefix(const std::string &p) {
    if (top_as<function_calls_factory>()) {
        top_as<function_calls_factory>()->set_package_prefix(p);
    }
}

void HDL_functions_factory::add_call_argument(const std::shared_ptr<Expression_base> &ec) {
    // The name in `$size(a)` reads as a type name. When it is a variable of the function, it is that variable's type
    if (ec && ec->is<Identifier_token>()) {
        auto &name = ec->as<Identifier_token>();
        annotate_read(name);
        if (name.get_variable_type()) {
            name.set_expression_type(nullptr);
            name.set_type_placeholder(false);
        }
    }
    if (top_as<function_calls_factory>()) {
        consumer_stack.top()->consume(ec);
    } else {
        add_component(ec);
    }
}

void HDL_functions_factory::start_ternary() {
    expr_factory_.push_level();
    auto ternary = std::make_unique<ternary_factory>();
    ternary->start_conditional();
    consumer_stack.push(std::move(ternary));
}

void HDL_functions_factory::start_streaming() {
    expr_factory_.push_level();
    auto stream = std::make_unique<streaming_factory>();
    stream->start_streaming();
    stream->set_direction(pending_stream_direction);
    if (pending_stream_slice_size) stream->set_slice_size(pending_stream_slice_size);
    pending_stream_direction = Streaming::left;
    pending_stream_slice_size = nullptr;
    consumer_stack.push(std::move(stream));
}

void HDL_functions_factory::stop_streaming() {
    if (top_as<streaming_factory>()) {
        expr_factory_.pop_level();
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        sink_value(result);
    }
}

void HDL_functions_factory::set_stream_direction(Streaming::stream_direction d) {
    pending_stream_direction = d;
}

void HDL_functions_factory::set_stream_slice_size(const std::shared_ptr<Expression_base> &s) {
    pending_stream_slice_size = s;
}

void HDL_functions_factory::stop_ternary() {
    expr_factory_.pop_level();
    if (top_as<ternary_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        sink_value(result);
    }
}

void HDL_functions_factory::stop_expression(bool new_expr) {
    expr_factory_.stop_expression(new_expr);
    // A [...] selection owns a pushed context until stop_bit_selection: its
    // level-0 closings are index fragments, not statement values.
    // Range bounds opened inside a selection do complete here.
    if (selection_depth > (top_as<ranges_factory>() ? range_selection_depths.back() : 0)) return;
    if (expr_factory_.get_level() == 0) {
        // Inside a call argument (marker on top) completions accumulate in
        // the argument expression; the argument's own exit finalizes exactly
        // one value into the call (see stop_call_argument).
        if (top_as<call_argument_frame>()) return;
        auto expr = expr_factory_.get_expression_v2();
        if (expr.has_value()) {
            if (expr->get_operation() != Expression_v2::none) {
                add_value(Expression_v2::unwrap(std::move(*expr)));
            } else if (auto lhs = expr->get_lhs()) {
                add_value(lhs);
            }
        }
        expr_factory_.clear_expression();
        // While a ternary is still open, further branches follow: stay active
        // so the next branch opens its own nesting frame (same imbalance as
        // in HDL_parameters_factory without this).
        if (top_as<ternary_factory>()) expr_factory_.reactivate();
    }
}

void HDL_functions_factory::start_range_select() {
    expr_factory_.push_level();
    auto range = std::make_unique<ranges_factory>();
    range->start();
    range->open_range();
    consumer_stack.push(std::move(range));
    range_selection_depths.push_back(selection_depth);
}

void HDL_functions_factory::stop_range_select() {
    auto *range = top_as<ranges_factory>();
    if (!range) return;
    range->close_range();
    const auto bounds = range->get_dimensions().first.front();
    consumer_stack.pop();
    range_selection_depths.pop_back();
    expr_factory_.pop_level();
    if (bounds.first_bound) expr_factory_.set_last_range(bounds.first_bound, bounds.second_bound);
}

void HDL_functions_factory::start_bit_selection() {
    if (!top_as<replication_factory>()) {
        // Open a pushed expression context for the selection, mirroring
        // start_function_call: index operators nest exactly like statement
        // operators, and composite index parts sink back into it.
        expr_factory_.pause();
        expr_factory_.push_level();
        ++selection_depth;
    }
}

void HDL_functions_factory::stop_bit_selection() {
    if (selection_depth == 0) return;
    std::shared_ptr<Expression_base> idx;
    if (auto cur = expr_factory_.get_expression_v2()) {
        idx = Expression_v2::unwrap(std::move(*cur));
    }
    expr_factory_.pop_level();
    --selection_depth;
    if (idx) {
        if (selection_depth == 0 && lvalue_open) {
            pending_lhs_indices.push_back(idx);
        } else {
            expr_factory_.add_index(idx);
        }
    }
}

