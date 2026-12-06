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

#ifndef ANANKE_SV_VISITOR_HPP
#define ANANKE_SV_VISITOR_HPP

#include "mgp_sv/sv2017BaseListener.h"
#include "mgp_sv/sv2017.h"

#include "data_model/HDL/statement/hdl_import_stmt.hpp"
#include "data_model/HDL/factories/HDL_parameters_factory.hpp"
#include "data_model/HDL/factories/HDL_modules_factory.hpp"
#include "data_model/HDL/factories/HDL_packages_factory.hpp"
#include "frontend/analysis/system_verilog/type_engine.hpp"
#include "data_model/HDL/factories/HDL_interfaces_factory.hpp"
#include "data_model/HDL/factories/HDL_classes_factory.hpp"
#include "data_model/HDL/factories/HDL_instances_factory.hpp"
#include "data_model/HDL/factories/HDL_loops_factory.hpp"
#include "data_model/HDL/factories/HDL_conditionals_factory.hpp"
#include "data_model/HDL/factories/HDL_functions_factory.hpp"
#include "frontend/analysis/system_verilog/sv_semantic_checker.hpp"

#include "data_model/HDL/parameters/components/Parameter_components.hpp"
#include "data_model/parse_options.hpp"

#include <set>
#include <utility>
#include <vector>
#include <string>
#include <iostream>
#include <unordered_map>
#include <filesystem>
#include <nlohmann/json.hpp>

using namespace mgp_sv;

class sv_visitor : public sv2017BaseListener {
public:
    sv_visitor();
    void enterEveryRule(antlr4::ParserRuleContext *ctx) override;
    void enterModule_declaration(sv2017::Module_declarationContext *ctx) override;
    void exitModule_declaration(sv2017::Module_declarationContext *ctx) override;
    void enterInterface_declaration(sv2017::Interface_declarationContext *ctx) override;
    void exitInterface_declaration(sv2017::Interface_declarationContext *ctx) override;
    void enterModule_or_interface_or_program_or_udp_instantiation(sv2017::Module_or_interface_or_program_or_udp_instantiationContext *ctx) override;
    void exitModule_or_interface_or_program_or_udp_instantiation(sv2017::Module_or_interface_or_program_or_udp_instantiationContext *ctx) override;
    void exitInterface_header(sv2017::Interface_headerContext *ctx) override;
    void enterPrimaryTfCall(sv2017::PrimaryTfCallContext *ctx) override;
    bool is_known_system_function(const std::string &name) const;
    [[nodiscard]] bool is_error() const { return had_error; }
    // Violations recorded by the checker, in visit order. The visitor never
    // touches this list beyond forwarding the check calls.
    const std::vector<semantic_violation> &get_semantic_violations() const {
        return semantic_checker.get_violations();
    }
    void set_file(const std::string &p) { current_file = p; }
    void set_options(const parse_options &o) {
        opts_ = o;
        semantic_checker.set_options(o);
    }

    void enterCast_separator(sv2017::Cast_separatorContext *ctx) override;
    void enterPrimaryCast2(sv2017::PrimaryCast2Context *ctx) override;
    void exitPrimaryCast2(sv2017::PrimaryCast2Context *ctx) override;
    void enterPrimaryCast(sv2017::PrimaryCastContext *ctx) override;
    void exitPrimaryCast(sv2017::PrimaryCastContext *ctx) override;


    void enterClass_declaration(sv2017::Class_declarationContext *ctx) override;
    void exitClass_declaration(sv2017::Class_declarationContext *ctx) override;
    void enterClass_method(sv2017::Class_methodContext *ctx) override;
    void enterInterface_class_declaration(sv2017::Interface_class_declarationContext *ctx) override;
    void exitInterface_class_declaration(sv2017::Interface_class_declarationContext *ctx) override;
    // Task and constructor bodies never activate the function factory, so
    // their depth is tracked explicitly to keep their locals out of the
    // enclosing class property list.
    void enterTask_declaration(sv2017::Task_declarationContext *ctx) override;
    void exitTask_declaration(sv2017::Task_declarationContext *ctx) override;
    void enterClass_constructor_declaration(sv2017::Class_constructor_declarationContext *ctx) override;
    void exitClass_constructor_declaration(sv2017::Class_constructor_declarationContext *ctx) override;

    void exitPrimaryTfCall(sv2017::PrimaryTfCallContext *ctx) override;
    void enterList_of_arguments(sv2017::List_of_argumentsContext *ctx) override;
    void enterPackage_declaration(sv2017::Package_declarationContext *ctx) override;
    void exitPackage_declaration(sv2017::Package_declarationContext *ctx) override;
    void enterPackage_import_declaration(sv2017::Package_import_declarationContext *ctx) override;
    void exitPackage_or_class_scoped_path(sv2017::Package_or_class_scoped_pathContext *ctx) override;
    void enterParameter_declaration(sv2017::Parameter_declarationContext *ctx) override;
    void exitParameter_declaration(sv2017::Parameter_declarationContext *ctx) override;
    void enterParameter_port_declaration(sv2017::Parameter_port_declarationContext *ctx) override;
    void enterType_assignment(sv2017::Type_assignmentContext *ctx) override;
    void exitType_assignment(sv2017::Type_assignmentContext *ctx) override;
    void exitParameter_port_declaration(sv2017::Parameter_port_declarationContext *ctx) override;
    void enterParameter_override(sv2017::Parameter_overrideContext *ctx) override;
    void exitParameter_override(sv2017::Parameter_overrideContext *ctx) override;
    void enterParam_assignment(sv2017::Param_assignmentContext *ctx) override;
    void exitParam_assignment(sv2017::Param_assignmentContext *ctx) override;
    void exitAnsi_port_declaration(sv2017::Ansi_port_declarationContext *ctx) override;
    void enterAnsi_port_declaration(sv2017::Ansi_port_declarationContext *ctx) override;

    void enterExpression(sv2017::ExpressionContext *ctx) override;
    void exitExpression(sv2017::ExpressionContext *ctx) override;
    void exitOperator_mul_div_mod(sv2017::Operator_mul_div_modContext *ctx) override;
    void exitOperator_plus_minus(sv2017::Operator_plus_minusContext *ctx) override;
    void exitOperator_shift(sv2017::Operator_shiftContext *ctx) override;
    void exitUnary_operator(sv2017::Unary_operatorContext *ctx) override;
    void exitOperator_cmp(sv2017::Operator_cmpContext *ctx) override;
    void exitOperator_eq_neq(sv2017::Operator_eq_neqContext *ctx) override;
    void exitOperator_bitwise_and(sv2017::Operator_bitwise_andContext *ctx) override;
    void exitOperator_bitwise_or(sv2017::Operator_bitwise_orContext *ctx) override;
    void exitOperator_xor(sv2017::Operator_xorContext *ctx) override;
    void exitOperator_power(sv2017::Operator_powerContext *ctx) override;
    void exitOperator_log_and(sv2017::Operator_log_andContext *ctx) override;
    void exitOperator_log_or(sv2017::Operator_log_orContext *ctx) override;

    void exitPrimaryLit(sv2017::PrimaryLitContext *ctx) override;
    void enterPrimaryPath(sv2017::PrimaryPathContext *ctx) override;
    void exitPrimaryPath(sv2017::PrimaryPathContext *ctx) override;

    void enterNamed_port_connection(sv2017::Named_port_connectionContext *ctx) override;
    void exitNamed_port_connection(sv2017::Named_port_connectionContext *ctx) override;
    void enterNamed_parameter_assignment(sv2017::Named_parameter_assignmentContext *ctx) override;
    void exitNamed_parameter_assignment(sv2017::Named_parameter_assignmentContext *ctx) override;

    void enterAssignment_pattern(sv2017::Assignment_patternContext *ctx) override;
    void exitAssignment_pattern(sv2017::Assignment_patternContext *ctx) override;
    void enterStructure_pattern_key(sv2017::Structure_pattern_keyContext *ctx) override;

    void exitPrimaryBitSelect(sv2017::PrimaryBitSelectContext *ctx) override;

    void exitPrimaryIndex(sv2017::PrimaryIndexContext *ctx) override;

    void enterPrimaryDot(sv2017::PrimaryDotContext *ctx) override;
    void exitPrimaryDot(sv2017::PrimaryDotContext *ctx) override;

    void enterReplication_value(sv2017::Replication_valueContext *ctx) override;


    void enterPrimaryCall(sv2017::PrimaryCallContext *ctx) override;
    void exitPrimaryCall(sv2017::PrimaryCallContext *ctx) override;

    void enterBit_select(sv2017::Bit_selectContext *ctx) override;
    void exitBit_select(sv2017::Bit_selectContext *ctx) override;

    void exitFirst_range_identifier(sv2017::First_range_identifierContext *ctx) override;

    void exitRange_separator(sv2017::Range_separatorContext *ctx) override;
    void enterRange_expression(sv2017::Range_expressionContext *ctx) override;
    void exitRange_expression(sv2017::Range_expressionContext *ctx) override;

    void enterArray_range_expression(sv2017::Array_range_expressionContext *ctx) override;
    void exitArray_range_expression(sv2017::Array_range_expressionContext *ctx) override;

    void enterUnpacked_dimension(sv2017::Unpacked_dimensionContext *ctx) override;
    void enterVariable_dimension(sv2017::Variable_dimensionContext *ctx) override;

    void exitConcatenation_item(sv2017::Concatenation_itemContext *ctx) override;

    void enterConstant_param_expression(sv2017::Constant_param_expressionContext *ctx) override;

    void enterReplication_assignment(sv2017::Replication_assignmentContext *ctx) override;
    void exitReplication_assignment(sv2017::Replication_assignmentContext *ctx) override;


    void enterConcatenation(sv2017::ConcatenationContext *ctx) override;
    void exitConcatenation(sv2017::ConcatenationContext *ctx) override;
    void enterStreaming_concatenation(sv2017::Streaming_concatenationContext *ctx) override;
    void exitStreaming_concatenation(sv2017::Streaming_concatenationContext *ctx) override;
    void enterStream_concatenation(sv2017::Stream_concatenationContext *ctx) override;
    void exitStream_concatenation(sv2017::Stream_concatenationContext *ctx) override;
    void exitSlice_size(sv2017::Slice_sizeContext *ctx) override;


    void enterReplication(sv2017::ReplicationContext *ctx) override;
    void exitReplication(sv2017::ReplicationContext *ctx) override;

    std::vector<std::shared_ptr<hdl_statement_base>> get_entities();
    std::vector<std::shared_ptr<hdl_import_stmt>> get_imports() {return file_imports;}
    const std::set<std::string> &get_declared_names() const {return declared_names;}
    const std::vector<unresolved_unit_name> &get_pending_unit_names() const {
        return semantic_checker.get_pending_unit_names();
    }

    void exitData_type_or_implicit(sv2017::Data_type_or_implicitContext *ctx) override;


    void enterData_type(sv2017::Data_typeContext *ctx) override;
    void exitData_type(sv2017::Data_typeContext *ctx) override;

    void enterLocal_parameter_declaration(sv2017::Local_parameter_declarationContext *ctx) override;
    void exitLocal_parameter_declaration(sv2017::Local_parameter_declarationContext *ctx) override;

    void enterLoop_generate_construct(sv2017::Loop_generate_constructContext *ctx) override;
    void exitLoop_generate_construct(sv2017::Loop_generate_constructContext *ctx) override;

    void enterGenvar_initialization(sv2017::Genvar_initializationContext *ctx) override;
    void exitGenvar_initialization(sv2017::Genvar_initializationContext *ctx) override;

    void enterGenvar_expression(sv2017::Genvar_expressionContext *ctx) override;
    void exitGenvar_expression(sv2017::Genvar_expressionContext *ctx) override;

    void enterConstant_expression(sv2017::Constant_expressionContext *ctx) override;
    void exitConstant_expression(sv2017::Constant_expressionContext *ctx) override;

    void enterIf_generate_construct(sv2017::If_generate_constructContext *ctx) override;
    void exitIf_generate_construct(sv2017::If_generate_constructContext *ctx) override;
    void enterGenerate_item(sv2017::Generate_itemContext *ctx) override;
    void exitGenerate_item(sv2017::Generate_itemContext *ctx) override;

    void enterConditional_statement(sv2017::Conditional_statementContext *ctx) override;
    void exitConditional_statement(sv2017::Conditional_statementContext *ctx) override;
    void enterCase_statement(sv2017::Case_statementContext *ctx) override;
    void exitCase_statement(sv2017::Case_statementContext *ctx) override;
    void enterCase_item(sv2017::Case_itemContext *ctx) override;
    void enterStatement_or_null(sv2017::Statement_or_nullContext *ctx) override;
    void exitStatement_or_null(sv2017::Statement_or_nullContext *ctx) override;

    void enterUntyped_function_declaration(sv2017::Untyped_function_declarationContext *ctx) override;

    void exitFunction_declaration(sv2017::Function_declarationContext *ctx) override;

    void enterLoop_statement(sv2017::Loop_statementContext *ctx) override;
    void exitLoop_statement(sv2017::Loop_statementContext *ctx) override;

    void exitStatement_item(sv2017::Statement_itemContext *ctx) override;
    void exitAssignment_operator(sv2017::Assignment_operatorContext *ctx) override;

    void enterFor_initialization(sv2017::For_initializationContext *ctx) override;
    void exitFor_initialization(sv2017::For_initializationContext *ctx) override;

    void enterFor_end_expression(sv2017::For_end_expressionContext *ctx) override;
    void exitFor_end_expression(sv2017::For_end_expressionContext *ctx) override;

    void enterFor_step(sv2017::For_stepContext *ctx) override;
    void exitFor_step(sv2017::For_stepContext *ctx) override;

    void enterInc_or_dec_expressionPost(sv2017::Inc_or_dec_expressionPostContext *ctx) override;
    void exitInc_or_dec_expressionPost(sv2017::Inc_or_dec_expressionPostContext *ctx) override;
    void enterInc_or_dec_expressionPre(sv2017::Inc_or_dec_expressionPreContext *ctx) override;
    void exitInc_or_dec_expressionPre(sv2017::Inc_or_dec_expressionPreContext *ctx) override;
    void capture_increment_step(sv2017::Variable_lvalueContext *target, sv2017::Inc_or_dec_operatorContext *op);
    void finish_increment_statement(antlr4::ParserRuleContext *ctx, sv2017::Inc_or_dec_operatorContext *op);
    // Hands a completed function body assignment to the enclosing conditional or loop.
    void route_function_assignment();

    void exitBlocking_assignment(sv2017::Blocking_assignmentContext *ctx) override;

    void enterJump_statement(sv2017::Jump_statementContext *ctx) override;
    void exitJump_statement(sv2017::Jump_statementContext *ctx) override;

    void enterVariable_lvalue(sv2017::Variable_lvalueContext *ctx) override;
    void exitVariable_lvalue(sv2017::Variable_lvalueContext *ctx) override;
    // Streaming-unpack lvalue approximation (see .cpp). True when the
    // statement was given a plain-member target and parsing may continue.
    bool handle_streaming_lvalue(sv2017::Variable_lvalueContext *ctx);
    // Concatenation lvalue (`{a[1:0], b} = X`): members are collected into a
    // factory frame and emitted as one multi-target statement at assignment
    // end. True when every member is modelable (nested concatenations
    // recurse); streaming/assignment-pattern members decline to the drop.
    bool handle_concatenation_lvalue(sv2017::Variable_lvalueContext *ctx);

    void exitGenvar_iteration(sv2017::Genvar_iterationContext *ctx) override;

    void enterName_of_instance(sv2017::Name_of_instanceContext *ctx) override;
    void exitName_of_instance(sv2017::Name_of_instanceContext *ctx) override;

    void enterTf_port_item(sv2017::Tf_port_itemContext *ctx) override;
    void exitTf_port_item(sv2017::Tf_port_itemContext *ctx) override;
    void enterTf_port_declaration(sv2017::Tf_port_declarationContext *ctx) override;
    void exitTf_port_declaration(sv2017::Tf_port_declarationContext *ctx) override;
    void enterList_of_tf_variable_identifiers_item(sv2017::List_of_tf_variable_identifiers_itemContext *ctx) override;
    void exitList_of_tf_variable_identifiers_item(sv2017::List_of_tf_variable_identifiers_itemContext *ctx) override;
    void enterList_of_arguments_named_item(sv2017::List_of_arguments_named_itemContext *ctx) override;
    void enterFunction_data_type_or_implicit(sv2017::Function_data_type_or_implicitContext *ctx) override;
    void exitFunction_data_type_or_implicit(sv2017::Function_data_type_or_implicitContext *ctx) override;
    void exitTf_port_list(sv2017::Tf_port_listContext *ctx) override;

    void enterData_declaration(sv2017::Data_declarationContext *ctx) override;
    void enterVariable_decl_assignment(sv2017::Variable_decl_assignmentContext *ctx) override;
    void exitVariable_decl_assignment(sv2017::Variable_decl_assignmentContext *ctx) override;
    void enterNet_decl_assignment(sv2017::Net_decl_assignmentContext *ctx) override;
    void exitNet_decl_assignment(sv2017::Net_decl_assignmentContext *ctx) override;
    void exitPort_identifier(sv2017::Port_identifierContext *ctx) override;
    void enterNet_type_declaration(sv2017::Net_type_declarationContext *ctx) override;
    void enterNet_declaration(sv2017::Net_declarationContext *ctx) override;
    void exitNet_declaration(sv2017::Net_declarationContext *ctx) override;
    void enterContinuous_assign(sv2017::Continuous_assignContext *ctx) override;
    void exitVariable_assignment(sv2017::Variable_assignmentContext *ctx) override;
    void exitContinuous_assign(sv2017::Continuous_assignContext *ctx) override;
    void enterAlways_construct(sv2017::Always_constructContext *ctx) override;
    void exitAlways_construct(sv2017::Always_constructContext *ctx) override;
    void exitInitial_construct(sv2017::Initial_constructContext *ctx) override;
    void record_write_set_block(
        procedural_block_kind_t kind, antlr4::ParserRuleContext *construct, antlr4::tree::ParseTree *body,
        sv2017::Event_controlContext *sensitivity);
    void exitSource_text(sv2017::Source_textContext *ctx) override;
    void exitData_declaration(sv2017::Data_declarationContext *ctx) override;

    void enterStruct_union_member(sv2017::Struct_union_memberContext *ctx) override;
    void exitStruct_union_member(sv2017::Struct_union_memberContext *ctx) override;
    void enterEnum_name_declaration(sv2017::Enum_name_declarationContext *ctx) override;
    void exitEnum_name_declaration(sv2017::Enum_name_declarationContext *ctx) override;
    void enterData_type_primitive(sv2017::Data_type_primitiveContext *ctx) override;



private:
    void route_expression_text(const std::string& text);
    void route_expression_component(const std::shared_ptr<Expression_base>& ec);
    // True when an expression sits inside [...] dimension bounds as opposed
    // to a plain value expression (e.g. a variable initializer).
    static bool expression_in_decl_dimensions(antlr4::tree::ParseTree *node);
    // True when an expression is a top-level call argument (a direct child
    // of a `list_of_arguments`, named or positional): such expressions are
    // framed so interior completions accumulate into the argument instead of
    // being claimed as extra call arguments (see call_argument_frame).
    static bool is_top_call_argument(antlr4::tree::ParseTree *node);
    // True when `prefix` names an already-parsed package/resource defining a
    // typedef `name` (e.g. `p::fmt_e`): disambiguates `pkg::Type'(x)`
    // type-casts from `pkg::PARAM'(x)` size-casts, which share the `::` shape.
    bool is_package_typedef(const std::string &prefix, const std::string &name);
    void process_operation(Expression_v2::expression_operator op);
    // Starts collecting a function argument type. False when it is not one that can be converted to.
    bool start_argument_type(sv2017::Data_type_or_implicitContext *dti);
    std::shared_ptr<hdl_type> finish_argument_type(sv2017::Data_type_or_implicitContext *dti);
    std::shared_ptr<hdl_type> setup_data_type(sv2017::Data_type_or_implicitContext *dtoi);
    std::shared_ptr<hdl_type> setup_data_type(sv2017::Data_typeContext *dt);
    std::shared_ptr<hdl_type> resolve_data_type(sv2017::Data_typeContext *dt);
    // Atom type with optional explicit signing (`int unsigned`, ...):
    // getText() concatenates the tokens spaceless ("intunsigned"), so split
    // the base type from the signing keyword before lookup, as the
    // struct-member path already does.
    std::shared_ptr<hdl_type> resolve_atom_type(sv2017::Data_type_primitiveContext *prim);
    // Enum base capture (e.g. `logic` in `enum logic [1:0]`): stash a fresh
    // primitive for Type_engine to dimension at the first member. Scoped and
    // absent bases keep today's behavior.
    void capture_enum_base(sv2017::Data_typeContext *dt);
    std::shared_ptr<Expression_base> build_data_type_expression(sv2017::Data_typeContext *dt);

    bool in_param_declaration = false;
    bool in_function_var_decl = false;
    bool in_function_argument_decl = false;
    bool in_function_return_decl = false;
    // The return type precedes the function name, which starts the factory.
    std::shared_ptr<hdl_type> pending_return_type;
    bool in_function_composite_decl = false;
    // Assignment value seen when a declared name started; used to
    // tell a real initializer apart from a stale value at its end.
    std::shared_ptr<Expression_base> pending_function_local_init;
    // One name of the open data or net declaration, with what is written after it
    struct declared_name_t {
        std::string name;
        std::vector<dimension_t> dimensions;
        std::shared_ptr<Expression_base> initializer;
    };
    std::vector<declared_name_t> declaration_names;
    bool capturing_names() const {
        return capturing_module_signal || in_function_var_decl || in_function_composite_decl;
    }
    // Adds the variables of a function-local declaration, all of the given type
    void add_function_locals(const std::shared_ptr<hdl_type> &type);
    // Types of the arguments declared by the current tf_port_declaration
    std::optional<std::shared_ptr<hdl_type>> pending_argument_type;
    // Depth of open task/constructor bodies (see above); function bodies are
    // covered by f_factory instead.
    int in_method_body = 0;
    // Set while walking a class-scope property declaration whose type ranging
    // was opened in enterData_declaration; consumed by the matching exit.
    bool capturing_class_property = false;

    // Module-scope logic tracking (wire/reg declarations, `assign`, comb
    // always blocks). Declarations reuse the type-engine flow of class
    // properties; assignments and comb bodies borrow f_factory as a scratch
    // statement collector (the same machinery function bodies use) and are
    // converted into logic statements on exit.
    bool module_logic_scope_open(antlr4::ParserRuleContext *ctx);
    void emit_module_signals(signal_storage_t storage,
                             net_type_t net, unsigned int line, antlr4::tree::ParseTree *at);
    // Files a logic statement where its construct sits: in the enclosing generate if / for (which already
    // collect instances the same way), or in the module. Generate state is left alone.
    void route_logic_statement(const std::shared_ptr<hdl_statement_base> &stmt, antlr4::tree::ParseTree *at);
    // Procedural capture (assign, comb blocks) reuses the conditional and loop factories for if/case/for in
    // the body, so the generate constructs around it are parked while it runs and put back afterwards.
    void suspend_generate_state();
    void resume_generate_state();
    std::vector<std::pair<HDL_conditionals_factory, HDL_loops_factory>> suspended_generate;
    // Continuous assignments of the open `assign`, filed once the generate state is back (one construct can
    // hold several: `assign a = x, b = y;`).
    std::vector<std::shared_ptr<hdl_statement_base>> pending_logic;
    bool capturing_module_signal = false;
    // `nettype` names declared in this file: `name x;` declares a net of that kind, whereas the same shape with a
    // data type name declares a variable (see enterNet_declaration).
    std::set<std::string> declared_nettypes;
    bool in_continuous_assign = false;
    bool in_comb_block = false;
    // Set when something inside the open logic construct could not be
    // modeled (e.g. an unsupported lvalue); the construct is then dropped
    // instead of being recorded half-built, and the file is NOT rejected.
    bool module_logic_failed = false;
    procedural_block_kind_t comb_block_kind = procedural_block_kind_t::always_comb;
    // Port/net/variable conflicts directly inside one module, task or function.
    void check_scope_declarations(antlr4::ParserRuleContext *scope, bool is_tf_scope);
    void check_variable_declaration_shapes(sv2017::Data_declarationContext *ctx);
    // Constant-expression and width rules plus the name tables they need (sv_constant_hooks.cpp).
    void check_constant_context(antlr4::ParserRuleContext *ctx);

    bool had_error = false;
    // Parse options (strict mode disables the lenient workarounds); unit
    // tests that drive the visitor directly keep the default lenient set.
    parse_options opts_;
    // Source path for diagnostics (set by sv_analyzer::process_hdl; empty in
    // unit tests that drive the visitor directly).
    std::string current_file;
    // Unsupported-lvalue warning fires once per file: UVM pack macros expand
    // to the same streaming-concatenation target several times per file.
    // had_error is still set on every occurrence; only the log is deduped.
    bool unsupported_lvalue_warned = false;
    std::vector<std::shared_ptr<hdl_statement_base>> entities;
    std::vector<std::string> active_genvars;
    std::shared_ptr<Expression_base> make_loop_aware_value(const std::string &text);

    std::string current_declaration_type;
    std::vector<std::string> pending_defparam_path;
    std::string pending_defparam_param;
    bool skip_current_defparam = false;

    Type_engine type_engine;
    sv_semantic_checker semantic_checker;
    void track_enum_declaration(sv2017::Data_declarationContext *ctx);
    // Compilation-unit scope declarations, in source order (see checker).
    void check_unit_scope_description(sv2017::DescriptionContext *ctx);
    HDL_functions_factory f_factory;
    HDL_modules_factory modules_factory;
    HDL_packages_factory packages_factory;
    // Route a statement/typedef/function to whichever resource is open
    // (module, package, interface or class — innermost scope wins, so the
    // class factory is checked first). Packages, interfaces and classes are
    // siblings of modules now.
    void route_resource_statement(const std::shared_ptr<hdl_statement_base> &s);
    void route_resource_typedef(const std::string &name, const std::shared_ptr<hdl_type> &type);
    void route_resource_struct_def(const std::string &name, const std::shared_ptr<hdl_type> &type);
    void route_resource_function(
        const hdl_function_statement &f, const std::string &ret_type_name, unsigned int line);
    // File a finished class into its enclosing scope (class, module, package
    // or interface) so declaration scope is preserved; scope-less classes go
    // to the top-level entities.
    void file_finished_class(const std::shared_ptr<hdl_class_statement> &cls);
    std::vector<std::shared_ptr<hdl_import_stmt>> file_imports;
    std::set<std::string> declared_names;
    HDL_interfaces_factory interfaces_factory;
    HDL_classes_factory classes_factory;
    HDL_instances_factory deps_factory;
    HDL_parameters_factory params_factory;
    HDL_loops_factory loops_factory;
    HDL_conditionals_factory conditionals_factory;

    bool in_anonymous_struct = false;
    bool top_level_struct_started = false;
    // Set while walking an enum-typed ANSI port declaration whose composite
    // was opened in enterAnsi_port_declaration; consumed by the matching
    // exit (covers module header ports and direction-less interface body
    // declarations, which parse as ansi_port_declaration rather than
    // data_declaration).
    bool ansi_port_enum_open = false;
    // Set while the type of an ANSI port is being collected by the type engine
    bool capturing_port_type = false;
    void start_port_type(sv2017::Ansi_port_declarationContext *ctx);
    int do_capture_depth = 0;

    std::shared_ptr<HDL_parameter> pending_composite_type_param;
    void finalize_pending_composite_type_param();
    // type parameters whose default carries dimensions (`type T = logic [31:0]`), keyed by their assignment: the
    // dimensions are collected by the type engine while the assignment is walked and patched onto the parameter
    // at its exit
    std::map<sv2017::Type_assignmentContext *, std::shared_ptr<HDL_parameter>> type_params_with_dimensions;
    void track_type_param_dimensions(sv2017::Type_assignmentContext *ta, const std::shared_ptr<HDL_parameter> &p);
    void maybe_open_composite_type_default(sv2017::Data_typeContext *dt, bool single,
                                           const std::shared_ptr<HDL_parameter> &p);
    bool in_streaming_slice = false;
    bool in_type_argument = false;
    std::shared_ptr<hdl_type> pending_anon_struct_type;

    std::string instance_prefix;
    std::string instance_item;

    struct pending_case_t {
        std::shared_ptr<Expression_base> selector;
        std::vector<std::shared_ptr<Expression_base>> item_values;
        bool in_values = false;
        bool is_default = false;
        bool cond_started = false;
    };
    std::vector<pending_case_t> case_stack;
};


#endif //ANANKE_SV_VISITOR_HPP
