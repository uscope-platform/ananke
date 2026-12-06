// Copyright 2021 Filippo Savi
// Author: Filippo Savi <filssavi@gmail.com>
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.



#include <gtest/gtest.h>

#include "frontend/analysis/system_verilog/sv_analyzer.hpp"
#include "frontend/analysis/vhdl/vhdl_analyzer.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/parameters/components/token/LoopVar_token.hpp"
#include "data_model/HDL/parameters/components/Ternary.hpp"
#include "data_model/HDL/statement/hdl_statements.hpp"

#include "test_paths.hpp"


TEST( analysis_test , package) {
    auto  test_file = mm_file(td_file("check_files/test_package.sv"));
    sv_analyzer analyzer;

    
    auto resource = analyzer.analyze("", test_file.view()).value() .get_content()[0]->as<hdl_package_statement>();

    std::vector<std::shared_ptr<HDL_parameter>> check_map;

    auto p = std::make_shared<HDL_value_parameter>();
    p->set_name("bus_base");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    Expression_v2 e;
    p->set_raw_value(std::make_shared<Numeric_token>("32'h43c00000"));
    check_map.push_back(p);

    p = std::make_shared<HDL_value_parameter>();
    p->set_name("timebase");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    p->set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("bus_base")));
    check_map.push_back(p);

    p = std::make_shared<HDL_value_parameter>();
    p->set_name("gpio");
    p->set_type(Type_engine::create_primitive_type("implicit"));

    Expression_v2 e2, e3, e4;
    e4.set_lhs(std::make_shared<Numeric_token>("32'h1000"));
    e4.set_rhs(std::make_shared<Numeric_token>("2"));
    e4.set_operation(Expression_v2::multiply);
    e3.set_rhs(std::make_shared<Numeric_token>("2"));
    e3.set_lhs(std::make_shared<Expression_v2>(e4));
    e3.set_operation(Expression_v2::divide);
    e2.set_lhs(std::make_shared<Identifier_token>(qualified_identifier("timebase")));
    e2.set_rhs(std::make_shared<Expression_v2>(e3));
    e2.set_operation(Expression_v2::add);
    e.set_lhs(std::make_shared<Expression_v2>(e2));
    e.set_rhs(std::make_shared<Numeric_token>("1"));
    e.set_operation(Expression_v2::add);
    p->set_raw_value(std::make_shared<Expression_v2>(e));
    check_map.push_back(p);

    p = std::make_shared<HDL_value_parameter>();
    p->set_name("scope_mux");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    p->set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("gpio")));
    check_map.push_back(p);

    p = std::make_shared<HDL_value_parameter>();
    p->set_name("out_of_order");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    p->set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("scope_mux")));
    check_map.push_back(p);

    p = std::make_shared<HDL_value_parameter>();
    p->set_name("modulo_parameter");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    e.set_lhs(std::make_shared<Numeric_token>("3"));
    e.set_rhs(std::make_shared<Numeric_token>("2"));
    e.set_operation(Expression_v2::modulo);
    p->set_raw_value(std::make_shared<Expression_v2>(e));
    check_map.push_back(p);

    p = std::make_shared<HDL_value_parameter>();
    p->set_name("subtraction_parameter");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    e.set_lhs(std::make_shared<Numeric_token>("'o4"));
    e.set_rhs(std::make_shared<Numeric_token>("'b10"));
    e.set_operation(Expression_v2::subtract);
    p->set_raw_value(std::make_shared<Expression_v2>(e));
    check_map.push_back(p);

    auto parameters = resource.get_parameter_statements();
    ASSERT_EQ(check_map.size(), parameters.size());
    for (size_t i = 0; i < check_map.size(); ++i) {
        ASSERT_EQ(*check_map[i], *parameters[i]);
    }

}




TEST( analysis_test , sv_module) {
    auto test_pattern = R"(
        `timescale 10 ns / 1 ns

        module Decoder (
            input wire clock,
            input wire reset,
            axi_stream.slave data_in,
            axi_stream.master data_out
        );

            parameter module_parameter_1 = 56;
            localparam module_parameter_2 = 74;

            axi_lite if_array[module_parameter_2+1]();

            reg [31:0] memory [5:0];
            initial memory = $readmemh("mem/init/file.dat");

            SyndromeCalculator #(
                .TEST_PARAM(test_package::param)
            ) SC (
                .clock(clock),
                .reset(reset),
                .data_in(data_in),
                .syndrome(data_out)
            );

        endmodule


        interface test_if;

            logic signal_1;
            logic signal_2;
        endinterface
    )";
    sv_analyzer analyzer;
    auto res = analyzer.analyze("/test/file.sv",test_pattern).value().get_content();
    auto resource = res[0]->as<hdl_resource_statement>();


    std::unordered_map<std::string, HDL_port> test_ports;

    test_ports["clock"] = {input_port};
    test_ports["reset"] = {input_port};
    test_ports["data_in"] = {interface_port, {"axi_stream", "slave"}};
    test_ports["data_out"] = {interface_port, {"axi_stream", "master"}};

    hdl_resource_statement check_res;
    check_res.set_language(hdl_language::system_verilog);
    check_res.set_name("Decoder");
    check_res.set_line_n(3);
    check_res.set_ports(test_ports);

    auto p = std::make_shared<HDL_value_parameter>();
    p->set_name("module_parameter_1");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    p->set_raw_value(std::make_shared<Numeric_token>("56"));
    check_res.add_statement(p);


    p = std::make_shared<HDL_value_parameter>();
    p->set_name("module_parameter_2");
    p->set_type(Type_engine::create_primitive_type("implicit"));
    p->set_raw_value(std::make_shared<Numeric_token>("74"));
    check_res.add_statement(p);

    auto sc = std::make_shared<hdl_instance_statement>();
    sc->set_name("SC");
    sc->set_type("SyndromeCalculator");
    sc->set_dependency_class(module);
    sc->add_port_connection("clock", {HDL_net("clock")});
    sc->add_port_connection("reset", {HDL_net("reset")});
    sc->add_port_connection("data_in", {HDL_net("data_in")});
    sc->add_port_connection("syndrome", {HDL_net("data_out")});
    auto pkg_param = std::make_shared<HDL_value_parameter>();
    pkg_param->set_name("TEST_PARAM");
    pkg_param->set_raw_value(std::make_shared<Identifier_token>(qualified_identifier("test_package", "param")));
    sc->add_parameter(pkg_param);

    auto if_array = std::make_shared<hdl_instance_statement>();
    if_array->set_name("if_array");
    if_array->set_type("axi_lite");
    if_array->set_dependency_class(module);
    auto quant = std::make_shared<HDL_value_parameter>();
    quant->set_name("instance_array_qualifier");
    Expression_v2 qe;
    qe.set_lhs(std::make_shared<Identifier_token>(qualified_identifier("module_parameter_2")));
    qe.set_rhs(std::make_shared<Numeric_token>("1"));
    qe.set_operation(Expression_v2::add);
    quant->set_raw_value(std::make_shared<Expression_v2>(qe));
    if_array->set_array_quantifier(quant);

    auto init_file = std::make_shared<hdl_instance_statement>();
    init_file->set_name("__init_file__");
    init_file->set_type("mem/init/file.dat");
    init_file->set_dependency_class(memory_init);

    auto pkg_stmt = std::make_shared<hdl_instance_statement>();
    pkg_stmt->set_name("param");
    pkg_stmt->set_type("test_package");
    pkg_stmt->set_dependency_class(package);

    // Module-scope variables are tracked as signal declarations.
    auto memory_type = std::make_shared<HDL_simple_type>(
        Type_engine::create_primitive_type("reg")->as<HDL_simple_type>());
    memory_type->set_packed_dimensions({dimension_t{std::make_shared<Numeric_token>("31"),
                                                    std::make_shared<Numeric_token>("0"), true}});
    memory_type->set_unpacked_dimensions({dimension_t{std::make_shared<Numeric_token>("5"),
                                                      std::make_shared<Numeric_token>("0"), false}});
    auto memory_decl = std::make_shared<hdl_signal_declaration>("memory");
    memory_decl->set_storage(signal_storage_t::variable);
    memory_decl->set_type(memory_type);

    // `initial memory = $readmemh(...)` is tracked as a block that writes `memory`.
    hdl_lvalue memory_write;
    memory_write.set_target("memory");
    auto init_block = std::make_shared<hdl_procedural_block_statement>(procedural_block_kind_t::initial);
    init_block->add_written(memory_write);

    check_res.add_statement(if_array);
    check_res.add_statement(memory_decl);
    check_res.add_statement(init_file);
    check_res.add_statement(init_block);
    check_res.add_statement(pkg_stmt);
    check_res.add_statement(sc);


    ASSERT_EQ(resource, check_res);

    auto iface = res[1]->as<hdl_interface_statement>();
    hdl_interface_statement check_if;
    check_if.set_language(hdl_language::system_verilog);
    check_if.set_name("test_if");
    check_if.set_line_n(30);
    ASSERT_EQ(iface, check_if);
}

TEST( analysis_test , vhdl_module) {

    vhdl_analyzer analyzer(td_file("check_files/test_vhdl_module.vhd"));
    analyzer.cleanup_content("`(.*)");
    auto resource = analyzer.analyze().get_content()[0]->as<hdl_resource_statement>();
    hdl_resource_statement check_res;
    check_res.set_language(hdl_language::vhdl);
    check_res.set_name("half_adder");
    check_res.set_line_n(4);
    std::unordered_map<std::string, HDL_port> ports;
    ports["i_bit1"] = {input_port};
    ports["i_bit2"] = {input_port};
    ports["o_sum"] = {output_port};
    ports["o_carry"] = {output_port};
    check_res.set_ports(ports);
    auto stmt = std::make_shared<hdl_instance_statement>();
    stmt->set_name("and_component");
    stmt->set_type("andgate");
    stmt->set_dependency_class(module);
    std::unordered_map<std::string, std::vector<HDL_net>> inst_ports;
    inst_ports["i1"] = {HDL_net("i_bit1")};
    inst_ports["i2"] = {HDL_net("i_bit2")};
    inst_ports["o"] = {HDL_net("o_carry")};
    stmt->set_ports(inst_ports);
    check_res.add_statement(stmt);
    ASSERT_EQ(resource, check_res);
}


TEST(analysis_test, port_concat_assignment) {
    auto test_pattern = R"(
    module test_mod ();


        axil_crossbar_interface  axi_xbar (
            .clock(clock),
            .slaves('{axi_in}),
            .masters('{timebase_axi, gpio_axi, fcore_axi})
        );


    endmodule
    )";

    sv_analyzer analyzer;
    
    auto resource = analyzer.analyze("",test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto stmt = std::dynamic_pointer_cast<hdl_instance_statement>(resource.get_statements()[0]);
    ASSERT_NE(stmt, nullptr);

    auto check_stmt = std::make_shared<hdl_instance_statement>();
    check_stmt->set_type("axil_crossbar_interface");
    check_stmt->set_name("axi_xbar");
    check_stmt->set_dependency_class(module);
    check_stmt->add_port_connection("clock", {HDL_net("clock")});
    check_stmt->add_port_connection("slaves", {HDL_net("axi_in")});
    check_stmt->add_port_connection("masters", {HDL_net("timebase_axi"), HDL_net("gpio_axi"), HDL_net("fcore_axi")});

    ASSERT_EQ(*stmt, *check_stmt);
}


TEST(analysis_test, interfaces_array) {
    auto test_pattern =R"(
    module test_mod ();

        axi_lite  cores_control[3]();

    endmodule
    )";

    sv_analyzer analyzer;
    
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    auto stmt = std::dynamic_pointer_cast<hdl_instance_statement>(resource.get_statements()[0]);
    ASSERT_NE(stmt, nullptr);

    auto check_stmt = std::make_shared<hdl_instance_statement>();
    check_stmt->set_type("axi_lite");
    check_stmt->set_name("cores_control");
    check_stmt->set_dependency_class(module);
    auto array_qual = std::make_shared<HDL_value_parameter>();
    array_qual->set_name("instance_array_qualifier");
    array_qual->set_raw_value(std::make_shared<Numeric_token>("3"));
    check_stmt->set_array_quantifier(array_qual);
    ASSERT_EQ(*stmt, *check_stmt);
}



TEST(analysis_test, parameter_array_assignment) {
    auto test_pattern = R"(
    module test_mod ();
        integer i;

            SyndromeCalculator #(
                .TEST_PARAM(TEST_ARRAY[2])
            ) SC (
                .clock(clock)
            );

    endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    // `integer i;` is tracked as a signal declaration ahead of the instance.
    std::shared_ptr<hdl_instance_statement> stmt;
    for (const auto &s : resource.get_statements())
        if (auto candidate = std::dynamic_pointer_cast<hdl_instance_statement>(s)) stmt = candidate;
    ASSERT_NE(stmt, nullptr);
    auto param = stmt->find_parameter("TEST_PARAM");
    ASSERT_NE(param, nullptr);

    HDL_value_parameter reference_param;
    reference_param.set_name("TEST_PARAM");
    Identifier_token t(qualified_identifier("TEST_ARRAY"));
    t.add_array_index(std::make_shared<Numeric_token>("2"));
    reference_param.set_raw_value(std::make_shared<Identifier_token>(t));

    ASSERT_EQ(reference_param, *param);
}


TEST(analysis_test, included_declaration) {
    auto test_pattern = R"(
        `include "/tmp/include_test.svh"
        module test_module ();
            parameter TEST_PARAM = 6;
        endmodule
    )";

    std::ofstream ofs("/tmp/include_test.svh");
    if (!ofs.is_open()) {
        std::cerr << "CRITICAL ERROR: Could not create the file in /tmp!" << std::endl;
    }
    ofs<< "module test_module_2 ();\n wire test_wire;\nassign test_wire = 5;\nendmodule;"<< std::endl;

    sv_analyzer analyzer;

    auto resource = analyzer.analyze("/tmp/file.sv",test_pattern).value().get_content();
    EXPECT_EQ(resource[0]->as<hdl_resource_statement>().getName(), "test_module_2");
    EXPECT_EQ(resource[1]->as<hdl_resource_statement>().getName(), "test_module");
}




TEST(analysis_test, nested_included_declaration) {
    auto test_pattern = R"(
        `include "/tmp/include_test.svh"
        module test_module ();
            parameter TEST_PARAM = 6;
        endmodule
    )";

    std::ofstream ofs("/tmp/include_test.svh");

    ofs<< "\n\n`include \"/tmp/include_nested.svh\"\n\n\nmodule test_module_2 ();\n wire test_wire;\nassign test_wire = 5;\nendmodule;";
    ofs.close();

    ofs = std::ofstream("/tmp/include_nested.svh");

    ofs<< "module test_module_3 ();\n wire test_wire;\nassign test_wire = 4;\nendmodule;";
    ofs.close();

    sv_analyzer analyzer;

    auto resource = analyzer.analyze("/tmp/file.sv",test_pattern).value().get_content();
    EXPECT_EQ(resource[0]->as<hdl_resource_statement>().getName(), "test_module_3");
    EXPECT_EQ(resource[1]->as<hdl_resource_statement>().getName(), "test_module_2");
    EXPECT_EQ(resource[2]->as<hdl_resource_statement>().getName(), "test_module");
}


TEST(analysis_test, generate_for_loop) {
    auto test_pattern = R"(
        module dependency();
        endmodule

        module test_mod();
            genvar n;
            generate
                for (n = 0; n < 3; n = n + 1) begin
                    dependency d();
                end
            endgenerate
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[1]->as<hdl_resource_statement>();

    hdl_loop_statement expected;

    auto init = std::make_shared<HDL_value_parameter>();
    init->set_name("n");
    init->set_raw_value(std::make_shared<Numeric_token>("0"));
    expected.set_init(init);

    Expression_v2 end_cond;
    end_cond.set_lhs(std::make_shared<LoopVar_token>("n"));
    end_cond.set_rhs(std::make_shared<Numeric_token>("3"));
    end_cond.set_operation(Expression_v2::less);
    expected.set_end_condition(std::make_shared<Expression_v2>(end_cond));

    Expression_v2 iter;
    iter.set_lhs(std::make_shared<LoopVar_token>("n"));
    iter.set_rhs(std::make_shared<Numeric_token>("1"));
    iter.set_operation(Expression_v2::add);
    expected.set_iteration(std::make_shared<Expression_v2>(iter));

    auto inst = std::make_shared<hdl_instance_statement>();
    inst->set_name("d");
    inst->set_type("dependency");
    inst->set_dependency_class(module);
    expected.add_body_stmt(inst);

    const auto& stmts = resource.get_statements();
    ASSERT_EQ(stmts.size(), 1);
    auto loop = std::dynamic_pointer_cast<hdl_loop_statement>(stmts[0]);
    ASSERT_NE(loop, nullptr);
    ASSERT_EQ(*loop, expected);
}

TEST(analysis_test, generate_for_loop_ternary_bounds) {
    // Ternaries in a generate-loop init and end condition (el2_pic_ctrl GW
    // loop shape) must parse intact: the init keeps its branches and the end
    // comparison keeps the ternary on its RHS. Previously the init branches
    // were dropped (`i = p==0`) and the `i <` leaked into the ternary true
    // branch, leaving a bare ternary as the end condition and running the
    // loop to the iteration ceiling.
    auto test_pattern = R"(
        module test_mod #(parameter int N = 2)();
            genvar p;
            for (p=0; p<=N; p++) begin : OUTER
                for(genvar i = (p==0 ? 1 : 0); i < (p==N ? 9-p*4 : 4); i++) begin : GW
                end
            end
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();

    auto cond = [](const std::string &var, const std::shared_ptr<Expression_base> &rhs) {
        Expression_v2 e;
        e.set_lhs(std::make_shared<LoopVar_token>(var));
        e.set_rhs(rhs);
        e.set_operation(Expression_v2::equal);
        return std::make_shared<Expression_v2>(e);
    };

    hdl_loop_statement inner;
    auto inner_init = std::make_shared<HDL_value_parameter>();
    inner_init->set_name("i");
    auto init_ternary = std::make_shared<Ternary>();
    init_ternary->set_condition(cond("p", std::make_shared<Numeric_token>("0")));
    init_ternary->set_true_value(std::make_shared<Numeric_token>("1"));
    init_ternary->set_false_value(std::make_shared<Numeric_token>("0"));
    inner_init->set_raw_value(init_ternary);
    inner.set_init(inner_init);

    Expression_v2 prod;
    prod.set_lhs(std::make_shared<LoopVar_token>("p"));
    prod.set_rhs(std::make_shared<Numeric_token>("4"));
    prod.set_operation(Expression_v2::multiply);
    Expression_v2 diff;
    diff.set_lhs(std::make_shared<Numeric_token>("9"));
    diff.set_rhs(std::make_shared<Expression_v2>(prod));
    diff.set_operation(Expression_v2::subtract);
    auto end_ternary = std::make_shared<Ternary>();
    end_ternary->set_condition(cond("p", std::make_shared<Identifier_token>(qualified_identifier("N"))));
    end_ternary->set_true_value(std::make_shared<Expression_v2>(diff));
    end_ternary->set_false_value(std::make_shared<Numeric_token>("4"));
    Expression_v2 end_cond;
    end_cond.set_lhs(std::make_shared<LoopVar_token>("i"));
    end_cond.set_rhs(end_ternary);
    end_cond.set_operation(Expression_v2::less);
    inner.set_end_condition(std::make_shared<Expression_v2>(end_cond));

    Expression_v2 inner_iter;
    // NOTE: see outer_iter above: `i++` yields a plain Identifier LHS.
    inner_iter.set_lhs(std::make_shared<Identifier_token>(qualified_identifier("i")));
    inner_iter.set_rhs(std::make_shared<Numeric_token>("1"));
    inner_iter.set_operation(Expression_v2::add);
    inner.set_iteration(std::make_shared<Expression_v2>(inner_iter));

    hdl_loop_statement outer;
    auto outer_init = std::make_shared<HDL_value_parameter>();
    outer_init->set_name("p");
    outer_init->set_raw_value(std::make_shared<Numeric_token>("0"));
    outer.set_init(outer_init);

    Expression_v2 outer_end;
    outer_end.set_lhs(std::make_shared<LoopVar_token>("p"));
    outer_end.set_rhs(std::make_shared<Identifier_token>(qualified_identifier("N")));
    outer_end.set_operation(Expression_v2::less_equal);
    outer.set_end_condition(std::make_shared<Expression_v2>(outer_end));

    Expression_v2 outer_iter;
    // NOTE: `p++` routes through exitGenvar_iteration's make_value, so the
    // step LHS is a plain Identifier (unlike init/end, which see LoopVar).
    outer_iter.set_lhs(std::make_shared<Identifier_token>(qualified_identifier("p")));
    outer_iter.set_rhs(std::make_shared<Numeric_token>("1"));
    outer_iter.set_operation(Expression_v2::add);
    outer.set_iteration(std::make_shared<Expression_v2>(outer_iter));
    outer.add_body_stmt(std::make_shared<hdl_loop_statement>(inner));

    const auto& stmts = resource.get_statements();
    std::shared_ptr<hdl_loop_statement> loop;
    for (const auto &s : stmts) {
        loop = std::dynamic_pointer_cast<hdl_loop_statement>(s);
        if (loop) break;
    }
    ASSERT_NE(loop, nullptr);
    ASSERT_EQ(*loop, outer);
}
TEST(analysis_test, string_unlisted_escape_sequences) {
    auto test_pattern = R"(
        module test_mod ();
            string separator = "\.(";
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    EXPECT_EQ(resource.getName(), "test_mod");
    EXPECT_FALSE(analyzer.has_syntax_errors());
}

TEST(analysis_test, const_property_new_initializer) {
    auto test_pattern = R"(
        class test_class;
            const local test_class events = new("events");
            const int COUNT = 5;
        endclass
    )";

    sv_analyzer analyzer;
    auto result = analyzer.analyze("", test_pattern);
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(analyzer.has_syntax_errors());
}

TEST(analysis_test, visitor_malformed_input_no_crash) {
    sv_analyzer analyzer;

    // These inputs historically crashed the visitor (null ctx accessors after
    // error recovery, $readmemh with no arguments, unsupported concatenation
    // lvalue, pop_last on an empty function body). They must now complete
    // without throwing; whether the file is kept or skipped depends on how
    // the parser recovers, which is intentionally not asserted.
    (void)analyzer.analyze("", "module top; my_mod (.a(x), .b(y); endmodule");
    (void)analyzer.analyze("", "module top; initial $readmemh; endmodule");
    (void)analyzer.analyze("", "module top; function void f(); {a, b} = 1; endfunction endmodule");
    (void)analyzer.analyze("", "module top; function void f(); if (x) a = ; endfunction endmodule");
}

TEST(analysis_test, ref_named_instance) {
    // `ref` is a reserved keyword but is used as an instance name in places so i must not choke on it
    auto test_pattern = R"(
        module test_mod (
            input logic x
        );
            sub_mod ref (
                .a (x)
            );
        endmodule
    )";

    sv_analyzer analyzer;
    auto resource = analyzer.analyze("", test_pattern).value().get_content()[0]->as<hdl_resource_statement>();
    EXPECT_FALSE(analyzer.has_syntax_errors());

    const auto& stmts = resource.get_statements();
    ASSERT_EQ(stmts.size(), 1);

    auto inst = std::dynamic_pointer_cast<hdl_instance_statement>(stmts[0]);
    ASSERT_NE(inst, nullptr);
    EXPECT_EQ(inst->get_name(), "ref");
    EXPECT_EQ(inst->get_type(), "sub_mod");
}

TEST(analysis_test, dpi_import_implicit_return) {
    // DPI imports may omit the return type. This is technically illegal but people do it in the wild and the big 3
    // Accept it so i must not choke on it
    auto test_pattern = R"(
        package test_pkg;
            import "DPI-C" function my_dpi_fn(input string filename);
            import "DPI-C" context function my_ctx_fn(input longint address, inout byte buffer[]);
        endpackage
    )";

    sv_analyzer analyzer;
    auto result = analyzer.analyze("", test_pattern);
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(analyzer.has_syntax_errors());
}




TEST(analysis_test, underscore_separated_parameter) {
    // Regression test: `parameter MAX_CYCLES = 10_000_000;` was parsed as an
    // identifier instead of the integer 10000000.
    auto test_pattern = R"(
        module underscore_test;
            parameter MAX_CYCLES = 10_000_000;
            parameter HEX_MASK = 32'hFF_FF_00_FF;
        endmodule
    )";

    sv_analyzer analyzer;
    auto result = analyzer.analyze("", test_pattern);
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(analyzer.has_syntax_errors());
    auto resource = result.value().get_content()[0]->as<hdl_resource_statement>();

    const auto& stmts = resource.get_statements();
    ASSERT_EQ(stmts.size(), 2);

    auto max_cycles = std::dynamic_pointer_cast<HDL_parameter>(stmts[0]);
    ASSERT_NE(max_cycles, nullptr);
    EXPECT_EQ(max_cycles->get_name(), "MAX_CYCLES");
    auto raw = std::dynamic_pointer_cast<Numeric_token>(max_cycles->get_expression());
    ASSERT_NE(raw, nullptr) << "10_000_000 was parsed as an identifier";
    auto val = raw->evaluate({});
    ASSERT_TRUE(val.has_value());
    ASSERT_TRUE(val->is_integer());
    EXPECT_EQ(val->get_integer().get_value(), 10000000);

    auto hex_mask = std::dynamic_pointer_cast<HDL_parameter>(stmts[1]);
    ASSERT_NE(hex_mask, nullptr);
    EXPECT_EQ(hex_mask->get_name(), "HEX_MASK");
    auto hex_raw = std::dynamic_pointer_cast<Numeric_token>(hex_mask->get_expression());
    ASSERT_NE(hex_raw, nullptr);
    auto hex_val = hex_raw->evaluate({});
    ASSERT_TRUE(hex_val.has_value());
    EXPECT_EQ(hex_val->get_integer().get_value(), 0xFFFF00FF);
}

TEST(sv_analysis, readmem_hex_init_file) {
    // .hex images take the same memory_init path as .dat/.mem, keeping the
    // full literal so unresolved references can be reported downstream.
    sv_analyzer analyzer;
    auto res = analyzer.analyze("/test/file.sv",
        "module top;\n"
        "  reg [7:0] m [3:0];\n"
        "  initial $readmemh(\"prog.hex\", m);\n"
        "endmodule\n").value().get_content();
    auto resource = res[0]->as<hdl_resource_statement>();

    bool found = false;
    for (const auto &s : resource.get_statements()) {
        auto inst = std::dynamic_pointer_cast<hdl_instance_statement>(s);
        if (inst && inst->get_dependency_class() == memory_init) {
            EXPECT_EQ(inst->get_name(), "__init_file__");
            EXPECT_EQ(inst->get_type(), "prog.hex");
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(sv_analysis, syntax_error_fails_analysis_loudly) {
    // A file with a syntax error must fail analysis (no silent partial
    // entities): the error is logged with file:line:col context and the
    // analyzer reports has_error/has_syntax_errors.
    sv_analyzer analyzer;
    auto res = analyzer.analyze("/test/broken.sv",
        "module broken;\n"
        "  wire x\n"
        "  assign x = 1;\n"
        "endmodule\n");
    EXPECT_FALSE(res.has_value());
    EXPECT_TRUE(analyzer.has_error());
    EXPECT_TRUE(analyzer.has_syntax_errors());
    EXPECT_NE(analyzer.get_error().find("Syntax error"), std::string::npos);
}

TEST(sv_analysis, stray_token_fails_analysis_loudly) {
    // An illegal character (lexer-level failure) fails the same way.
    sv_analyzer analyzer;
    auto res = analyzer.analyze("/test/broken.sv",
        "module broken;\n"
        "  wire x;\n"
        "  assign x = 1;\n"
        "endmodule\n"
        "@\n");
    EXPECT_FALSE(res.has_value());
    EXPECT_TRUE(analyzer.has_error());
    EXPECT_TRUE(analyzer.has_syntax_errors());
}
