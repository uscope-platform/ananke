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

#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/statement/hdl_function_statement.hpp"
#include "data_model/HDL/statement/hdl_assignment_statement.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_TYPE(hdl_function_statement)
CEREAL_REGISTER_POLYMORPHIC_RELATION(hdl_statement_base, hdl_function_statement)

bool hdl_function_statement::is_scalar() const {
    if (body.size() != 1) return false;
    auto assignment = std::dynamic_pointer_cast<hdl_assignment_statement>(body[0]);
    if (assignment == nullptr || assignment->get_targets().size() != 1) return false;
    for (const auto &sel : assignment->get_member_selects()) {
        if (sel.has_bounds()) return false;
    }
    const auto &indices = assignment->get_indices();
    return assignment->get_targets().front().get_instance().empty()
        && assignment->get_targets().front().get_name() == name
        && (indices.empty() || indices.front() == nullptr);
}

parameter_deps_t hdl_function_statement::get_dependencies() const {
    parameter_deps_t deps;
    merge_body_deps(deps, body);
    for (const auto& v : local_variables) {
        if (v) deps.merge(v->get_dependencies());
    }
    // The result and argument widths are needed to convert values to them.
    if (return_type && return_type->is<HDL_simple_type>()) deps.merge(return_type->get_dependencies());
    for (const auto &[argument, type] : argument_types) {
        if (type->is<HDL_simple_type>()) deps.merge(type->get_dependencies());
    }
    for (const auto &[argument, value] : argument_defaults) {
        if (value) deps.merge(value->get_dependencies());
    }
    return deps;
}

bool hdl_function_statement::equals(const hdl_statement_base& other) const {
    const auto& rhs = static_cast<const hdl_function_statement&>(other);
    bool retval = name == rhs.name;
    retval &= language == rhs.language;
    retval &= argument_names == rhs.argument_names;
    for (const auto &argument : argument_names) {
        const auto type = get_argument_type(argument), other_type = rhs.get_argument_type(argument);
        retval &= type && other_type ? type->is_equal(*other_type) : type == other_type;
        const auto value = get_argument_default(argument), other_value = rhs.get_argument_default(argument);
        retval &= value && other_value ? *value == *other_value : value == other_value;
    }
    if (return_type && rhs.return_type) {
        retval &= return_type->is_equal(*rhs.return_type);
    } else {
        retval &= return_type == rhs.return_type;
    }
    if (body.size() != rhs.body.size()) return false;
    for (size_t i = 0; i < body.size(); i++)
        retval &= (!body[i] && !rhs.body[i]) || (body[i] && rhs.body[i] && *body[i] == *rhs.body[i]);
    if (local_variables.size() != rhs.local_variables.size()) return false;
    for (size_t i = 0; i < local_variables.size(); i++) {
        if (!local_variables[i] && !rhs.local_variables[i]) continue;
        if (!local_variables[i] || !rhs.local_variables[i]) return false;
        retval &= *local_variables[i] == *rhs.local_variables[i];
    }
    return retval;
}

std::string hdl_function_statement::print() const {
    return "function " + name + "(...)";
}

void PrintTo(const hdl_function_statement& s, std::ostream* os) {
    *os << "\nfunction: " << s.name << " body: " << s.body.size();
    for (const auto& a : s.body) {
        *os << "\n  " << a->print();
    }
}
