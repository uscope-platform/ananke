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

#include "analysis/HDL_ast_builder_v2.hpp"
#include "data_model/data_store.hpp"
#include "data_model/settings_store.hpp"


using namespace std::string_literals;

TEST(parameter_extraction, struct_typed_parameter) {
    auto test_pattern = R"(
        module test_mod #()();
            typedef struct packed {
                int field_a;
                int field_b;
            } my_struct_t;
            parameter my_struct_t struct_param = '{42, 17};
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    std::shared_ptr<HDL_parameter> p;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "struct_param") p = d;
    ASSERT_NE(p, nullptr);
    HDL_struct_type check_struct;
    check_struct.packed = true;
    struct_member m;
    m.name = "field_a";
    auto t1 = Type_engine::create_primitive_type("int");
    m.type = t1;
    check_struct.member.emplace_back(m);
    m.name = "field_b";
    auto t2 = Type_engine::create_primitive_type("int");
    m.type = t2;
    check_struct.member.emplace_back(m);

    ASSERT_TRUE(p->get_type()->is<HDL_struct_type>());
    EXPECT_EQ(check_struct, p->get_type()->as<HDL_struct_type>());

    Concatenation c;
    c.add_component(std::make_shared<Numeric_token>("42"));
    c.add_component(std::make_shared<Numeric_token>("17"));
    EXPECT_TRUE(p->get_expression()->is<Concatenation>());
    EXPECT_EQ(p->get_expression()->as<Concatenation>(), c);

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_param");
    EXPECT_EQ(defaults[check_id], static_cast<uint64_t>(180388626449));
}




TEST(parameter_extraction, nested_struct_parameter) {
    auto test_pattern = R"(
        module test_mod #()();

            typedef struct packed {
              reg [7:0] field_a;
              reg [7:0] field_b;
            } inner_struct;

            typedef struct packed {
                inner_struct nested;
              reg [15:0] field_c;
            } outer_struct;

            parameter outer_struct struct_param = '{'{8'hCA, 8'hFE},16'hBEBE};

        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    std::shared_ptr<HDL_parameter> p;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "struct_param") p = d;
    ASSERT_NE(p, nullptr);


    ASSERT_TRUE(p->get_type()->is<HDL_struct_type>());
    ASSERT_EQ(p->get_type()->as<HDL_struct_type>().member[0].name, "nested");
    ASSERT_TRUE(p->get_type()->as<HDL_struct_type>().member[0].type->is<HDL_struct_type>());

    Concatenation outer_c, inner_c;
    inner_c.add_component(std::make_shared<Numeric_token>("8'hCA"));
    inner_c.add_component(std::make_shared<Numeric_token>("8'hFE"));
    outer_c.add_component(std::make_shared<Concatenation>(inner_c));
    outer_c.add_component(std::make_shared<Numeric_token>("16'hBEBE"));
    EXPECT_TRUE(p->get_expression()->is<Concatenation>());
    EXPECT_EQ(p->get_expression()->as<Concatenation>(), outer_c);

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_param");
    EXPECT_EQ(defaults[check_id], static_cast<uint64_t>(3405692606));
}


TEST(parameter_extraction, packed_struct_access_initialization) {
    auto test_pattern = R"(
        module test_mod #()();
            typedef struct packed {
                int field_a;
                int field_b;
            } my_struct_t;
            parameter my_struct_t struct_param = '{42, 17};
            parameter integer struct_access_param = struct_param.field_b;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_access_param");
    EXPECT_EQ(defaults[check_id], 17);
}



TEST(parameter_extraction, nested_packed_struct_access_initialization) {
    auto test_pattern = R"(
        module test_mod #()();

            typedef struct packed {
              reg [7:0] field_a;
              reg [7:0] field_b;
            } inner_struct;

            typedef struct packed {
                inner_struct nested;
              reg [15:0] field_c;
            } outer_struct;

            parameter outer_struct struct_param = '{'{8'hCA, 8'hFE},16'hBEBE};
            parameter integer struct_access_param = struct_param.nested.field_b;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_access_param");
    EXPECT_EQ(defaults[check_id], 254);
}


TEST(parameter_extraction, inline_nested_struct_parameter) {
    auto test_pattern = R"(
        module test_mod #()();
            typedef struct packed {
                struct packed {
                    reg [7:0] field_a;
                    reg [7:0] field_b;
                } nested;
                reg [15:0] field_c;
            } outer_struct;

            parameter outer_struct struct_param = '{'{8'hCA, 8'hFE},16'hBEBE};

        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    std::shared_ptr<HDL_parameter> p;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "struct_param") p = d;
    ASSERT_NE(p, nullptr);

    HDL_struct_type inner_check;
    inner_check.packed = true;
    struct_member m;
    m.name = "field_a";
    HDL_simple_type byte_type;
    byte_type.set_packed_dimensions({
        {std::make_shared<Numeric_token>("7"), std::make_shared<Numeric_token>("0"), true}
    });
    m.type = std::make_shared<HDL_simple_type>(byte_type);
    inner_check.member.push_back(m);
    m.name = "field_b";
    m.type = std::make_shared<HDL_simple_type>(byte_type);
    inner_check.member.push_back(m);

    HDL_struct_type outer_check;
    outer_check.packed = true;
    struct_member m2;
    m2.name = "nested";
    m2.type = std::make_shared<HDL_struct_type>(inner_check);
    outer_check.member.push_back(m2);
    m2 = {};
    m2.name = "field_c";
    HDL_simple_type word_type;
    word_type.set_packed_dimensions({
        {std::make_shared<Numeric_token>("15"), std::make_shared<Numeric_token>("0"), true}
    });
    m2.type = std::make_shared<HDL_simple_type>(word_type);
    outer_check.member.push_back(m2);

    ASSERT_TRUE(p->get_type()->is<HDL_struct_type>());
    EXPECT_EQ(outer_check, p->get_type()->as<HDL_struct_type>());

    Concatenation outer_c, inner_c;
    inner_c.add_component(std::make_shared<Numeric_token>("8'hCA"));
    inner_c.add_component(std::make_shared<Numeric_token>("8'hFE"));
    outer_c.add_component(std::make_shared<Concatenation>(inner_c));
    outer_c.add_component(std::make_shared<Numeric_token>("16'hBEBE"));
    EXPECT_TRUE(p->get_expression()->is<Concatenation>());
    EXPECT_EQ(p->get_expression()->as<Concatenation>(), outer_c);

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_param");
    EXPECT_EQ(defaults[check_id], static_cast<uint64_t>(3405692606));
}


TEST(parameter_extraction, inline_nested_struct_access_initialization) {
    auto test_pattern = R"(
        module test_mod #()();

            typedef struct packed {
                struct packed {
                    reg [7:0] field_a;
                    reg [7:0] field_b;
                } nested;
                reg [15:0] field_c;
            } outer_struct;

            parameter outer_struct struct_param = '{'{8'hCA, 8'hFE},16'hBEBE};
            parameter integer struct_access_param = struct_param.nested.field_b;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_access_param");
    EXPECT_EQ(defaults[check_id], 254);
}


TEST(parameter_extraction, struct_unpacked_parameter) {
    auto test_pattern = R"(
        module test_mod #()();
            typedef struct {
                int field_a;
                int field_b;
            } my_struct_t;
            parameter my_struct_t struct_param = '{42, 17};
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    std::shared_ptr<HDL_parameter> p;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "struct_param") p = d;
    ASSERT_NE(p, nullptr);
    HDL_struct_type check_struct;
    struct_member m;
    m.name = "field_a";
    auto t1 = Type_engine::create_primitive_type("int");
    m.type = t1;
    check_struct.member.emplace_back(m);
    m.name = "field_b";
    auto t2 = Type_engine::create_primitive_type("int");
    m.type = t2;
    check_struct.member.emplace_back(m);

    ASSERT_TRUE(p->get_type()->is<HDL_struct_type>());
    EXPECT_EQ(check_struct, p->get_type()->as<HDL_struct_type>());

    Concatenation c;
    c.add_component(std::make_shared<Numeric_token>("42"));
    c.add_component(std::make_shared<Numeric_token>("17"));
    EXPECT_TRUE(p->get_expression()->is<Concatenation>());
    EXPECT_EQ(p->get_expression()->as<Concatenation>(), c);

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    auto expected_values = array_value<hdl_integer>::from_list({42, 17});

    std::map<qualified_identifier, resolved_parameter> check_defaults  = {
        {qualified_identifier("struct_param"), expected_values},
        {qualified_identifier("","struct_param", "field_a"), hdl_integer(42)},
        {qualified_identifier("","struct_param", "field_b"), hdl_integer(17)}
    };
    EXPECT_EQ(defaults, check_defaults);
}




TEST(parameter_extraction, unpacked_struct_access_initialization) {
    auto test_pattern = R"(
        module test_mod #()();
            typedef struct {
                int field_a;
                int field_b;
            } my_struct_t;
            parameter my_struct_t struct_param = '{12, 32};
            parameter integer struct_access_param = struct_param.field_b;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("struct_access_param");
    EXPECT_EQ(defaults[check_id], 32);

}

TEST(parameter_extraction, packed_struct_parametrized_member_width) {
    auto test_pattern = R"(
        module test_mod #(
            parameter WIDTH = 8
        )();
            typedef struct packed {
                int field_a;
                logic [WIDTH-1:0] field_b;
            } my_struct_t;
            parameter my_struct_t s = '{42, 17};
            parameter integer extracted = s.field_b;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    qualified_identifier s_id = qualified_identifier("s");
    ASSERT_TRUE(defaults.contains(s_id));
    EXPECT_EQ(defaults[s_id], static_cast<uint64_t>(10769));

    qualified_identifier ext_id = qualified_identifier("extracted");
    ASSERT_TRUE(defaults.contains(ext_id));
    EXPECT_EQ(defaults[ext_id], 17);
}

TEST(parameter_extraction, packed_struct_parametrized_member_width_wide) {
    auto test_pattern = R"(
        module test_mod #(
            parameter WIDTH = 16
        )();
            typedef struct packed {
                logic [WIDTH-1:0] field_a;
                logic [WIDTH-1:0] field_b;
            } my_struct_t;
            parameter my_struct_t s = '{1000, 50000};
            parameter integer extracted = s.field_a;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    qualified_identifier s_id = qualified_identifier("s");
    ASSERT_TRUE(defaults.contains(s_id));
    uint64_t expected = 65586000;
    EXPECT_EQ(defaults[s_id], expected);

    qualified_identifier ext_id = qualified_identifier("extracted");
    ASSERT_TRUE(defaults.contains(ext_id));
    EXPECT_EQ(defaults[ext_id], 1000);

    // Verify struct field entries in solved parameters
    qualified_identifier fa_id("field_a");
    fa_id.set_instance_prefix({"s"});
    ASSERT_TRUE(defaults.contains(fa_id));
    EXPECT_EQ(defaults[fa_id], 1000);

    qualified_identifier fb_id("field_b");
    fb_id.set_instance_prefix({"s"});
    ASSERT_TRUE(defaults.contains(fb_id));
    EXPECT_EQ(defaults[fb_id], 50000);
}


TEST(parameter_extraction, anonymous_packed_struct_typed_parameter) {
    auto test_pattern = R"(
        module test_mod #()();
            struct packed {
                int field_a;
                int field_b;
            } anon_struct = '{42, 17};
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    std::shared_ptr<HDL_parameter> p;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "anon_struct") p = d;
    ASSERT_NE(p, nullptr);
    ASSERT_TRUE(p->get_type()->is<HDL_struct_type>());
    auto &st = p->get_type()->as<HDL_struct_type>();
    EXPECT_TRUE(st.packed);
    ASSERT_EQ(st.member.size(), 2);
    EXPECT_EQ(st.member[0].name, "field_a");
    ASSERT_TRUE(st.member[0].type != nullptr);
    dimension_t check_dim;
    check_dim.packed = true;
    check_dim.first_bound = std::make_shared<Numeric_token>(31, 32);
    check_dim.second_bound = std::make_shared<Numeric_token>(0, 32);
    ASSERT_EQ(st.member[0].type->as<HDL_simple_type>().get_packed_dimensions()[0],check_dim);
    EXPECT_EQ(st.member[1].name, "field_b");
    ASSERT_TRUE(st.member[1].type != nullptr);
    ASSERT_EQ(st.member[1].type->as<HDL_simple_type>().get_packed_dimensions()[0],check_dim);

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    qualified_identifier check_id = qualified_identifier("anon_struct");
    EXPECT_EQ(defaults[check_id], static_cast<uint64_t>(180388626449));
}

TEST(parameter_extraction, anonymous_unpacked_struct_parameter) {
    auto test_pattern = R"(
        module test_mod #()();
            struct {
                int field_a;
                int field_b;
            } anon_struct =  '{42, 17};
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    std::shared_ptr<HDL_parameter> p;
    for (const auto &d : resource.get_parameter_statements())
        if (d->get_name() == "anon_struct") p = d;
    ASSERT_NE(p, nullptr);
    ASSERT_TRUE(p->get_type()->is<HDL_struct_type>());
    auto &st = p->get_type()->as<HDL_struct_type>();
    EXPECT_FALSE(st.packed);
    ASSERT_EQ(st.member.size(), 2);
    EXPECT_EQ(st.member[0].name, "field_a");
    ASSERT_TRUE(st.member[0].type != nullptr);
    EXPECT_EQ(st.member[1].name, "field_b");
    ASSERT_TRUE(st.member[1].type != nullptr);

    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    auto expected_values = array_value<hdl_integer>::from_list({42, 17});
    qualified_identifier sid = qualified_identifier("anon_struct");
    EXPECT_EQ(defaults[sid], expected_values);
}

TEST(parameter_extraction, enum_typedef_parameter) {
    auto test_pattern = R"(
        module test_mod ();
            typedef enum { IDLE, RUN, DONE } state_t;
            parameter state_t S = IDLE;
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto typedefs = resource.get_typedefs();
    ASSERT_TRUE(typedefs.contains("state_t"));
    EXPECT_TRUE(typedefs.at("state_t")->is<HDL_enum_type>());
    auto &et = typedefs.at("state_t")->as<HDL_enum_type>();
    EXPECT_EQ(et.members.size(), 3);
    EXPECT_EQ(et.members[0].name, "IDLE");
    EXPECT_EQ(et.members[1].name, "RUN");
    EXPECT_EQ(et.members[2].name, "DONE");
    EXPECT_EQ(et.members[0].value.value(), 0);
    EXPECT_EQ(et.members[1].value.value(), 1);
    EXPECT_EQ(et.members[2].value.value(), 2);
}

TEST(parameter_extraction, enum_parameter_evaluation) {
    auto test_pattern = R"(
        module test_mod ();
            typedef enum { IDLE, RUN, DONE } state_t;
            parameter state_t S = RUN;
            parameter V = S + 1;
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(defaults.at(qualified_identifier("S")).get_integer(), 1);
    EXPECT_EQ(defaults.at(qualified_identifier("V")).get_integer(), 2);
}

TEST(parameter_extraction, enum_with_explicit_values) {
    auto test_pattern = R"(
        module test_mod ();
            typedef enum { A = 10, B = 20, C = 30 } vals_t;
            parameter vals_t X = B;
            parameter Y = X + A;
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(defaults.at(qualified_identifier("X")).get_integer(), 20);
    EXPECT_EQ(defaults.at(qualified_identifier("Y")).get_integer(), 30);
}

TEST(parameter_extraction, union_typedef_parameter) {
    auto test_pattern = R"(
        module test_mod ();
            typedef union { logic [31:0] raw; struct packed { logic [15:0] hi; logic [15:0] lo; } split; } word_t;
        endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto typedefs = resource.get_typedefs();
    ASSERT_TRUE(typedefs.contains("word_t"));
    EXPECT_TRUE(typedefs.at("word_t")->is<HDL_union_type>());
}

TEST(parameter_extraction, package_union_parameter) {
    auto test_pattern = R"(
        package my_types_pkg;
            typedef union packed {
                logic [15:0] raw;
                struct packed {
                    logic [7:0] hi;
                    logic [7:0] lo;
                } bytes;
            } bus_val_u;
        endpackage

        module test_mod #(
            parameter my_types_pkg::bus_val_u DEFAULT_VAL = 16'hABCD,
            parameter test_field_access = DEFAULT_VAL.bytes.hi
        )();
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"test_mod"}))[0];

    ASSERT_TRUE(ast_v2->has_parameter("DEFAULT_VAL"));
    auto val_param = ast_v2->find_value_parameter("DEFAULT_VAL");
    ASSERT_NE(val_param, nullptr);
    auto val = val_param->get_numeric_value();
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val.value().get_value(), 0xABCD);

    ASSERT_TRUE(ast_v2->has_parameter("test_field_access"));
    auto field_param = ast_v2->find_value_parameter("test_field_access");
    ASSERT_NE(field_param, nullptr);
    auto field_val = field_param->get_numeric_value();
    ASSERT_TRUE(field_val.has_value());
    EXPECT_EQ(field_val.value().get_value(), 0xAB);
}

TEST(parameter_extraction, inline_enum_variable) {
    auto test_pattern = R"(
module test_mod (
    input wire clock,
    input wire reset
);
    enum logic [2:0] {
        idle_state,
        active_state,
        done_state
    } state;
endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    EXPECT_FALSE(resources.get_content().empty());
}

TEST(parameter_extraction, inline_enum_with_parameters) {
    auto test_pattern = R"(
module test_mod (
    input wire clock,
    input wire reset
);
    parameter W = 8;
    enum logic [1:0] {
        idle_state,
        active_state
    } state;
    localparam V = W + 1;
endmodule
    )";
    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto defaults = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(defaults.at(qualified_identifier("W")).get_integer(), 8);
    EXPECT_EQ(defaults.at(qualified_identifier("V")).get_integer(), 9);
}



TEST(parameter_extraction, int_to_struct_cast) {
    auto test_pattern = R"(
    package pkg;
        typedef struct packed {
            int unsigned a;
            bit          b;
        } my_struct_t;

        localparam my_struct_t TEST_ZERO = my_struct_t'(0);
        localparam my_struct_t TEST_VAL  = my_struct_t'(5);
    endpackage
)";

    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value().get_content();
    auto& pkg = resources[0]->as<hdl_package_statement>();
    auto solved = parameter_solver::process_parameters(pkg.get_parameter_statements(), {});

    ASSERT_EQ(0, solved.at(qualified_identifier("TEST_ZERO")).get_integer());
    ASSERT_EQ(5, solved.at(qualified_identifier("TEST_VAL")).get_integer());
}


TEST(parameter_extraction, cross_package_enum_init) {
    auto test_pattern = R"(

        package type_pkg;
            /// Cache type parameter
            typedef enum logic [2:0] {
                WB = 0,
                WT = 1,
                HPDCACHE_WT = 2,
                HPDCACHE_WB = 3,
                HPDCACHE_WT_WB = 4
              } cache_type_t;

        endpackage

    package pkg;


        /// Cache type parameter
        typedef enum logic [2:0] {
            WB = 0,
            WT = 1,
            HPDCACHE_WT = 2,
            HPDCACHE_WB = 3,
            HPDCACHE_WT_WB = 4
          } cache_type_t;

        localparam type_pkg::cache_type_t CVA6ConfigDcacheType = type_pkg::WT;

    endpackage
)";

    sv_analyzer analyzer;

    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    d_store->store_file({"/dev/zero", "file_hash", file});
    std::shared_ptr<hdl_package_statement> p_pkg = std::static_pointer_cast<hdl_package_statement>(resources[1]);

    parameter_solver::propagate_types(p_pkg, d_store);
    auto pkg_context = package_solver().retrieve(p_pkg->get_parameter_statements(), d_store);
    auto solved = parameter_solver::process_parameters(p_pkg->get_parameter_statements(), pkg_context);

    ASSERT_EQ(1, solved.at(qualified_identifier("CVA6ConfigDcacheType")).get_integer().get_value());
}



TEST(parameter_extraction, array_of_struct_nested_literals) {
    // Unpacked array of structs with nested literals: the outer '{...} is an
    // array literal (one entry per element), not a struct literal for the
    // element type. Pre-fix the [0:N-1] dims on the typedef reference were
    // dropped, sizing the outer literal as the 2-member struct ("5 components
    // for 2 members") and defaulting the parameter to 0 (wrong type).
    auto test_pattern = R"(
package fp_pkg;
    typedef struct packed {
        int unsigned exp_bits;
        int unsigned man_bits;
    } fp_encoding_t;
    localparam int unsigned NUM = 5;
endpackage

module test_mod #()();
    localparam fp_pkg::fp_encoding_t [0:fp_pkg::NUM-1] TAB = '{
        '{8, 23}, '{11, 52}, '{5, 10}, '{5, 2}, '{8, 7}
    };
endmodule
)";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    std::shared_ptr<hdl_resource_statement> mod;
    for (auto &r : resources) {
        if (!r->is<hdl_resource_statement>()) continue;
        auto res = std::static_pointer_cast<hdl_resource_statement>(r);
        if (res->getName() == "test_mod") mod = res;
    }
    ASSERT_TRUE(mod);

    parameter_solver::propagate_types(mod, d_store);
    auto mod_context = package_solver().retrieve(mod->get_parameter_statements(), d_store);
    auto solved = parameter_solver::process_parameters(mod->get_parameter_statements(), mod_context);

    auto expected = array_value<hdl_integer>::from_list({
        static_cast<hdl_integer>((8LL << 32) | 23),
        static_cast<hdl_integer>((11LL << 32) | 52),
        static_cast<hdl_integer>((5LL << 32) | 10),
        static_cast<hdl_integer>((5LL << 32) | 2),
        static_cast<hdl_integer>((8LL << 32) | 7)
    });
    EXPECT_EQ(solved.at(qualified_identifier("TAB")), expected);
}

TEST(parameter_extraction, packed_struct_two_dimensional_member_arrays) {
    // PMA shape (cva6_cfg_t): packed members whose two dimensions both extend
    // the primitive base type. Both must stay packed so the member widths
    // multiply; routing the second to unpacked collapses every member to
    // width 1 and the whole struct solves to garbage.
    auto test_pattern = R"(
package pma_pkg;
    localparam int unsigned NR = 2;
    typedef struct packed {
        logic [NR-1:0][7:0] base;
        logic [NR-1:0][7:0] len;
    } pma_t;
    localparam pma_t CFG = '{
        '{8'h11, 8'h22},
        '{8'h33, 8'h44}
    };
endpackage
)";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    std::shared_ptr<hdl_package_statement> pkg;
    for (auto &r : resources) {
        auto res = std::static_pointer_cast<hdl_package_statement>(r);
        if (res->getName() == "pma_pkg") pkg = res;
    }
    ASSERT_TRUE(pkg);

    parameter_solver::propagate_types(pkg, d_store);
    auto pkg_context = package_solver().retrieve(pkg->get_parameter_statements(), d_store);
    auto solved = parameter_solver::process_parameters(pkg->get_parameter_statements(), pkg_context);

    EXPECT_EQ(solved.at(qualified_identifier("CFG")).get_integer().get_value(), 0x11223344);
    qualified_identifier base_id("base");
    base_id.set_instance_prefix({"CFG"});
    qualified_identifier len_id("len");
    len_id.set_instance_prefix({"CFG"});
    EXPECT_EQ(solved.at(base_id).get_integer().get_value(), 0x1122);
    EXPECT_EQ(solved.at(len_id).get_integer().get_value(), 0x3344);
}


TEST(parameter_extraction, array_of_struct_same_file_typedef) {
    // Same as array_of_struct_nested_literals but with a bare same-file
    // typedef reference: exercises the registry-clone path in finalize_type
    // (shared typedef object must not be polluted with dimensions).
    auto test_pattern = R"(
module test_mod #()();
    typedef struct packed {
        int unsigned a;
        int unsigned b;
    } my_t;
    localparam my_t [0:1] ARR = '{'{1, 2}, '{3, 4}};
endmodule
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto solved = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    auto expected = array_value<hdl_integer>::from_list({
        static_cast<hdl_integer>((1LL << 32) | 2),
        static_cast<hdl_integer>((3LL << 32) | 4)
    });
    EXPECT_EQ(solved.at(qualified_identifier("ARR")), expected);
}

TEST(parameter_extraction, struct_enum_member_packed_width) {
    auto test_pattern = R"(
package p;
    typedef enum logic [1:0] {A, B, C} e_t;
    typedef struct packed {
        e_t f;
        logic g;
    } s_t;
    localparam W = $bits(s_t);
endpackage
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_package_statement>();

    auto solved = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("W")).get_integer().get_value(), 3);
}

TEST(parameter_extraction, bits_of_struct_with_array_member) {
    auto test_pattern = R"(
package p;
    typedef logic [7:0] byte_t;
    typedef byte_t [0:1] bytes_t;
    typedef struct packed {
        bytes_t m;
        logic g;
    } s_t;
    localparam W = $bits(s_t);
endpackage
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_package_statement>();

    auto solved = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("W")).get_integer().get_value(), 17);
}

TEST(parameter_extraction, packed_struct_literal_with_array_member) {
    auto test_pattern = R"(
package p;
    typedef logic [7:0] byte_t;
    typedef byte_t [0:1] bytes_t;
    typedef struct packed {
        bytes_t m;
        logic g;
    } s_t;
    localparam s_t V = '{'{8'h11, 8'h22}, 1'b1};
endpackage
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_package_statement>();

    auto solved = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("V")).get_integer().get_value(), 0x2245);

    qualified_identifier m_id("m");
    m_id.set_instance_prefix({"V"});
    ASSERT_TRUE(solved.contains(m_id));
    auto arr = solved.at(m_id).get_int_array();
    EXPECT_EQ(arr.at({0}).value().get_value(), 0x11);
    EXPECT_EQ(arr.at({1}).value().get_value(), 0x22);
}

TEST(parameter_extraction, package_literal_bare_enum_member) {

    auto test_pattern = R"(
package p;
    typedef enum logic [1:0] {A, B, C} e_t;
    typedef struct packed {
        e_t f;
        logic g;
    } s_t;
    localparam s_t V = '{B, 1'b1};
endpackage
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_package_statement>();

    auto solved = parameter_solver::process_parameters(resource.get_parameter_statements(), {});
    EXPECT_EQ(solved.at(qualified_identifier("V")).get_integer().get_value(), 3);
}

TEST(parameter_extraction, single_bound_dimension_completed) {
    auto test_pattern = R"(
package p;
    typedef logic [7:0] arr_t [4];
endpackage
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_package_statement>();

    auto typedefs = resource.get_typedefs();
    ASSERT_TRUE(typedefs.contains("arr_t"));
    auto dims = typedefs["arr_t"]->as<HDL_simple_type>().get_unpacked_dimensions();
    ASSERT_EQ(dims.size(), 1);
    EXPECT_TRUE(dims[0].first_bound != nullptr);
    EXPECT_TRUE(dims[0].second_bound != nullptr);
}

TEST(parameter_extraction, enum_unpacked_array_parameter) {
    // Enum-base typedef chain (e.g. unit_type_t [0:NUM-1]): trailing unpacked
    // dims must fuse onto a cloned HDL_enum_type, preserving members and base
    // type. Pre-fix the chain degraded to HDL_simple_type and element enum
    // values were lost downstream.
    auto test_pattern = R"(
module test_mod #()();
    localparam int unsigned NUM_FMT = 2;
    typedef enum logic [1:0] {DISABLED, PARALLEL, MERGED} unit_type_t;
    typedef unit_type_t [0:NUM_FMT-1] fmt_unit_types_t;
    typedef fmt_unit_types_t [0:1] opgrp_fmt_unit_types_t;
    localparam fmt_unit_types_t ARR = '{PARALLEL, MERGED};
endmodule
)";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto typedefs = resource.get_typedefs();
    ASSERT_TRUE(typedefs.contains("unit_type_t"));
    ASSERT_TRUE(typedefs.contains("fmt_unit_types_t"));
    ASSERT_TRUE(typedefs.contains("opgrp_fmt_unit_types_t"));

    auto &base = typedefs["unit_type_t"]->as<HDL_enum_type>();
    EXPECT_TRUE(base.get_unpacked_dimensions().empty());
    EXPECT_TRUE(base.is_scalar());
    ASSERT_EQ(base.members.size(), 3);
    EXPECT_EQ(base.members[0].name, "DISABLED");
    EXPECT_EQ(base.members[1].name, "PARALLEL");
    EXPECT_EQ(base.members[2].name, "MERGED");

    ASSERT_TRUE(typedefs["fmt_unit_types_t"]->is<HDL_enum_type>());
    auto &fmt = typedefs["fmt_unit_types_t"]->as<HDL_enum_type>();
    EXPECT_FALSE(fmt.is_scalar());
    ASSERT_EQ(fmt.get_unpacked_dimensions().size(), 1);
    EXPECT_EQ(fmt.members, base.members);
    ASSERT_TRUE(fmt.base_type != nullptr);

    ASSERT_TRUE(typedefs["opgrp_fmt_unit_types_t"]->is<HDL_enum_type>());
    auto &opgrp = typedefs["opgrp_fmt_unit_types_t"]->as<HDL_enum_type>();
    ASSERT_EQ(opgrp.get_unpacked_dimensions().size(), 2);
    EXPECT_EQ(opgrp.members, base.members);

    // The shared base object must be unpolluted by the merge.
    EXPECT_TRUE(typedefs["unit_type_t"]->as<HDL_enum_type>().get_unpacked_dimensions().empty());

    auto solved = parameter_solver::process_parameters(resource.get_parameter_statements(), {});

    auto expected = array_value<hdl_integer>::from_list({
        static_cast<hdl_integer>(1),
        static_cast<hdl_integer>(2)
    });
    EXPECT_EQ(solved.at(qualified_identifier("ARR")), expected);
}

TEST(parameter_extraction, function_loop_body_capture) {
    // Statements in function for-loop bodies (scalar accumulation): the body
    // comes out empty so the function returns the initializer.
    auto test_pattern = R"(
package p;
    function automatic int pidx(logic [4:0] cfg);
        automatic int res = 0;
        for (int i = 0; i < 5; i++)
            res = res + cfg[i];
        return res;
    endfunction
endpackage

module test_mod #()();
    function automatic int midx(logic [4:0] cfg);
        automatic int res = 0;
        for (int i = 0; i < 5; i++)
            res = res + cfg[i];
        return res;
    endfunction
    localparam int M_IDX = midx(5'b10101);
    localparam int P_IDX = p::pidx(5'b10101);
endmodule
)";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", file});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"test_mod"}))[0];

    ASSERT_TRUE(ast_v2->has_parameter("M_IDX"));
    auto midx_param = ast_v2->find_value_parameter("M_IDX");
    ASSERT_NE(midx_param, nullptr);
    EXPECT_EQ(midx_param->get_numeric_value(), 3);
    ASSERT_TRUE(ast_v2->has_parameter("P_IDX"));
    auto pidx_param = ast_v2->find_value_parameter("P_IDX");
    ASSERT_NE(pidx_param, nullptr);
    EXPECT_EQ(pidx_param->get_numeric_value(), 3);
}

TEST(parameter_extraction, function_nested_call_arithmetic) {
    // Nested calls combined with arithmetic in a function return.
    auto test_pattern = R"(
package p;
    typedef struct packed {
        int unsigned exp_bits;
        int unsigned man_bits;
    } e_t;
    localparam e_t [0:1] TAB = '{'{8, 23}, '{11, 52}};
    typedef enum logic [0:0] {A0, A1} fmt_e;

    function automatic int unsigned fget(fmt_e fmt);
        return TAB[fmt].exp_bits;
    endfunction

    function automatic int unsigned fcall_mul();
        return fget(fmt_e'(1)) * 10;
    endfunction

    function automatic int unsigned fcall_add();
        return fget(fmt_e'(0)) + fget(fmt_e'(1));
    endfunction
endpackage

module test_mod #()();
    localparam int unsigned B_MUL = p::fcall_mul();
    localparam int unsigned B_ADD = p::fcall_add();
endmodule
)";
    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"test_mod"}))[0];

    ASSERT_TRUE(ast_v2->has_parameter("B_MUL"));
    auto bmul_param = ast_v2->find_value_parameter("B_MUL");
    ASSERT_NE(bmul_param, nullptr);
    EXPECT_EQ(bmul_param->get_numeric_value(), 110);
    ASSERT_TRUE(ast_v2->has_parameter("B_ADD"));
    auto badd_param = ast_v2->find_value_parameter("B_ADD");
    ASSERT_NE(badd_param, nullptr);
    EXPECT_EQ(badd_param->get_numeric_value(), 19);
}

TEST(parameter_extraction, struct_array_element_field_read) {
    // Field read on one element of a struct array: TAB[1].exp_bits.
    auto test_pattern = R"(
package p;
    typedef struct packed {
        int unsigned exp_bits;
        int unsigned man_bits;
    } fp_encoding_t;
    localparam int unsigned NUM = 2;
    localparam fp_encoding_t [0:NUM-1] TAB = '{'{8, 23}, '{11, 52}};
endpackage

module test_mod #()();
    localparam int unsigned W = p::TAB[1].exp_bits;
    localparam int unsigned M = p::TAB[0].man_bits;
endmodule
)";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"test_mod"}))[0];

    ASSERT_TRUE(ast_v2->has_parameter("W"));
    auto w_param = ast_v2->find_value_parameter("W");
    ASSERT_NE(w_param, nullptr);
    ASSERT_TRUE(w_param->get_numeric_value().has_value());
    EXPECT_EQ(w_param->get_numeric_value().value().get_value(), 11);
    ASSERT_TRUE(ast_v2->has_parameter("M"));
    auto m_param = ast_v2->find_value_parameter("M");
    ASSERT_NE(m_param, nullptr);
    ASSERT_TRUE(m_param->get_numeric_value().has_value());
    EXPECT_EQ(m_param->get_numeric_value().value().get_value(), 23);
}

TEST(parameter_extraction, nested_generate_loops) {
    auto test_pattern = R"(
module leaf #(parameter int V = 0)();
endmodule
module test_mod #()();
    for (genvar i = 0; i < 2; i++) begin : outer
        localparam int V = (i + 1) * 10;
        for (genvar j = 0; j < 2; j++) begin : inner
            leaf #(.V(V + j)) inst();
        end
    end
endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"test_mod"}))[0];

    auto deps = ast_v2->get_dependencies();
    ASSERT_EQ(deps.size(), 4);
    std::vector<int64_t> expected = {10, 11, 20, 21};
    for (size_t k = 0; k < expected.size(); ++k) {
        auto lp = deps[k]->find_value_parameter("V");
        ASSERT_NE(lp, nullptr) << "instance " << k;
        EXPECT_EQ(lp->get_numeric_value(), expected[k]) << "instance " << k;
    }
}

TEST(parameter_extraction, loop_variable_dependency_collision_in_function) {
    auto test_pattern = R"(
package p;
    function automatic int fsum(int n);
        automatic int res = 0;
        for (int k = 0; k < n; k++)
            res = res + k;
        return res;
    endfunction
endpackage
module leaf #(parameter int V = 0)();
endmodule
module test_mod #()();
    localparam int P = p::fsum(4);
    for (genvar k = 0; k < 2; k++) begin : g
        localparam int Q = k * 100;
        leaf #(.V(Q)) inst();
    end
endmodule
    )";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast_v2 = b2.build_ast(std::vector<std::string>({"test_mod"}))[0];

    ASSERT_TRUE(ast_v2->has_parameter("P"));
    auto p_param = ast_v2->find_value_parameter("P");
    ASSERT_NE(p_param, nullptr);
    EXPECT_EQ(p_param->get_numeric_value(), 6);

    auto deps = ast_v2->get_dependencies();
    ASSERT_EQ(deps.size(), 2);
    std::vector<int64_t> expected_q = {0, 100};
    for (size_t i = 0; i < expected_q.size(); ++i) {
        auto lp = deps[i]->find_value_parameter("V");
        ASSERT_NE(lp, nullptr) << "instance " << i;
        EXPECT_EQ(lp->get_numeric_value(), expected_q[i]) << "instance " << i;
    }
}

TEST(parameter_extraction, struct_keyed_plus_default_literal) {
    // Keyed members combined with `default:` (IEEE 1800-2017 §10.9.1) is
    // legal: members not mentioned take the default value. Pre-fix the
    // frontend dropped the `default:` key, the literal looked mixed
    // keyed/positional, and the backend packed positionally, scrambling
    // every field (caliptra TL_H2D_DEFAULT: d_ready landed in a_valid...).
    auto test_pattern = R"(
package tlul_pkg;
    typedef struct packed {
        logic       a_valid;
        logic [2:0] a_opcode;
        logic [2:0] a_param;
        logic [7:0] a_data;
        logic       d_ready;
    } tl_h2d_t;
    localparam tl_h2d_t TL_H2D_DEFAULT = '{
        d_ready:  1'b1,
        a_opcode: 3'd4,
        a_data:   8'hFF,
        default:  '0
    };
    localparam tl_h2d_t TL_ALL_DEFAULT = '{default: '0};
endpackage
)";

    sv_analyzer analyzer;
    auto file = analyzer.analyze("", test_pattern).value();
    auto resources = file.get_content();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    d_store->store_file({"/dev/zero", "file_hash", file});
    std::shared_ptr<hdl_package_statement> pkg;
    for (auto &r : resources) {
        if (!r->is<hdl_package_statement>()) continue;
        auto p = std::static_pointer_cast<hdl_package_statement>(r);
        if (p->getName() == "tlul_pkg") pkg = p;
    }
    ASSERT_TRUE(pkg);

    parameter_solver::propagate_types(pkg, d_store);
    auto pkg_context = package_solver().retrieve(pkg->get_parameter_statements(), d_store);
    auto solved = parameter_solver::process_parameters(pkg->get_parameter_statements(), pkg_context);

    // MSB->LSB: a_valid=0, a_opcode=4, a_param=0, a_data=0xFF, d_ready=1.
    EXPECT_EQ(solved.at(qualified_identifier("TL_H2D_DEFAULT")).get_integer().get_value(), 0x41FF);
    EXPECT_EQ(solved.at(qualified_identifier("TL_ALL_DEFAULT")).get_integer().get_value(), 0);
}

TEST(parameter_extraction, imported_typedef_array_dims_kept) {
    // Bare typedef reference through an import (`import pkg::*`) with
    // reference-site unpacked dims (`T Arr[N]`): the dims must survive the
    // typedef swap in propagate_imports. Pre-fix they were dropped, the
    // literal was sized as one struct ("2 values for a 4-member struct")
    // and positionally scrambled (caliptra kmac AppCfg). Separate files are
    // essential: single-file patterns resolve the typedef at parse time and
    // never exercise the swap.
    auto pkg_pattern = R"(
package cfg_pkg;
    typedef struct packed {
        logic [2:0] mode;
        logic [7:0] data;
    } cfg_t;
    parameter cfg_t CFG_ONE = '{3'd4, 8'hFF};
endpackage
)";
    auto mod_pattern = R"(
module test_mod
    import cfg_pkg::*;
#(
    parameter int unsigned N = 2,
    parameter cfg_t ARR[N] = '{CFG_ONE, CFG_ONE}
)();
endmodule
module top();
    test_mod #(.N(2)) u0();
endmodule
)";

    sv_analyzer analyzer;
    auto pkg_file = analyzer.analyze("/pkg.sv", pkg_pattern).value();
    auto mod_file = analyzer.analyze("/mod.sv", mod_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/pkg.sv", "hash_pkg", pkg_file});
    d_store->store_file({"/mod.sv", "hash_mod", mod_file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast = b2.build_ast(std::vector<std::string>({"top"}))[0];
    ASSERT_EQ(ast->get_dependencies().size(), 1);
    auto arr = ast->get_dependencies()[0]->find_value_parameter("ARR");
    ASSERT_NE(arr, nullptr);
    auto arr_val = arr->get_int_array_value();
    ASSERT_TRUE(arr_val.has_value());
    // MSB->LSB per element: mode=4, data=0xFF -> 0x4FF; two elements.
    for (auto &v : arr_val->elements()) EXPECT_EQ(v.get_value(), 0x4FF);
    EXPECT_EQ(arr_val->elements().size(), 2);
}

TEST(parameter_extraction, concat_item_binary_after_composite) {
    // A composite completing mid-item followed by a binary operator keeps
    // the composite as the operation's lhs: `{R-X, Y}` is 2 components, not
    // `{R, -X, Y}` (caliptra prim_count ResetValues, silently scrambled).
    // The trailing case guards genuine item-initial unaries, which must not
    // be reclaimed as binary lhs.
    auto pkg_pattern = R"(
package fn_pkg;
    function automatic int fsum(input int n);
        return n;
    endfunction
endpackage
)";
    auto test_pattern = R"(
module test_mod
    import fn_pkg::*;
#(
    parameter int Width = 2,
    parameter logic [Width-1:0] ResetValue = '0
)();
    localparam int NumCnt = 2;
    localparam logic [NumCnt-1:0][Width-1:0] D = {{Width{1'b1}} - ResetValue, ResetValue};
    localparam logic [5:0] J = {{2'b11, 2'b00}-1, 2'b0};
    localparam logic [15:0] Q = {8'd5, -8'd1};
    localparam logic [5:0] H = {fsum(4)-2'd1, 2'b0};
endmodule
module top();
    test_mod #(.Width(2)) u0();
endmodule
)";

    sv_analyzer analyzer;
    auto pkg_file = analyzer.analyze("/pkg.sv", pkg_pattern).value();
    auto file = analyzer.analyze("/mod.sv", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/pkg.sv", "hash_pkg", pkg_file});
    d_store->store_file({"/mod.sv", "hash_mod", file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast = b2.build_ast(std::vector<std::string>({"top"}))[0];
    ASSERT_EQ(ast->get_dependencies().size(), 1);
    auto inst = ast->get_dependencies()[0];
    // D = {2'b11 - 0, 2'b00} = 12; J = {12-1, 0} = {11, 0} = 44.
    EXPECT_EQ(inst->find_value_parameter("D")->get_numeric_value().value().get_value(), 12);
    EXPECT_EQ(inst->find_value_parameter("J")->get_numeric_value().value().get_value(), 44);
    // Q = {5, 0xFF} = 0x05FF: the unary second item is untouched.
    EXPECT_EQ(inst->find_value_parameter("Q")->get_numeric_value().value().get_value(), 0x05FF);
    // H = {(4-1), 0} = {3, 0} = 12: user calls behave like replications.
    EXPECT_EQ(inst->find_value_parameter("H")->get_numeric_value().value().get_value(), 12);
}

TEST(parameter_extraction, imported_array_typedef_used_with_more_dimensions) {
    // A package typedef that is already an array, used with further dimensions
    // through a qualified name and through an import.
    auto pkg_pattern = R"(
package arr_pkg;
    typedef int row_t [0:2];
endpackage
)";
    auto mod_pattern = R"(
module test_mod
    import arr_pkg::*;
#(
    parameter arr_pkg::row_t QUALIFIED [1:0] = '{'{1, 2, 3}, '{4, 5, 6}},
    parameter row_t IMPORTED [1:0] = '{'{1, 2, 3}, '{4, 5, 6}},
    parameter int Q_SIZE = $size(QUALIFIED),
    parameter int Q_INNER = $size(QUALIFIED, 2),
    parameter int Q_10 = QUALIFIED[1][0],
    parameter int Q_02 = QUALIFIED[0][2],
    parameter int I_SIZE = $size(IMPORTED),
    parameter int I_10 = IMPORTED[1][0],
    parameter int I_02 = IMPORTED[0][2]
)();
endmodule
module top();
    test_mod u0();
endmodule
)";

    sv_analyzer analyzer;
    auto pkg_file = analyzer.analyze("/pkg.sv", pkg_pattern).value();
    auto mod_file = analyzer.analyze("/mod.sv", mod_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/pkg.sv", "hash_pkg", pkg_file});
    d_store->store_file({"/mod.sv", "hash_mod", mod_file});

    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast = b2.build_ast(std::vector<std::string>({"top"}))[0];
    ASSERT_EQ(ast->get_dependencies().size(), 1);
    const std::vector<std::pair<std::string, int64_t>> expected = {
        {"Q_SIZE", 2}, {"Q_INNER", 3}, {"Q_10", 1}, {"Q_02", 6},
        {"I_SIZE", 2}, {"I_10", 1}, {"I_02", 6}
    };
    for (const auto &[name, value] : expected) {
        auto param = ast->get_dependencies()[0]->find_value_parameter(name);
        ASSERT_NE(param, nullptr) << name;
        ASSERT_TRUE(param->get_value().has_value()) << name;
        EXPECT_EQ(param->get_value().value().get_integer().get_value(), value) << name;
    }
}

TEST(parameter_extraction, packed_array_of_structs_member) {
    // Packed dimensions on a struct or enum type count towards its width.
    // Expected values are the ones Verilator gives.
    auto test_pattern = R"(
        module test_mod;
            typedef struct packed { logic [3:0] a; logic [3:0] b; } nibbles_t;
            typedef enum logic [1:0] {E0, E1, E2} state_t;
            typedef struct packed { nibbles_t [1:0] pair; logic [3:0] tail; } record_t;
            typedef struct packed { state_t [2:0] states; } states_t;

            localparam record_t R = '{pair: '{'{a: 1, b: 2}, '{a: 3, b: 4}}, tail: 5};
            localparam int RECORD_BITS = $bits(record_t);
            localparam int STATES_BITS = $bits(states_t);
            localparam int VALUE = R;
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = std::static_pointer_cast<hdl_resource_statement>(analyzer.analyze("", test_pattern).value().get_content()[0]);

    parameter_solver::propagate_functions(resource, nullptr);
    auto defaults = parameter_solver::process_parameters(resource->get_parameter_statements(), {});

    const std::vector<std::pair<std::string, int64_t>> expected = {
        {"RECORD_BITS", 20}, {"STATES_BITS", 6}, {"VALUE", 0x12345}
    };
    for (const auto &[name, value] : expected) {
        ASSERT_TRUE(defaults.contains(qualified_identifier(name))) << name;
        EXPECT_EQ(defaults.at(qualified_identifier(name)).get_integer().get_value(), value) << name;
    }
}

// an unpacked struct streams member by member, an array member element by element
TEST(parameter_extraction, streaming_unpacked_struct_with_array_member) {
    auto test_pattern = R"(
        module top #()();
            typedef struct {
                struct packed { logic [7:0] l; logic [7:0] m; } c;
                logic [7:0] b;
                logic [7:0] t;
                logic [7:0] d [3];
            } s_t;
            parameter s_t X = '{t: 1, default: 0};
            localparam logic [55:0] M = {>>{X}};
            localparam C = $countones(($bits(s_t))'({>>{X}}));
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast = b2.build_ast(std::vector<std::string>({"top"}))[0];

    // c = 16 bits, b = 8, t = 8 (1), d = 3 x 8: t sits above the 24 bits of d
    auto m = ast->find_value_parameter("M");
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->get_numeric_value(), 1 << 24);
    auto c = ast->find_value_parameter("C");
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->get_numeric_value(), 1);
}

TEST(parameter_extraction, parameter_list_inherits_previous_type) {
    auto test_pattern = R"(
        module top #(parameter [3:0] A = 1, B = 16, C = 'h1F, parameter D = 300, int E = 70000)();
            localparam logic [7:0] L1 = 1, L2 = 260;
            parameter [3:0] P1 = 2, P2 = 17;
            parameter int P3 = 100000, P4 = 200000;
        endmodule
    )";
    sv_analyzer analyzer;
    auto resources = analyzer.analyze("", test_pattern).value();
    std::shared_ptr<data_store> d_store = std::make_shared<data_store>(true, "/tmp/test_data_store");
    std::shared_ptr<settings_store> s_store = std::make_shared<settings_store>(true, "/tmp/test_data_store", "test_profile");
    d_store->store_file({"/dev/zero", "file_hash", resources});
    HDL_ast_builder_v2 b2(s_store, d_store, Depfile());
    auto ast = b2.build_ast(std::vector<std::string>({"top"}))[0];

    // a parameter without a type takes the one of the previous parameter in its list (IEEE 1800-2017 6.20.2)
    auto value = [&](const std::string &name) {
        auto p = ast->find_value_parameter(name);
        EXPECT_NE(p, nullptr) << name;
        return p ? p->get_numeric_value().value().get_value() : -1;
    };
    EXPECT_EQ(value("A"), 1);
    EXPECT_EQ(value("B"), 0);    // 16 in 4 bits
    EXPECT_EQ(value("C"), 15);
    EXPECT_EQ(value("D"), 300);  // new parameter-port declaration without a type is untyped again
    EXPECT_EQ(value("E"), 70000);
    EXPECT_EQ(value("L1"), 1);
    EXPECT_EQ(value("L2"), 4);   // 260 in 8 bits
    EXPECT_EQ(value("P2"), 1);   // 17 in 4 bits
    EXPECT_EQ(value("P4"), 200000);
}
