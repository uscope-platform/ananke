//  Copyright 2026 University of Nottingham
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

#include <sstream>

#include <gtest/gtest.h>
#include <cereal/archives/binary.hpp>
#include <cereal/types/string.hpp>

#include "data_model/array_value.hpp"

using ints = array_value<int>;

TEST(array_value_test, access_by_declared_index) {
    // [3:2][5:7]
    ints a({{3, 2}, {5, 7}});
    ASSERT_EQ(a.elements().size(), 6);
    EXPECT_TRUE(a.set({3, 5}, 1));
    EXPECT_TRUE(a.set({2, 7}, 6));
    EXPECT_EQ(a.elements(), (std::vector<int>{1, 0, 0, 0, 0, 6}));
    EXPECT_EQ(a.at({2, 7}), 6);
}

TEST(array_value_test, access_outside_the_array) {
    ints a({{4, 7}}, 9);
    EXPECT_FALSE(a.set({3}, 1));
    EXPECT_FALSE(a.set({8}, 1));
    EXPECT_FALSE(a.at({0}).has_value());
    // wrong number of indices
    EXPECT_FALSE(a.at({4, 0}).has_value());
    EXPECT_EQ(a.elements(), (std::vector<int>{9, 9, 9, 9}));
}

TEST(array_value_test, four_dimensions) {
    auto a = ints::zero_based({2, 2, 2, 2});
    EXPECT_TRUE(a.set({1, 0, 1, 1}, 5));
    EXPECT_EQ(a.at({1, 0, 1, 1}), 5);
    EXPECT_EQ(a.elements()[11], 5);
    auto sub = a.slice(1);
    ASSERT_TRUE(sub.has_value());
    EXPECT_EQ(sub->rank(), 3);
    EXPECT_EQ(sub->at({0, 1, 1}), 5);
}

TEST(array_value_test, join_and_wrap) {
    const auto row_a = ints::from_list({1, 2});
    const auto row_b = ints::from_list({3, 4});

    auto joined = ints::join(row_a, row_b);
    ASSERT_TRUE(joined.has_value());
    EXPECT_EQ(*joined, ints::from_list({1, 2, 3, 4}));

    auto wrapped = ints::wrap({row_a, row_b});
    ASSERT_TRUE(wrapped.has_value());
    EXPECT_EQ(wrapped->rank(), 2);
    EXPECT_EQ(wrapped->at({1, 0}), 3);
    EXPECT_EQ(wrapped->slice(1), row_b);
    EXPECT_EQ(wrapped->to_string(), "{{1, 2}, {3, 4}}");
}

TEST(array_value_test, mismatched_shapes) {
    const auto short_row = ints::from_list({1});
    const auto long_row = ints::from_list({2, 3});
    EXPECT_FALSE(ints::wrap({short_row, long_row}).has_value());
    EXPECT_FALSE(ints::join(*ints::wrap({long_row}), long_row).has_value());
    // a single row array is not the same as a one dimensional one
    EXPECT_NE(*ints::wrap({long_row}), long_row);
}

TEST(array_value_test, equality_ignores_bounds) {
    ints a({{1, 0}}, 4);
    ints b({{6, 7}}, 4);
    EXPECT_EQ(a, b);
}

TEST(array_value_test, growing_write) {
    ints a;
    EXPECT_TRUE(a.write_growing(2, 7));
    EXPECT_EQ(a, ints::from_list({0, 0, 7}));
    EXPECT_TRUE(a.write_growing(0, 1));
    EXPECT_EQ(a, ints::from_list({1, 0, 7}));
    EXPECT_FALSE(a.write_growing(-1, 1));
}

TEST(array_value_test, json_has_at_least_three_levels) {
    EXPECT_EQ(ints::from_list({1, 2}).dump().dump(), "[[[1,2]]]");
    EXPECT_EQ(ints::zero_based({1, 1, 1, 2}, 3).dump().dump(), "[[[[3,3]]]]");
    EXPECT_EQ(ints{}.dump().dump(), "[]");
}

TEST(array_value_test, serialization) {
    ints a({{3, 2}, {0, 1}});
    a.set({2, 1}, 8);
    std::stringstream buffer;
    {
        cereal::BinaryOutputArchive out(buffer);
        out(a);
    }
    ints b;
    {
        cereal::BinaryInputArchive in(buffer);
        in(b);
    }
    EXPECT_EQ(a, b);
    EXPECT_EQ(b.at({2, 1}), 8);
}
