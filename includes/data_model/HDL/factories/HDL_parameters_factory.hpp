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

#ifndef ANANKE_HDL_PARAMETERS_FACTORY_HPP
#define ANANKE_HDL_PARAMETERS_FACTORY_HPP

#include <memory>
#include <stack>

#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/HDL_definitions.hpp"
#include "resource_factory_base.hpp"
#include "data_model/HDL/factories/parameters/expressions_factory.hpp"
#include "data_model/HDL/factories/parameters/factory_base.hpp"
#include "data_model/HDL/parameters/components/Streaming.hpp"

class  HDL_parameters_factory : protected resources_factory_base<HDL_value_parameter> {

public:
    void new_parameter(const std::string &name);

    std::shared_ptr<HDL_value_parameter> get_parameter();

    void set_type(const std::shared_ptr<hdl_type> &type);

    void add_component(const std::shared_ptr<Expression_base> &c){add_component(c, false);}
    void add_component(const std::shared_ptr<Expression_base> &c, bool is_call_argument);


    void start_initialization_list();
    void stop_initialization_list(bool default_assignment);
    void record_literal_key(const std::string &key);
    void clear_literal_keys();

    void start_bit_selection();
    void stop_bit_selection();

    void close_array_index();
    // Range read (`x[hi:lo]`) of the last routed identifier: the bound
    // expressions completed in between are collected and attached to it.
    void start_range_select();
    void stop_range_select();

    void start_param_assignment();
    void stop_param_assignment();

    void start_replication();
    void stop_replication();

    void start_replication_assignment();
    void stop_replication_assignment();
    void start_expression_new(bool new_expr);
    void stop_expression_new(bool new_expr);


    void set_operation(const Expression_v2::expression_operator &op);

    void start_packed_assignment();
    void stop_packed_assignment();

    void start_concatenation();
    void stop_concatenation();

    void start_streaming();
    void stop_streaming();
    void set_stream_direction(Streaming::stream_direction d);
    void set_stream_slice_size(const std::shared_ptr<Expression_base> &s);

    void start_cast(bool expression_size);
    void set_cast_type(const std::string &t);
    void stop_cast();
    void advance_cast();

    void start_function_assignment(const std::string &f_name);
    void stop_function_assignment();
    void set_function_package_prefix(const std::string &p);

    void start_function_call(const std::string &f_name);
    void stop_function_call();
    void set_language(hdl_language l) { language = l; }

    // Call-argument framing (see call_argument_frame): pushed when a
    // top-level call argument starts, popped when it completes with exactly
    // one value delivered to the call.
    void start_call_argument();
    void stop_call_argument();
    void set_call_argument_name(const std::string &name);
    void skip_to_call_argument(size_t position);

    bool in_packed_context() const {return ctx == param_context::packed_dim; }
    bool is_param_assignment() const {return ctx == param_context::declaration;}
    bool is_param_override() const {return ctx == param_context::override;}
    bool is_component_relevant() const {
        return expr_factory.active() || !consumer_stack.empty() || ctx == param_context::packed_dim;
    }

    void start_instance_parameter_assignment(const std::string& parameter_name);

    void clear_expression();

    void start_ternary_operator();
    void stop_ternary();

    void start_param_override();
    void stop_param_override();

private:
    enum class param_context {
        idle,
        declaration,
        override,
        packed_dim
    };

    template<typename T>
    T* top_as() {
        if (consumer_stack.empty()) return nullptr;
        return dynamic_cast<T*>(consumer_stack.top().get());
    }

    expressions_factory expr_factory;

    std::stack<std::unique_ptr<factory_base>> consumer_stack;

    param_context ctx = param_context::idle;

    bool in_bit_selection = false;

    // For each active cast, records whether start_cast opened an expression
    // level (concatenation/size context) so stop_cast can balance it exactly.
    std::vector<bool> cast_started_expression;

    std::shared_ptr<hdl_type> current_type = std::make_shared<HDL_simple_type>();

    hdl_language language = hdl_language::unknown;

    Streaming::stream_direction pending_stream_direction = Streaming::left;
    std::shared_ptr<Expression_base> pending_stream_slice_size;
};


#endif //ANANKE_HDL_PARAMETERS_FACTORY_HPP
