//  Copyright 2023 Filippo Savi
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

#ifndef ANANKE_HDL_PARAMETER_HPP
#define ANANKE_HDL_PARAMETER_HPP

#include <string>
#include <nlohmann/json.hpp>

#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/parameters/components/HDL_function_call.hpp"
#include "data_model/HDL/types/HDL_external_type.hpp"
#include "common/dimension.hpp"
#include "data_model/HDL/statement/hdl_statement_base.hpp"

class hdl_function_statement;

// Common part of every parameter declaration: a name, a declared/resolved type and the
// raw (unsolved) expression. What the parameter *holds* differs by kind, see the two
// subclasses: a value parameter solves to a value, a type parameter binds a type.
class HDL_parameter : public hdl_statement_base {
public:
    HDL_parameter() = default;
    explicit HDL_parameter(const std::string &n) : name(n) {}

    virtual std::shared_ptr<HDL_parameter> clone() const = 0;
    virtual bool is_type_param() const = 0;
    virtual nlohmann::json dump() = 0;

    void set_name(const std::string &n) {name = n;}
    std::string get_name() const {return name;}
    qualified_identifier get_identifier(){return qualified_identifier(name);}

    std::shared_ptr<hdl_type> get_type()const {return type;}
    void set_type(const std::shared_ptr<hdl_type> &t){type = t;}

    void set_raw_value(const std::shared_ptr<Expression_base> &e) { raw_value = e; }
    std::shared_ptr<Expression_base> get_expression() {
        return raw_value;
    }

    void propagate_function(const hdl_function_def_ptr &def) override;
    parameter_deps_t get_dependencies() const override;
    std::string print() const override {return to_string();}
    std::string to_string() const {return print_declaration();}

    friend bool operator <(const HDL_parameter& lhs, const HDL_parameter& rhs);
    friend void PrintTo(const HDL_parameter& point, std::ostream* os);

protected:
    virtual std::string print_declaration() const = 0;
    // name, type and raw value are the same for both kinds
    bool equals_common(const HDL_parameter &other) const;

    std::string name;
    std::shared_ptr<hdl_type> type = std::make_shared<HDL_simple_type>();
    std::shared_ptr<Expression_base> raw_value;
};


#endif //ANANKE_HDL_PARAMETER_HPP
