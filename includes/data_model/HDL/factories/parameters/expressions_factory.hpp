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


#ifndef ANANKE_EXPRESSIONS_FACTORY_HPP
#define ANANKE_EXPRESSIONS_FACTORY_HPP

#include <stack>
#include "data_model/HDL/parameters/components/Expression_v2.hpp"
#include "data_model/HDL/factories/parameters/factory_base.hpp"

class expressions_factory {
public:
    void increase_level() {expression_level++;}
    void decrease_level() {expression_level--;}
    void push_level();
    void pop_level();
    void clear_level() {expression_level = 0;}
    void start_expression(bool new_expr);
    void stop_expression(bool new_expr);
    void clear_expression() {
        current_v2 = Expression_v2();
        operation_set = false;
    }
    std::optional<Expression_v2> get_expression_v2();
    [[nodiscard]] int get_level() const {return expression_level;}
    void add_component(const std::shared_ptr<Expression_base> &ec);
    void set_operation(const Expression_v2::expression_operator &op);
    [[nodiscard]] bool has_operation() const {return operation_set;}
    void pause();
    void add_index(const std::shared_ptr<Expression_base> &idx);
    // `[msb:lsb]` range read: same last-routed-identifier lookup as
    // add_index, but stores bounds instead of an index expression.
    void set_last_range(const std::shared_ptr<Expression_base> &hi, const std::shared_ptr<Expression_base> &lo);
    void start_bit_selection();
    void stop_bit_selection();

    void consume(const std::shared_ptr<Expression_base>& v);
    bool active() const;
    // Ternary branches: after one branch completes back at level 0, the next
    // branch must still open its own nesting frame. Staying active across
    // branch boundaries balances every branch entry (push) with its exit
    // (pop); otherwise the exit pops an ancestor frame (e.g. in `i < (c ? a
    // : b)` the true branch grafts itself onto `i <`).
    void reactivate() { factory_active = true; }
private:
    // State saved when entering a nested expression context (concatenation,
    // function call, ...): the enclosing partial expression plus its level and
    // activation, restored on pop.
    struct expression_context {
        int level;
        bool active;
        Expression_v2 current;
    };

    bool factory_active = false;
    bool paused = false;
    bool skip_nesting = false;
    int expression_level = 0;
    bool operation_set = false;
    Expression_v2 current_v2 ={};
    std::stack<Expression_v2> nested_expressions;
    std::stack<expression_context> context_stack;
    bool bit_select_active = false;
    Expression_v2 bit_select_v2 = {};

};


#endif //ANANKE_EXPRESSIONS_FACTORY_HPP