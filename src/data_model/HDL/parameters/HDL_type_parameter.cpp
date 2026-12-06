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


#include "data_model/HDL/parameters/HDL_type_parameter.hpp"

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_TYPE(HDL_type_parameter)
CEREAL_REGISTER_POLYMORPHIC_RELATION(hdl_statement_base, HDL_type_parameter)
CEREAL_REGISTER_POLYMORPHIC_RELATION(HDL_parameter, HDL_type_parameter)


std::optional<qualified_identifier> HDL_type_parameter::type_ref_target() const {
    if (raw_value && raw_value->is<Type_ref>()) return raw_value->as<Type_ref>().get_target();
    return std::nullopt;
}

std::optional<qualified_identifier> HDL_type_parameter::identifier_target() const {
    if (raw_value && raw_value->is<Identifier_token>()) return raw_value->as<Identifier_token>().get_value();
    return std::nullopt;
}

std::optional<qualified_identifier> HDL_type_parameter::referenced_type_name() const {
    if (auto id = identifier_target()) return id;
    return type_ref_target();
}

std::shared_ptr<hdl_type> HDL_type_parameter::bind(const std::map<qualified_identifier, std::shared_ptr<hdl_type>> &known_types) {
    if (auto target = type_ref_target()) {
        if (auto it = known_types.find(*target); it != known_types.end()) {
            type = it->second;
            return type;
        }
    }
    return type;
}

bool HDL_type_parameter::equals(const hdl_statement_base& other) const {
    const auto &rhs = static_cast<const HDL_type_parameter&>(other);
    bool ret = equals_common(rhs);
    if (raw_value && rhs.raw_value) {
        ret &= *raw_value == *rhs.raw_value;
    } else {
        ret &= raw_value == rhs.raw_value;
    }
    return ret;
}


std::string HDL_type_parameter::print_declaration() const {
    // a type parameter holds a type, not an expression: print it as `type T = <type>`
    std::string result = "type " + name;
    if (raw_value) {
        result += " = " + raw_value->print();
    } else if (type) {
        result += " = ";
        if (type->is<HDL_simple_type>()) result += type->as<HDL_simple_type>().get_type_name();
        result += type->to_print();
    }
    return result;
}


nlohmann::json HDL_type_parameter::dump() {
    nlohmann::json ret;
    ret["name"] = name;
    // type parameters carry a type, not a value: dump the declared/overridden type
    ret["type"] = "type_parameter";
    ret["value"] = type ? type->dump() : nlohmann::json();
    if (raw_value) ret["expression"] = raw_value->print();
    return ret;
}

