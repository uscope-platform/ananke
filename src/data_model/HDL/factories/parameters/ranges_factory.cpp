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

#include "data_model/HDL/factories/parameters/ranges_factory.hpp"

#include "data_model/HDL/parameters/components/Expression_v2.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"

void ranges_factory::start() {
    is_active = true;
}

void ranges_factory::open_range() {
    if (!is_active) return;
    status = first_bound;
}

void ranges_factory::advance_range() {
    if (!is_active) return;
    status = second_bound;
}

void ranges_factory::clear() {
    status = first_bound;
    stage = packed;
    packed_dimensions.clear();
    unpacked_dimensions.clear();
    current_dim = dimension_t();
    name_start = 0;
}

void ranges_factory::begin_name_dimensions() {
    stage = unpacked;
    name_start = unpacked_dimensions.size();
}

std::vector<dimension_t> ranges_factory::take_name_dimensions() {
    const auto first = unpacked_dimensions.begin() + static_cast<std::ptrdiff_t>(name_start);
    std::vector<dimension_t> taken(first, unpacked_dimensions.end());
    unpacked_dimensions.erase(first, unpacked_dimensions.end());
    return taken;
}

std::pair<std::vector<dimension_t>, std::vector<dimension_t>> ranges_factory::get_dimensions() const {
    return {packed_dimensions, unpacked_dimensions};
}

void ranges_factory::consume(const std::shared_ptr<Expression_base> &v) {
    // On a consumer stack (range reads) bounds arrive as completed
    // expressions, high first.
    add_expression(v);
    advance_range();
}


void ranges_factory::close_range() {
    if (!is_active) return;

    if (current_dim.second_bound == nullptr) {
        if (stage == unpacked && current_dim.first_bound) {
            // An unpacked size `[N]` is the range `[0:N-1]` (LRM 7.4.2).
            auto last = std::make_shared<Expression_v2>();
            last->set_lhs(current_dim.first_bound);
            last->set_operation(Expression_v2::subtract);
            last->set_rhs(std::make_shared<Numeric_token>("1"));
            current_dim.first_bound = std::make_shared<Numeric_token>("0");
            current_dim.second_bound = last;
        } else {
            // we are parsing a non-ranged dimension, add a second 0 bound
            current_dim.second_bound = std::make_shared<Numeric_token>("0");
        }
    }
    if (stage == packed) {
        current_dim.packed = true;
        packed_dimensions.push_back(current_dim);
    } else {
        unpacked_dimensions.push_back(current_dim);
    }
    current_dim = dimension_t();
}

void ranges_factory::advance_stage() {
    if (!is_active) return;
    stage = unpacked;
}

void ranges_factory::add_expression(const std::shared_ptr<Expression_base> &e) {
    if (!is_active) return;
    if (status == first_bound)
        current_dim.first_bound = e;
    else if (status == second_bound)
        current_dim.second_bound = e;
}


void ranges_factory::stop() {
    is_active = false;
}


