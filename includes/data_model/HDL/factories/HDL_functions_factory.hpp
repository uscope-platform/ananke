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


#ifndef ANANKE_HDL_FUNCTIONS_FACTORY_HPP
#define ANANKE_HDL_FUNCTIONS_FACTORY_HPP

#include <optional>
#include <memory>
#include <stack>
#include <string>
#include <utility>
#include <vector>

#include "data_model/HDL/statement/hdl_statements.hpp"
#include "data_model/HDL/HDL_definitions.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/factories/parameters/expressions_factory.hpp"
#include "data_model/HDL/factories/parameters/factory_base.hpp"
#include "data_model/HDL/parameters/components/Streaming.hpp"

class Identifier_token;

class HDL_functions_factory {
public:
    HDL_functions_factory() = default;
    void set_name(const std::string  &s) {
        f.set_name(s);
        phase = arguments;
        active = true;
    }
    void start_assignment(const qualified_identifier &n);
    // Concatenation-lvalue frame: members are collected one by one as the
    // walker descends (add_concat_target opens index capture for each
    // member's own `[...]`), then finish_assignment emits a single statement
    // holding every member. Selects ride in the parallel index slots; a null
    // entry means "whole variable".
    void start_concat_lvalue();
    void add_concat_target(const qualified_identifier &n, concat_member_select select = {});
    [[nodiscard]] bool in_concat_lvalue() const { return in_concat; }
    // `return expr` assigns to the function itself with no lvalue select, so
    // unlike start_assignment it must not open lvalue_index capture: any
    // [...] in the returned expression belongs to the RHS.
    void start_return();
    std::string get_function_name() const { return f.get_name(); }
    // The type is empty when the argument declares neither a type nor a
    // direction, in which case it shares the previous argument's type.
    void add_argument(const std::string &a, std::optional<std::shared_ptr<hdl_type>> type = nullptr);
    // Argument defaults are expressions outside the body: they are built like
    // body expressions and taken back with take_default_value.
    void start_default_value();
    // Null when no value was completed since start_default_value.
    std::shared_ptr<Expression_base> take_default_value();
    void set_argument_default(const std::string &a, const std::shared_ptr<Expression_base> &v) {
        f.set_argument_default(a, v);
    }
    void add_local_variable(const std::shared_ptr<HDL_parameter> &p) { f.add_local_variable(p); }
    void add_component(const std::shared_ptr<Expression_base> &c);
    // Gives a read of a variable of the function its declared type
    void annotate_read(Identifier_token &read) const;
    void add_value(const std::shared_ptr<Expression_base> &v);
    void close_lvalue();
    // The lvalue being closed carries a [...] select (bit, range or indexed
    // part select), whether or not an index expression was recorded for it.
    void mark_lvalue_selected() { if (!in_concat) pending_lhs_select = true; }
    void start_body(){phase = body;}
    void finish_assignment();
    // `a op= b` assigns `a op b`: the target is read back when the statement finishes.
    void set_compound_operator(Expression_v2::expression_operator op) { compound_operator = op; }
    // `a++` and `a--` as statements.
    void finish_increment(Expression_v2::expression_operator op);
    void add_loop(const std::shared_ptr<hdl_loop_statement> &ls) {
        f.add_statement(ls);
    }
    void add_statement(const std::shared_ptr<hdl_statement_base> &s) {
        f.add_statement(s);
    }
    std::shared_ptr<hdl_statement_base> pop_last() { return f.pop_last(); }
    hdl_function_statement get_function();
    // Built-in return types; typedef names are resolved by the enclosing scope.
    void set_return_type(const std::shared_ptr<hdl_type> &t) { f.set_return_type(t); }
    void set_return_type_name(const std::string &n) { return_type_name = n; }
    std::string get_return_type_name() const { return return_type_name; }
    bool is_active()const{return active;}
    bool is_raw_body()const{return consumer_stack.empty();}

    void start_replication();
    void stop_replication();

    void start_concat();
    void stop_concat();
    void start_streaming();
    void stop_streaming();
    void set_stream_direction(Streaming::stream_direction d);
    void set_stream_slice_size(const std::shared_ptr<Expression_base> &s);

    void start_cast(bool expression_size);
    void stop_cast();
    void set_cast_type(const std::string &t);
    void advance_cast();

    void start_expression(bool new_expr = false);
    void stop_expression(bool new_expr = false);
    void start_function_call(const std::string &name);
    void stop_function_call();
    // Call-argument framing (see call_argument_frame): pushed when a
    // top-level call argument starts, popped when it completes with exactly
    // one value delivered to the call.
    void start_call_argument();
    void stop_call_argument();
    void set_call_argument_name(const std::string &name);
    void skip_to_call_argument(size_t position);
    void set_function_package_prefix(const std::string &p);
    void set_language(hdl_language l) { language = l; }
    void add_call_argument(const std::shared_ptr<Expression_base> &ec);
    void start_ternary();
    void stop_ternary();

    void start_bit_selection();
    // Range read (`x[hi:lo]`) of the last routed identifier: the bound
    // expressions completed in between are collected and attached to it.
    void start_range_select();
    void stop_range_select();
    std::shared_ptr<Expression_base> get_last_value() const { return assignment_value; }
    int get_expression_level() const { return expr_factory_.get_level(); }
    // True while inside a [...] selection or range: it owns a pushed
    // expression context until stop_bit_selection, so level-0 closings
    // inside must not be mistaken for completed statement expressions.
    bool in_selection() const { return selection_depth > 0 || !range_selection_depths.empty(); }

    void stop_bit_selection();

    void set_operation(Expression_v2::expression_operator op);

private:
    // The current assignment target as an operand, with its element or bit selection.
    // Null when the selection cannot be read back.
    std::shared_ptr<Expression_base> read_target() const;

    template<typename T>
    T* top_as() {
        if (consumer_stack.empty()) return nullptr;
        return dynamic_cast<T*>(consumer_stack.top().get());
    }

    // Single sink for completed subexpressions (call/cast/concat/... results
    // and finished outer expressions): into a wrapping consumer, into the
    // open expression (statement RHS or pushed [...] selection alike), or
    // parked as the pending assignment value.
    void sink_value(const std::shared_ptr<Expression_base> &v);
    expressions_factory expr_factory_;
    bool active = false;
    Streaming::stream_direction pending_stream_direction = Streaming::left;
    std::shared_ptr<Expression_base> pending_stream_slice_size;
    // [...] selection state. A selection opens a pushed expression context
    // (mirroring function calls) so composite indices nest exactly like RHS
    // expressions. selection_depth guards nesting; lvalue_open distinguishes
    // an LHS selection (stashed for close_lvalue) from an RHS one (attached
    // to its identifier); pending_lhs_indices carries the former, one entry for
    // each [...] in order.
    int selection_depth = 0;
    // selection_depth at the start of each open range read.
    std::vector<int> range_selection_depths;
    bool lvalue_open = false;
    // The pending assignment comes from a `return` statement.
    bool pending_return = false;
    Expression_v2::expression_operator compound_operator = Expression_v2::none;
    std::vector<std::shared_ptr<Expression_base>> pending_lhs_indices;
    // A [...] select was seen on the single-target lvalue, whether or not its
    // index survived as an expression (range selects with non-literal bounds
    // leave none): the write is partial, never the whole variable.
    bool pending_lhs_select = false;
    bool current_lhs_select = false;
    std::stack<std::unique_ptr<factory_base>> consumer_stack;
    hdl_function_statement f;
    std::string return_type_name;
    hdl_language language = hdl_language::unknown;

    enum{
        arguments,
        body
    }phase, phase_before_default = arguments;
    std::shared_ptr<Expression_base> value_before_default;
    std::shared_ptr<Expression_base> assignment_value;
    qualified_identifier current_assigned_variable;
    std::vector<std::shared_ptr<Expression_base>> current_lhs_indices;
    // Concatenation-lvalue frame, see start_concat_lvalue. Parallel with the
    // single-target fields above, which stay untouched while a frame is open.
    // Select bounds ride alongside so evaluation can unpack literal ranges.
    bool in_concat = false;
    struct concat_pending_target {
        qualified_identifier target;
        std::vector<std::shared_ptr<Expression_base>> indices;
        concat_member_select select;
    };
    std::vector<concat_pending_target> pending_concat_targets;
};



#endif //ANANKE_HDL_FUNCTIONS_FACTORY_HPP
