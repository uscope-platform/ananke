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

#ifndef ANANKE_HDL_TYPE_PARAMETER_HPP
#define ANANKE_HDL_TYPE_PARAMETER_HPP

#include "data_model/HDL/parameters/HDL_parameter.hpp"

// `parameter type T = ...`: binds a type, never a value. The bound type lives in `type`,
// the expression it was written as (a type reference, an identifier...) in `raw_value`.
class HDL_type_parameter : public HDL_parameter {
public:
    HDL_type_parameter() = default;
    explicit HDL_type_parameter(const std::string &n) : HDL_parameter(n) {}

    std::shared_ptr<HDL_parameter> clone() const override {return std::make_shared<HDL_type_parameter>(*this);}
    bool is_type_param() const override {return true;}

    bool equals(const hdl_statement_base& other) const override;

    template<class Archive>
    void serialize( Archive & ar ) {
        ar(name, raw_value, type);
    }

    nlohmann::json dump() override;

protected:
    std::string print_declaration() const override;
};

#endif //ANANKE_HDL_TYPE_PARAMETER_HPP
