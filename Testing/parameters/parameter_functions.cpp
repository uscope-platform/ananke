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


#include <gtest/gtest.h>

#include "frontend/analysis/system_verilog/sv_analyzer.hpp"
#include "data_model/HDL/statement/hdl_statements.hpp"
#include "frontend/analysis/system_verilog/type_engine.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "analysis/parameter_solver.hpp"
#include "analysis/package_solver.hpp"
#include "data_model/HDL/parameters/components/Replication.hpp"
#include "data_model/HDL/parameters/components/Concatenation.hpp"
#include "data_model/HDL/parameters/components/Cast.hpp"
#include "data_model/HDL/parameters/components/HDL_function_call.hpp"
#include "data_model/HDL/parameters/components/Ternary.hpp"
#include "data_model/HDL/parameters/components/Expression_v2.hpp"
#include "data_model/HDL/parameters/components/token/Identifier_token.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"
#include "data_model/HDL/statement/hdl_assignment_statement.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/HDL_definitions.hpp"
#include "frontend/analysis/vhdl/vhdl_analyzer.hpp"

using namespace std::string_literals;

TEST(parameter_extraction, simple_function_parameter) {
    auto test_pattern = R"(


        module test_mod #(
        )();
            localparam ADDR_WIDTH = 31;
            function logic [ADDR_WIDTH-1:0] CTRL_ADDR_CALC();
                CTRL_ADDR_CALC = 100;
            endfunction

            parameter [ADDR_WIDTH-1:0] TEST_PARAM = CTRL_ADDR_CALC();
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");
    auto param_type = HDL_simple_type();
    Expression_v2 e;
    e.set_lhs(std::make_shared<Identifier_token>(qualified_identifier("ADDR_WIDTH")));
    e.set_rhs(std::make_shared<Numeric_token>("1"));
    e.set_operation(Expression_v2::subtract);
    param_type.add_dimension({
         std::make_shared<Expression_v2>(e),
        std::make_shared<Numeric_token>("0"),
        true
    });
    p.set_type(std::make_shared<HDL_simple_type>(param_type));
    p.set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("CTRL_ADDR_CALC")));
    HDL_function_call call("CTRL_ADDR_CALC");
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    ASSERT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), 100}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_in_function) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            function [15:0] get_axis_metadata (input [4:0] size,input is_signed, input is_float);
              begin
                get_axis_metadata = { 10'h0, is_float, is_signed, 1'b1};
              end
            endfunction

            parameter integer TEST_PARAM = get_axis_metadata(11, 1'b1, 1'b0);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");
    p.set_type(Type_engine::create_primitive_type("integer"));
    p.set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("CTRL_ADDR_CALC")));
    HDL_function_call call("get_axis_metadata");
    call.add_argument(std::make_shared<Numeric_token>("11"));
    call.add_argument(std::make_shared<Numeric_token>("1'b1"));
    call.add_argument(std::make_shared<Numeric_token>("1'b0"));
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    EXPECT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), 3}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, replication_in_function) {
    auto test_pattern = R"(


        module test_mod #(
        )();
            function [15:0] get_axis_metadata (input [4:0] size,input is_signed, input is_float);
              begin
                get_axis_metadata = {4{1'b1}};
              end
            endfunction

            parameter integer TEST_PARAM = get_axis_metadata(11, 1'b1, 1'b0);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");
    p.set_type(Type_engine::create_primitive_type("integer"));
    p.set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("CTRL_ADDR_CALC")));
    HDL_function_call call("get_axis_metadata");
    call.add_argument(std::make_shared<Numeric_token>("11"));
    call.add_argument(std::make_shared<Numeric_token>("1'b1"));
    call.add_argument(std::make_shared<Numeric_token>("1'b0"));
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    EXPECT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), 15}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, cast_in_concat_in_function) {
    auto test_pattern = R"(


        module test_mod #(
        )();
            function [15:0] get_axis_metadata (input [4:0] size,input is_signed, input is_float);
              begin
                get_axis_metadata = { 10'h0, is_float, is_signed, 4'(size - 8)};
              end
            endfunction

            parameter integer TEST_PARAM = get_axis_metadata(11, 1'b1, 1'b0);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");
    p.set_type(Type_engine::create_primitive_type("integer"));
    p.set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("CTRL_ADDR_CALC")));
    HDL_function_call call("get_axis_metadata");
    call.add_argument(std::make_shared<Numeric_token>("11"));
    call.add_argument(std::make_shared<Numeric_token>("1'b1"));
    call.add_argument(std::make_shared<Numeric_token>("1'b0"));
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    EXPECT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), 19}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, function_with_parameters) {
    auto test_pattern = R"(


        module test_mod #(
        )();

            function logic [ADDR_WIDTH-1:0] CTRL_ADDR_CALC(int i, reg [5:0] b [1:0]);
            endfunction

        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto func = resource.get_functions()["CTRL_ADDR_CALC"];



    hdl_function_statement f;
    f.set_language(hdl_language::system_verilog);
    f.set_name("CTRL_ADDR_CALC");
    auto return_left = std::make_shared<Expression_v2>();
    return_left->set_lhs(std::make_shared<Identifier_token>(qualified_identifier("ADDR_WIDTH")));
    return_left->set_operation(Expression_v2::subtract);
    return_left->set_rhs(std::make_shared<Numeric_token>("1"));
    auto return_type = Type_engine::create_primitive_type("logic");
    return_type->as<HDL_simple_type>().set_packed_dimensions({{return_left, std::make_shared<Numeric_token>("0"), true}});
    f.set_return_type(return_type);
    auto b_type = Type_engine::create_primitive_type("reg");
    b_type->as<HDL_simple_type>().set_packed_dimensions({{std::make_shared<Numeric_token>("5"), std::make_shared<Numeric_token>("0"), true}});
    b_type->as<HDL_simple_type>().set_unpacked_dimensions({{std::make_shared<Numeric_token>("1"), std::make_shared<Numeric_token>("0"), false}});
    f.add_argument("i", Type_engine::create_primitive_type("int"));
    f.add_argument("b", b_type);

    ASSERT_EQ(f,  func);

}



TEST(parameter_extraction, loop_function_parameter) {
    auto test_pattern = R"(


        module test_mod #(
        )();
            typedef logic [31:0] ctrl_addr_init_t [2:0];
                function ctrl_addr_init_t CTRL_ADDR_CALC();
                    for(int i = 0; i<3; i++)begin
                        CTRL_ADDR_CALC[i] = 100*i;
                    end
                endfunction

            parameter logic [31:0] TEST_PARAM [2:0] = CTRL_ADDR_CALC();
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");
    auto param_type = HDL_simple_type();

    param_type.add_dimension({
         std::make_shared<Numeric_token>("31"),
        std::make_shared<Numeric_token>("0"),
        true
    });
    param_type.add_dimension({
         std::make_shared<Numeric_token>("2"),
        std::make_shared<Numeric_token>("0"),
        false
    });
    p.set_type(std::make_shared<HDL_simple_type>(param_type));
    p.set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("CTRL_ADDR_CALC")));
    HDL_function_call call("CTRL_ADDR_CALC");
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    ASSERT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    auto av = array_value<hdl_integer>::from_list({0, 100, 200});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), av}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, parametric_loop_function_parameter) {
    auto test_pattern = R"(

        module test_mod #(
            parameter N_CHAINS = 3,
            parameter OFFSET = 100
        )();

            typedef logic [31:0] ctrl_addr_init_t [2:0];
            function ctrl_addr_init_t CTRL_ADDR_CALC();
                for(int i = 0; i<N_CHAINS; i++)begin
                    CTRL_ADDR_CALC[i] = OFFSET*i;
                end
            endfunction

        parameter logic [31:0] TEST_PARAM [2:0] = CTRL_ADDR_CALC();
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");
    p.set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("CTRL_ADDR_CALC")));
    HDL_function_call call("CTRL_ADDR_CALC");

    auto param_type = HDL_simple_type();
    param_type.add_dimension({
         std::make_shared<Numeric_token>("31"),
        std::make_shared<Numeric_token>("0"),
        true
    });
    param_type.add_dimension({
        std::make_shared<Numeric_token>("2"),
       std::make_shared<Numeric_token>("0"),
       false
   });
    p.set_type(std::make_shared<HDL_simple_type>(param_type));
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    ASSERT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    auto av = array_value<hdl_integer>::from_list({0, 100, 200});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), av}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, function_with_arguments) {
    auto test_pattern = R"(
        module test_mod #(
        )();

            function logic [31:0] add(integer a, integer b);
                add = a + b;
            endfunction

          parameter [31:0] TEST_PARAM = add(5, 7);

        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : resource->get_parameter_statements())
        if (d->get_name() == "TEST_PARAM") param = d;
    ASSERT_NE(param, nullptr);

    HDL_parameter p;
    p.set_name("TEST_PARAM");

    HDL_function_call call("add");
    call.add_argument(std::make_shared<Numeric_token>("5"));
    call.add_argument(std::make_shared<Numeric_token>("7"));
    Expression_v2 e;
    e.set_lhs(std::make_shared<Numeric_token>(5, 3));
    e.set_rhs(std::make_shared<Numeric_token>(7, 3));
    e.set_operation(Expression_v2::add);
    auto param_type = HDL_simple_type();
    param_type.add_dimension({
        std::make_shared<Numeric_token>("31"),
       std::make_shared<Numeric_token>("0"),
       true
   });
    p.set_type(std::make_shared<HDL_simple_type>(param_type));
    p.set_raw_value(std::make_shared<HDL_function_call>(call));

    ASSERT_EQ(p, *param);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});


    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), 12}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_with_variables) {
    auto test_pattern = R"(
        module test_mod #(
        )();

            function integer compute();
                int tmp;
                tmp = 42;
                compute = tmp;
            endfunction

            parameter integer TEST_PARAM = compute();
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    auto functions = resource->get_functions();

    EXPECT_EQ(functions.size(), 1);
    EXPECT_TRUE(functions.contains("compute"));
    auto result = functions["compute"];

    hdl_function_statement check_f;
    check_f.set_language(hdl_language::system_verilog);
    check_f.set_name("compute");
    check_f.set_return_type(Type_engine::create_primitive_type("integer"));

    auto lv = std::make_shared<HDL_parameter>("tmp");
    lv->set_type(Type_engine::create_primitive_type("int"));
    check_f.add_local_variable(lv);

    auto s1 = std::make_shared<hdl_assignment_statement>();
    s1->set_target("tmp");
    s1->set_value(std::make_shared<Numeric_token>("42"));
    check_f.add_statement(s1);

    auto s2 = std::make_shared<hdl_assignment_statement>();
    s2->set_target("compute");
    s2->set_value(std::make_shared<Identifier_token>(qualified_identifier("tmp")));
    check_f.add_statement(s2);

    EXPECT_EQ(check_f, result);


    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    EXPECT_EQ(defaults[sid], 42);

}

TEST(parameter_extraction, concat_size_mixup_in_function) {
    auto test_pattern = R"(

        module test_mod #(
        )();
           function [15:0] get_axis_metadata ();
            reg [3:0] biased_size;
            begin
                biased_size = 10;
                get_axis_metadata = { 10'h1, biased_size};
            end
            endfunction
            localparam TEST_PARAM = get_axis_metadata();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);


    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    EXPECT_EQ(defaults[sid], 26);

}

TEST(parameter_extraction, top_level_function_simple) {
    auto test_pattern = R"(
        function integer calc();
            calc = 77;
        endfunction

        module test_mod #(
        )();
            localparam TEST_PARAM = calc();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[1]);
    auto functions = resource->get_functions();

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    EXPECT_EQ(defaults[sid], 77);
}


TEST(parameter_extraction, top_level_function_with_args) {
    auto test_pattern = R"(
        function integer add(input integer a, input integer b);
            add = a + b;
        endfunction

        module test_mod #(
        )();
            localparam TEST_PARAM = add(5, 7);
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[1]);

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    EXPECT_EQ(defaults[sid], 12);
}


TEST(parameter_extraction, conditional_in_function) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            parameter CONDITION = 1;

            function integer compute();
                if(CONDITION ==2)begin
                    compute = 32;
                end else begin
                    compute = 47;
                end
            endfunction


            localparam TEST_PARAM = compute();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    EXPECT_EQ(defaults[sid], 47);
}

TEST(parameter_extraction, struct_returning_function) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            typedef struct {
                logic [31:0] base;
                logic [31:0] size;
            } addr_range_t;

            function addr_range_t compute_addr();
                compute_addr.base = 32'h1000;
                compute_addr.size = 32'h400;
            endfunction

            parameter addr_range_t TEST_PARAM = compute_addr();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    auto av = array_value<hdl_integer>::from_list({0x1000, 0x400});

    std::map<qualified_identifier, resolved_parameter> check_defaults = {
        {qualified_identifier("TEST_PARAM"), av}
    };
    for (const auto& [name, value] : check_defaults) {
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, packed_struct_returning_function) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            typedef struct packed {
                logic [15:0] base;
                logic [15:0] size;
            } addr_range_t;

            function addr_range_t compute_addr();
                compute_addr.base = 16'hCAFE;
                compute_addr.size = 16'hBEBE;
            endfunction

            parameter logic [31:0] TEST_PARAM = compute_addr();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});


    std::map<qualified_identifier, resolved_parameter> check_defaults = {
        {qualified_identifier("TEST_PARAM"), hdl_integer(0xCAFEBEBE)}
    };
    for (const auto& [name, value] : check_defaults) {
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, packed_struct_returning_function_reverse_order) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            typedef struct packed {
                logic [15:0] base;
                logic [15:0] size;
            } addr_range_t;

            function addr_range_t compute_addr();
                compute_addr.size = 16'hBEBE;
                compute_addr.base = 16'hCAFE;
            endfunction

            parameter logic [31:0] TEST_PARAM = compute_addr();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});


    std::map<qualified_identifier, resolved_parameter> check_defaults = {
        {qualified_identifier("TEST_PARAM"), hdl_integer(0xCAFEBEBE)}
    };
    for (const auto& [name, value] : check_defaults) {
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, packed_struct_returning_computed_fields) {
    // Struct fields copied from another struct carry minimal (unset) widths,
    // so packing must use the declared member widths: a=3, b=5 in 16-bit
    // fields packs as 3*65536 + 5. (Member layout follows the SV packed
    // convention, member[0] most significant, matching struct literals and
    // extract_struct_fields.)
    auto test_pattern = R"(
        module test_mod #(
        )();
            typedef struct packed {
                logic [15:0] a;
                logic [15:0] b;
            } pair_t;

            localparam pair_t U = '{16'd3, 16'd5};

            function pair_t build();
                build.a = U.a;
                build.b = U.b;
            endfunction

            parameter pair_t P = build();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);

    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("P");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 196613);
}

TEST(parameter_extraction, concat_and_assignment_in_function) {
    auto test_pattern = R"(

        module test_mod #(
        )();
           function [15:0] get_axis_metadata (input [4:0] size,input is_signed, input is_float);
            reg [3:0] biased_size;
            begin
                biased_size = size -8;
                get_axis_metadata = { 10'h0, is_float, is_signed, biased_size};
            end
            endfunction
            localparam TEST_PARAM = get_axis_metadata(18, 1, 0);
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);


    parameter_solver::propagate_functions(resource, d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    EXPECT_EQ(defaults[sid], 26);

}

TEST(parameter_extraction, return_statement_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer compute(input integer a);
                return a + 1;
            endfunction

            parameter integer TEST_PARAM = compute(41);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier tcid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(tcid));
    EXPECT_EQ(defaults[tcid], 42);
}

TEST(parameter_extraction, case_statement_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            parameter integer SEL_M = 1;
            parameter integer SEL_D = 5;
            function integer compute_m();
                case (SEL_M)
                    0, 1: compute_m = 10;
                    2: compute_m = 20;
                    default: compute_m = 30;
                endcase
            endfunction
            function integer compute_d();
                case (SEL_D)
                    0, 1: compute_d = 10;
                    2: compute_d = 20;
                    default: compute_d = 30;
                endcase
            endfunction

            parameter integer P_M = compute_m();
            parameter integer P_D = compute_d();
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier mid = qualified_identifier("P_M");
    ASSERT_TRUE(defaults.contains(mid));
    EXPECT_EQ(defaults[mid], 10);
    qualified_identifier did = qualified_identifier("P_D");
    ASSERT_TRUE(defaults.contains(did));
    EXPECT_EQ(defaults[did], 30);
}

TEST(parameter_extraction, initialized_local_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer compute(input integer a);
                int t = a + 10;
                compute = t;
            endfunction

            parameter integer TEST_PARAM = compute(5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 15);
}

TEST(parameter_extraction, nested_call_function_parameter) {
    // Repro for KNOWN_ISSUES.md #11: a user call nested inside another
    // function's body parses but never receives its definition (single-pass
    // propagation), so it evaluates to 0. No name shadowing involved.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer helper(input integer x);
                helper = x + 1;
            endfunction
            function integer compute(input integer a);
                compute = helper(a) * 10;
            endfunction

            parameter integer TEST_PARAM = compute(1);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 20);
}

TEST(parameter_extraction, streaming_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            parameter [7:0] SRC = 8'hAB;
            function logic [7:0] compute();
                compute = {<<{SRC}};
            endfunction
            function logic [7:0] compute_arg(input logic [7:0] a);
                compute_arg = {<<{a}};
            endfunction

            parameter logic [7:0] P_SRC = compute();
            parameter logic [7:0] P_ARG = compute_arg(8'hAB);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("P_SRC");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 0xD5);
    qualified_identifier aid = qualified_identifier("P_ARG");
    ASSERT_TRUE(defaults.contains(aid));
    EXPECT_EQ(defaults[aid], 0xD5);
}

TEST(parameter_extraction, anonymous_struct_local_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            typedef struct packed {
                logic [7:0] hi;
                logic [7:0] lo;
            } pair_t;
            localparam pair_t U = '{8'hCA, 8'hFE};
            function logic [15:0] compute();
                struct packed { logic [7:0] hi; logic [7:0] lo; } tmp;
                tmp = U;
                compute = tmp;
            endfunction

            parameter logic [15:0] TEST_PARAM = compute();
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 0xCAFE);
}

TEST(parameter_extraction, anonymous_enum_member_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer compute(input integer a);
                enum {IDLE, RUN, DONE} state;
                state = RUN;
                compute = state;
            endfunction

            parameter integer TEST_PARAM = compute(0);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 1);
}

TEST(parameter_extraction, anonymous_enum_local_function_parameter) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer compute(input integer a);
                enum {IDLE, RUN, DONE} state;
                state = DONE;
                compute = state + a;
            endfunction

            parameter integer TEST_PARAM = compute(40);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 42);
}

namespace {
// Print-snapshot of a function's body statements. Used to prove the shared
// definition is never mutated by solving (any pointer reseat in an
// expression changes its print).
std::string snapshot_function_body(const std::shared_ptr<hdl_resource_statement> &resource, const std::string &fname) {
    auto def = resource->get_function_shared(fname);
    if (!def) return "<missing>";
    std::string s;
    for (const auto &stmt : def->get_body()) {
        if (stmt) {
            s += stmt->print();
            s += "\n";
        }
    }
    return s;
}
std::string snapshot_function_body(const std::shared_ptr<hdl_package_statement> &resource, const std::string &fname) {
    auto def = resource->get_function_shared(fname);
    if (!def) return "<missing>";
    std::string s;
    for (const auto &stmt : def->get_body()) {
        if (stmt) {
            s += stmt->print();
            s += "\n";
        }
    }
    return s;
}
}

TEST(parameter_extraction, function_multi_site_no_cross_contamination) {
    // KNOWN_ISSUES.md item 1 repro: two call sites of the same function with
    // different actuals must not corrupt each other, in either solve order,
    // and the shared definition must come out identical to how it went in.
    // The old clone+substitute design solved Z as 1 (stuck always-true).
    const char *pattern_yz = R"(
        module test_mod #(
        )();
            function integer compute2(input integer a);
                bit f = (a == 32) ? 1'b1 : 1'b0;
                compute2 = f;
            endfunction
            parameter integer Y = compute2(32);
            parameter integer Z = compute2(64);
        endmodule
    )";
    const char *pattern_zy = R"(
        module test_mod #(
        )();
            function integer compute2(input integer a);
                bit f = (a == 32) ? 1'b1 : 1'b0;
                compute2 = f;
            endfunction
            parameter integer Z = compute2(64);
            parameter integer Y = compute2(32);
        endmodule
    )";
    for (const char *pattern : {pattern_yz, pattern_zy}) {
        sv_analyzer analyzer;
        auto resource = std::static_pointer_cast<hdl_resource_statement>(
            analyzer.analyze("", pattern).value().get_content()[0]);

        const std::string before = snapshot_function_body(resource, "compute2");
        ASSERT_NE(before, "<missing>");

        parameter_solver::propagate_functions(resource, nullptr);
        auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

        EXPECT_EQ(defaults[qualified_identifier("Y")], 1);
        EXPECT_EQ(defaults[qualified_identifier("Z")], 0);
        EXPECT_EQ(snapshot_function_body(resource, "compute2"), before);
    }
}

TEST(parameter_extraction, function_nested_call_solves) {
    // Depth-2 nesting through the shared link: the nested call links during
    // the solver fixpoint cascade, binds in the chained caller context, and
    // neither definition is mutated.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer helper(input integer x);
                helper = x * 2;
            endfunction
            function integer compute(input integer a);
                compute = helper(a) + 1;
            endfunction
            parameter integer TEST_PARAM = compute(5);
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    const std::string helper_before = snapshot_function_body(resource, "helper");
    const std::string compute_before = snapshot_function_body(resource, "compute");
    ASSERT_NE(helper_before, "<missing>");
    ASSERT_NE(compute_before, "<missing>");

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("TEST_PARAM");
    ASSERT_TRUE(defaults.contains(sid));
    EXPECT_EQ(defaults[sid], 11);
    EXPECT_EQ(snapshot_function_body(resource, "helper"), helper_before);
    EXPECT_EQ(snapshot_function_body(resource, "compute"), compute_before);
}

TEST(parameter_extraction, function_call_sites_stable_across_solves) {
    // Reverse direction of KNOWN_ISSUES.md item 1: solving must never mutate
    // the caller's own trees (the old grafting aliased caller nodes into
    // bodies, letting later passes mutate call sites). Solving the same
    // resource twice must print identical call sites and solve identical
    // values.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer compute2(input integer a);
                bit f = (a == 32) ? 1'b1 : 1'b0;
                compute2 = f;
            endfunction
            parameter integer Y = compute2(32);
            parameter integer Z = compute2(64);
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    auto call_stmts = resource->get_parameter_statements();
    auto call_print = [&](const std::string &name) {
        for (const auto &d : call_stmts)
            if (d->get_name() == name) return d->get_expression()->print();
        return std::string{};
    };
    const std::string y_before = call_print("Y");
    const std::string z_before = call_print("Z");
    ASSERT_EQ(y_before, "compute2(32)");
    ASSERT_EQ(z_before, "compute2(64)");

    parameter_solver::propagate_functions(resource, nullptr);
    auto first = parameter_solver::process_parameters(resource->get_parameter_statements(), {});
    ASSERT_EQ(first[qualified_identifier("Y")], 1);
    ASSERT_EQ(first[qualified_identifier("Z")], 0);

    EXPECT_EQ(call_print("Y"), y_before);
    EXPECT_EQ(call_print("Z"), z_before);

    auto second = parameter_solver::process_parameters(resource->get_parameter_statements(), {});
    EXPECT_EQ(second[qualified_identifier("Y")], 1);
    EXPECT_EQ(second[qualified_identifier("Z")], 0);
    EXPECT_EQ(call_print("Y"), y_before);
    EXPECT_EQ(call_print("Z"), z_before);
}

TEST(parameter_extraction, function_formal_shadows_caller_name) {
    // A formal must hide a same-named caller parameter inside the body:
    // Y must be 1 (the bound actual), not 100 (the leaked caller value).
    // Actuals themselves still evaluate in the caller context (see the
    // mixed test below: a comes from the caller, b is caller-visible).
    auto test_pattern = R"(
        module test_mod #(
        )();
            parameter integer a = 100;
            function integer f(input integer a);
                f = a;
            endfunction
            parameter integer Y = f(1);
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    ASSERT_TRUE(defaults.contains(qualified_identifier("Y")));
    EXPECT_EQ(defaults[qualified_identifier("Y")], 1);
}

TEST(parameter_extraction, function_actuals_evaluate_in_caller_context) {
    // Companion to the shadowing test: non-formal names stay visible from
    // the caller context, and actuals are evaluated there before binding.
    auto test_pattern = R"(
        module test_mod #(
        )();
            parameter integer b = 5;
            function integer f(input integer a);
                f = a + b;
            endfunction
            parameter integer Y = f(b);
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    ASSERT_TRUE(defaults.contains(qualified_identifier("Y")));
    EXPECT_EQ(defaults[qualified_identifier("Y")], 10);
}

TEST(parameter_extraction, function_return_struct_read_leaks_into_dependencies) {
    // Repro for the CVA6 build_config issue: intra-function reads of the
    // return struct under construction (cfg.FETCH_WIDTH) leak into the
    // call's dependencies. They are bound inside the body, so no FETCH_WIDTH
    // entry should survive dependency filtering (the sorter leaf-matches it
    // against any same-named parameter).
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] XLEN;
                logic [31:0] FETCH_WIDTH;
            } my_cfg_t;
        endpackage

        package build_pkg;
            function integer build_config(config_pkg::my_cfg_t CVA6Cfg);
                config_pkg::my_cfg_t cfg;
                cfg.XLEN = CVA6Cfg.XLEN;
                cfg.FETCH_WIDTH = CVA6Cfg.XLEN;
                build_config = cfg.FETCH_WIDTH;
            endfunction
        endpackage

        module test_mod #(
            parameter integer RESULT = build_pkg::build_config(0)
        )();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto mod = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[2]);
    parameter_solver::propagate_functions(mod, d_store);

    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : mod->get_parameter_statements())
        if (d->get_name() == "RESULT") param = d;
    ASSERT_NE(param, nullptr);
    auto call = std::dynamic_pointer_cast<HDL_function_call>(param->get_expression());
    ASSERT_TRUE(call);
    ASSERT_TRUE(call->get_linked_definition());

    const auto deps = param->get_dependencies();
    EXPECT_TRUE(deps.functions.contains(qualified_identifier("build_pkg", "build_config")));
    for (const auto &d : deps.data) {
        EXPECT_NE(d.get_name(), "FETCH_WIDTH") << "leaked dep: " << d.print();
        if (!d.get_instance().empty()) {
            EXPECT_NE(d.get_instance().front(), "CVA6Cfg") << "leaked dep: " << d.print();
            EXPECT_NE(d.get_instance().front(), "cfg") << "leaked dep: " << d.print();
        }
    }
}

TEST(parameter_extraction, function_struct_local_return_solves) {
    // End-to-end CVA6 shape: struct formal, struct-typed return-var local
    // built via cfg.FIELD assigns, field reads back, package-qualified
    // actual, `return cfg`. Asserts solved field values, definition
    // immutability, and dependency cleanliness together.
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] XLEN;
                logic [31:0] FETCH_WIDTH;
            } my_cfg_t;
            parameter my_cfg_t user_cfg = '{32'd32, 32'd2};
        endpackage

        package build_pkg;
            function config_pkg::my_cfg_t build_config(config_pkg::my_cfg_t CVA6Cfg);
                config_pkg::my_cfg_t cfg;
                cfg.XLEN = CVA6Cfg.XLEN;
                cfg.FETCH_WIDTH = CVA6Cfg.XLEN + 32'd2;
                return cfg;
            endfunction
        endpackage

        module test_mod #(
            parameter config_pkg::my_cfg_t RESULT = build_pkg::build_config(config_pkg::user_cfg)
        )();
        endmodule
    )";

    sv_analyzer analyzer;
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    auto file = analyzer.analyze("", test_pattern).value();
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[2]);

    const std::string def_before = snapshot_function_body(
        std::static_pointer_cast<hdl_package_statement>(resources[1]), "build_config");
    ASSERT_NE(def_before, "<missing>");

    auto pkg_defaults = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    // Seed exactly as package_solver::retrieve exports: instance-preserving
    // canonical form plus the flat legacy alias for bare pkg::FIELD reads.
    std::map<qualified_identifier, resolved_parameter> ctx;
    for (auto &[id, val] : pkg_defaults) {
        qualified_identifier qid(id.get_name());
        qid.set_package_prefix({"config_pkg"});
        const auto inst = id.get_instance();
        if (!inst.empty()) qid.set_instance_prefix(inst);
        ctx[qid] = val;
        if (!inst.empty()) {
            qualified_identifier flat("config_pkg", id.get_name());
            if (!ctx.contains(flat)) ctx[flat] = val;
        }
    }

    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);

    std::shared_ptr<HDL_parameter> param;
    for (const auto &d : mod->get_parameter_statements())
        if (d->get_name() == "RESULT") param = d;
    ASSERT_NE(param, nullptr);
    for (const auto &d : param->get_dependencies().data) {
        EXPECT_NE(d.get_name(), "FETCH_WIDTH") << "leaked dep: " << d.print();
        if (!d.get_instance().empty()) {
            EXPECT_NE(d.get_instance().front(), "CVA6Cfg") << "leaked dep: " << d.print();
            EXPECT_NE(d.get_instance().front(), "cfg") << "leaked dep: " << d.print();
        }
    }

    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), ctx);
    qualified_identifier sid = qualified_identifier("RESULT");
    ASSERT_TRUE(solved.contains(sid));
    ASSERT_TRUE(solved.at(sid).is_integer());
    // SV packed layout: member[0] (XLEN=32) most significant, member[1]
    // (32+2=34) least significant — matching struct literals and
    // extract_struct_fields, so downstream XLEN reads come back correct.
    EXPECT_EQ(solved.at(sid).get_integer().get_value(), (32LL << 32) | 34);
    EXPECT_EQ(snapshot_function_body(
        std::static_pointer_cast<hdl_package_statement>(resources[1]), "build_config"), def_before);
}

TEST(parameter_extraction, struct_field_downstream_uses) {
    // Downstream uses of a function-produced struct: plain field read,
    // struct-field-driven size cast (CVA6Cfg.XLEN'(…) shape), and keyed
    // struct literal. Locks the ::-field, package-export, and re-key fixes.
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] XLEN;
                logic [31:0] FETCH_WIDTH;
            } my_cfg_t;
            parameter my_cfg_t user_cfg = '{32'd32, 32'd2};
        endpackage

        package build_pkg;
            function config_pkg::my_cfg_t build_config(config_pkg::my_cfg_t CVA6Cfg);
                config_pkg::my_cfg_t cfg;
                cfg.XLEN = CVA6Cfg.XLEN;
                cfg.FETCH_WIDTH = CVA6Cfg.XLEN + 32'd2;
                return cfg;
            endfunction
        endpackage

        module test_mod #(
            parameter config_pkg::my_cfg_t RESULT = build_pkg::build_config(config_pkg::user_cfg)
        )();
            parameter integer XL = RESULT.XLEN;
            parameter integer W = RESULT.XLEN'(1);
            parameter config_pkg::my_cfg_t K = '{XLEN: 32'd7, FETCH_WIDTH: 32'd9};
        endmodule
    )";

    sv_analyzer analyzer;
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    auto file = analyzer.analyze("", test_pattern).value();
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[2]);

    auto pkg_defaults = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    // Seed exactly as package_solver::retrieve exports: instance-preserving
    // canonical form plus the flat legacy alias for bare pkg::FIELD reads.
    std::map<qualified_identifier, resolved_parameter> ctx;
    for (auto &[id, val] : pkg_defaults) {
        qualified_identifier qid(id.get_name());
        qid.set_package_prefix({"config_pkg"});
        const auto inst = id.get_instance();
        if (!inst.empty()) qid.set_instance_prefix(inst);
        ctx[qid] = val;
        if (!inst.empty()) {
            qualified_identifier flat("config_pkg", id.get_name());
            if (!ctx.contains(flat)) ctx[flat] = val;
        }
    }

    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), ctx);

    EXPECT_EQ(solved.at(qualified_identifier("XL")).get_integer(), 32);
    EXPECT_EQ(solved.at(qualified_identifier("W")).get_integer(), 1);
}

TEST(parameter_extraction, interrupt_shaped_uses) {
    // Full CVA6 interrupt shape: package enum constant as cast content,
    // replication inside a keyed literal, and a local type whose dimensions
    // depend on a function-produced struct field. Package enum members are
    // seeded into ctx exactly as package_solver::retrieve exports them.
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] XLEN;
                logic [31:0] FETCH_WIDTH;
            } my_cfg_t;
            typedef enum logic [2:0] {IRQ_S = 3, IRQ_M = 5} irq_t;
            parameter my_cfg_t user_cfg = '{32'd32, 32'd2};
        endpackage

        package build_pkg;
            function config_pkg::my_cfg_t build_config(config_pkg::my_cfg_t CVA6Cfg);
                config_pkg::my_cfg_t cfg;
                cfg.XLEN = CVA6Cfg.XLEN;
                cfg.FETCH_WIDTH = CVA6Cfg.XLEN + 32'd2;
                return cfg;
            endfunction
        endpackage

        module test_mod #(
            parameter config_pkg::my_cfg_t RESULT = build_pkg::build_config(config_pkg::user_cfg)
        )();
            parameter integer XL2 = RESULT.XLEN;
            parameter integer Q = (5 << 1) | 3;
            localparam type itype_t = struct packed {
                logic [RESULT.XLEN-1:0] f0;
                logic [RESULT.XLEN-1:0] f1;
            };
            localparam itype_t I = '{
                f0: (RESULT.XLEN'(1) << (RESULT.XLEN - 1)) | RESULT.XLEN'(config_pkg::IRQ_S),
                f1: {2{2'b01}}
            };
        endmodule
    )";

    sv_analyzer analyzer;
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    auto file = analyzer.analyze("", test_pattern).value();
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[2]);

    auto pkg_defaults = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    std::map<qualified_identifier, resolved_parameter> ctx;
    for (auto &[id, val] : pkg_defaults) {
        qualified_identifier qid(id.get_name());
        qid.set_package_prefix({"config_pkg"});
        const auto inst = id.get_instance();
        if (!inst.empty()) qid.set_instance_prefix(inst);
        ctx[qid] = val;
        if (!inst.empty()) {
            qualified_identifier flat("config_pkg", id.get_name());
            if (!ctx.contains(flat)) ctx[flat] = val;
        }
    }
    ctx[qualified_identifier("config_pkg", "", "IRQ_S")] = 3;
    ctx[qualified_identifier("config_pkg", "", "IRQ_M")] = 5;

    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), ctx);

    ASSERT_TRUE(solved.contains(qualified_identifier("XL2")));
    EXPECT_EQ(solved.at(qualified_identifier("XL2")).get_integer(), 32);
    ASSERT_TRUE(solved.contains(qualified_identifier("Q")));
    EXPECT_EQ(solved.at(qualified_identifier("Q")).get_integer(), 11);
}


TEST(parameter_extraction, wide_struct_member_roundtrip) {
    // A >1024-bit packed struct must pack bit-exactly (shift/mask caps) and
    // its members must read back through package-qualified dotted selects
    // (::-branch + instance-preserving export). U == 7*2^1056 + 9.
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] A;
                logic [1023:0] W;
                logic [31:0] B;
            } wide_t;
            parameter wide_t U = '{32'd7, 1024'({64'd0}), 32'd9};
        endpackage
        module test_mod #(
        )();
            parameter integer A = config_pkg::U.A;
            parameter integer B = config_pkg::U.B;
        endmodule
    )";
    sv_analyzer analyzer;
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    auto file = analyzer.analyze("", test_pattern).value();
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[1]);
    auto pkg_defaults = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    std::map<qualified_identifier, resolved_parameter> ctx;
    for (auto &[id, val] : pkg_defaults) {
        qualified_identifier qid(id.get_name());
        qid.set_package_prefix({"config_pkg"});
        const auto inst = id.get_instance();
        if (!inst.empty()) qid.set_instance_prefix(inst);
        ctx[qid] = val;
        if (!inst.empty()) {
            qualified_identifier flat("config_pkg", id.get_name());
            if (!ctx.contains(flat)) ctx[flat] = val;
        }
    }
    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), ctx);
    EXPECT_EQ(solved.at(qualified_identifier("A")).get_integer(), 7);
    EXPECT_EQ(solved.at(qualified_identifier("B")).get_integer(), 9);
    EXPECT_EQ(pkg_defaults.at(qualified_identifier("U")).get_integer().to_wide().str(),
              "5404723255734155000562543590669331166637026017566661180489767098205613620666379654860392326011886106362569980812903150099672932287981240608478903959599188115885246162170274847226212898996934945635522360799061643523918351684466739236170667608429400994818383772226377055611930474497274466420380754701698470471015755415561");
}

TEST(parameter_extraction, huge_struct_member_roundtrip) {
    // Tens-of-kb packed struct (CVA6 shapes): members round-trip through the
    // package export and single-bit selects past bit 1023 resolve.
    // H == 0x80000007 * 2^40032 + 9, 40064 bits total.
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] A;
                logic [39999:0] W;
                logic [31:0] B;
            } huge_t;
            parameter huge_t H = '{32'h80000007, 40000'({64'd0}), 32'd9};
        endpackage
        module test_mod #(
        )();
            parameter integer A = config_pkg::H.A;
            parameter integer B = config_pkg::H.B;
            parameter integer TOPBIT = config_pkg::H[40063];
            parameter integer BOTBIT = config_pkg::H[0];
            parameter integer WBIT = config_pkg::H[32];
        endmodule
    )";
    sv_analyzer analyzer;
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    auto file = analyzer.analyze("", test_pattern).value();
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[1]);
    auto pkg_defaults = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    std::map<qualified_identifier, resolved_parameter> ctx;
    for (auto &[id, val] : pkg_defaults) {
        qualified_identifier qid(id.get_name());
        qid.set_package_prefix({"config_pkg"});
        const auto inst = id.get_instance();
        if (!inst.empty()) qid.set_instance_prefix(inst);
        ctx[qid] = val;
        if (!inst.empty()) {
            qualified_identifier flat("config_pkg", id.get_name());
            if (!ctx.contains(flat)) ctx[flat] = val;
        }
    }
    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), ctx);
    EXPECT_EQ(solved.at(qualified_identifier("A")).get_integer(), 0x80000007LL);
    EXPECT_EQ(solved.at(qualified_identifier("B")).get_integer(), 9);
    EXPECT_EQ(solved.at(qualified_identifier("TOPBIT")).get_integer(), 1);
    EXPECT_EQ(solved.at(qualified_identifier("BOTBIT")).get_integer(), 1);
    EXPECT_EQ(solved.at(qualified_identifier("WBIT")).get_integer(), 0);
}

TEST(parameter_extraction, package_localparam_struct_shapes) {
    // localparams in one package typed by another package's struct, with an
    // unsized cast, a cross-package enum member, replication, and a sized
    // cast of an expression. Keys are in member order (out-of-order keyed
    // literals assemble positionally — separate deferred work).
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] X;
                logic [31:0] Y;
            } pair_t;
            typedef enum logic [1:0] {E_ZERO = 0, E_ONE = 1} e_t;
        endpackage
        package user_pkg;
            localparam integer A = 5;
            localparam config_pkg::pair_t P = '{X: unsigned'(A), Y: config_pkg::E_ONE};
            localparam config_pkg::pair_t Q = '{X: 32'd7, Y: 32'd9};
            localparam integer R = {2{2'b01}};
            localparam integer S = 32'(A + 1);
        endpackage
        module test_mod #(
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto pkg = std::static_pointer_cast<hdl_package_statement>(resources[1]);
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    parameter_solver::propagate_types(pkg, d_store);
    std::map<qualified_identifier, resolved_parameter> pctx;
    pctx[qualified_identifier("config_pkg", "", "E_ZERO")] = 0;
    pctx[qualified_identifier("config_pkg", "", "E_ONE")] = 1;
    auto solved = parameter_solver::process_parameters(pkg->get_parameter_statements(), pctx);
    EXPECT_EQ(solved.at(qualified_identifier("A")).get_integer(), 5);
    EXPECT_EQ(solved.at(qualified_identifier("P")).get_integer(), (5LL << 32) | 1);
    EXPECT_EQ(solved.at(qualified_identifier("Q")).get_integer(), (7LL << 32) | 9);
    EXPECT_EQ(solved.at(qualified_identifier("R")).get_integer(), 5);
    EXPECT_EQ(solved.at(qualified_identifier("S")).get_integer(), 6);
}

TEST(parameter_extraction, cast_in_binary_inside_literal) {
    // A cast inside an enclosing binary expression inside a stacked consumer
    // (struct literal) must not fragment: stop_cast routes the completed
    // cast operand-first. Consumer-first routing solved f0 as 2 here.
    auto test_pattern = R"(
        package p;
            typedef struct packed { logic [31:0] f0; logic [31:0] f1; } s_t;
            parameter s_t V = '{f0: (8'(1) << 2), f1: 32'd5};
        endpackage
        module test_mod #(
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto solved = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("V")).get_integer(), (4LL << 32) | 5);
}

TEST(parameter_extraction, keyed_struct_literal_member_order) {
    // Keyed struct literals assemble by member name, not source position:
    // scrambled key order packs into member order, and unmentioned members
    // default to zero (partial literals).
    auto test_pattern = R"(
        package config_pkg;
            typedef struct packed {
                logic [31:0] A;
                logic [31:0] B;
                logic [31:0] C;
            } trio_t;
        endpackage
        package user_pkg;
            localparam config_pkg::trio_t T = '{
                C: 32'd3,
                A: 32'd1,
                B: 32'd2
            };
            localparam config_pkg::trio_t P = '{
                B: 32'd20
            };
        endpackage
        module test_mod #(
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto pkg = std::static_pointer_cast<hdl_package_statement>(resources[1]);
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    parameter_solver::propagate_types(pkg, d_store);
    auto solved = parameter_solver::process_parameters(pkg->get_parameter_statements(), {});
    auto field = [&](const std::string &root, const std::string &name) {
        qualified_identifier qid(name);
        qid.set_instance_prefix({root});
        return solved.at(qid).get_integer().get_value();
    };
    EXPECT_EQ(field("T", "A"), 1);
    EXPECT_EQ(field("T", "B"), 2);
    EXPECT_EQ(field("T", "C"), 3);
    EXPECT_EQ(solved.at(qualified_identifier("T")).get_integer().to_wide().str(), "18446744082299486211");
    EXPECT_EQ(field("P", "A"), 0);
    EXPECT_EQ(field("P", "B"), 20);
    EXPECT_EQ(field("P", "C"), 0);
}

TEST(parameter_extraction, ternary_unsized_cast_branches) {
    // Ternary branches inherit the container type so nested unsized casts
    // (unsigned'/bit') size as at top level instead of going missing.
    auto test_pattern = R"(
        package p;
            function integer pick(bit sel);
                integer r;
                r = sel ? unsigned'(2) : unsigned'(1);
                return r;
            endfunction
            function bit pickb(bit sel);
                bit r;
                r = sel ? bit'(1) : bit'(0);
                return r;
            endfunction
        endpackage
        module test_mod #(
            parameter integer V0 = p::pick(1'b0),
            parameter integer V1 = p::pick(1'b1),
            parameter bit W0 = p::pickb(1'b0),
            parameter bit W1 = p::pickb(1'b1)
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[1]);
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("V0")).get_integer(), 1);
    EXPECT_EQ(solved.at(qualified_identifier("V1")).get_integer(), 2);
    EXPECT_EQ(solved.at(qualified_identifier("W0")).get_integer(), 0);
    EXPECT_EQ(solved.at(qualified_identifier("W1")).get_integer(), 1);
}

TEST(parameter_extraction, cast_scalar_target_widths) {

    auto test_pattern = R"(
        package p;
            localparam integer A = shortint'(-5);
            localparam integer B = shortint'(70000);
            localparam longint C = longint'(1099511627776);
            localparam integer D = longint'(-1);
            localparam integer E = byte'(200);
            localparam integer F = byte'(-1);
            localparam integer G = int'(-1);
            localparam integer H = integer'(70000);
            localparam integer I = integer'(1099511627776);
            localparam integer J = bit'(0);
            localparam integer K = bit'(1);
            localparam integer L = bit'(5);
        endpackage
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto pkg = resources[0]->as<hdl_package_statement>();
    auto solved = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});
    // NOTE: compared in the int64 domain (get_value): hdl_integer operator==
    // is width-relative and would alias e.g. 200 and -56 at 8 bits.
    EXPECT_EQ(solved.at(qualified_identifier("A")).get_integer().get_value(), -5);
    EXPECT_EQ(solved.at(qualified_identifier("B")).get_integer().get_value(), 4464);
    EXPECT_EQ(solved.at(qualified_identifier("C")).get_integer().get_value(), 1099511627776LL);
    EXPECT_EQ(solved.at(qualified_identifier("D")).get_integer().get_value(), -1);
    EXPECT_EQ(solved.at(qualified_identifier("E")).get_integer().get_value(), -56);
    EXPECT_EQ(solved.at(qualified_identifier("F")).get_integer().get_value(), -1);
    EXPECT_EQ(solved.at(qualified_identifier("G")).get_integer().get_value(), -1);
    EXPECT_EQ(solved.at(qualified_identifier("H")).get_integer().get_value(), 70000);
    EXPECT_EQ(solved.at(qualified_identifier("I")).get_integer().get_value(), 0);
    EXPECT_EQ(solved.at(qualified_identifier("J")).get_integer().get_value(), 0);
    EXPECT_EQ(solved.at(qualified_identifier("K")).get_integer().get_value(), 1);
    EXPECT_EQ(solved.at(qualified_identifier("L")).get_integer().get_value(), 1);
}

TEST(parameter_extraction, function_struct_bit_cast_width) {
    // A bit' cast in a function body sizes to 1 bit, not to the call's
    // container: previously it inherited the whole struct width and blew up
    // the return pack (R.XLEN-style top members read back as 0).
    auto test_pattern = R"(
        package p;
            typedef struct packed {
                logic [31:0] X;
                bit F;
            } s_t;
            function s_t mk(bit b);
                s_t r;
                r.X = 32'd64;
                r.F = bit'(b);
                return r;
            endfunction
        endpackage
        module test_mod #(
            parameter p::s_t R = p::mk(1'b1)
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[1]);
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    parameter_solver::propagate_types(mod, d_store);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), {});
    auto field = [&](const std::string &name) {
        qualified_identifier qid(name);
        qid.set_instance_prefix({"R"});
        return solved.at(qid).get_integer().get_value();
    };
    EXPECT_EQ(field("X"), 64);
    EXPECT_EQ(field("F"), 1);
    EXPECT_EQ(solved.at(qualified_identifier("R")).get_integer().to_wide().str(), "129");
}

TEST(parameter_extraction, cast_size_single_operand) {
    // A cast size following a binary operator takes only the immediately
    // preceding operand (`A op X'(C)` sizes by X, not by `A op X`).
    auto test_pattern = R"(
        module test_mod #(
            parameter integer V = (8'(1) << 7) | 8'(3),
            parameter integer W = 1 + 8'(3)
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    auto mod = std::static_pointer_cast<hdl_resource_statement>(resources[0]);

    auto c1 = std::make_shared<Cast>();
    c1->set_size(std::make_shared<Numeric_token>("8"));
    c1->set_content(std::make_shared<Numeric_token>("1"));
    auto sh = std::make_shared<Expression_v2>();
    sh->set_lhs(c1);
    sh->set_operation(Expression_v2::expression_operator::logic_shift_left);
    sh->set_rhs(std::make_shared<Numeric_token>("7"));
    auto c2 = std::make_shared<Cast>();
    c2->set_size(std::make_shared<Numeric_token>("8"));
    c2->set_content(std::make_shared<Numeric_token>("3"));
    auto top_v = std::make_shared<Expression_v2>();
    top_v->set_lhs(sh);
    top_v->set_operation(Expression_v2::expression_operator::bitwise_or);
    top_v->set_rhs(c2);

    HDL_parameter check_v("V");
    check_v.set_type(Type_engine::create_primitive_type("integer"));
    check_v.set_raw_value(top_v);

    auto c3 = std::make_shared<Cast>();
    c3->set_size(std::make_shared<Numeric_token>("8"));
    c3->set_content(std::make_shared<Numeric_token>("3"));
    auto top_w = std::make_shared<Expression_v2>();
    top_w->set_lhs(std::make_shared<Numeric_token>("1"));
    top_w->set_operation(Expression_v2::expression_operator::add);
    top_w->set_rhs(c3);

    HDL_parameter check_w("W");
    check_w.set_type(Type_engine::create_primitive_type("integer"));
    check_w.set_raw_value(top_w);

    auto mod_decls = mod->get_parameter_statements();
    auto find_decl = [&](const std::string &name) {
        for (const auto &d : mod_decls)
            if (d->get_name() == name) return d;
        return std::shared_ptr<HDL_parameter>{};
    };
    EXPECT_EQ(check_v, *find_decl("V"));
    EXPECT_EQ(check_w, *find_decl("W"));

    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("V")).get_integer().get_value(), 131);
    EXPECT_EQ(solved.at(qualified_identifier("W")).get_integer().get_value(), 4);
}

TEST(parameter_extraction, package_function_owner_disambiguates) {
    // Two same-named packages where only one defines the called function:
    // the call must link to the defining package regardless of store order.
    auto test_pattern = R"(
        module test_mod #(
            parameter integer RESULT = test_pkg::buildit()
        )();
        endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});

    auto decoy = std::make_shared<hdl_package_statement>();
    decoy->set_name("test_pkg");
    auto other = std::make_shared<HDL_parameter>("OTHER");
    other->set_type(Type_engine::create_primitive_type("integer"));
    decoy->add_statement(other);

    auto real = std::make_shared<hdl_package_statement>();
    real->set_name("test_pkg");
    hdl_function_statement func;
    func.set_name("buildit");
    auto stmt = std::make_shared<hdl_assignment_statement>();
    stmt->set_target("buildit");
    stmt->set_value(std::make_shared<Numeric_token>("42"));
    func.add_statement(stmt);
    real->add_function(func);

    hdl_file fdecoy;
    fdecoy.set_content({decoy});
    hdl_file freal;
    freal.set_content({real});
    d_store->store_file({"/dev/decoy", "hash_decoy", fdecoy});
    d_store->store_file({"/dev/real", "hash_real", freal});

    auto mod = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[0]);
    parameter_solver::propagate_functions(mod, d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), {});

    qualified_identifier sid = qualified_identifier("RESULT");
    ASSERT_TRUE(solved.contains(sid));
    EXPECT_EQ(solved.at(sid).get_integer(), 42);
}

TEST(parameter_extraction, while_loop_solvable) {
    // While loops in constant functions are first-class: condition-driven,
    // body assignments carry state into the next predicate evaluation.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function int unsigned flz_count(input int unsigned v);
                int unsigned bits;
                bits = 0;
                while (v > 1) begin
                    v = v >> 1;
                    bits = bits + 1;
                end
                return bits;
            endfunction

            parameter int unsigned TEST_FLZ = flz_count(8);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // 8 -> 4 -> 2 -> 1 : three iterations until the predicate fails.
    std::map<qualified_identifier, resolved_parameter> check_defaults = {
        {qualified_identifier("TEST_FLZ"), 3}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, repeat_loop_solvable) {
    // Repeat loops: the count is evaluated once at entry and the body runs
    // that many times. Oracle cross-checked with xrun 25.03 ($display -> 9).
    auto test_pattern = R"(
        module test_mod #(
        )();
            function int unsigned bump(input int unsigned v);
                int unsigned r;
                r = v;
                repeat (4) begin
                    r = r + 1;
                end
                return r;
            endfunction

            parameter int unsigned TEST_R = bump(5);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults = {
        {qualified_identifier("TEST_R"), 9}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, do_while_loop_solvable) {
    // do…while: the body runs at least once, the post-checked predicate
    // sees the body state each pass (input 0 still produces one iteration).
    auto test_pattern = R"(
        module test_mod #(
        )();
            function int unsigned cnt_down(input int unsigned v);
                int unsigned iters;
                iters = 0;
                do begin
                    v = v >> 1;
                    iters = iters + 1;
                end while (v > 0);
                return iters;
            endfunction

            parameter int unsigned CNT4 = cnt_down(4);
            parameter int unsigned CNT0 = cnt_down(0);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // 4 -> 2 -> 1 -> 0: three iterations. Input 0: one iteration by the
    // at-least-once semantics.
    std::map<qualified_identifier, resolved_parameter> check_defaults = {
        {qualified_identifier("CNT4"), 3},
        {qualified_identifier("CNT0"), 1}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, function_chained_addition_operands) {
    // Chained binary ops in a function return: `a + b + 1` must not lose
    // the middle operand.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function automatic int fadd3(int a, int b);
                return a + b + 1;
            endfunction

            parameter R = fadd3(10, 20);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 31}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_for_loop_if_body) {
    // Conditional inside a function for-loop body: the if must materialize
    // instead of leaving an empty loop.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function automatic int fcount(logic [4:0] cfg);
                automatic int res = 0;
                for (int i = 0; i < 5; i++) begin
                    if (cfg[i]) res = res + 1;
                end
                return res;
            endfunction

            parameter R = fcount(5'b10101);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 3}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_call_in_loop_body) {
    // A call inside a loop-body expression must reach the loop assembly:
    // `res = mymax(res, i)` must accumulate instead of degrading to
    // `res = res`.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function automatic int mymax(int a, int b);
                return (a > b) ? a : b;
            endfunction

            function automatic int facc();
                automatic int res = 0;
                for (int i = 0; i < 5; i++)
                    res = mymax(res, i);
                return res;
            endfunction

            parameter R = facc();
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 4}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_ternary_in_loop_body) {
    // A ternary inside a loop-body expression exercises the same composite
    // path as calls (consumer_stack in f_factory): it must survive the
    // handoff into the loop body instead of degrading.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function automatic int facc();
                automatic int res = 0;
                for (int i = 0; i < 5; i++)
                    res = (i > res) ? i : res;
                return res;
            endfunction

            parameter R = facc();
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 4}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_cast_in_loop_body) {
    // A cast inside a loop-body expression exercises the cast_factory path
    // through f_factory into the loop body.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function automatic int facc();
                automatic int res = 0;
                for (int i = 0; i < 5; i++)
                    res = res + int'(i);
                return res;
            endfunction

            parameter R = facc();
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 10}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_indexed_local_accumulation) {
    // Indexed writes to a function-local array must accumulate per element:
    // `res[i] = cfg[i]` over 5 iterations must rebuild the mask.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function automatic logic [4:0] fmask(logic [4:0] cfg);
                automatic logic [4:0] res;
                for (int i = 0; i < 5; i++)
                    res[i] = cfg[i];
                return res;
            endfunction

            parameter R = fmask(5'b10101);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 21}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, function_enum_cast_loop_var_argument) {
    // Enum cast of a loop variable passed as a call argument in a loop:
    // `p::fget(p::fmt_e'(i))` must resolve per iteration like the
    // literal-argument form already does.
    auto test_pattern = R"(
        package p;
            typedef struct packed {
                int unsigned exp_bits;
                int unsigned man_bits;
            } e_t;
            localparam e_t [0:4] TAB = '{'{8, 23}, '{11, 52}, '{5, 10}, '{5, 2}, '{8, 7}};
            typedef enum logic [2:0] {A0, A1, A2, A3, A4} fmt_e;

            function automatic int unsigned fget(fmt_e f);
                return TAB[f].exp_bits;
            endfunction
        endpackage

        module test_mod #(
        )();
            function automatic int fsum();
                automatic int res = 0;
                for (int i = 0; i < 5; i++)
                    res = res + p::fget(p::fmt_e'(i));
                return res;
            endfunction

            parameter R = fsum();
        endmodule
    )";

    sv_analyzer analyzer;

    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[1]);

    parameter_solver::propagate_functions(resource, d_store);
    auto pkg_ctx = package_solver().retrieve(resource->get_parameter_statements(), d_store);
    if (auto overlaid = overlay_unambiguous_scope(pkg_ctx)) pkg_ctx = *overlaid;
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), pkg_ctx);

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("R"), 37}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, nested_user_call_in_builtin_arg) {
    auto test_pattern = R"(
module test_mod #()();
    function automatic int dbl(int x);
        return x * 2;
    endfunction
    localparam int V = $clog2(dbl(16));
endmodule
    )";
    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);
    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});
    EXPECT_EQ(defaults.at(qualified_identifier("V")).get_integer(), 5);
}

TEST(parameter_extraction, user_minimum_maximum_shadow_builtins) {
    auto test_pattern = R"(
package p;
    function automatic int minimum(int a, int b);
        return a - b;
    endfunction
    function automatic int maximum(int a, int b);
        return a + b;
    endfunction
endpackage
module test_mod #()();
    localparam int V_MIN = p::minimum(10, 4);
    localparam int V_MAX = p::maximum(3, 4);
endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[1]);
    parameter_solver::propagate_functions(resource, d_store);
    auto pkg_ctx = package_solver().retrieve(resource->get_parameter_statements(), d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), pkg_ctx);
    EXPECT_EQ(defaults.at(qualified_identifier("V_MIN")).get_integer(), 6);
    EXPECT_EQ(defaults.at(qualified_identifier("V_MAX")).get_integer(), 7);
}

TEST(parameter_extraction, unqualified_minimum_maximum_use_user_definition) {
    // Inside an SV package, unqualified `minimum`/`maximum` must resolve to
    // the package's own functions, not the VHDL builtins. Divergent
    // semantics prove the user body executes (builtins would give 7 / 42).
    auto test_pattern = R"(
package p;
    function automatic int minimum(int a, int b);
        return a - b;
    endfunction
    function automatic int maximum(int a, int b);
        return a + b;
    endfunction
    function automatic int sub_wrap(int x);
        return minimum(2*x, 7);
    endfunction
    function automatic int add_wrap(int x);
        return maximum(3, 2*x);
    endfunction
endpackage
module test_mod #()();
    localparam int V_MIN = p::sub_wrap(21);
    localparam int V_MAX = p::add_wrap(21);
endmodule
    )";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    auto resource = std::static_pointer_cast<hdl_resource_statement>(file.get_content()[1]);
    parameter_solver::propagate_functions(resource, d_store);
    auto pkg_ctx = package_solver().retrieve(resource->get_parameter_statements(), d_store);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), pkg_ctx);
    EXPECT_EQ(defaults.at(qualified_identifier("V_MIN")).get_integer(), 35);
    EXPECT_EQ(defaults.at(qualified_identifier("V_MAX")).get_integer(), 45);

    // Declarations record their source language.
    EXPECT_EQ(std::static_pointer_cast<hdl_package_statement>(file.get_content()[0])->get_language(),
              hdl_language::system_verilog);
    EXPECT_EQ(resource->get_language(), hdl_language::system_verilog);
}

TEST(parameter_extraction, declarations_record_source_language) {
    auto sv_pattern = R"(
package lang_pkg;
    function automatic int foo(int x);
        return x + 1;
    endfunction
endpackage
module lang_mod #()();
endmodule
interface lang_if;
    logic s;
endinterface
    )";
    sv_analyzer analyzer;
    auto sv_content = analyzer.analyze("", sv_pattern).value().get_content();
    auto find_sv = [&](const std::string &name) -> hdl_resource_statement* {
        for (auto &c : sv_content) {
            if (!c->is<hdl_resource_statement>()) continue;
            auto &r = c->as<hdl_resource_statement>();
            if (r.getName() == name) return &r;
        }
        return nullptr;
    };
    auto find_sv_pkg = [&](const std::string &name) -> hdl_package_statement* {
        for (auto &c : sv_content) {
            if (!c->is<hdl_package_statement>()) continue;
            auto &r = c->as<hdl_package_statement>();
            if (r.getName() == name) return &r;
        }
        return nullptr;
    };

    hdl_package_statement pkg_check;
    pkg_check.set_language(hdl_language::system_verilog);
    pkg_check.set_name("lang_pkg");
    pkg_check.set_line_n(2);
    hdl_function_statement foo;
    foo.set_language(hdl_language::system_verilog);
    foo.set_name("foo");
    foo.set_return_type(Type_engine::create_primitive_type("int"));
    foo.add_argument("x", Type_engine::create_primitive_type("int"));
    auto ret = std::make_shared<hdl_assignment_statement>();
    ret->set_target("foo");
    ret->set_return(true);
    Expression_v2 sum;
    sum.set_lhs(std::make_shared<Identifier_token>(qualified_identifier("x")));
    sum.set_rhs(std::make_shared<Numeric_token>("1"));
    sum.set_operation(Expression_v2::add);
    ret->set_value(std::make_shared<Expression_v2>(sum));
    foo.add_statement(ret);
    pkg_check.add_function(foo);
    auto *pkg = find_sv_pkg("lang_pkg");
    ASSERT_NE(pkg, nullptr);
    ASSERT_EQ(*pkg, pkg_check);

    hdl_resource_statement mod_check;
    mod_check.set_language(hdl_language::system_verilog);
    mod_check.set_name("lang_mod");
    mod_check.set_line_n(7);
    auto *mod = find_sv("lang_mod");
    ASSERT_NE(mod, nullptr);
    ASSERT_EQ(*mod, mod_check);

    hdl_interface_statement if_check;
    if_check.set_language(hdl_language::system_verilog);
    if_check.set_name("lang_if");
    if_check.set_line_n(9);
    hdl_interface_statement *iface = nullptr;
    for (auto &c : sv_content) {
        if (!c->is<hdl_interface_statement>()) continue;
        auto &r = c->as<hdl_interface_statement>();
        if (r.getName() == "lang_if") iface = &r;
    }
    ASSERT_NE(iface, nullptr);
    ASSERT_EQ(*iface, if_check);

    auto vhdl_pattern = R"(
package lang_pkg is
    constant WIDTH : integer := 8;
end lang_pkg;
entity lang_ent is
    generic (W : integer := 8);
end lang_ent;
)";
    vhdl_analyzer vanalyzer("test.vhd");
    auto vhdl_content = vanalyzer.analyze_content(vhdl_pattern, "test.vhd").get_content();
    auto find_vhdl = [&](const std::string &name) -> hdl_resource_statement* {
        for (auto &c : vhdl_content) {
            if (!c->is<hdl_resource_statement>()) continue;
            auto &r = c->as<hdl_resource_statement>();
            if (r.getName() == name) return &r;
        }
        return nullptr;
    };
    auto find_vhdl_pkg = [&](const std::string &name) -> hdl_package_statement* {
        for (auto &c : vhdl_content) {
            if (!c->is<hdl_package_statement>()) continue;
            auto &r = c->as<hdl_package_statement>();
            if (r.getName() == name) return &r;
        }
        return nullptr;
    };
    auto make_int_param = [](const std::string &name, const std::string &value) {
        auto p = std::make_shared<HDL_parameter>(name);
        auto t = std::make_shared<HDL_simple_type>();
        t->set_type_name("integer");
        t->set_signed(true);
        p->set_type(t);
        p->set_raw_value(std::make_shared<Numeric_token>(value));
        return p;
    };

    hdl_package_statement vpkg_check;
    vpkg_check.set_language(hdl_language::vhdl);
    vpkg_check.set_name("lang_pkg");
    vpkg_check.set_line_n(2);
    vpkg_check.add_statement(make_int_param("width", "8"));
    auto *vpkg = find_vhdl_pkg("lang_pkg");
    ASSERT_NE(vpkg, nullptr);
    ASSERT_EQ(*vpkg, vpkg_check);

    hdl_resource_statement vent_check;
    vent_check.set_language(hdl_language::vhdl);
    vent_check.set_name("lang_ent");
    vent_check.set_line_n(5);
    vent_check.add_statement(make_int_param("w", "8"));
    auto *vent = find_vhdl("lang_ent");
    ASSERT_NE(vent, nullptr);
    ASSERT_EQ(*vent, vent_check);
}

TEST(parameter_extraction, duplicate_declaration_each_gets_function_link) {
    // Same-name declarations are distinct objects; function propagation must
    // link each of them. Regression test: the propagation dedup used to be
    // keyed by name, so only the first one was linked and the solved value
    // defaulted to 0 ("empty body").
    auto test_pattern = R"(
    module test_mod #()();
        function int unsigned f(logic a);
            f = 1;
        endfunction
        localparam P = f(1);
        localparam P = f(1);
    endmodule
    )";

    sv_analyzer analyzer;
    auto mod = std::static_pointer_cast<hdl_resource_statement>(
        analyzer.analyze("", test_pattern).value().get_content()[0]);

    HDL_parameter check;
    check.set_name("P");
    check.set_type(Type_engine::create_primitive_type("implicit"));
    HDL_function_call call("f");
    call.add_argument(std::make_shared<Numeric_token>("1"));
    check.set_raw_value(std::make_shared<HDL_function_call>(call));

    auto decls = mod->get_parameter_statements();
    ASSERT_EQ(decls.size(), 2u);
    for (const auto &p : decls) ASSERT_EQ(check, *p);

    parameter_solver::propagate_functions(mod, nullptr);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("P")).get_integer().get_value(), 1);
}

TEST(parameter_extraction, concat_lvalue_in_function) {
    // `{a, b} = 11` zero-extends the 32-bit input across 64 bits of members:
    // a takes the top 32 (0), b the low 32 (11).
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer combine(input [31:0] v);
                int a;
                int b;
                {a, b} = v;
                combine = a + b;
            endfunction

            parameter integer TEST_PARAM = combine(11);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARAM"), 11}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_lvalue_selected_members_in_function) {
    // Full-coverage scatter unpacks exactly: the 4-bit RHS lands across the
    // members, so the read-back equals the input slice.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer scatter(input [31:0] v);
                int acc;
                {acc[1:0], acc[3:2]} = v[3:0];
                scatter = acc;
            endfunction

            parameter integer TEST_SCATTER = scatter(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // Low nibble of 0xA5 scattered across the members.
    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_SCATTER"), 5}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_lvalue_partial_scatter_in_function) {
    // Partial coverage merges into the previous value: only the scattered
    // slices change, the rest is preserved.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer scatter(input [31:0] v);
                int acc;
                acc = 8'hF0;
                {acc[1:0], acc[3:2]} = v[3:0];
                scatter = acc;
            endfunction

            parameter integer TEST_PARTIAL = scatter(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // 0xF0 with low nibble scattered from 0xA5 -> 0xF5.
    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_PARTIAL"), 245}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_lvalue_truncation_in_function) {
    // Narrower total than RHS truncates the excess top bits with a warning.
    // (Single-member `{r[1:0]} = x` keeps single-assignment behavior by
    // design, so truncation is pinned with two members.)
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer narrow(input [31:0] v);
                int r;
                int dummy;
                {r[1:0], dummy[1:0]} = v;
                narrow = r;
            endfunction

            parameter integer TEST_NARROW = narrow(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // Low 2 bits of 0xA5.
    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_NARROW"), 1}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_lvalue_negative_rhs_in_function) {
    // Negative RHS values mask to their native width and zero-fill above it

    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer neg(input [31:0] v);
                int a;
                int b;
                {a, b} = v;
                neg = a + b;
            endfunction

            parameter integer TEST_NEG = neg(-1);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_NEG"), -1}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_lvalue_nested_in_function) {
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer nested(input [31:0] v);
                int a;
                int b;
                int c;
                {{a, b}, c} = v;
                nested = a + b + c;
            endfunction

            parameter integer TEST_NESTED = nested(11);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_NESTED"), 11}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, single_lvalue_range_select_in_function) {
    // Single range write merges into the previous value exactly like a
    // concatenation member: only the selected slices change.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer scatter(input [31:0] opcode);
                int acc;
                acc = 8'hF0;
                acc[3:2] = opcode[3:2];
                scatter = acc;
            endfunction

            parameter integer TEST_SINGLE_RANGE = scatter(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // 0xF0 with bits [3:2] scattered from 0xA5 -> 0xF5.
    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_SINGLE_RANGE"), 244}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, single_member_concat_unpacks_in_function) {
    // A single-member concatenation carries bounds, so it unpacks instead of
    // following the whole-var single-assignment path.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer narrow(input [31:0] v);
                int r;
                {r[1:0]} = v;
                narrow = r;
            endfunction

            parameter integer TEST_SINGLE_CONCAT = narrow(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // Low 2 bits of 0xA5.
    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_SINGLE_CONCAT"), 1}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, range_select_read_in_function) {
    // Range reads slice exactly like range writes do.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function integer readback(input [31:0] v);
                int y;
                y = v[7:4];
                readback = y;
            endfunction

            parameter integer TEST_READ = readback(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // Bits [7:4] of 0xA5.
    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_READ"), 10}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        ASSERT_EQ(value, defaults.at(name));
    }
}

TEST(parameter_extraction, concat_lvalue_dynamic_member_in_function) {
    // A part-select member is never width-resolved (not even via declaration
    // lookup, which would give a bogus whole-var width for a slice): it and
    // everything after it take the whole value, stopping the cursor. The
    // 64-bit RHS proves it: misclassifying `a` as bare would slice it to 0
    // instead. Wide return/parameter avoid narrowing the observed value.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function logic [63:0] dyn(input [63:0] v, input [31:0] k);
                int a;
                int b;
                {a[k +: 2], b} = v;
                dyn = a;
            endfunction

            parameter logic [63:0] TEST_DYN = dyn(64'hA5A5A5A5, 0);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    EXPECT_EQ(defaults.at(qualified_identifier("TEST_DYN")).get_integer().get_value(), 2779096485LL);
}

TEST(parameter_extraction, real_rom_generation_function) {
    auto test_pattern = R"(
        module test_mod #(
            parameter integer N_BITS = 3,
            parameter integer OUTPUT_WIDTH = N_BITS + 3
        )();
            typedef logic [OUTPUT_WIDTH-2:0] rom_t [2**N_BITS];

            function automatic rom_t gen_rom();
                rom_t   result;
                real    interval_start, interval_end, midpoint_rec;
                longint midpoint_rec_fixed, max_val;

                max_val = (longint'(1) << OUTPUT_WIDTH) - 1;
                for (int i = 0; i < 2**N_BITS; i++) begin
                    interval_start = 1.0 + real'(i) / (2.0**N_BITS);
                    interval_end = interval_start + 1.0 / (2.0**N_BITS);
                    midpoint_rec = 2.0 / (interval_start + interval_end);
                    midpoint_rec_fixed = longint'(midpoint_rec * (2.0**OUTPUT_WIDTH));
                    if (midpoint_rec_fixed >max_val) midpoint_rec_fixed = max_val;
                    result[i] = midpoint_rec_fixed[OUTPUT_WIDTH-2:0];
                end
                return result;
            endfunction

            localparam rom_t ROM = gen_rom();
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    // Midpoint reciprocals scaled by 2^6 round to 60, 54, 49, 45, 41, 38, 35, 33; the ROM keeps bits [4:0].
    auto rom = array_value<hdl_integer>::from_list({28, 22, 17, 13, 9, 6, 3, 1});

    ASSERT_TRUE(defaults.contains(qualified_identifier("ROM")));
    ASSERT_EQ(resolved_parameter(rom), defaults.at(qualified_identifier("ROM")));
}


TEST(parameter_extraction, real_to_integral_cast) {
    // Real operands are rounded to the nearest integer, halves away from zero,
    // before taking the width and signedness of the target (LRM 6.12.1).
    auto test_pattern = R"(
        module test_mod #(
        )();
            localparam longint TEST_LONGINT = longint'(2.5);
            localparam shortint TEST_SHORTINT = shortint'(-2.5);
            localparam byte TEST_BYTE = byte'(129.2);
            localparam bit TEST_BIT = bit'(2.7);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_LONGINT"), 3},
        {qualified_identifier("TEST_SHORTINT"), -3},
        {qualified_identifier("TEST_BYTE"), -127},
        {qualified_identifier("TEST_BIT"), 1}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, parametric_range_select_read_in_function) {
    // Part-select bounds may be any constant expression, not only literals.
    auto test_pattern = R"(
        module test_mod #(
            parameter integer HI = 7,
            parameter integer LO = 4
        )();
            function integer readback(input [31:0] v);
                int y;
                y = v[HI:LO];
                readback = y;
            endfunction

            parameter integer TEST_READ = readback(32'hA5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_READ"), 10}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, real_return_value_function) {
    // A function declared real returns its value without loss.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function real half(input int v);
                half = real'(v) / 2.0;
            endfunction

            function real from_integer(input int v);
                from_integer = v;
            endfunction

            function real returned(input int v);
                if (v > 2) return 0.25 * v;
                else return 0.5;
            endfunction

            function real accumulate(input int n);
                accumulate = 0.0;
                for (int i = 0; i < n; i++) begin
                    accumulate = accumulate + half(1);
                end
            endfunction

            function int scaled(input int v);
                real r;
                r = half(v) * 10.0;
                scaled = int'(r);
            endfunction

            localparam real TEST_HALF = half(3);
            localparam real TEST_FROM_INTEGER = from_integer(7);
            localparam real TEST_RETURN = returned(3);
            localparam real TEST_ELSE = returned(1);
            localparam real TEST_ACCUMULATE = accumulate(3);
            localparam int TEST_SCALED = scaled(5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_HALF"), 1.5},
        {qualified_identifier("TEST_FROM_INTEGER"), 7.0},
        {qualified_identifier("TEST_RETURN"), 0.75},
        {qualified_identifier("TEST_ELSE"), 0.5},
        {qualified_identifier("TEST_ACCUMULATE"), 1.5},
        {qualified_identifier("TEST_SCALED"), 25}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name));
    }
}


TEST(parameter_extraction, parametric_range_select_expression_bounds) {
    // Bounds may be any constant expression, including system and (outside
    // constant functions) user function calls, and the select may sit anywhere
    // within a larger expression.
    auto test_pattern = R"(
        module test_mod #(
            parameter integer W = 8,
            parameter integer LSB = 4
        )();
            function integer upper(input [31:0] v);
                upper = 1000 + v[LSB + $clog2(W):LSB];
            endfunction

            function integer joined(input [31:0] v);
                joined = {v[W-1:W/2], v[(W/2)-1:0]};
            endfunction

            function integer msb(input int width);
                msb = width - 1;
            endfunction

            function integer composite(input [31:0] v);
                int r;
                r = 0;
                if (v[W-1:W-4] == 4'hA) r = v[1 + $clog2(W):0] + v[(W > 4 ? 7 : 3):4];
                composite = r;
            endfunction

            localparam logic [31:0] BASE = 32'hA5;
            localparam int TEST_COMPOSITE = composite(BASE);
            localparam int TEST_CALL_BOUND = BASE[4+$clog2(W):4];
            localparam int TEST_TERNARY_BOUND = BASE[(W > 4 ? 7 : 3):4];
            localparam int TEST_SUM_BOUNDS = upper(BASE);
            localparam int TEST_USER_CALL_BOUND = BASE[msb(W):4];
            localparam int TEST_CONCAT = joined(BASE);
            localparam int TEST_PARAM_RIGHT = 1000 + BASE[W-1:W-4];
            localparam int TEST_PARAM_LEFT = BASE[W-1:W-4] + 1000;
            localparam int TEST_LITERAL_RIGHT = 1000 + BASE[7:4];
            localparam logic [7:0] TEST_PARAM_CONCAT = {BASE[W/2-1:0], BASE[W-1:W/2]};
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_COMPOSITE"), 15},
        {qualified_identifier("TEST_CALL_BOUND"), 10},
        {qualified_identifier("TEST_TERNARY_BOUND"), 10},
        {qualified_identifier("TEST_SUM_BOUNDS"), 1010},
        {qualified_identifier("TEST_USER_CALL_BOUND"), 10},
        {qualified_identifier("TEST_CONCAT"), 165},
        {qualified_identifier("TEST_PARAM_RIGHT"), 1010},
        {qualified_identifier("TEST_PARAM_LEFT"), 1010},
        {qualified_identifier("TEST_LITERAL_RIGHT"), 1010},
        {qualified_identifier("TEST_PARAM_CONCAT"), 90}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name)) << testing::PrintToString(value);
    }
}


TEST(parameter_extraction, early_return_in_function) {
    // `return` leaves the function: nothing after it is executed.
    auto test_pattern = R"(
        module test_mod #(
        )();
            function int from_branch(input int v);
                if (v > 2) return 10;
                return 20;
            endfunction

            function int from_loop(input int v);
                for (int i = 0; i < 8; i++) begin
                    if (i == v) return i * 100;
                end
                return 7;
            endfunction

            function int before_assignment(input int v);
                return v + 1;
                before_assignment = 99;
            endfunction

            localparam int TEST_BRANCH = from_branch(5);
            localparam int TEST_FALL_THROUGH = from_branch(1);
            localparam int TEST_LOOP = from_loop(2);
            localparam int TEST_DEAD_CODE = before_assignment(3);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_BRANCH"), 10},
        {qualified_identifier("TEST_FALL_THROUGH"), 20},
        {qualified_identifier("TEST_LOOP"), 200},
        {qualified_identifier("TEST_DEAD_CODE"), 4}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name)) << name.print();
    }
}


TEST(parameter_extraction, implicit_real_to_integer_in_function) {
    // A real assigned to an integral variable or result is rounded to the
    // nearest integer, halves away from zero (LRM 6.12.1).
    auto test_pattern = R"(
        module test_mod #(
        )();
            function int to_result(input int v);
                to_result = v * 0.5;
            endfunction

            function int returned(input int v);
                return v * 2.4;
            endfunction

            function int to_local(input int v);
                int a;
                a = v * 0.5;
                to_local = a * 10;
            endfunction

            typedef logic [7:0] byte_t;

            function byte_t to_typedef(input int v);
                to_typedef = v * 0.5;
            endfunction

            function int to_unsigned_local(input int v);
                logic [7:0] b;
                b = v * 0.5;
                to_unsigned_local = b;
            endfunction

            function int to_element(input int v);
                int values [2];
                values[1] = v * 0.5;
                to_element = values[1];
            endfunction

            localparam int TEST_RESULT = to_result(5);
            localparam int TEST_NEGATIVE = to_result(-5);
            localparam int TEST_TYPEDEF = to_typedef(5);
            localparam int TEST_UNSIGNED = to_unsigned_local(-5);
            localparam int TEST_ELEMENT = to_element(5);
            localparam int TEST_RETURN = returned(5);
            localparam int TEST_LOCAL = to_local(5);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_RESULT"), 3},
        {qualified_identifier("TEST_NEGATIVE"), -3},
        {qualified_identifier("TEST_TYPEDEF"), 3},
        {qualified_identifier("TEST_UNSIGNED"), 253},
        {qualified_identifier("TEST_ELEMENT"), 3},
        {qualified_identifier("TEST_RETURN"), 12},
        {qualified_identifier("TEST_LOCAL"), 30}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name)) << name.print();
    }
}


TEST(parameter_extraction, implicit_integer_to_real_in_function) {
    // An integer assigned to a real variable becomes real, so arithmetic on
    // that variable is not integer arithmetic (LRM 6.12.1).
    auto test_pattern = R"(
        module test_mod #(
        )();
            function real halve_local(input int v);
                real a;
                a = v;
                halve_local = a / 2;
            endfunction

            function real halve_result(input int v);
                halve_result = v;
                halve_result = halve_result / 2;
            endfunction

            function real halve_argument(input real v);
                halve_argument = v / 2;
            endfunction

            function int scaled(input int v);
                real a;
                a = v;
                a = a / 2;
                scaled = int'(a * 10.0);
            endfunction

            function automatic real halve_initialized(input int v);
                real a = 3;
                halve_initialized = a / v;
            endfunction

            function real halve_both(input real a, b);
                halve_both = a / 2 + b / 2;
            endfunction

            function int halve_after_real(input real a, input int b);
                halve_after_real = b / 2;
            endfunction

            localparam real TEST_LOCAL = halve_local(3);
            localparam real TEST_INITIALIZED = halve_initialized(2);
            localparam real TEST_INHERITED = halve_both(3, 5);
            localparam int TEST_NOT_INHERITED = halve_after_real(3, 3);
            localparam real TEST_RESULT = halve_result(3);
            localparam real TEST_ARGUMENT = halve_argument(3);
            localparam int TEST_SCALED = scaled(3);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_LOCAL"), 1.5},
        {qualified_identifier("TEST_RESULT"), 1.5},
        {qualified_identifier("TEST_ARGUMENT"), 1.5},
        {qualified_identifier("TEST_SCALED"), 15},
        {qualified_identifier("TEST_INITIALIZED"), 1.5},
        {qualified_identifier("TEST_INHERITED"), 4.0},
        {qualified_identifier("TEST_NOT_INHERITED"), 1}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name)) << name.print();
    }
}


TEST(parameter_extraction, implicit_real_to_integer_argument) {
    // A real passed to an integral argument is rounded and takes the width of
    // that argument before the body reads it (LRM 6.12.1).
    auto test_pattern = R"(
        module test_mod #(
        )();
            localparam W = 3;
            typedef bit [3:0] nibble_t;

            function automatic int scaled_parametric(input bit [W-1:0] v);
                scaled_parametric = v * 10;
            endfunction

            function automatic int scaled_typedef(input nibble_t v);
                scaled_typedef = v * 10;
            endfunction

            function automatic int scaled_bit(input bit v);
                scaled_bit = v * 10;
            endfunction

            function automatic int scaled(input int v);
                scaled = v * 10;
            endfunction

            function automatic real halve(input int v);
                halve = v / 2;
            endfunction

            function automatic int scaled_nibble(input bit [3:0] v);
                scaled_nibble = v * 10;
            endfunction

            function automatic int scaled_pair(input int a, b);
                scaled_pair = a * 100 + b * 10;
            endfunction

            localparam int TEST_PARAMETRIC = scaled_parametric(9.6);
            localparam int TEST_TYPEDEF = scaled_typedef(17.6);
            localparam int TEST_BIT = scaled_bit(2.6);
            localparam int TEST_ROUND_UP = scaled(2.6);
            localparam int TEST_ROUND_NEGATIVE = scaled(-2.5);
            localparam real TEST_DIVISION = halve(2.6);
            localparam int TEST_NARROW = scaled_nibble(17.6);
            localparam int TEST_INHERITED = scaled_pair(1.5, 2.4);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_ROUND_UP"), 30},
        {qualified_identifier("TEST_ROUND_NEGATIVE"), -30},
        {qualified_identifier("TEST_DIVISION"), 1.0},
        {qualified_identifier("TEST_NARROW"), 20},
        {qualified_identifier("TEST_INHERITED"), 220},
        {qualified_identifier("TEST_PARAMETRIC"), 20},
        {qualified_identifier("TEST_TYPEDEF"), 20},
        {qualified_identifier("TEST_BIT"), 10}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name)) << name.print();
    }
}


TEST(parameter_extraction, implicit_integer_truncation_of_argument) {
    // An integer passed to a narrower argument is truncated to its width and
    // takes its signedness before the body reads it (LRM 10.8).
    auto test_pattern = R"(
        module test_mod #(
        )();
            typedef bit [3:0] nibble_t;

            function automatic int scaled_implicit_signed(input signed [3:0] v);
                scaled_implicit_signed = v * 10;
            endfunction

            function automatic int scaled_nibbles(input nibble_t [1:0] v);
                scaled_nibbles = v * 10;
            endfunction

            function automatic int joined(input bit [3:0] a, b);
                joined = {a, b};
            endfunction

            function automatic int scaled_byte(input byte v);
                scaled_byte = v * 10;
            endfunction

            function automatic int scaled_nibble(input bit [3:0] v);
                scaled_nibble = v * 10;
            endfunction

            function automatic int scaled_signed_nibble(input logic signed [3:0] v);
                scaled_signed_nibble = v * 10;
            endfunction

            function automatic int scaled_unsigned(input bit [7:0] v);
                scaled_unsigned = v * 10;
            endfunction

            function automatic int scaled_int(input int v);
                scaled_int = v * 10;
            endfunction

            localparam int WIDE = 300;
            localparam longint HUGE = 64'h1_0000_0005;

            localparam int TEST_IMPLICIT_SIGNED = scaled_implicit_signed(-1);
            localparam int TEST_PACKED_TYPEDEF = scaled_nibbles(17);
            localparam int TEST_JOINED = joined(17, 2);
            localparam int TEST_TO_SIGNED = scaled_int(32'hFFFFFFFF);
            localparam int TEST_BYTE = scaled_byte(300);
            localparam int TEST_BYTE_SIGN = scaled_byte(200);
            localparam int TEST_NIBBLE = scaled_nibble(17);
            localparam int TEST_SIGNED_NIBBLE = scaled_signed_nibble(9);
            localparam int TEST_NEGATIVE = scaled_unsigned(-1);
            localparam int TEST_PARAMETER = scaled_byte(WIDE);
            localparam int TEST_LONG = scaled_int(HUGE);
        endmodule
    )";


    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("TEST_BYTE"), 440},
        {qualified_identifier("TEST_BYTE_SIGN"), -560},
        {qualified_identifier("TEST_NIBBLE"), 10},
        {qualified_identifier("TEST_SIGNED_NIBBLE"), -70},
        {qualified_identifier("TEST_NEGATIVE"), 2550},
        {qualified_identifier("TEST_PARAMETER"), 440},
        {qualified_identifier("TEST_LONG"), 50},
        {qualified_identifier("TEST_IMPLICIT_SIGNED"), -10},
        {qualified_identifier("TEST_PACKED_TYPEDEF"), 170},
        {qualified_identifier("TEST_JOINED"), 18},
        {qualified_identifier("TEST_TO_SIGNED"), -10}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name));
        EXPECT_EQ(value, defaults.at(name)) << name.print();
    }
}


// Evaluates the constant functions of a module and compares its parameters.
static void check_constant_function_values(
    const std::string &source, const std::map<qualified_identifier, resolved_parameter> &expected) {
    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", source).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    for (const auto &[name, value] : expected) {
        if (!defaults.contains(name)) {
            ADD_FAILURE() << "unresolved " << name.print();
            continue;
        }
        EXPECT_EQ(value, defaults.at(name)) << name.print();
    }
}

TEST(parameter_extraction, constant_function_local_truncation) {
    // An integer assigned to a narrower local is truncated to its width and
    // takes its signedness (LRM 10.7).
    auto test_pattern = R"(
        module test_mod;
            localparam W = 3;

            typedef bit [3:0] nibble_t;

            typedef struct packed {
                bit [3:0] hi;
                bit [3:0] lo;
            } pair_t;

            function automatic int l_byte();
                byte a;
                a = 300;
                l_byte = a * 10;
            endfunction

            function automatic int l_byte_sign();
                byte a;
                a = 200;
                l_byte_sign = a * 10;
            endfunction

            function automatic int l_shortint();
                shortint a;
                a = 70000;
                l_shortint = a * 10;
            endfunction

            function automatic int l_nibble();
                bit [3:0] a;
                a = 17;
                l_nibble = a * 10;
            endfunction

            function automatic int l_signed_nibble();
                logic signed [3:0] a;
                a = 9;
                l_signed_nibble = a * 10;
            endfunction

            function automatic int l_negative();
                bit [7:0] a;
                a = -1;
                l_negative = a * 10;
            endfunction

            function automatic int l_parametric();
                bit [W-1:0] a;
                a = 10;
                l_parametric = a * 10;
            endfunction

            function automatic int l_typedef();
                nibble_t a;
                a = 17;
                l_typedef = a * 10;
            endfunction

            function automatic int l_packed_typedef();
                nibble_t [1:0] a;
                a = 300;
                l_packed_typedef = a * 10;
            endfunction

            function automatic int l_initializer();
                bit [3:0] a = 17;
                l_initializer = a * 10;
            endfunction

            function automatic int l_from_argument(input int x);
                byte a;
                a = x;
                l_from_argument = a * 10;
            endfunction

            function automatic int l_if(input int x);
                byte a;
                if (x == 0) a = 300;
                else a = 1;
                l_if = a * 10;
            endfunction

            function automatic int l_for();
                byte a;
                a = 0;
                for (int i = 0; i < 3; i++) a = a + 100;
                l_for = a * 10;
            endfunction

            function automatic int l_case(input int x);
                byte a;
                case (x)
                    0: a = 300;
                    default: a = 1;
                endcase
                l_case = a * 10;
            endfunction

            function automatic int l_struct_member();
                pair_t s;
                s.lo = 17;
                s.hi = 0;
                l_struct_member = s.lo * 10;
            endfunction

            function automatic int l_array_element();
                bit [3:0] a [2];
                a[0] = 17;
                a[1] = 0;
                l_array_element = a[0] * 10;
            endfunction

            localparam int L_BYTE = l_byte();

            localparam int L_BYTE_SIGN = l_byte_sign();

            localparam int L_SHORTINT = l_shortint();

            localparam int L_NIBBLE = l_nibble();

            localparam int L_SIGNED_NIBBLE = l_signed_nibble();

            localparam int L_NEGATIVE = l_negative();

            localparam int L_PARAMETRIC = l_parametric();

            localparam int L_TYPEDEF = l_typedef();

            localparam int L_PACKED_TYPEDEF = l_packed_typedef();

            localparam int L_INITIALIZER = l_initializer();

            localparam int L_FROM_ARGUMENT = l_from_argument(300);

            localparam int L_IF = l_if(0);

            localparam int L_FOR = l_for();

            localparam int L_CASE = l_case(0);

            localparam int L_STRUCT_MEMBER = l_struct_member();

            localparam int L_ARRAY_ELEMENT = l_array_element();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("L_BYTE"), 440},
        {qualified_identifier("L_BYTE_SIGN"), -560},
        {qualified_identifier("L_SHORTINT"), 44640},
        {qualified_identifier("L_NIBBLE"), 10},
        {qualified_identifier("L_SIGNED_NIBBLE"), -70},
        {qualified_identifier("L_NEGATIVE"), 2550},
        {qualified_identifier("L_PARAMETRIC"), 20},
        {qualified_identifier("L_TYPEDEF"), 10},
        {qualified_identifier("L_PACKED_TYPEDEF"), 440},
        {qualified_identifier("L_INITIALIZER"), 10},
        {qualified_identifier("L_FROM_ARGUMENT"), 440},
        {qualified_identifier("L_IF"), 440},
        {qualified_identifier("L_FOR"), 440},
        {qualified_identifier("L_CASE"), 440},
        {qualified_identifier("L_STRUCT_MEMBER"), 10},
        {qualified_identifier("L_ARRAY_ELEMENT"), 10}
    });
}

TEST(parameter_extraction, constant_function_result_truncation) {
    // The function result is truncated to the return type, whether it is assigned
    // through the function name or a return statement.
    auto test_pattern = R"(
        module test_mod;
            localparam W = 3;

            typedef bit [3:0] nibble_t;

            function automatic byte r_byte(input int x);
                r_byte = x;
            endfunction

            function automatic byte r_byte_sign(input int x);
                r_byte_sign = x;
            endfunction

            function automatic shortint r_shortint(input int x);
                r_shortint = x;
            endfunction

            function automatic bit [3:0] r_nibble(input int x);
                r_nibble = x;
            endfunction

            function automatic logic signed [3:0] r_signed_nibble(input int x);
                r_signed_nibble = x;
            endfunction

            function automatic nibble_t r_typedef(input int x);
                r_typedef = x;
            endfunction

            function automatic bit [W-1:0] r_parametric(input int x);
                r_parametric = x;
            endfunction

            function automatic byte r_return(input int x);
                return x;
            endfunction

            function automatic bit [3:0] r_return_nibble(input int x);
                return x;
            endfunction

            function automatic byte r_real_to_byte(input real x);
                r_real_to_byte = x;
            endfunction

            localparam int R_BYTE = r_byte(300);

            localparam int R_BYTE_SIGN = r_byte_sign(200);

            localparam int R_SHORTINT = r_shortint(70000);

            localparam int R_NIBBLE = r_nibble(17);

            localparam int R_SIGNED_NIBBLE = r_signed_nibble(9);

            localparam int R_TYPEDEF = r_typedef(17);

            localparam int R_PARAMETRIC = r_parametric(10);

            localparam int R_RETURN = r_return(300);

            localparam int R_RETURN_NIBBLE = r_return_nibble(17);

            localparam int R_REAL_TO_BYTE = r_real_to_byte(299.6);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("R_BYTE"), 44},
        {qualified_identifier("R_BYTE_SIGN"), -56},
        {qualified_identifier("R_SHORTINT"), 4464},
        {qualified_identifier("R_NIBBLE"), 1},
        {qualified_identifier("R_SIGNED_NIBBLE"), -7},
        {qualified_identifier("R_TYPEDEF"), 1},
        {qualified_identifier("R_PARAMETRIC"), 2},
        {qualified_identifier("R_RETURN"), 44},
        {qualified_identifier("R_RETURN_NIBBLE"), 1},
        {qualified_identifier("R_REAL_TO_BYTE"), 44}
    });
}

TEST(parameter_extraction, constant_function_result_read_back) {
    // The function name is a variable of the return type and can be read in the body.
    auto test_pattern = R"(
        module test_mod;
            function automatic int b_halve(input int x);
                b_halve = x;
                b_halve = b_halve / 2;
            endfunction

            function automatic int b_accumulate(input int x);
                b_accumulate = 0;
                for (int i = 0; i < x; i++) b_accumulate = b_accumulate + i;
            endfunction

            function automatic bit [3:0] r_read_back(input int x);
                r_read_back = x;
                r_read_back = r_read_back / 2;
            endfunction

            localparam int B_HALVE = b_halve(6);

            localparam int B_ACCUMULATE = b_accumulate(4);

            localparam int R_READ_BACK = r_read_back(18);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("B_HALVE"), 3},
        {qualified_identifier("B_ACCUMULATE"), 6},
        {qualified_identifier("R_READ_BACK"), 1}
    });
}

TEST(parameter_extraction, constant_function_compound_assignment) {
    // Compound assignments and increments apply their operator to the variable.
    auto test_pattern = R"(
        module test_mod;
            function automatic int c_modulo();
                int a;
                a = 11;
                a %= 4;
                c_modulo = a;
            endfunction

            function automatic int c_and();
                int a;
                a = 6;
                a &= 3;
                c_and = a;
            endfunction

            function automatic int c_xor();
                int a;
                a = 6;
                a ^= 3;
                c_xor = a;
            endfunction

            function automatic int c_shift_right();
                int a;
                a = -16;
                a >>>= 2;
                c_shift_right = a;
            endfunction

            function automatic int c_expression();
                int a;
                a = 10;
                a *= 2 + 3;
                c_expression = a;
            endfunction

            function automatic int c_pre_increment();
                int a;
                a = 10;
                ++a;
                --a;
                ++a;
                c_pre_increment = a;
            endfunction

            function automatic int c_element();
                int a [2];
                a[0] = 1;
                a[1] = 10;
                a[1] += 5;
                a[1]++;
                c_element = a[1] * 10 + a[0];
            endfunction

            function automatic int c_bit_range();
                bit [7:0] a;
                a = 8'h25;
                a[7:4] += 3;
                c_bit_range = a;
            endfunction

            function automatic int c_in_loop();
                c_in_loop = 0;
                for (int i = 0; i < 4; i++) begin
                    int n;
                    n = i;
                    n++;
                    c_in_loop = n;
                end
            endfunction

            function automatic int c_in_branch();
                int a;
                a = 1;
                if (a == 1) a += 2;
                else a++;
                c_in_branch = a;
            endfunction

            function automatic int c_step();
                int n;
                n = 0;
                for (int i = 0; i < 10; i += 2) n = i;
                c_step = n;
            endfunction

            function automatic int c_step_multiply();
                int n;
                n = 0;
                for (int i = 1; i < 20; i *= 3) n = i;
                c_step_multiply = n;
            endfunction

            function automatic int c_step_pre();
                int n;
                n = 0;
                for (int i = 0; i < 5; ++i) n = i;
                c_step_pre = n;
            endfunction

            function automatic int c_add();
                int a;
                a = 10;
                a += 4;
                c_add = a;
            endfunction

            function automatic int c_subtract();
                int a;
                a = 10;
                a -= 4;
                c_subtract = a;
            endfunction

            function automatic int c_multiply();
                int a;
                a = 10;
                a *= 4;
                c_multiply = a;
            endfunction

            function automatic int c_divide();
                int a;
                a = 20;
                a /= 4;
                c_divide = a;
            endfunction

            function automatic int c_or();
                int a;
                a = 10;
                a |= 4;
                c_or = a;
            endfunction

            function automatic int c_shift();
                int a;
                a = 10;
                a <<= 2;
                c_shift = a;
            endfunction

            function automatic int c_increment();
                int a;
                a = 10;
                a++;
                c_increment = a;
            endfunction

            function automatic int c_decrement();
                int a;
                a = 10;
                a--;
                c_decrement = a;
            endfunction

            function automatic int l_compound();
                byte a;
                a = 120;
                a += 10;
                l_compound = a;
            endfunction

            function automatic int l_increment();
                byte a;
                a = 127;
                a++;
                l_increment = a;
            endfunction

            function automatic int l_real_compound();
                int a;
                a = 3;
                a += 0.6;
                l_real_compound = a * 10;
            endfunction

            function automatic int f_compound();
                real a;
                a = 3;
                a /= 2;
                f_compound = int'(a * 10.0);
            endfunction

            function automatic int f_accumulate();
                real a;
                a = 0;
                for (int i = 0; i < 3; i++) a += i;
                f_accumulate = int'(a / 2 * 10.0);
            endfunction

            localparam int C_ADD = c_add();

            localparam int C_SUBTRACT = c_subtract();

            localparam int C_MULTIPLY = c_multiply();

            localparam int C_DIVIDE = c_divide();

            localparam int C_OR = c_or();

            localparam int C_SHIFT = c_shift();

            localparam int C_INCREMENT = c_increment();

            localparam int C_DECREMENT = c_decrement();

            localparam int L_COMPOUND = l_compound();

            localparam int L_INCREMENT = l_increment();

            localparam int L_REAL_COMPOUND = l_real_compound();

            localparam int F_COMPOUND = f_compound();

            localparam int F_ACCUMULATE = f_accumulate();
            localparam int C_MODULO = c_modulo();
            localparam int C_AND = c_and();
            localparam int C_XOR = c_xor();
            localparam int C_SHIFT_RIGHT = c_shift_right();
            localparam int C_EXPRESSION = c_expression();
            localparam int C_PRE_INCREMENT = c_pre_increment();
            localparam int C_ELEMENT = c_element();
            localparam int C_BIT_RANGE = c_bit_range();
            localparam int C_IN_LOOP = c_in_loop();
            localparam int C_IN_BRANCH = c_in_branch();
            localparam int C_STEP = c_step();
            localparam int C_STEP_MULTIPLY = c_step_multiply();
            localparam int C_STEP_PRE = c_step_pre();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("C_MODULO"), 3},
        {qualified_identifier("C_AND"), 2},
        {qualified_identifier("C_XOR"), 5},
        {qualified_identifier("C_SHIFT_RIGHT"), -4},
        {qualified_identifier("C_EXPRESSION"), 50},
        {qualified_identifier("C_PRE_INCREMENT"), 11},
        {qualified_identifier("C_ELEMENT"), 161},
        {qualified_identifier("C_BIT_RANGE"), 85},
        {qualified_identifier("C_IN_LOOP"), 4},
        {qualified_identifier("C_IN_BRANCH"), 3},
        {qualified_identifier("C_STEP"), 8},
        {qualified_identifier("C_STEP_MULTIPLY"), 9},
        {qualified_identifier("C_STEP_PRE"), 4},
        {qualified_identifier("C_ADD"), 14},
        {qualified_identifier("C_SUBTRACT"), 6},
        {qualified_identifier("C_MULTIPLY"), 40},
        {qualified_identifier("C_DIVIDE"), 5},
        {qualified_identifier("C_OR"), 14},
        {qualified_identifier("C_SHIFT"), 40},
        {qualified_identifier("C_INCREMENT"), 11},
        {qualified_identifier("C_DECREMENT"), 9},
        {qualified_identifier("L_COMPOUND"), -126},
        {qualified_identifier("L_INCREMENT"), -128},
        {qualified_identifier("L_REAL_COMPOUND"), 40},
        {qualified_identifier("F_COMPOUND"), 15},
        {qualified_identifier("F_ACCUMULATE"), 15}
    });
}

TEST(parameter_extraction, constant_function_default_arguments) {
    // An omitted actual takes the default value of the argument.
    auto test_pattern = R"(
        module test_mod;
            function automatic int d_int(input int v = 5);
                d_int = v * 10;
            endfunction

            function automatic int d_second(input int a, input int b = 7);
                d_second = a * 10 + b;
            endfunction

            function automatic int a_default(input bit [3:0] v = 17);
                a_default = v * 10;
            endfunction

            function automatic real f_argument_default(input real v = 3);
                f_argument_default = v / 2;
            endfunction

            localparam int D_INT = d_int();

            localparam int D_SECOND = d_second(2);

            localparam int A_DEFAULT = a_default();

            localparam real F_ARGUMENT_DEFAULT = f_argument_default();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("D_INT"), 50},
        {qualified_identifier("D_SECOND"), 27},
        {qualified_identifier("A_DEFAULT"), 10},
        {qualified_identifier("F_ARGUMENT_DEFAULT"), 1.5}
    });
}

TEST(parameter_extraction, constant_function_named_arguments) {
    // Actuals passed by name bind to the argument of that name.
    auto test_pattern = R"(
        module test_mod;
            function automatic int n_swapped(input int a, input int b);
                n_swapped = a * 10 + b;
            endfunction

            function automatic int a_named(input byte a, input byte b);
                a_named = a * 1000 + b;
            endfunction

            localparam int N_SWAPPED = n_swapped(.b(2), .a(1));

            localparam int A_NAMED = a_named(.b(300), .a(1));
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("N_SWAPPED"), 12},
        {qualified_identifier("A_NAMED"), 1044}
    });
}

TEST(parameter_extraction, constant_function_old_style_arguments) {
    // Arguments declared in the function body are arguments of the function.
    auto test_pattern = R"(
        module test_mod;
            function automatic int o_int;
                input int a;
                input int b;
                o_int = a * 10 + b;
            endfunction

            function automatic int a_old_style;
                input byte v;
                a_old_style = v * 10;
            endfunction

            localparam int O_INT = o_int(1, 2);

            localparam int A_OLD_STYLE = a_old_style(300);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("O_INT"), 12},
        {qualified_identifier("A_OLD_STYLE"), 440}
    });
}

TEST(parameter_extraction, constant_function_argument_matching) {
    // Skipped positions, mixed and nested named arguments, defaults depending on
    // the surrounding scope, and functions without a port list.
    auto test_pattern = R"(
        module test_mod;
            localparam BASE = 4;

            function automatic int twice(input int v = BASE);
                twice = v * 2;
            endfunction

            function automatic int join3(input int a = 1, input int b = 2, input int c = twice());
                join3 = a * 10000 + b * 100 + c;
            endfunction

            function automatic int inner_call(input int x);
                inner_call = join3(.c(x), .a(twice(.v(x))));
            endfunction

            function automatic int skip_inside(input int x);
                skip_inside = join3(, x, twice(x));
            endfunction

            function automatic int old_list;
                input int a, b;
                input [3:0] c;
                old_list = a * 10000 + b * 100 + c;
            endfunction

            function int no_ports;
                no_ports = BASE + 1;
            endfunction

            localparam int DEFAULTS = join3();

            localparam int SKIPPED = join3(, 5);

            localparam int SKIPPED_TWO = join3(, , 3);

            localparam int SKIPPED_MIDDLE = join3(4, , 6);

            localparam int SKIPPED_NAMED = join3(, .c(7));

            localparam int SKIPPED_IN_BODY = skip_inside(8);

            localparam int MIXED = join3(7, .c(9));

            localparam int EMPTY_NAMED = join3(.a(), .b(3), .c(4));

            localparam int NESTED = join3(twice(), join3(0, 0, 1), twice(.v(3)));

            localparam int INNER = inner_call(3);

            localparam int OLD_LIST = old_list(1, 2, 19);

            localparam int NO_PORTS = no_ports();

            localparam int SELF = twice(1);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("DEFAULTS"), 10208},
        {qualified_identifier("SKIPPED"), 10508},
        {qualified_identifier("SKIPPED_TWO"), 10203},
        {qualified_identifier("SKIPPED_MIDDLE"), 40206},
        {qualified_identifier("SKIPPED_NAMED"), 10207},
        {qualified_identifier("SKIPPED_IN_BODY"), 10816},
        {qualified_identifier("MIXED"), 70209},
        {qualified_identifier("EMPTY_NAMED"), 10304},
        {qualified_identifier("NESTED"), 80106},
        {qualified_identifier("INNER"), 60203},
        {qualified_identifier("OLD_LIST"), 10203},
        {qualified_identifier("NO_PORTS"), 5},
        {qualified_identifier("SELF"), 2}
    });
}

TEST(parameter_extraction, negative_values_wider_than_64_bits) {
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            function automatic int top_bit(input bit signed [99:0] v);
                top_bit = v[99];
            endfunction

            function automatic int local_top_bit();
                bit signed [99:0] a;
                a = -1;
                local_top_bit = a[99];
            endfunction

            function automatic int unsigned_top_bit(input bit [99:0] v);
                unsigned_top_bit = v[99] * 10 + v[63];
            endfunction

            localparam bit signed [99:0] SP = -1;
            localparam bit [99:0] UP = -1;

            localparam int ARG_WIDE = top_bit(-1);
            localparam int LOCAL_WIDE = local_top_bit();
            localparam int PARAM_BIT = SP[99];
            localparam int PARAM_BIT_64 = SP[64];
            localparam int SIGNED_RANGE = SP[99:96];
            localparam int SIGNED_SHIFT = SP >> 96;
            localparam int UNSIGNED_BIT = UP[99];
            localparam int UNSIGNED_RANGE = UP[99:96];
            localparam int ARG_64_BIT_UNSIGNED = unsigned_top_bit(64'hFFFF_FFFF_FFFF_FFFF);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("ARG_WIDE"), 1},
        {qualified_identifier("LOCAL_WIDE"), 1},
        {qualified_identifier("PARAM_BIT"), 1},
        {qualified_identifier("PARAM_BIT_64"), 1},
        {qualified_identifier("SIGNED_RANGE"), 15},
        {qualified_identifier("SIGNED_SHIFT"), 15},
        {qualified_identifier("UNSIGNED_BIT"), 1},
        {qualified_identifier("UNSIGNED_RANGE"), 15},
        {qualified_identifier("ARG_64_BIT_UNSIGNED"), 1}
    });
}

TEST(parameter_extraction, unsigned_64_bit_values) {
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam longint unsigned BIG = 64'hFFFF_FFFF_0000_0005;

            localparam int TO_INT = BIG;
            localparam int LITERAL_TO_INT = 64'hFFFF_FFFF_0000_0007;
            localparam longint TO_LONGINT = 64'hFFFF_FFFF_FFFF_FFFE;
            localparam int LOW_HALF = BIG & 64'hFFFF;
            localparam int TOP = BIG[63];
            localparam int CAST_INT = int'(BIG);
            localparam int MODULO = BIG % 64'd10;
            localparam int DIFF_MODULO = (BIG - 64'd5) % 64'd7;
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("TO_INT"), 5},
        {qualified_identifier("LITERAL_TO_INT"), 7},
        {qualified_identifier("TO_LONGINT"), -2},
        {qualified_identifier("LOW_HALF"), 5},
        {qualified_identifier("TOP"), 1},
        {qualified_identifier("CAST_INT"), 5},
        {qualified_identifier("MODULO"), 5},
        {qualified_identifier("DIFF_MODULO"), 5}
    });
}

TEST(parameter_extraction, parameter_converted_to_declared_type) {
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam real FROM_INT = 3;
            localparam real FROM_DIVISION = 3 / 2;
            localparam realtime FROM_NEGATIVE = -3;
            localparam int TO_INT = 2.6;
            localparam int TO_INT_NEGATIVE = -2.5;
            localparam integer TO_INTEGER = 2.4;
            localparam longint TO_LONGINT = 5.5;
            localparam byte TO_BYTE = 199.6;
            localparam bit [3:0] TO_NIBBLE = 17.7;
            localparam [7:0] TO_RANGE = 300.2;
            localparam logic TO_BIT = 2.6;
            localparam UNTYPED = 2.5;
            localparam signed UNTYPED_SIGNED = 2.5;
            parameter UNTYPED_PARAMETER = 7.5;

            localparam int USE_FROM_INT = int'(FROM_INT / 2 * 10.0);
            localparam int USE_FROM_DIVISION = int'(FROM_DIVISION / 2 * 10.0);
            localparam int USE_FROM_NEGATIVE = int'(FROM_NEGATIVE / 2 * 10.0);
            localparam int USE_UNTYPED = int'(UNTYPED * 10.0);
            localparam int USE_UNTYPED_SIGNED = int'(UNTYPED_SIGNED * 10.0);
            localparam int USE_UNTYPED_PARAMETER = int'(UNTYPED_PARAMETER * 10.0);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("TO_INT"), 3},
        {qualified_identifier("TO_INT_NEGATIVE"), -3},
        {qualified_identifier("TO_INTEGER"), 2},
        {qualified_identifier("TO_LONGINT"), 6},
        {qualified_identifier("TO_BYTE"), -56},
        {qualified_identifier("TO_NIBBLE"), 2},
        {qualified_identifier("TO_RANGE"), 44},
        {qualified_identifier("TO_BIT"), 1},
        {qualified_identifier("USE_FROM_INT"), 15},
        {qualified_identifier("USE_FROM_DIVISION"), 5},
        {qualified_identifier("USE_FROM_NEGATIVE"), -15},
        {qualified_identifier("USE_UNTYPED"), 25},
        {qualified_identifier("USE_UNTYPED_SIGNED"), 25},
        {qualified_identifier("USE_UNTYPED_PARAMETER"), 75}
    });
}

TEST(parameter_extraction, parameter_converted_to_signed_range) {
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam signed [3:0] TO_SIGNED_RANGE = 8.6;
            localparam int USE_SIGNED_RANGE = TO_SIGNED_RANGE;
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("TO_SIGNED_RANGE"), -7},
        {qualified_identifier("USE_SIGNED_RANGE"), -7}
    });
}

TEST(parameter_extraction, constant_function_builtin_typedef) {
    // A typedef of a built in type keeps its width and sign. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            typedef byte byte_t;
            typedef bit one_t;
            typedef int int_t;
            typedef logic signed [7:0] s8_t;
            typedef byte unsigned ubyte_t;
            typedef int unsigned uint_t;

            function automatic int signed_vector(input s8_t v);
                signed_vector = v;
            endfunction

            function automatic int unsigned_byte(input ubyte_t v);
                unsigned_byte = v;
            endfunction

            function automatic longint unsigned_int(input uint_t v);
                unsigned_int = v;
            endfunction

            function automatic int byte_dims(input byte_t [1:0] v);
                byte_dims = v;
            endfunction

            function automatic int bit_dims(input one_t [3:0] v);
                bit_dims = v;
            endfunction

            function automatic int byte_arg(input byte_t v);
                byte_arg = v;
            endfunction

            function automatic int byte_local();
                byte_t a;
                a = 200;
                byte_local = a;
            endfunction

            function automatic int int_arg(input int_t v);
                int_arg = v;
            endfunction

            localparam int BYTE_DIMS = byte_dims(70000);
            localparam int BIT_DIMS = bit_dims(300);
            localparam int BYTE_ARG = byte_arg(200);
            localparam int BYTE_LOCAL = byte_local();
            localparam int INT_ARG = int_arg(64'h1_0000_0005);
            localparam int SIGNED_VECTOR = signed_vector(200);
            localparam int UNSIGNED_BYTE = unsigned_byte(300);
            localparam longint UNSIGNED_INT = unsigned_int(-1);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("BYTE_DIMS"), 4464},
        {qualified_identifier("BIT_DIMS"), 12},
        {qualified_identifier("BYTE_ARG"), -56},
        {qualified_identifier("BYTE_LOCAL"), -56},
        {qualified_identifier("INT_ARG"), 5},
        {qualified_identifier("SIGNED_VECTOR"), -56},
        {qualified_identifier("UNSIGNED_BYTE"), 44},
        {qualified_identifier("UNSIGNED_INT"), hdl_integer(4294967295)}
    });
}

TEST(parameter_extraction, constant_function_result_bit_write) {
    // Writing bits or elements of a packed variable keeps the rest of it. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            function automatic bit [7:0] bit_then_read();
                bit_then_read = 0;
                bit_then_read[2] = 1;
                bit_then_read = bit_then_read + 1;
            endfunction

            function automatic bit [7:0] bit_only();
                bit_only = 0;
                bit_only[2] = 1;
            endfunction

            function automatic bit [7:0] bit_over_value();
                bit_over_value = 8'hF0;
                bit_over_value[0] = 1;
            endfunction

            function automatic bit [7:0] bit_without_init();
                bit_without_init[3] = 1;
            endfunction

            function automatic bit [0:7] ascending_bit();
                ascending_bit = 0;
                ascending_bit[0] = 1;
            endfunction

            function automatic bit [7:0] part_then_read();
                part_then_read = 0;
                part_then_read[3:0] = 5;
                part_then_read = part_then_read + 1;
            endfunction

            function automatic int local_bit();
                bit [7:0] a;
                a = 0;
                a[2] = 1;
                a = a + 1;
                local_bit = a;
            endfunction

            function automatic int local_part();
                bit [7:0] a;
                a = 8'hF0;
                a[3:0] = 5;
                local_part = a;
            endfunction

            function automatic bit [1:0][7:0] element_write();
                element_write = 0;
                element_write[1] = 8'h12;
                element_write = element_write + 1;
            endfunction

            function automatic int element_read_back();
                bit [1:0][7:0] a;
                a = 0;
                a[1] = 8'h12;
                element_read_back = a[1];
            endfunction

            function automatic int ascending_read_back();
                bit [0:7] a;
                a = 0;
                a[0] = 1;
                ascending_read_back = a[0] * 10 + a[7];
            endfunction

            function automatic int bit_read_back();
                bit [7:0] a;
                a[6] = 1;
                bit_read_back = a[6] * 10 + a[0];
            endfunction

            function automatic int signed_bit();
                byte a;
                a = 0;
                a[7] = 1;
                signed_bit = a;
            endfunction

            function automatic bit [7:0] loop_bits();
                for (int i = 0; i < 8; i++) loop_bits[i] = i[0];
                loop_bits = loop_bits + 1;
            endfunction

            function automatic bit [3:0] out_of_range();
                int i;
                i = 6;
                out_of_range = 4'h5;
                out_of_range[i] = 1;
            endfunction

            localparam int ELEMENT_READ_BACK = element_read_back();
            localparam int ASCENDING_READ_BACK = ascending_read_back();
            localparam int BIT_READ_BACK = bit_read_back();
            localparam int SIGNED_BIT = signed_bit();
            localparam int LOOP_BITS = loop_bits();
            localparam int OUT_OF_RANGE = out_of_range();
            localparam int BIT_THEN_READ = bit_then_read();
            localparam int BIT_ONLY = bit_only();
            localparam int BIT_OVER_VALUE = bit_over_value();
            localparam int BIT_WITHOUT_INIT = bit_without_init();
            localparam int ASCENDING_BIT = ascending_bit();
            localparam int PART_THEN_READ = part_then_read();
            localparam int LOCAL_BIT = local_bit();
            localparam int LOCAL_PART = local_part();
            localparam int ELEMENT_WRITE = element_write();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("BIT_THEN_READ"), 5},
        {qualified_identifier("BIT_ONLY"), 4},
        {qualified_identifier("BIT_OVER_VALUE"), 241},
        {qualified_identifier("BIT_WITHOUT_INIT"), 8},
        {qualified_identifier("ASCENDING_BIT"), 128},
        {qualified_identifier("PART_THEN_READ"), 6},
        {qualified_identifier("LOCAL_BIT"), 5},
        {qualified_identifier("LOCAL_PART"), 245},
        {qualified_identifier("ELEMENT_WRITE"), 4609},
        {qualified_identifier("ELEMENT_READ_BACK"), 18},
        {qualified_identifier("ASCENDING_READ_BACK"), 10},
        {qualified_identifier("BIT_READ_BACK"), 10},
        {qualified_identifier("SIGNED_BIT"), -128},
        {qualified_identifier("LOOP_BITS"), 171},
        {qualified_identifier("OUT_OF_RANGE"), 5}
    });
}

TEST(parameter_extraction, constant_function_multi_index_and_packed_element) {
    // A write keeps every index of a multi dimensional array, and a read of a packed variable picks the element
    // the first declared dimension names. Expected values are the ones Verilator gives (run as ordinary code).
    auto test_pattern = R"(
        module test_mod;
            function automatic int two_d_write();
                int a [2][3];
                for (int i = 0; i < 2; i++) for (int j = 0; j < 3; j++) a[i][j] = 0;
                a[0][2] = 7;
                a[1][2] = 5;
                two_d_write = a[0][2] * 10 + a[1][2];
            endfunction

            function automatic int packed_element();
                logic [3:0][7:0] q;
                q = 32'h04030201;
                packed_element = q[1];
            endfunction

            function automatic int packed_element_bit();
                logic [3:0][7:0] q;
                q = 32'h04030201;
                packed_element_bit = q[2][1] * 10 + q[1][0];
            endfunction

            localparam int TWO_D_WRITE = two_d_write();
            localparam int PACKED_ELEMENT = packed_element();
            localparam int PACKED_ELEMENT_BIT = packed_element_bit();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("TWO_D_WRITE"), 75},
        {qualified_identifier("PACKED_ELEMENT"), 2},
        {qualified_identifier("PACKED_ELEMENT_BIT"), 10}
    });
}

TEST(parameter_extraction, constant_function_size_of_own_variables) {
    // $size, $bits and $dimensions of a variable declared inside the function. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            function automatic int size_of_array();
                int a [6];
                size_of_array = $size(a);
            endfunction

            function automatic int size_of_second();
                int a [2][3];
                size_of_second = $size(a, 2);
            endfunction

            function automatic int size_of_packed();
                logic [11:0] v;
                size_of_packed = $size(v);
            endfunction

            function automatic int bits_of_array();
                logic [7:0] a [4];
                bits_of_array = $bits(a);
            endfunction

            localparam int SIZE_OF_ARRAY = size_of_array();
            localparam int SIZE_OF_SECOND = size_of_second();
            localparam int SIZE_OF_PACKED = size_of_packed();
            localparam int BITS_OF_ARRAY = bits_of_array();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("SIZE_OF_ARRAY"), 6},
        {qualified_identifier("SIZE_OF_SECOND"), 3},
        {qualified_identifier("SIZE_OF_PACKED"), 12},
        {qualified_identifier("BITS_OF_ARRAY"), 32}
    });
}

TEST(parameter_extraction, constant_function_unsized_array_write) {
    // Arrays declared with `[N]` stay arrays when an element is written. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam N = 4;
            typedef bit [7:0] list_t [N];

            function automatic int typedef_array();
                list_t a;
                a[1] = 300;
                a[2] = 9;
                typedef_array = a[1] * 100 + a[2];
            endfunction

            function automatic int local_array();
                int a [N];
                a[3] = 100;
                a[0] = 5;
                local_array = a[3] + a[0];
            endfunction

            function automatic int local_vector_array();
                bit [7:0] a [N];
                a[1] = 300;
                local_vector_array = a[1];
            endfunction

            localparam int TYPEDEF_ARRAY = typedef_array();
            localparam int LOCAL_ARRAY = local_array();
            localparam int LOCAL_VECTOR_ARRAY = local_vector_array();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("TYPEDEF_ARRAY"), 4409},
        {qualified_identifier("LOCAL_ARRAY"), 105},
        {qualified_identifier("LOCAL_VECTOR_ARRAY"), 44}
    });
}

TEST(parameter_extraction, comparison_with_negative_values) {
    // A comparison gives 1 or 0. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam int EQ_WIDE = 64'hFFFF_FFFF_FFFF_FFFF == -1;
            localparam int EQ_SMALL = 32'hFFFF_FFFF == -1;
            localparam int EQ_PLAIN = 5 == 5;
            localparam int NOT_EQ = 64'hFFFF_FFFF_FFFF_FFFF != 5;
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("EQ_WIDE"), 1},
        {qualified_identifier("EQ_SMALL"), 1},
        {qualified_identifier("EQ_PLAIN"), 1},
        {qualified_identifier("NOT_EQ"), 1}
    });
}

TEST(parameter_extraction, prefix_operator_after_another_operator) {
    // A prefix operator belongs to the operand after it, not to the operator before it.
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam int A = 3 - -2;
            localparam int B = 4 * -2 + 1;
            localparam int C = (5 == -(-5)) + 10 * (6 != -6);
            localparam int E = 1 + !0 + !5;
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("A"), 5},
        {qualified_identifier("B"), -7},
        {qualified_identifier("C"), 11},
        {qualified_identifier("E"), 2}
    });
}

TEST(parameter_extraction, array_size_with_product_in_dimension) {
    // A product inside a dimension is part of the size. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam N = 4;
            localparam int X [N*3+5:0] = '{default: 0};
            localparam int Y [N+2*3:0] = '{default: 0};
            localparam int SIZE_X = $size(X);
            localparam int SIZE_Y = $size(Y);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("SIZE_X"), 18},
        {qualified_identifier("SIZE_Y"), 11}
    });
}

TEST(parameter_extraction, array_literals_follow_the_declared_bounds) {
    // A literal fills an array from its left bound, and copying an array goes position by position, left to
    // right, whatever the bounds are. Expected values are the ones Verilator gives when the arrays are
    // assigned in a procedural block (it does not copy parameter arrays that way).
    auto test_pattern = R"(
        module test_mod;
            localparam int A [3:0] = '{1, 2, 3, 4};
            localparam int B [0:3] = '{1, 2, 3, 4};
            localparam int C [0:3] = A;
            localparam int D [1:0][2:0] = '{'{1, 2, 3}, '{4, 5, 6}};
            localparam int E [0:1][0:2] = D;

            localparam int A3 = A[3];
            localparam int A0 = A[0];
            localparam int B0 = B[0];
            localparam int B3 = B[3];
            localparam int C0 = C[0];
            localparam int C3 = C[3];
            localparam int D12 = D[1][2];
            localparam int D00 = D[0][0];
            localparam int E00 = E[0][0];
            localparam int E01 = E[0][1];
            localparam int E12 = E[1][2];
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("A3"), 1},
        {qualified_identifier("A0"), 4},
        {qualified_identifier("B0"), 1},
        {qualified_identifier("B3"), 4},
        {qualified_identifier("C0"), 1},
        {qualified_identifier("C3"), 4},
        {qualified_identifier("D12"), 1},
        {qualified_identifier("D00"), 6},
        {qualified_identifier("E00"), 1},
        {qualified_identifier("E01"), 2},
        {qualified_identifier("E12"), 6}
    });
}

// The four tests below show bugs that are not fixed yet. Expected values are the ones Verilator gives.

TEST(parameter_extraction, plain_decimals_are_signed_in_comparisons) {
    // A plain decimal number is signed, so comparing it with a negative one is a signed comparison
    auto test_pattern = R"(
        module test_mod;
            localparam int GREATER_THAN_NEGATIVE = 8 > -3;
            localparam int NEGATIVE_LESS_THAN = -3 < 8;
            localparam int MINUS_ONE_BELOW_ZERO = -1 < 0;
            localparam int DIFFERENCE_BELOW_ZERO = 3 - 5 < 0;
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("GREATER_THAN_NEGATIVE"), 1},
        {qualified_identifier("NEGATIVE_LESS_THAN"), 1},
        {qualified_identifier("MINUS_ONE_BELOW_ZERO"), 1},
        {qualified_identifier("DIFFERENCE_BELOW_ZERO"), 1}
    });
}

TEST(parameter_extraction, bitwise_not_of_unsized_literal) {
    // An unsized literal is 32 bits wide, so inverting it gives 32 bits
    auto test_pattern = R"(
        module test_mod;
            localparam int SUM_WITH_NOT_ZERO = 7 + ~0;
            localparam int NOT_ZERO_IS_MINUS_ONE = ~0 == -1;
            localparam int NOT_FIVE = ~5;
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("SUM_WITH_NOT_ZERO"), 6},
        {qualified_identifier("NOT_ZERO_IS_MINUS_ONE"), 1},
        {qualified_identifier("NOT_FIVE"), -6}
    });
}

TEST(parameter_extraction, packed_parameter_element_reads) {
    // The first dimension of a packed parameter is the most significant one
    auto test_pattern = R"(
        module test_mod;
            typedef logic [3:0][7:0] quad_t;
            localparam logic [3:0][7:0] Q = 32'h04030201;
            localparam quad_t R = 32'h0A0B0C0D;

            localparam int Q_ELEMENT = Q[1];
            localparam int Q_BIT_OF_ELEMENT = Q[2][1];
            localparam int Q_TOP_ELEMENT = Q[3][0];
            localparam int R_ELEMENT = R[2];
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("Q_ELEMENT"), 2},
        {qualified_identifier("Q_BIT_OF_ELEMENT"), 1},
        {qualified_identifier("Q_TOP_ELEMENT"), 0},
        {qualified_identifier("R_ELEMENT"), 11}
    });
}

TEST(parameter_extraction, sum_of_narrow_values_keeps_its_carry) {
    // The sum is as wide as the variable it goes into, not as the operands
    auto test_pattern = R"(
        module test_mod;
            function automatic int sum_in_function();
                logic [3:0] d = 9, e = 9;
                int c;
                c = d + e;
                sum_in_function = c;
            endfunction

            localparam logic [3:0] D = 9;
            localparam logic [3:0] E = 9;
            localparam int SUM_OF_PARAMETERS = D + E;
            localparam int SUM_IN_FUNCTION = sum_in_function();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("SUM_OF_PARAMETERS"), 18},
        {qualified_identifier("SUM_IN_FUNCTION"), 18}
    });
}

TEST(parameter_extraction, parameter_real_array) {
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam real A [2] = '{1.5, 2.5};
            localparam real B [2] = '{3, 4};

            localparam int PARAM_REALS = int'(A[0] * 10.0 + A[1] * 100.0);
            localparam int PARAM_INTS_IN_REAL = int'(B[0] / 2 * 10.0);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("PARAM_REALS"), 265},
        {qualified_identifier("PARAM_INTS_IN_REAL"), 15}
    });
}

TEST(parameter_extraction, constant_function_struct_argument) {
    // An integer passed to a packed struct argument is readable through its members.
    auto test_pattern = R"(
        module test_mod;
            typedef struct packed {
                bit [3:0] hi;
                bit [3:0] lo;
            } pair_t;

            function automatic int a_struct(input pair_t v);
                a_struct = v.lo * 100 + v.hi;
            endfunction

            typedef struct packed {
                bit [3:0] top;
                pair_t inner;
            } nested_t;

            function automatic int a_nested(input nested_t v);
                a_nested = v.top * 1000 + v.inner.hi * 100 + v.inner.lo;
            endfunction

            localparam int A_STRUCT = a_struct(300);

            localparam int A_NESTED = a_nested(12'h321);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("A_STRUCT"), 1202},
        {qualified_identifier("A_NESTED"), 3201}
    });
}

TEST(parameter_extraction, constant_function_argument_width) {
    // Arguments with dimensions added to a typedef still convert their actual.
    auto test_pattern = R"(
        module test_mod;
            typedef bit [3:0] nibble_t;

            function automatic int a_packed_typedef(input nibble_t [1:0] v);
                a_packed_typedef = v * 10;
            endfunction

            typedef bit signed [3:0] snibble_t;

            function automatic int a_signed_typedef(input snibble_t [1:0] v);
                a_signed_typedef = v;
            endfunction

            localparam int A_PACKED_TYPEDEF = a_packed_typedef(300);

            localparam int A_SIGNED_TYPEDEF = a_signed_typedef(-1);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("A_PACKED_TYPEDEF"), 440},
        {qualified_identifier("A_SIGNED_TYPEDEF"), 255}
    });
}

TEST(parameter_extraction, constant_function_wide_argument_sign) {
    // A negative actual is sign extended into an argument wider than 64 bits.
    auto test_pattern = R"(
        module test_mod;
            function automatic int a_wide_sign(input bit [99:0] v);
                a_wide_sign = v[99];
            endfunction

            localparam int A_WIDE_SIGN = a_wide_sign(-1);

            localparam int A_WIDE_UNSIGNED = a_wide_sign(64'hFFFF_FFFF_FFFF_FFFF);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("A_WIDE_SIGN"), 1},
        {qualified_identifier("A_WIDE_UNSIGNED"), 0}
    });
}

TEST(parameter_extraction, constant_function_typedef_real) {
    // A typedef of real behaves as real for locals, arguments and results.
    auto test_pattern = R"(
        module test_mod;
            typedef real real_t;

            function automatic int f_typedef_local();
                real_t a;
                a = 3;
                f_typedef_local = int'(a / 2 * 10.0);
            endfunction

            function automatic real f_argument_typedef(input real_t v);
                f_argument_typedef = v / 2;
            endfunction

            function automatic real_t f_result_typedef(input int v);
                f_result_typedef = v;
                f_result_typedef = f_result_typedef / 2;
            endfunction

            localparam int F_TYPEDEF_LOCAL = f_typedef_local();

            localparam real F_ARGUMENT_TYPEDEF = f_argument_typedef(3);

            localparam real F_RESULT_TYPEDEF = f_result_typedef(3);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("F_TYPEDEF_LOCAL"), 15},
        {qualified_identifier("F_ARGUMENT_TYPEDEF"), 1.5},
        {qualified_identifier("F_RESULT_TYPEDEF"), 1.5}
    });
}

TEST(parameter_extraction, constant_function_real_array) {
    // The elements of a real array are real.
    auto test_pattern = R"(
        module test_mod;
            function automatic int f_array_element();
                real a [2];
                a[0] = 3;
                a[1] = 0;
                f_array_element = int'(a[0] / 2 * 10.0);
            endfunction

            localparam int F_ARRAY_ELEMENT = f_array_element();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("F_ARRAY_ELEMENT"), 15}
    });
}

TEST(parameter_extraction, real_arrays_with_mixed_literals_and_two_dimensions) {
    // A list with a real in it is a list of reals, and a real array can have several dimensions.
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            localparam real M [3] = '{2, 1.5, 4};
            localparam int MIXED = int'(M[0] * 10.0 + M[1] * 100.0 + M[2]);

            function automatic int two_dimensions();
                real a [2][2];
                a[0][0] = 1.5; a[1][1] = 2.5; a[0][1] = 1; a[1][0] = 0;
                two_dimensions = int'(a[0][0] * 10.0 + a[1][1] * 100.0 + a[0][1] / 2 * 1000.0);
            endfunction

            localparam int TWO_DIMENSIONS = two_dimensions();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("MIXED"), 174},
        {qualified_identifier("TWO_DIMENSIONS"), 765}
    });
}

TEST(parameter_extraction, constant_function_supported_conversions) {
    // Conversions in constant functions that must keep working.
    auto test_pattern = R"(
        module test_mod;
            localparam W = 3;

            function automatic int l_byte_unsigned();
                byte unsigned a;
                a = 200;
                l_byte_unsigned = a * 10;
            endfunction

            function automatic int l_longint_to_int();
                int a; longint b;
                b = 64'h1_0000_0005;
                a = b;
                l_longint_to_int = a / 1;
            endfunction

            function automatic int l_bit_range();
                bit [7:0] a;
                a = 0;
                a[1:0] = 7;
                l_bit_range = a;
            endfunction

            function automatic int l_real_round_array();
                int a [2];
                a[0] = 2.6;
                a[1] = 0;
                l_real_round_array = a[0] * 10;
            endfunction

            function automatic real r_int_to_real_return(input int x);
                return x;
            endfunction

            function automatic int a_byte_unsigned(input byte unsigned v);
                a_byte_unsigned = v * 10;
            endfunction

            function automatic int a_shortint(input shortint v);
                a_shortint = v * 10;
            endfunction

            function automatic longint a_int_unsigned(input int unsigned v);
                a_int_unsigned = v / 2;
            endfunction

            function automatic int a_two_dimensions(input bit [1:0][3:0] v);
                a_two_dimensions = v * 10;
            endfunction

            function automatic int a_inner(input byte v);
                a_inner = v * 10;
            endfunction
            function automatic int a_nested(input int v);
                a_nested = a_inner(v + 1);
            endfunction

            function automatic int a_expression(input byte v);
                a_expression = v * 10;
            endfunction

            function automatic int f_local_expression(input int x);
                real a;
                a = x + 1;
                f_local_expression = int'(a / 2 * 10.0);
            endfunction

            function automatic int f_shortreal();
                shortreal a;
                a = 3;
                f_shortreal = int'(a / 2 * 10.0);
            endfunction

            function automatic int f_realtime();
                realtime a;
                a = 3;
                f_realtime = int'(a / 2 * 10.0);
            endfunction

            localparam int L_BYTE_UNSIGNED = l_byte_unsigned();

            localparam int L_LONGINT_TO_INT = l_longint_to_int();

            localparam int L_BIT_RANGE = l_bit_range();

            localparam int L_REAL_ROUND_ARRAY = l_real_round_array();

            localparam real R_INT_TO_REAL_RETURN = r_int_to_real_return(3) / 2;

            localparam int A_BYTE_UNSIGNED = a_byte_unsigned(200);

            localparam int A_SHORTINT = a_shortint(70000);

            localparam int A_INT_UNSIGNED = a_int_unsigned(-1);

            localparam int A_TWO_DIMENSIONS = a_two_dimensions(300);

            localparam int A_NESTED = a_nested(299);

            localparam int A_EXPRESSION = a_expression(W * 100);

            localparam int F_LOCAL_EXPRESSION = f_local_expression(4);

            localparam int F_SHORTREAL = f_shortreal();

            localparam int F_REALTIME = f_realtime();
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("L_BYTE_UNSIGNED"), 2000},
        {qualified_identifier("L_LONGINT_TO_INT"), 5},
        {qualified_identifier("L_BIT_RANGE"), 3},
        {qualified_identifier("L_REAL_ROUND_ARRAY"), 30},
        {qualified_identifier("R_INT_TO_REAL_RETURN"), 1.5},
        {qualified_identifier("A_BYTE_UNSIGNED"), 2000},
        {qualified_identifier("A_SHORTINT"), 44640},
        {qualified_identifier("A_INT_UNSIGNED"), 2147483647},
        {qualified_identifier("A_TWO_DIMENSIONS"), 440},
        {qualified_identifier("A_NESTED"), 440},
        {qualified_identifier("A_EXPRESSION"), 440},
        {qualified_identifier("F_LOCAL_EXPRESSION"), 25},
        {qualified_identifier("F_SHORTREAL"), 15},
        {qualified_identifier("F_REALTIME"), 15}
    });
}

TEST(parameter_extraction, constant_function_system_call_ranges) {
    // System function calls in the ranges of results, locals and arguments give
    // the width values are converted to.
    auto test_pattern = R"(
        module test_mod;
            localparam W = 9;

            function automatic logic [$clog2(W)-1:0] s_result(input int x);
                s_result = x;
            endfunction

            function automatic int s_local();
                logic [$clog2(W):0] a;
                a = 40;
                s_local = a * 10;
            endfunction

            function automatic int s_argument(input logic [$clog2(W)-1:0] v);
                s_argument = v * 10;
            endfunction

            function automatic logic [$clog2(W + 8) - 1 : 0] s_expression(input int x);
                s_expression = x;
            endfunction

            localparam int S_RESULT = s_result(20);
            localparam int S_LOCAL = s_local();
            localparam int S_ARGUMENT = s_argument(20);
            localparam int S_EXPRESSION = s_expression(40);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("S_RESULT"), 4},
        {qualified_identifier("S_LOCAL"), 80},
        {qualified_identifier("S_ARGUMENT"), 40},
        {qualified_identifier("S_EXPRESSION"), 8}
    });
}

TEST(parameter_extraction, constant_function_arguments_declared_in_body_with_dimensions) {
    // Each name keeps its own dimensions. Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            function automatic int body_args;
                input int x [2];
                input int y [0:1], z;
                body_args = x[0]*10 + x[1] + y[0] + y[1] + z;
            endfunction

            localparam int X [2] = '{1, 2};
            localparam int Y [0:1] = '{3, 4};
            localparam int BODY_ARGS = body_args(X, Y, 5);
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    ASSERT_TRUE(defaults.contains(qualified_identifier("BODY_ARGS")));
    EXPECT_EQ(resolved_parameter(24), defaults.at(qualified_identifier("BODY_ARGS")));
}

TEST(parameter_extraction, constant_function_array_literal_arguments) {
    // An array literal passed to a function takes the shape of the argument it is bound to.
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            function automatic int body_args;
                input int x [2];
                input int y [0:1], z;
                body_args = x[0]*10 + x[1] + y[0] + y[1] + z;
            endfunction

            function automatic int header_args(input int x [3], input int y);
                header_args = x[0]*100 + x[1]*10 + x[2] + y;
            endfunction

            localparam int BODY_ARGS = body_args('{1, 2}, '{3, 4}, 5);
            localparam int HEADER_ARGS = header_args('{1, 2, 3}, 4);
        endmodule
    )";

    check_constant_function_values(test_pattern, {
        {qualified_identifier("BODY_ARGS"), 24},
        {qualified_identifier("HEADER_ARGS"), 127}
    });
}

TEST(parameter_extraction, constant_function_several_variables_per_declaration) {
    // Every name of a declaration is a variable of its own, with its own dimensions and initializer.
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            function automatic int several_locals();
                int a [2], b [0:2], c;
                a[0] = 1; a[1] = 2; b[0] = 3; b[2] = 4; c = 5;
                several_locals = a[0]*10000 + a[1]*1000 + b[0]*100 + b[2]*10 + c;
            endfunction

            function automatic int several_initializers();
                int a = 3, b = a + 1, c;
                logic [3:0] d = 4'h9, e = 4'h1;
                c = d + e;
                several_initializers = a*1000 + b*100 + c;
            endfunction

            function automatic int several_structs();
                struct packed { logic [3:0] hi; logic [3:0] lo; } p, q;
                p = 8'h12; q = 8'h34;
                several_structs = p*1000 + q;
            endfunction

            function automatic int several_enums();
                enum logic [1:0] {A, B, C} s, t;
                s = B; t = C;
                several_enums = s*10 + t;
            endfunction

            localparam int LOCALS = several_locals();
            localparam int INITIALIZERS = several_initializers();
            localparam int STRUCTS = several_structs();
            localparam int ENUMS = several_enums();
        endmodule
    )";

    sv_analyzer analyzer;

    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("LOCALS"), 12345},
        {qualified_identifier("INITIALIZERS"), 3410},
        {qualified_identifier("STRUCTS"), 18052},
        {qualified_identifier("ENUMS"), 12}
    };
    for(const auto& [name, value]:check_defaults){
        ASSERT_TRUE(defaults.contains(name)) << name.get_name();
        EXPECT_EQ(value, defaults.at(name)) << name.get_name();
    }
}
