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


#include "data_model/HDL/parameters/common/resolved_parameter.hpp"

hdl_integer resolved_parameter::get_integer() const {
    return std::get<hdl_integer>(content);
}

std::string resolved_parameter::get_string() const {
    return std::get<std::string>(content);
}

array_value<hdl_integer> resolved_parameter::get_int_array() const {
    return std::get<array_value<hdl_integer>>(content);
}

array_value<std::string> resolved_parameter::get_string_array() const {
    return std::get<array_value<std::string>>(content);
}

array_value<double> resolved_parameter::get_real_array() const {
    return std::get<array_value<double>>(content);
}

double resolved_parameter::get_real() const {
    return std::get<double>(content);
}

resolved_parameter resolved_parameter::with_bounds(const std::vector<array_range> &bounds) const {
    if (bounds.empty()) return *this;
    if (is_int_array()) {
        if (auto bounded = get_int_array().with_bounds(bounds)) return resolved_parameter(*bounded);
    } else if (is_real_array()) {
        if (auto bounded = get_real_array().with_bounds(bounds)) return resolved_parameter(*bounded);
    } else if (is_string_array()) {
        if (auto bounded = get_string_array().with_bounds(bounds)) return resolved_parameter(*bounded);
    }
    return *this;
}
