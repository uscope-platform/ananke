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

#ifndef ANANKE_HDL_VALUE_PARAMETER_HPP
#define ANANKE_HDL_VALUE_PARAMETER_HPP

#include "data_model/HDL/parameters/HDL_parameter.hpp"

// A parameter, localparam, function local, loop variable...: anything that solves to a value.
class HDL_value_parameter : public HDL_parameter {
public:
    HDL_value_parameter() = default;
    explicit HDL_value_parameter(const std::string &n) : HDL_parameter(n) {}

    std::shared_ptr<HDL_parameter> clone() const override {return std::make_shared<HDL_value_parameter>(*this);}
    bool is_type_param() const override {return false;}

    void set_value(const resolved_parameter &val){solved_value = val;}

    std::string get_string_value() const {
        if (!solved_value.has_value()) return "";
        return solved_value.value().get_string();
    }

    [[nodiscard]] std::optional<hdl_integer>  get_numeric_value() const {
        if (!solved_value.has_value()) return 0;
        return solved_value.value().get_integer();
    }

    [[nodiscard]] std::optional<array_value<hdl_integer>> get_int_array_value() const{
        if (!solved_value.has_value()) return {};
        return solved_value.value().get_int_array();
    }

    [[nodiscard]] std::optional<resolved_parameter> get_value() const {return solved_value;}

    std::expected<resolved_parameter, solver_errors> evaluate(const std::map<qualified_identifier, resolved_parameter> &context);
    std::expected<resolved_parameter, solver_errors> cast_result(const  resolved_parameter &in, const std::optional<resolved_type> &sizes);
    bool equals(const hdl_statement_base& other) const override;
    explicit operator std::string();

    bool is_array() const{return type && !type->is_scalar();}

    template<class Archive>
    void serialize( Archive & ar ) {
        ar(name, raw_value, type);
    }

    nlohmann::json dump() override;

protected:
    std::string print_declaration() const override;

private:
    std::optional<resolved_parameter> solved_value;
};

#endif //ANANKE_HDL_VALUE_PARAMETER_HPP
