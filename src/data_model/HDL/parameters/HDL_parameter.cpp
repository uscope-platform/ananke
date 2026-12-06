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


#include "data_model/HDL/parameters/HDL_parameter.hpp"

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_POLYMORPHIC_RELATION(hdl_statement_base, HDL_parameter)


bool HDL_parameter::equals_common(const HDL_parameter &other) const {
    bool ret = name == other.name;
    if (type && other.type) {
        ret &= type->is_equal(*other.type);
    } else {
        ret &= type == other.type;
    }
    return ret;
}


bool operator<(const HDL_parameter &lhs, const HDL_parameter &rhs) {
    return lhs.get_name()<rhs.get_name();
}


void PrintTo(const HDL_parameter &param, std::ostream *os) {
    *os << param.to_string();
}


void HDL_parameter::propagate_function(const hdl_function_def_ptr &def) {
    if (def && raw_value) raw_value->propagate_function(def);
}


parameter_deps_t HDL_parameter::get_dependencies() const {
    parameter_deps_t result;
    if (type) result.merge(type->get_dependencies());

    if (raw_value)  result.merge(raw_value->get_dependencies());
    return result;
}

