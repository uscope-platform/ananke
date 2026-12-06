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

#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/factories/HDL_parameters_factory.hpp"
#include "data_model/HDL/factories/parameters/replication_factory.hpp"
#include "data_model/HDL/factories/parameters/concatenation_factory.hpp"
#include "data_model/HDL/factories/parameters/function_calls_factory.hpp"
#include "data_model/HDL/factories/parameters/ternary_factory.hpp"
#include "data_model/HDL/factories/parameters/ranges_factory.hpp"
#include "data_model/HDL/factories/parameters/call_argument_frame.hpp"
#include "data_model/HDL/factories/parameters/cast_factory.hpp"
#include "data_model/HDL/factories/parameters/streaming_factory.hpp"


void HDL_parameters_factory::new_parameter(const std::string &name) {
    current_resource.set_name(name);
    current_resource.set_type(current_type);
}

std::shared_ptr<HDL_value_parameter> HDL_parameters_factory::get_parameter() {
    auto resource = get_resource();
    return std::make_shared<HDL_value_parameter>(resource);
}

void HDL_parameters_factory::set_type(const std::shared_ptr<hdl_type> &type) {
    current_type = type;
}

void HDL_parameters_factory::add_component(const std::shared_ptr<Expression_base> &c, bool is_call_argument) {
    if (is_call_argument) {
        if (top_as<function_calls_factory>()) {
            consumer_stack.top()->consume(c);
        }
        expr_factory.increase_level();
        expr_factory.stop_expression(false);
    } else {
        expr_factory.add_component(c);
    }
}

void HDL_parameters_factory::start_initialization_list() {
    if (ctx == param_context::declaration || ctx == param_context::packed_dim || ctx == param_context::override) {
        auto concat = std::make_unique<concatenation_factory>();
        concat->start_concatenation();
        consumer_stack.push(std::move(concat));
    }
}


void HDL_parameters_factory::record_literal_key(const std::string &key) {
    if (top_as<concatenation_factory>()) {
        top_as<concatenation_factory>()->add_key(key);
    }
}

void HDL_parameters_factory::clear_literal_keys() {
    if (top_as<concatenation_factory>()) {
        top_as<concatenation_factory>()->clear_keys();
    }
}

void HDL_parameters_factory::stop_initialization_list(bool default_assignment) {
    if (top_as<concatenation_factory>()) {
        if (top_as<replication_factory>()) {
            stop_replication();
        }
        if (default_assignment) {
            top_as<concatenation_factory>()->set_default_init();
        }
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else {
            current_resource.set_type(current_type);
            expr_factory.clear_expression();
            current_resource.set_raw_value(result);
        }
    }
}


void HDL_parameters_factory::start_bit_selection() {
    in_bit_selection = true;
    expr_factory.start_bit_selection();
}

void HDL_parameters_factory::stop_bit_selection() {
    if (in_bit_selection) {
        expr_factory.stop_bit_selection();
        in_bit_selection = false;
    }
}

void HDL_parameters_factory::start_range_select() {
    // Nothing is routed to expressions inside a bit selection.
    if (in_bit_selection) return;
    expr_factory.push_level();
    auto range = std::make_unique<ranges_factory>();
    range->start();
    range->open_range();
    consumer_stack.push(std::move(range));
}

void HDL_parameters_factory::stop_range_select() {
    if (in_bit_selection) return;
    auto *range = top_as<ranges_factory>();
    if (!range) return;
    range->close_range();
    const auto bounds = range->get_dimensions().first.front();
    consumer_stack.pop();
    expr_factory.pop_level();
    if (bounds.first_bound) expr_factory.set_last_range(bounds.first_bound, bounds.second_bound);
}

void HDL_parameters_factory::close_array_index() {
    if(in_bit_selection && (ctx == param_context::declaration || ctx == param_context::packed_dim || (top_as<replication_factory>() && top_as<replication_factory>()->is_assignment_context()) || ctx == param_context::override)){
        expr_factory.stop_bit_selection();
        in_bit_selection = false;
    }
}

void HDL_parameters_factory::start_param_assignment() {
    ctx = param_context::declaration;
}

void HDL_parameters_factory::stop_param_assignment() {
    ctx = param_context::idle;
}

void HDL_parameters_factory::stop_replication() {
    if (top_as<replication_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        expr_factory.pop_level();
        if (expr_factory.active() && (top_as<concatenation_factory>() || top_as<ranges_factory>())) {
            // A composite finishing mid-item (e.g. `{R-X, Y}`) belongs to the
            // open item expression as the binary operator's lhs, not to the
            // concatenation as a finished component. A complete item takes
            // the same path and lands as one component at the item boundary.
            expr_factory.consume(result);
        } else if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else if (expr_factory.active()) {
            expr_factory.consume(result);
        } else {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(result);
        }
    }
}

void HDL_parameters_factory::start_replication_assignment() {
    auto repl = std::make_unique<replication_factory>();
    repl->start_replication(false);
    consumer_stack.push(std::move(repl));
    expr_factory.push_level();
}

void HDL_parameters_factory::stop_replication_assignment() {
    if (top_as<replication_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        expr_factory.pop_level();
        if (expr_factory.active() && (top_as<concatenation_factory>() || top_as<ranges_factory>())) {
            // Same mid-item case as stop_replication: keep the composite in
            // the open item expression instead of closing a component early.
            expr_factory.consume(result);
        } else if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else if (expr_factory.active()) {
            expr_factory.consume(result);
        } else {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(result);
        }
    }
}

void HDL_parameters_factory::stop_packed_assignment() {
    if(ctx == param_context::packed_dim && !top_as<concatenation_factory>()){
        ctx = param_context::idle;
    }
}

void HDL_parameters_factory::start_expression_new(bool new_expr) {
    if (in_bit_selection) return;
    expr_factory.start_expression(new_expr);
}

void HDL_parameters_factory::stop_expression_new(bool new_expr) {
    if (in_bit_selection) return;
    expr_factory.stop_expression(new_expr);
    if (expr_factory.get_level() == 0) {
        // Inside a call argument (marker on top) completions accumulate in
        // the argument expression; the argument's own exit finalizes exactly
        // one value into the call (see stop_call_argument). Routing them
        // here would either claim extra arguments or double-count the value
        // already held by the expression.
        if (top_as<call_argument_frame>()) return;
        auto expr = expr_factory.get_expression_v2();
        if (expr.has_value()) {
            if (expr->get_operation() != Expression_v2::none) {
                if (!consumer_stack.empty()) {
                    consumer_stack.top()->consume(Expression_v2::unwrap(expr.value()));
                } else {
                    current_resource.set_type(current_type);
                    current_resource.set_raw_value(Expression_v2::unwrap(expr.value()));
                }
            } else if (auto lhs = expr->get_lhs()) {
                if (!consumer_stack.empty()) {
                    consumer_stack.top()->consume(lhs);
                } else {
                    current_resource.set_type(current_type);
                    current_resource.set_raw_value(lhs);
                }
            }
        }
        expr_factory.clear_expression();
        // While a ternary is still open, further branches follow: stay active
        // so the next branch opens its own nesting frame (see reactivate).
        if (top_as<ternary_factory>()) expr_factory.reactivate();
    }
}

void HDL_parameters_factory::set_operation(const Expression_v2::expression_operator &op) {
    expr_factory.set_operation(op);
}

void HDL_parameters_factory::start_packed_assignment() {
    ctx = param_context::packed_dim;
}

void HDL_parameters_factory::start_concatenation() {
    if(ctx == param_context::declaration || ctx == param_context::override || ctx == param_context::packed_dim){
        expr_factory.push_level();
        auto concat = std::make_unique<concatenation_factory>();
        concat->start_concatenation();
        consumer_stack.push(std::move(concat));
    }

}

void HDL_parameters_factory::stop_concatenation() {
    if (top_as<concatenation_factory>()) {
        expr_factory.pop_level();
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        if (expr_factory.active() && (top_as<concatenation_factory>() || top_as<ranges_factory>())) {
            // A nested concatenation finishing mid-item (e.g. `{{a,b}-1, c}`)
            // belongs to the open item expression as the binary operator's
            // lhs, not to the outer concatenation as a finished component. A
            // complete item takes the same path and lands as one component at
            // the item boundary.
            expr_factory.consume(result);
        } else if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else if (expr_factory.active()) {
            expr_factory.consume(result);
        } else {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(result);
        }
    }
}

void HDL_parameters_factory::start_streaming() {
    if (ctx == param_context::declaration || ctx == param_context::override || ctx == param_context::packed_dim) {
        expr_factory.push_level();
        auto stream = std::make_unique<streaming_factory>();
        stream->start_streaming();
        stream->set_direction(pending_stream_direction);
        if (pending_stream_slice_size) stream->set_slice_size(pending_stream_slice_size);
        pending_stream_direction = Streaming::left;
        pending_stream_slice_size = nullptr;
        consumer_stack.push(std::move(stream));
    }
}

void HDL_parameters_factory::stop_streaming() {
    if (top_as<streaming_factory>()) {
        expr_factory.pop_level();
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        if (expr_factory.active() && (top_as<concatenation_factory>() || top_as<ranges_factory>())) {
            // Same mid-item case as stop_replication: keep the composite in
            // the open item expression instead of closing a component early.
            expr_factory.consume(result);
        } else if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else if (expr_factory.active()) {
            expr_factory.consume(result);
        } else {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(result);
        }
    }
}

void HDL_parameters_factory::set_stream_direction(Streaming::stream_direction d) {
    pending_stream_direction = d;
}

void HDL_parameters_factory::set_stream_slice_size(const std::shared_ptr<Expression_base> &s) {
    pending_stream_slice_size = s;
}

void HDL_parameters_factory::start_replication() {
    if(ctx == param_context::declaration || ctx == param_context::packed_dim || ctx == param_context::override || top_as<concatenation_factory>()){
        auto repl = std::make_unique<replication_factory>();
        repl->start_replication(true);
        consumer_stack.push(std::move(repl));
        expr_factory.push_level();
    }
}

void HDL_parameters_factory::start_instance_parameter_assignment(const std::string& parameter_name) {
    new_basic_resource(parameter_name);
}

void HDL_parameters_factory::clear_expression() {
    expr_factory.clear_level();
}

void HDL_parameters_factory::start_ternary_operator() {
    expr_factory.push_level();
    auto ternary = std::make_unique<ternary_factory>();
    ternary->start_conditional();
    consumer_stack.push(std::move(ternary));
}

void HDL_parameters_factory::stop_ternary(){
    expr_factory.pop_level();
    if (top_as<ternary_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        if (expr_factory.active() && (top_as<concatenation_factory>() || top_as<ranges_factory>())) {
            // Same mid-item case as stop_replication: keep the composite in
            // the open item expression instead of closing a component early.
            expr_factory.consume(result);
        } else if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else if (expr_factory.active()) {
            expr_factory.consume(result);
        } else {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(result);
        }
    }
}

void HDL_parameters_factory::start_param_override()  {
    ctx = param_context::override;
}

void HDL_parameters_factory::stop_param_override() {
    ctx = param_context::idle;
}

void HDL_parameters_factory::start_cast(bool expression_size) {
    bool in_ctx = ctx != param_context::idle || top_as<concatenation_factory>();
    if (in_ctx) {
        bool open_expression = top_as<concatenation_factory>() || expression_size;
        if (open_expression) {
            expr_factory.start_expression(false);
        } else {
            expr_factory.decrease_level();
        }
        cast_started_expression.push_back(open_expression);
        auto cast = std::make_unique<cast_factory>();
        cast->start(expression_size);
        auto pending = expr_factory.get_expression_v2();
        if (pending.has_value() && pending->get_operation() != Expression_v2::none &&
            !pending->get_rhs() && expr_factory.active()) {
            expr_factory.start_expression(true);
            cast->set_outer_suspended(true);
        }
        consumer_stack.push(std::move(cast));
    }
}

void HDL_parameters_factory::set_cast_type(const std::string &t) {
    auto* cast = top_as<cast_factory>();
    if (cast) {
        cast->set_type(t);
    }
}

void HDL_parameters_factory::stop_cast() {
    if (top_as<cast_factory>()) {
        auto expr = expr_factory.get_expression_v2();
        expr_factory.clear_expression();
        if (expr.has_value() && (expr->get_lhs() || expr->get_rhs())) {
            if (expr->get_operation() != Expression_v2::none) {
                consumer_stack.top()->consume(Expression_v2::unwrap(expr.value()));
            } else if (auto lhs = expr->get_lhs(); lhs && !lhs->is<Expression_v2>()) {
                consumer_stack.top()->consume(lhs);
            } else {
                consumer_stack.top()->consume(Expression_v2::unwrap(expr.value()));
            }
        }

        auto cast_value = consumer_stack.top()->result();
        const bool resume_outer = top_as<cast_factory>()->is_outer_suspended();
        consumer_stack.pop();

        if (!cast_started_expression.empty()) {
            bool open_expression = cast_started_expression.back();
            cast_started_expression.pop_back();
            if (open_expression) {
                expr_factory.stop_expression(false);
            } else {
                expr_factory.increase_level();
            }
        }

        expr_factory.consume(cast_value);
        if (resume_outer) {
            // Resume an outer `A op` suspended in advance_cast: the completed
            // cast becomes its rhs, and parsing continues normally.
            expr_factory.stop_expression(true);
        }
    }
}

void HDL_parameters_factory::advance_cast() {
    auto* cast = top_as<cast_factory>();
    if (cast) {
        auto expr = expr_factory.get_expression_v2();
        if (expr.has_value()) {
            cast->consume(Expression_v2::unwrap(expr.value()));
            expr_factory.clear_expression();
        }
        cast->advance_cast();
    }
}


void HDL_parameters_factory::start_function_assignment(const std::string &f_name) {
    auto calls = std::make_unique<function_calls_factory>();
    calls->set_language(language);
    calls->start_function(f_name);
    consumer_stack.push(std::move(calls));
    expr_factory.pause();
    expr_factory.push_level();
    expr_factory.clear_expression();
}

void HDL_parameters_factory::set_function_package_prefix(const std::string &p) {
    if (auto* fcf = top_as<function_calls_factory>()) {
        fcf->set_package_prefix(p);
    }
}

void HDL_parameters_factory::stop_function_assignment() {
    if (top_as<function_calls_factory>()) {
        auto result = consumer_stack.top()->result();
        consumer_stack.pop();
        expr_factory.pop_level();
        if (!consumer_stack.empty()) {
            consumer_stack.top()->consume(result);
        } else if (expr_factory.active()) {
            expr_factory.consume(result);
        } else {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(result);
            expr_factory.clear_expression();
        }
    } else {
        expr_factory.pop_level();
    }
}

void HDL_parameters_factory::start_function_call(const std::string &f_name) {
    auto calls = std::make_unique<function_calls_factory>();
    calls->set_language(language);
    calls->start_function(f_name);
    consumer_stack.push(std::move(calls));
    expr_factory.pause();
    expr_factory.push_level();
}

void HDL_parameters_factory::stop_function_call() {
    if (top_as<function_calls_factory>()) {
        auto call = consumer_stack.top()->result();
        consumer_stack.pop();
        expr_factory.pop_level();
        if (top_as<function_calls_factory>()) {
            consumer_stack.top()->consume(call);
        } else if (top_as<ternary_factory>() && !expr_factory.active()) {
            consumer_stack.top()->consume(call);
        } else if(expr_factory.active()) {
            // an operand of an expression still being built, e.g. `$f(x) > 0` as the condition of a ternary
            expr_factory.consume(call);
        } else if (top_as<concatenation_factory>()) {
            consumer_stack.top()->consume(call);
        } else if (top_as<replication_factory>()) {
            consumer_stack.top()->consume(call);
        } else if (ctx == param_context::packed_dim || ctx == param_context::declaration || ctx == param_context::override) {
            current_resource.set_type(current_type);
            current_resource.set_raw_value(call);
            expr_factory.clear_expression();
        }
    }
}

void HDL_parameters_factory::skip_to_call_argument(size_t position) {
    if (auto *call = top_as<function_calls_factory>()) call->skip_to_argument(position);
}

void HDL_parameters_factory::set_call_argument_name(const std::string &name) {
    if (auto *call = top_as<function_calls_factory>()) call->set_next_argument_name(name);
}

void HDL_parameters_factory::start_call_argument() {
    auto frame = std::make_unique<call_argument_frame>(expr_factory);
    consumer_stack.push(std::move(frame));
}

void HDL_parameters_factory::stop_call_argument() {
    // Pops the argument frame opened by start_call_argument and delivers the
    // accumulated argument expression. Interior completions were diverted
    // into the argument expression (never into the call), so exactly one
    // value is delivered per argument no matter how many composites it
    // contains.
    if (!top_as<call_argument_frame>()) return;
    consumer_stack.pop();
    auto expr = expr_factory.get_expression_v2();
    std::shared_ptr<Expression_base> value;
    if (expr.has_value()) {
        if (expr->get_operation() != Expression_v2::none) {
            value = Expression_v2::unwrap(expr.value());
        } else if (auto lhs = expr->get_lhs()) {
            value = lhs;
        }
    }
    expr_factory.clear_expression();
    if (!value) return;
    if (!consumer_stack.empty()) {
        consumer_stack.top()->consume(value);
    } else {
        current_resource.set_type(current_type);
        current_resource.set_raw_value(value);
    }
}
