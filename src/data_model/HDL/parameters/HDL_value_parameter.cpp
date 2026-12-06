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


#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "analysis/type_cast_engine.hpp"

#include <spdlog/spdlog.h>

#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_TYPE(HDL_value_parameter)
CEREAL_REGISTER_POLYMORPHIC_RELATION(hdl_statement_base, HDL_value_parameter)
CEREAL_REGISTER_POLYMORPHIC_RELATION(HDL_parameter, HDL_value_parameter)


bool HDL_value_parameter::equals(const hdl_statement_base& other) const {
    const auto &rhs = static_cast<const HDL_value_parameter&>(other);
    bool ret = equals_common(rhs);
    if (!solved_value.has_value() || !rhs.solved_value.has_value()) {
        if (raw_value && rhs.raw_value) {
            ret &= *raw_value == *rhs.raw_value;
        } else {
            ret &= raw_value == rhs.raw_value;
        }
    }
    ret &= solved_value == rhs.solved_value;
    return ret;
}


std::expected<resolved_parameter, solver_errors>  HDL_value_parameter::evaluate(const std::map<qualified_identifier, resolved_parameter> &context) {
    if (!type) return std::unexpected{wrong_type};
    if (!raw_value) return std::unexpected{missing_value};
    std::optional<resolved_type> container_size;
    if (type->is<HDL_external_type>()) {
        return std::unexpected{unresolved_external_type};
    } else {
        container_size = type->evaluate_type(context);
    }
    if (!container_size) return std::unexpected{missing_value};
    // Single-phase evaluation: the container type travels alongside the
    // context. Nodes derive per-site sizing locally from it.
    auto val = raw_value->evaluate(context, container_size);
    if (!val) return std::unexpected{val.error()};
    // Arrays are copied left to right into the declared bounds of the parameter
    val = val->with_bounds(unpacked_bounds(*container_size));
    if (type->is<HDL_simple_type>()) {
        auto cast = cast_result(val.value(), container_size);
        if (!cast) return cast;
        // A parameter declared with a range, or with no type, has the signedness it is declared with
        const auto &type_name = type->as<HDL_simple_type>().get_type_name();
        static const std::set<std::string> by_declaration = {"", "implicit", "logic", "reg", "bit"};
        if (cast->is_integer() && by_declaration.contains(type_name)) {
            auto number = cast->get_integer();
            number.set_signed(type->as<HDL_simple_type>().get_signed());
            return number;
        }
        return cast;
    } else {
        return val.value();
    }
}


std::expected<resolved_parameter, solver_errors> HDL_value_parameter::cast_result(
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
            // A declared integral type holds as many bits as it spans, an untyped parameter keeps the value as is
            if (!t.get_implicit() && width > 0 && width <= 64)
                val = t.get_signed() ? val.sign_extend(static_cast<int64_t>(width))
                                     : val.truncate_to(static_cast<int64_t>(width));
            val.set_size(width);
            return val;
        }
    }
    return in;

}


HDL_value_parameter::operator std::string() {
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


std::string HDL_value_parameter::print_declaration() const {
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


nlohmann::json HDL_value_parameter::dump() {
    nlohmann::json ret;

    ret["name"] = name;

    if (!solved_value.has_value())  ret["type"] = "unknown parameter type";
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
        // "value" saturates past 64 bits, the hex string keeps the full value
        if (solved_value.value().get_integer().is_wide())
            ret["wide_value"] = "0x" + solved_value.value().get_integer().to_wide().str(0, std::ios_base::hex);
    }
    else if (solved_value.value().is_int_array()) {
        ret["type"] = "array_parameter";
        ret["value"] = solved_value.value().get_int_array().dump();
    }

    // declared type of the parameter (dimensions are the declared, unevaluated expressions)
    if (type) ret["data_type"] = type->dump();

    return ret;
}

