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

#include <gtest/gtest.h>

#include "frontend/analysis/system_verilog/sv_analyzer.hpp"
#include "analysis/HDL_ast_builder_v2.hpp"
#include "analysis/parameter_solver.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/parameters/HDL_type_parameter.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "frontend/analysis/system_verilog/type_engine.hpp"

TEST(type_parameter_extraction, with_default) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = int
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();

    std::vector<std::shared_ptr<HDL_parameter>> check_params;
    auto p = std::make_shared<HDL_type_parameter>();
    p->set_name("T");
    p->set_type(Type_engine::create_primitive_type("int"));
    check_params.push_back(p);

    ASSERT_EQ(check_params.size(), parameters.size());
    for (size_t i = 0; i < check_params.size(); ++i) {
        ASSERT_EQ(*check_params[i], *parameters[i]);
    }
}

TEST(type_parameter_extraction, no_default) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();

    std::vector<std::shared_ptr<HDL_parameter>> check_params;
    auto p = std::make_shared<HDL_type_parameter>();
    p->set_name("T");
    check_params.push_back(p);

    ASSERT_EQ(check_params.size(), parameters.size());
    for (size_t i = 0; i < check_params.size(); ++i) {
        ASSERT_EQ(*check_params[i], *parameters[i]);
    }
}

TEST(type_parameter_extraction, unsigned_type) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type B = bit
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();

    std::vector<std::shared_ptr<HDL_parameter>> check_params;
    auto p = std::make_shared<HDL_type_parameter>();
    p->set_name("B");
    p->set_type(Type_engine::create_primitive_type("bit"));
    check_params.push_back(p);

    ASSERT_EQ(check_params.size(), parameters.size());
    for (size_t i = 0; i < check_params.size(); ++i) {
        ASSERT_EQ(*check_params[i], *parameters[i]);
    }
}

TEST(type_parameter_extraction, localparam_type) {
    auto test_pattern = R"(
        module test_mod ();
            localparam type U = int;
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();

    std::vector<std::shared_ptr<HDL_parameter>> check_params;
    auto p = std::make_shared<HDL_type_parameter>();
    p->set_name("U");
    p->set_type(Type_engine::create_primitive_type("int"));
    check_params.push_back(p);

    ASSERT_EQ(check_params.size(), parameters.size());
    for (size_t i = 0; i < check_params.size(); ++i) {
        ASSERT_EQ(*check_params[i], *parameters[i]);
    }
}

TEST(type_parameter_extraction, processing_with_default) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = int,
            parameter X = 42
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    ASSERT_TRUE(result.contains(qualified_identifier("T")));
    ASSERT_TRUE(result.contains(qualified_identifier("X")));
    EXPECT_EQ(result.at(qualified_identifier("X")).get_integer(), 42);
}

TEST(type_parameter_extraction, processing_no_default) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T,
            parameter X = 7
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    ASSERT_TRUE(result.contains(qualified_identifier("T")));
    ASSERT_TRUE(result.contains(qualified_identifier("X")));
    EXPECT_EQ(result.at(qualified_identifier("X")).get_integer(), 7);
}

TEST(type_parameter_extraction, processing_type_param_chain) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = int,
            parameter type U = T,
            parameter B = $bits(T)
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    EXPECT_EQ(result.at(qualified_identifier("B")).get_integer(), 32);
}

TEST(type_parameter_extraction, processing_bits_of_type_param) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = shortint,
            parameter B = $bits(T)
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    EXPECT_EQ(result.at(qualified_identifier("B")).get_integer(), 16);
}

TEST(type_parameter_extraction, processing_multiple_type_params) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type A = int,
            parameter type B = bit,
            parameter C = 99
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    ASSERT_TRUE(result.contains(qualified_identifier("A")));
    ASSERT_TRUE(result.contains(qualified_identifier("B")));
    ASSERT_TRUE(result.contains(qualified_identifier("C")));
    EXPECT_EQ(result.at(qualified_identifier("C")).get_integer(), 99);
}

TEST(type_parameter_extraction, override_type_param) {
    auto test_pattern = R"(
        module child #(
            parameter type T = bit
        )();
        endmodule

        module parent #(
            parameter type U = int
        )();
            child #(.T(U)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto child = ast_v2->get_dependencies()[0];
    ASSERT_TRUE(child->has_parameter("T"));
    auto t = child->find_parameter("T");
    ASSERT_NE(t, nullptr);
    ASSERT_TRUE(t->is_type_param());
    ASSERT_TRUE(t->get_type() != nullptr);
    EXPECT_TRUE(t->get_type()->is<HDL_simple_type>());
    EXPECT_TRUE(t->get_type()->as<HDL_simple_type>().get_signed());
}

TEST(type_parameter_extraction, override_recomputes_dependent_param) {
    auto test_pattern = R"(
        module child #(
            parameter type T = int,
            parameter W = $bits(T)
        )();
        endmodule

        module parent #(
            parameter type U = shortint
        )();
            child #(.T(U)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto child = ast_v2->get_dependencies()[0];
    ASSERT_TRUE(child->has_parameter("T"));
    auto t_param = child->find_parameter("T");
    ASSERT_NE(t_param, nullptr);
    ASSERT_TRUE(t_param->is_type_param());
    ASSERT_TRUE(child->has_parameter("W"));
    auto w_param = child->find_value_parameter("W");
    ASSERT_NE(w_param, nullptr);
    EXPECT_EQ(w_param->get_numeric_value(), 16);
}

TEST(type_parameter_extraction, used_in_port_declaration) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = int
        )(
            input T data_in,
            output T data_out
        );
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    auto resource = resources.get_content()[0]->as<hdl_resource_statement>();
    // THis test mainly verifies that using a parametrized type on a port does not crash the program
    std::shared_ptr<HDL_parameter> t;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "T") t = d;
    ASSERT_NE(t, nullptr);
    ASSERT_TRUE(t->is_type_param());
    EXPECT_TRUE(t->get_type()->is<HDL_simple_type>());
    EXPECT_TRUE(t->get_type()->as<HDL_simple_type>().get_signed());
}

TEST(type_parameter_extraction, dump_type_parameter) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = logic,
            parameter type U
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();
    ASSERT_EQ(parameters.size(), 2u);

    auto with_default = parameters[0]->dump();
    EXPECT_EQ(with_default["name"], "T");
    EXPECT_EQ(with_default["type"], "type_parameter");
    ASSERT_TRUE(with_default["value"].is_object());
    EXPECT_EQ(with_default["value"]["kind"], "simple");
    EXPECT_EQ(with_default["value"]["type_name"], "logic");

    auto no_default = parameters[1]->dump();
    EXPECT_EQ(no_default["type"], "type_parameter");
}

// Regression: packed dimensions on a type parameter default are dropped by the parser
TEST(type_parameter_extraction, packed_type) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = logic [31:0]
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();

    std::vector<std::shared_ptr<HDL_parameter>> check_params;
    auto p = std::make_shared<HDL_type_parameter>();
    p->set_name("T");
    auto t = Type_engine::create_primitive_type("logic");
    t->as<HDL_simple_type>().set_packed_dimensions(
        {dimension_t{std::make_shared<Numeric_token>("31"), std::make_shared<Numeric_token>("0"), true}});
    p->set_type(t);
    check_params.push_back(p);

    ASSERT_EQ(check_params.size(), parameters.size());
    for (size_t i = 0; i < check_params.size(); ++i) {
        ASSERT_EQ(*check_params[i], *parameters[i]);
    }
}

// Regression: a parameter port declared with a data type (`T X = 1` in a parameter port list) does not set up its
// own type, and inherits the one left over by the previous declaration
TEST(type_parameter_extraction, typed_parameter_port_after_type_parameter) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = logic [7:0],
            int X = 1
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto parameters = resource.get_parameter_statements();

    std::vector<std::shared_ptr<HDL_parameter>> check_params;
    auto t_type = Type_engine::create_primitive_type("logic");
    t_type->as<HDL_simple_type>().set_packed_dimensions(
        {dimension_t{std::make_shared<Numeric_token>("7"), std::make_shared<Numeric_token>("0"), true}});
    auto t = std::make_shared<HDL_type_parameter>();
    t->set_name("T");
    t->set_type(t_type);
    check_params.push_back(t);

    auto x = std::make_shared<HDL_value_parameter>();
    x->set_name("X");
    x->set_raw_value(std::make_shared<Numeric_token>("1"));
    x->set_type(Type_engine::create_primitive_type("int"));
    check_params.push_back(x);

    ASSERT_EQ(check_params.size(), parameters.size());
    for (size_t i = 0; i < check_params.size(); ++i) {
        ASSERT_EQ(*check_params[i], *parameters[i]);
    }
}

TEST(type_parameter_extraction, override_type_param_of_typed_parameter) {
    auto test_pattern = R"(
        module child #(
            parameter type T = logic [3:0],
            T X = 5
        )();
        endmodule

        module parent #(
            parameter type U = logic [7:0]
        )();
            child #(.T(U)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto child = ast_v2->get_dependencies()[0];
    ASSERT_TRUE(child->has_parameter("X"));
    auto x = child->find_value_parameter("X");
    ASSERT_NE(x, nullptr);

    // X takes the type U overrides T with, not the default of T
    auto x_type = Type_engine::create_primitive_type("logic");
    x_type->as<HDL_simple_type>().set_packed_dimensions(
        {dimension_t{std::make_shared<Numeric_token>("7"), std::make_shared<Numeric_token>("0"), true}});
    HDL_value_parameter check_x;
    check_x.set_name("X");
    check_x.set_raw_value(std::make_shared<Numeric_token>("5"));
    check_x.set_type(x_type);
    check_x.set_value(resolved_parameter(5));
    EXPECT_EQ(check_x, *x);
    EXPECT_EQ(x->get_numeric_value(), 5);
    EXPECT_EQ(x->dump()["size"], 8);
}

// a type parameter default can use an earlier value parameter: whatever uses the type needs that value solved first.
// The user is named so it sorts before the value it indirectly depends on.
TEST(type_parameter_extraction, type_default_depends_on_value_parameter) {
    auto test_pattern = R"(
        module test_mod #(
            parameter W = 8,
            parameter type T = logic [W-1:0],
            parameter A = $bits(T)
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    EXPECT_EQ(result.at(qualified_identifier("W")).get_integer(), 8);
    EXPECT_EQ(result.at(qualified_identifier("A")).get_integer(), 8);
}

TEST(type_parameter_extraction, value_declared_with_type_default_depending_on_value_parameter) {
    auto test_pattern = R"(
        module test_mod #(
            parameter W = 8,
            parameter type T = logic [W-1:0],
            parameter T A = '1
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    EXPECT_EQ(result.at(qualified_identifier("A")).get_integer().get_size(), 8);
}

TEST(type_parameter_extraction, value_declared_with_type_default_user_sorts_after_value) {
    auto test_pattern = R"(
        module test_mod #(
            parameter W = 8,
            parameter type T = logic [W-1:0],
            parameter T Z = '1
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(result.at(qualified_identifier("Z")).get_integer().get_size(), 8);
}

// a value parameter typed by a type parameter solves a struct literal like one typed directly by the struct, it used
// to be reported as unsolvable and collapse to a 1 bit integer when the struct has a nested struct member
TEST(type_parameter_extraction, value_typed_by_type_parameter_nested_struct_literal) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = struct { struct packed { logic [7:0] l; logic [7:0] m; } c; logic [7:0] b; },
            parameter T X = '{c: '{l: 8'd14, default: 0}, b: 1}
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    ASSERT_TRUE(result.at(qualified_identifier("X")).is_int_array());
    EXPECT_EQ(result.at(qualified_identifier("X")).get_int_array(), array_value<hdl_integer>::from_list({3584, 1}));
}

// same with an array member
TEST(type_parameter_extraction, value_typed_by_type_parameter_array_member_struct_literal) {
    auto test_pattern = R"(
        module test_mod #(
            parameter type T = struct { logic [7:0] a; logic [7:0] b; logic [7:0] d [3]; },
            parameter T X = '{a: 8'd224, b: 8'd1, default: 0}
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto result = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    ASSERT_TRUE(result.at(qualified_identifier("X")).is_int_array());
    auto elements = result.at(qualified_identifier("X")).get_int_array().elements();
    ASSERT_GE(elements.size(), 2u);
    EXPECT_EQ(elements[0], 224);
    EXPECT_EQ(elements[1], 1);
}

// a type parameter without a default is still the type of the parameters declared with it, the type an instance
// overrides it with has to reach them
TEST(type_parameter_extraction, value_typed_by_type_parameter_without_default_nested_struct_literal) {
    auto test_pattern = R"(
        module child #(
            parameter type T,
            parameter T X = '{c: '{l: 8'd14, default: 0}, b: 1}
        )();
        endmodule

        module parent ();
            typedef struct { struct packed { logic [7:0] l; logic [7:0] m; } c; logic [7:0] b; } s_t;
            child #(.T(s_t)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto x = ast_v2->get_dependencies()[0]->find_value_parameter("X");
    ASSERT_NE(x, nullptr);
    // c = {l: 14, m: 0} packs to 0x0E00, b = 1
    auto dump = x->dump();
    ASSERT_EQ(dump["type"], "array_parameter");
    auto &values = dump["value"][0][0];
    ASSERT_EQ(values.size(), 2u);
    EXPECT_EQ(values[0]["value"], 3584);
    EXPECT_EQ(values[1]["value"], 1);
}

// a keyed struct literal for a parameter declared with a type parameter is put in the member order of the type the
// instance overrides it with, the keys are not dropped
TEST(type_parameter_extraction, value_typed_by_type_parameter_keyed_literal_member_order) {
    auto test_pattern = R"(
        module child #(
            parameter type T,
            parameter T X = '{t: 1, default: 0}
        )();
        endmodule

        module parent ();
            typedef struct { logic [7:0] a; logic [7:0] b; logic [7:0] t; } s_t;
            child #(.T(s_t)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto x = ast_v2->get_dependencies()[0]->find_value_parameter("X");
    ASSERT_NE(x, nullptr);
    // a = 0, b = 0, t = 1
    auto dump = x->dump();
    ASSERT_EQ(dump["type"], "array_parameter");
    auto &values = dump["value"][0][0];
    ASSERT_EQ(values.size(), 3u);
    EXPECT_EQ(values[0]["value"], 0);
    EXPECT_EQ(values[1]["value"], 0);
    EXPECT_EQ(values[2]["value"], 1);
}

// `default:` fills every element of an array member, not one value for the whole member
TEST(type_parameter_extraction, value_typed_by_type_parameter_keyed_literal_array_member_fill) {
    auto test_pattern = R"(
        module child #(
            parameter type T,
            parameter T X = '{t: 1, default: 0}
        )();
        endmodule

        module parent ();
            typedef struct { logic [7:0] a; logic [7:0] b; logic [7:0] t; logic [7:0] d [3]; } s_t;
            child #(.T(s_t)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto x = ast_v2->get_dependencies()[0]->find_value_parameter("X");
    ASSERT_NE(x, nullptr);
    // a = 0, b = 0, t = 1, d = {0, 0, 0}
    auto dump = x->dump();
    ASSERT_EQ(dump["type"], "array_parameter");
    auto &values = dump["value"][0][0];
    ASSERT_EQ(values.size(), 6u);
    EXPECT_EQ(values[0]["value"], 0);
    EXPECT_EQ(values[1]["value"], 0);
    EXPECT_EQ(values[2]["value"], 1);
    EXPECT_EQ(values[3]["value"], 0);
    EXPECT_EQ(values[4]["value"], 0);
    EXPECT_EQ(values[5]["value"], 0);
}

// a struct literal that is only a default fills every member of the struct the instance overrides the type with,
// array members element by element
TEST(type_parameter_extraction, value_typed_by_type_parameter_default_only_literal) {
    auto test_pattern = R"(
        module child #(
            parameter type T,
            parameter T X = '{default: 0}
        )();
        endmodule

        module parent ();
            typedef struct { logic [7:0] a; logic [7:0] b; logic [7:0] t; logic [7:0] d [3]; } s_t;
            child #(.T(s_t)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto x = ast_v2->get_dependencies()[0]->find_value_parameter("X");
    ASSERT_NE(x, nullptr);
    // a, b, t and the three elements of d
    auto dump = x->dump();
    ASSERT_EQ(dump["type"], "array_parameter");
    EXPECT_EQ(dump["value"][0][0].size(), 6u);
}

// the width of a struct counts members whose type is a packed struct from a package
TEST(type_parameter_extraction, bits_of_struct_with_package_struct_members) {
    auto test_pattern = R"(
        package pk;
            typedef struct packed { logic [15:0] low; logic [15:0] high; } pair_t;
            typedef struct packed { pair_t slow; pair_t fast; } comparators_t;
        endpackage

        module child #(
            parameter type T,
            parameter WORDS = $bits(T) / 32
        )();
        endmodule

        module parent ();
            typedef struct {
                pk::comparators_t comparators;
                pk::pair_t calibration [4];
                reg [31:0] tap_data;
            } s_t;
            child #(.T(s_t)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto words = ast_v2->get_dependencies()[0]->find_value_parameter("WORDS");
    ASSERT_NE(words, nullptr);
    // comparators 64 bits, calibration 4 x 32, tap_data 32: 224 bits
    EXPECT_EQ(words->get_numeric_value().value().get_value(), 7);
}

// a literal for a package struct member keeps the full width of the member
TEST(type_parameter_extraction, value_typed_by_type_parameter_package_struct_member_literal) {
    auto test_pattern = R"(
        package pk;
            typedef struct packed { logic [15:0] low; logic [15:0] high; } pair_t;
            typedef struct packed { pair_t slow; pair_t fast; } comparators_t;
        endpackage

        module child #(
            parameter type T,
            parameter T X = '{comparators: '{slow: '{low: 16'h7fff, high: 16'h8000}, default: 0}, default: 0}
        )();
        endmodule

        module parent ();
            typedef struct { pk::comparators_t comparators; reg [31:0] tap_data; } s_t;
            child #(.T(s_t)) inst();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"parent"}))[0];

    auto x = ast_v2->get_dependencies()[0]->find_value_parameter("X");
    ASSERT_NE(x, nullptr);
    auto dump = x->dump();
    ASSERT_EQ(dump["type"], "array_parameter");
    auto &values = dump["value"][0][0];
    ASSERT_EQ(values.size(), 2u);
    // comparators is 64 bits: slow = {low = 0x7fff, high = 0x8000} in the upper half (low is declared first, so it is the most significant)
    EXPECT_EQ(values[0]["value"], 0x7fff800000000000);
    EXPECT_EQ(values[1]["value"], 0);
}
