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

#ifndef ANANKE_RESOLVED_PARAMETER_HPP
#define ANANKE_RESOLVED_PARAMETER_HPP

#include <variant>
#include <iomanip>
#include <cstdint>
#include <string>
#include "data_model/array_value.hpp"
#include "data_model/HDL/parameters/common/hdl_integer.hpp"


#include <cereal/types/variant.hpp>

#include "solver_errors.hpp"
#include "data_model/HDL/types/resolved_type.hpp"

// The declared bounds of the unpacked dimensions of a type, empty when the type does not record them
inline std::vector<array_range> unpacked_bounds(const resolved_type &type) {
    std::vector<array_range> bounds;
    if (type.unpacked_sizes.empty() || type.unpacked_left.size() != type.unpacked_sizes.size() ||
        type.unpacked_right.size() != type.unpacked_sizes.size())
        return bounds;
    for (size_t i = 0; i < type.unpacked_sizes.size(); ++i) bounds.push_back({type.unpacked_left[i], type.unpacked_right[i]});
    return bounds;
}

class resolved_parameter {
public:
    resolved_parameter() = default;
    resolved_parameter(int init_val) {
        content = static_cast<hdl_integer>(init_val);
        undefined = false;
    }
    resolved_parameter(uint64_t init_val) {
        content = static_cast<hdl_integer>(init_val);
        undefined = false;
    }
    resolved_parameter(hdl_integer init_val) {
        content = init_val;
        undefined = false;
    }
    resolved_parameter(const std::string &init_val) {
        content = init_val;
        undefined = false;
    }
    resolved_parameter(double init_val) {
        content = init_val;
        undefined = false;
    }
    resolved_parameter(const array_value<hdl_integer> &init_val) {
        content = init_val;
        undefined = false;
    }
    resolved_parameter(const array_value<std::string> &init_val) {
        content = init_val;
        undefined = false;
    }
    resolved_parameter(const array_value<double> &init_val) {
        content = init_val;
        undefined = false;
    }
    resolved_parameter(solver_errors) = delete; // explicitly stop conversion of an error to a valid value;
    [[nodiscard]] hdl_integer get_integer() const;
    [[nodiscard]] std::string get_string() const;
    [[nodiscard]] array_value<hdl_integer> get_int_array() const;
    [[nodiscard]] array_value<std::string> get_string_array() const;
    [[nodiscard]] array_value<double> get_real_array() const;
    [[nodiscard]] double get_real() const;
    [[nodiscard]] bool is_integer() const {return std::holds_alternative<hdl_integer>(content);}
    [[nodiscard]] bool is_string() const {return std::holds_alternative<std::string>(content);}
    [[nodiscard]] bool is_int_array() const {return std::holds_alternative<array_value<hdl_integer>>(content);}
    [[nodiscard]] bool is_string_array() const {return std::holds_alternative<array_value<std::string>>(content);}
    [[nodiscard]] bool is_real() const {return std::holds_alternative<double>(content);}
    [[nodiscard]] bool is_real_array() const {return std::holds_alternative<array_value<double>>(content);}

    // An array under the bounds of the container it is copied to, the first element going to the left bound.
    // Anything else, or an array of another shape, is returned as it is.
    [[nodiscard]] resolved_parameter with_bounds(const std::vector<array_range> &bounds) const;

    void set_undefined() {
        content = 0;
        undefined = true;
    }

    [[nodiscard]] bool is_undefined() const { return undefined; }

    bool operator==(const resolved_parameter&) const = default;

    friend std::ostream& operator<<(std::ostream& os, const resolved_parameter& rp) {
        std::visit([&os](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, int64_t>) {
                os << v;
            } else if constexpr (std::is_same_v<T, double>) {
                os << std::setprecision(17) << v;
            } else if constexpr (std::is_same_v<T, std::string>) {
                os << '"' << v << '"';
            } else {
                os << v.to_string();
            }
        }, rp.content);
        return os;
    }

    friend void PrintTo(const resolved_parameter& rp, std::ostream* os) {
        *os << rp;
    }

    template<class Archive>
    void serialize( Archive & ar ) {
        ar(content, undefined);
    }

private:

    std::variant<hdl_integer, std::string, array_value<hdl_integer>,  double, array_value<std::string>, array_value<double>> content;
    bool undefined = true;

};



#endif //ANANKE_RESOLVED_PARAMETER_HPP
