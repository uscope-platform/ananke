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

#ifndef ANANKE_HDL_FUNCTION_HPP
#define ANANKE_HDL_FUNCTION_HPP

#include <map>
#include <string>
#include <vector>
#include <memory>

#include <cereal/types/map.hpp>

#include "data_model/HDL/statement/hdl_statement_base.hpp"
#include "data_model/HDL/parameters/components/Expression_base.hpp"
#include "data_model/HDL/types/HDL_struct_type.hpp"
#include "data_model/HDL/HDL_definitions.hpp"

class HDL_parameter;

class hdl_function_statement : public hdl_statement_base {
public:
    parameter_deps_t get_dependencies() const override;
    bool equals(const hdl_statement_base& other) const override;
    std::string print() const override;

    void add_statement(const std::shared_ptr<hdl_statement_base> stmt){body.push_back(stmt);}
    std::shared_ptr<hdl_statement_base> pop_last(){
        if (body.empty()) return nullptr;
        auto s = body.back();
        body.pop_back();
        return s;
    }
    const std::vector<std::shared_ptr<hdl_statement_base>>& get_body() const { return body; }

    void set_name(const std::string &s) { name = s;}
    [[nodiscard]] std::string get_name()const{return name;}
    void set_language(hdl_language l) { language = l; }
    [[nodiscard]] hdl_language get_language() const { return language; }
    void add_argument(const std::string &s, const std::shared_ptr<hdl_type> &type = nullptr) {
        argument_names.push_back(s);
        if (type) argument_types[s] = type;
    }
    // Null when the argument's type is not recorded.
    [[nodiscard]] std::shared_ptr<hdl_type> get_argument_type(const std::string &s) const {
        const auto it = argument_types.find(s);
        return it == argument_types.end() ? nullptr : it->second;
    }
    void set_argument_default(const std::string &s, const std::shared_ptr<Expression_base> &value) {
        argument_defaults[s] = value;
    }
    // Null when the argument has no default value.
    [[nodiscard]] std::shared_ptr<Expression_base> get_argument_default(const std::string &s) const {
        const auto it = argument_defaults.find(s);
        return it == argument_defaults.end() ? nullptr : it->second;
    }
    [[nodiscard]] const std::map<std::string, std::shared_ptr<Expression_base>>& get_argument_defaults() const {
        return argument_defaults;
    }
    bool is_scalar() const;
    std::vector<std::string> get_arguments_names()const{return  argument_names;}

    void add_local_variable(const std::shared_ptr<HDL_parameter> &p) { local_variables.push_back(p); }
    const std::vector<std::shared_ptr<HDL_parameter>>& get_local_variables() const { return local_variables; }

    void set_return_type(const std::shared_ptr<hdl_type> &t) { return_type = t; }
    std::shared_ptr<hdl_type> get_return_type() const { return return_type; }

    void set_return_unpacked_bounds(
        const std::shared_ptr<Expression_base> &left,
        const std::shared_ptr<Expression_base> &right
    ) {
        return_unpacked_range_left = left;
        return_unpacked_range_right = right;
    }
    std::shared_ptr<Expression_base> get_return_unpacked_range_left() const { return return_unpacked_range_left; }
    std::shared_ptr<Expression_base> get_return_unpacked_range_right() const { return return_unpacked_range_right; }

    template<class Archive>
    void serialize( Archive & ar ) {
        ar(name, argument_names, argument_types, argument_defaults, return_type, body, local_variables, language);
    }

    friend void PrintTo(const hdl_function_statement& s, std::ostream* os);

private:
    std::string name;
    hdl_language language = hdl_language::unknown;
    std::vector<std::string> argument_names;
    std::map<std::string, std::shared_ptr<hdl_type>> argument_types;
    std::map<std::string, std::shared_ptr<Expression_base>> argument_defaults;
    std::shared_ptr<hdl_type> return_type;
    std::shared_ptr<Expression_base> return_unpacked_range_left;
    std::shared_ptr<Expression_base> return_unpacked_range_right;

    std::vector<std::shared_ptr<hdl_statement_base>> body;
    std::vector<std::shared_ptr<HDL_parameter>> local_variables;
};

#endif //ANANKE_HDL_FUNCTION_HPP
