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


#ifndef ANANKE_TYPE_ENGINE_HPP
#define ANANKE_TYPE_ENGINE_HPP

#include "data_model/HDL/factories/parameters/function_calls_factory.hpp"
#include <string>
#include <map>
#include <vector>

#include "data_model/HDL/types/HDL_struct_type.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/types/HDL_enum_type.hpp"
#include "data_model/HDL/types/HDL_union_type.hpp"
#include "data_model/HDL/factories/parameters/ranges_factory.hpp"
#include "data_model/HDL/factories/parameters/expressions_factory.hpp"

class Type_engine {
public:
    Type_engine() = default;

    enum type_kind{
        simple_type,
        struct_type,
        union_type,
        enum_type
    };

    void start_composite_type_declaration(type_kind kind);
    void open_composite_member();
    void close_composite_member(const std::string &name);
    std::shared_ptr<hdl_type> stop_composite_type_declaration(const std::string &name, bool anonymous);

    void start_simple_type_declaration();
    std::shared_ptr<hdl_type> stop_type_declaration(
        const std::string &name, const std::shared_ptr<hdl_type> &base = nullptr);

    void close_packed_dimensions();
    void start_unpacked_dimension_declaration();

    // The dimensions written after a declared name are collected apart from the ones of the declared type,
    // which all the names of a declaration share
    void begin_name_dimensions();
    [[nodiscard]] std::vector<dimension_t> take_name_dimensions();
    static std::shared_ptr<hdl_type> with_name_dimensions(
        const std::shared_ptr<hdl_type> &type, const std::vector<dimension_t> &dimensions);

    // The names of a parameter declaration without a type of their own take the packed dimensions of the
    // previous one (IEEE 1800-2017 6.20.2)
    void begin_param_list();
    void end_param_list();

    void start_range();
    void stop_range();
    void open_range();
    void close_range();
    void advance_range();

    // An expression with an operator is a level of its own, so that its operands bind tighter than the
    // operators around it
    void start_expression(bool nested = false);
    void add_component(const std::shared_ptr<Expression_base> &c);
    void stop_expression(bool nested = false);

    // System function calls inside a dimension bound
    void start_function_call(const std::string &name);
    void add_call_argument(const std::shared_ptr<Expression_base> &arg);
    void stop_function_call();
    [[nodiscard]] bool in_function_call() const { return !call_stack.empty(); }

    [[nodiscard]] bool active() const { return !composite_type_stack.empty(); }
    [[nodiscard]] bool is_ranging() const { return r_factory.active(); }
    [[nodiscard]] bool innermost_composite_packed() const {
        if (composite_type_stack.empty()) return true;
        if (composite_type_stack.back() == struct_type && !struct_stack.empty())
            return struct_stack.back().packed;
        if (composite_type_stack.back() == union_type && !union_stack.empty())
            return union_stack.back().packed;
        return true;
    }
    [[nodiscard]] bool has_type(const std::string &name) const;
    [[nodiscard]] std::shared_ptr<hdl_type> get_type(const std::string &name) const;
    // Base type of the enum currently being declared (packed dimensions are
    // attached once the first member opens). Returns nullptr when no enum
    // declaration is open or no explicit base was given (LRM default is int).
    [[nodiscard]] std::shared_ptr<hdl_type> get_current_enum_base() const;
    [[nodiscard]] bool is_simple_type()const{ return composite_type_stack.empty(); }
    [[nodiscard]] bool is_nested() const { return composite_type_stack.size() > 1; }

    bool is_type_param(const std::string &name) const { return type_param_names.contains(name); }
    void add_type_param(const std::string &name, const std::shared_ptr<hdl_type> &t);
    void clear_type_params();
    void set_pending_enum_base(const std::shared_ptr<hdl_type> &t) { pending_enum_base = t; }
    void clear_pending_enum_base() { pending_enum_base.reset(); }

    void set_base_type(const std::shared_ptr<hdl_type>  &t);
    std::shared_ptr<hdl_type> finalize_type();
    std::shared_ptr<hdl_type> finalize_dimensions();

    void set_type(const std::string & string);
    void set_packed();
    void set_member_signed(bool s);
    void set_current_member_type(const std::shared_ptr<hdl_type> &t);
    void set_current_enum_value(uint64_t v);

    void set_operation(Expression_v2::expression_operator subtract);

    static std::shared_ptr<hdl_type> create_primitive_type(const std::string &type_name);
    std::shared_ptr<hdl_type> resolve_type(const std::string &type_name);

private:
    HDL_struct_type &current_struct() { return struct_stack.back(); }
    const HDL_struct_type &current_struct() const { return struct_stack.back(); }
    HDL_enum_type &current_enum() { return enum_stack.back(); }
    const HDL_enum_type &current_enum() const { return enum_stack.back(); }
    HDL_union_type &current_union() { return union_stack.back(); }
    const HDL_union_type &current_union() const { return union_stack.back(); }

    expressions_factory expr_factory;
    ranges_factory r_factory;
    // Set when ranging was only opened for the current name
    bool name_ranging = false;
    std::vector<std::unique_ptr<function_calls_factory>> call_stack;
    std::map<std::string, std::shared_ptr<hdl_type>> type_registry;
    std::set<std::string> type_param_names;
    std::vector<type_kind> composite_type_stack;
    std::vector<HDL_struct_type> struct_stack;
    std::vector<HDL_enum_type> enum_stack;
    std::vector<HDL_union_type> union_stack;
    std::shared_ptr<hdl_type> current_type;
    bool param_list_active = false;
    std::optional<std::vector<dimension_t>> param_list_packed;
    std::shared_ptr<hdl_type> pending_enum_base;

};

#endif //ANANKE_TYPE_ENGINE_HPP
