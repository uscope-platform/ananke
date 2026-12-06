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
#include "analysis/type_cast_engine.hpp"

#include <spdlog/spdlog.h>

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_TYPE(HDL_parameter)
CEREAL_REGISTER_POLYMORPHIC_RELATION(hdl_statement_base, HDL_parameter)


HDL_parameter::HDL_parameter(const HDL_parameter &c) {

    name = c.name;
    type = c.type;
    solved_value = c.solved_value;
    is_type_param = c.is_type_param;

    raw_value = c.raw_value;
    return_unpacked_range_left = c.return_unpacked_range_left;
    return_unpacked_range_right = c.return_unpacked_range_right;
}


bool operator==(const HDL_parameter &lhs, const HDL_parameter &rhs) {
    bool ret = true;

    ret &= lhs.name == rhs.name;
    if (!lhs.solved_value.has_value() || !rhs.solved_value.has_value()) {
        if (lhs.raw_value && rhs.raw_value) {
            ret &= *lhs.raw_value == *rhs.raw_value;
        } else {
            ret &= lhs.raw_value == rhs.raw_value;
        }
    }

    if (lhs.type && rhs.type) {
        ret &= lhs.type->is_equal(*rhs.type);
    } else {
        ret &= lhs.type == rhs.type;
    }

    ret &= lhs.solved_value == rhs.solved_value;
    ret &= lhs.is_type_param == rhs.is_type_param;

    return ret;
}

bool operator<(const HDL_parameter &lhs, const HDL_parameter &rhs) {
    return lhs.get_name()<rhs.get_name();
}



std::expected<resolved_parameter, solver_errors>  HDL_parameter::evaluate(const std::map<qualified_identifier, resolved_parameter> &context) {
    if (is_type_param) return resolved_parameter(0);
    if (!type) return std::unexpected{wrong_type};
    if (!raw_value) return std::unexpected{missing_value};
    std::optional<resolved_type> container_size;
    if (type->is<HDL_external_type>()) {
        return std::unexpected{unresolved_external_type};
    } else {
        container_size = type->evaluate_type(context);
    }
    if (!container_size) return std::unexpected{missing_value};
    if (return_unpacked_range_left && return_unpacked_range_right) {
        auto lower = return_unpacked_range_left->evaluate(context);
        auto upper = return_unpacked_range_right->evaluate(context);
        if (lower && upper && lower->is_integer() && upper->is_integer()) {
            container_size->return_unpacked_ascending = lower->get_integer() < upper->get_integer();
        }
    }
    // Single-phase evaluation: the container type travels alongside the
    // context. Nodes derive per-site sizing locally from it.
    auto val = raw_value->evaluate(context, container_size);
    if (!val) return std::unexpected{val.error()};
    // Arrays are copied left to right into the declared bounds of the parameter
    val = val->with_bounds(unpacked_bounds(*container_size));
    if (type->is<HDL_simple_type>()) {
        return cast_result(val.value(), container_size);
    } else {
        return val.value();
    }
}

std::expected<resolved_parameter, solver_errors> HDL_parameter::cast_result(
    const resolved_parameter &in,
    const std::optional<resolved_type> &sizes
    ) {
    auto t = type->as<HDL_simple_type>();
    if (t.get_real() && in.is_integer()) return resolved_parameter(in.get_integer().to_double());
    if (t.get_real() && in.is_int_array())
        return resolved_parameter(in.get_int_array().transform<double>([](const hdl_integer &item) { return item.to_double(); }));
    if (!t.get_real() && in.is_real()) {
        // A parameter declared without an integral type or a range keeps the real value
        const auto &name = t.get_type_name();
        const bool has_range = !t.get_packed_dimensions().empty();
        static const std::set<std::string> integral_names = {
            "bit", "logic", "reg", "byte", "shortint", "int", "longint", "integer", "time"};
        if (!integral_names.contains(name) && !(name.empty() && has_range)) return in;
        uint64_t width = 1;
        if (sizes.has_value() && !sizes->packed_sizes.empty()) width = packed_width(*sizes);
        else if (name == "byte") width = 8;
        auto val = type_cast_engine::to_int(in.get_real(), 64);
        val = t.get_signed() ? type_cast_engine::to_signed(val, width) : type_cast_engine::to_unsigned(val, width);
        val.set_signed(t.get_signed());
        val.set_size(static_cast<int64_t>(width));
        return val;
    }
    if (in.is_integer()) {
        // An unsigned value using the 64th bit takes the sign of a signed parameter
        if (t.get_signed() && in.get_integer().is_wide() && sizes.has_value() && !sizes->packed_sizes.empty()
            && packed_width(*sizes) == 64) {
            auto val = in.get_integer().sign_extend(64);
            val.set_signed(true);
            val.set_size(64);
            return val;
        }
        if (t.get_signed() && !in.get_integer().get_signed()) {
            if (sizes.has_value() && !sizes->packed_sizes.empty() && packed_width(*sizes) == 32) {
                uint32_t truncated_val = in.get_integer().get_value() & 0xFFFFFFFF;
                return static_cast<int32_t>(truncated_val);
            }
        }
        if (sizes.has_value() && !sizes->packed_sizes.empty()) {
            auto val = in.get_integer();
            const auto width = packed_width(*sizes);
            // Beyond 64 bits a negative value fills the whole of an unsigned parameter
            if (width > 64 && !t.get_signed() && !val.is_wide() && val.get_value() < 0) {
                val = val.truncate_to(static_cast<int64_t>(width));
                val.set_signed(false);
            }
            val.set_size(width);
            return val;
        }
    }
    return in;

}


void HDL_parameter::propagate_function(const hdl_function_def_ptr &def) {
    if (def && raw_value) raw_value->propagate_function(def);
    if (!def) return;
    auto call = std::dynamic_pointer_cast<HDL_function_call>(raw_value);
    if (call && call->get_name() == def->get_name()) {
        return_unpacked_range_left = def->get_return_unpacked_range_left();
        return_unpacked_range_right = def->get_return_unpacked_range_right();
    }
}

HDL_parameter::operator std::string() {
    if (!solved_value.has_value()) return "";
    std::string ret_val;
    if(solved_value.value().is_string()) {
        ret_val = solved_value.value().get_string();
    }
    if(solved_value.value().is_integer()) {
        auto val = solved_value.value().get_integer();
        ret_val =  std::to_string(val);
    }
    if(solved_value.value().is_int_array()) {
        ret_val = "array value";
    }

    return ret_val;

}


void PrintTo(const HDL_parameter &param, std::ostream *os) {
    std::string result = param.to_string();
    *os << result;
}

bool HDL_parameter::equals(const hdl_statement_base& other) const {
    return *this == static_cast<const HDL_parameter&>(other);
}

std::string HDL_parameter::print() const {
    return to_string();
}

std::string HDL_parameter::to_string() const {
    if (is_type_param) {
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
    std::string result = name;

   if (type) result += type->to_print();

    if (raw_value) {
        result += " = " + raw_value->print();
    } else {
        result += " = !!no expression!!";
    }

    if (solved_value.has_value()) {
        result += "  [solved: ";
        std::ostringstream ss;
        ss << solved_value.value();
        result += ss.str();
        result += "]";
    }

    return result;
}

parameter_deps_t HDL_parameter::get_dependencies() const {
    parameter_deps_t result;
    if (type) result.merge(type->get_dependencies());

    if (raw_value)  result.merge(raw_value->get_dependencies());
    return result;
}


nlohmann::json HDL_parameter::dump() {
    nlohmann::json ret;


    ret["name"] = name;

    if (is_type_param) {
        // type parameters carry a type, not a value: dump the declared/overridden type
        ret["type"] = "type_parameter";
        ret["value"] = type ? type->dump() : nlohmann::json();
        if (raw_value) ret["expression"] = raw_value->print();
    }
    else if (!solved_value.has_value())  ret["type"] = "unknown parameter type";
    else if (solved_value.value().is_string()) {
        ret["type"] = "string_parameter";
        std::vector<std::string> values_s;
        auto value = solved_value.value();
        std::string str_val = solved_value.value().get_string();
        if (str_val.size() >= 2 && str_val.front() == '"' && str_val.back() == '"') {
            str_val = str_val.substr(1, str_val.size() - 2);
        }
        values_s.push_back(str_val);
        ret["value"] = values_s;
    }
    else if (solved_value.value().is_integer()) {
        ret["type"] = "numeric_parameter";
        ret["value"]= std::vector<int64_t>();
        if(solved_value.has_value()) ret["value"].push_back(solved_value.value().get_integer().get_value());
        // width and signedness of the solved value, next to the declared type
        ret["size"] = solved_value.value().get_integer().get_size();
        ret["signed"] = solved_value.value().get_integer().get_signed();
    }
    else if (solved_value.value().is_int_array()) {
        ret["type"] = "array_parameter";
        ret["value"] = solved_value.value().get_int_array().dump();
    }

    // declared type of the parameter (dimensions are the declared, unevaluated expressions)
    if (!is_type_param && type) ret["data_type"] = type->dump();

    return ret;
}
