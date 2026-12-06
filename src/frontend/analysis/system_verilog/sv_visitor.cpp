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

#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/parameters/HDL_type_parameter.hpp"
#include <algorithm>
#include <cctype>
#include <set>

#include "frontend/analysis/system_verilog/sv_visitor.hpp"

#include <sys/stat.h>

#include "frontend/analysis/system_verilog/sv_parsing_helpers.hpp"
#include "data_model/HDL/statement/hdl_parameter_override_statement.hpp"
#include "data_model/HDL/statement/hdl_resource_statement.hpp"
#include "data_model/HDL/statement/hdl_assignment_statement.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"
#include "data_model/HDL/parameters/components/token/Real_token.hpp"
#include "data_model/HDL/parameters/components/token/Time_token.hpp"
#include "data_model/HDL/parameters/components/token/Identifier_token.hpp"
#include "data_model/HDL/parameters/components/token/LoopVar_token.hpp"
#include "data_model/HDL/parameters/components/token/Type_ref.hpp"
#include "data_model/HDL/parameters/components/Streaming.hpp"
#include "data_model/HDL/parameters/components/token/String_token.hpp"
#include "data_model/HDL/parameters/components/HDL_builtin_function.hpp"
#include "data_model/HDL/types/HDL_external_type.hpp"


sv_visitor::sv_visitor() {
    // Everything this visitor builds is SystemVerilog: stamp declarations
    // and restrict builtin classification to the SV table, so SV user
    // functions (e.g. `maximum`) are never shadowed by VHDL builtins.
    params_factory.set_language(hdl_language::system_verilog);
    f_factory.set_language(hdl_language::system_verilog);
    modules_factory.set_language(hdl_language::system_verilog);
    packages_factory.set_language(hdl_language::system_verilog);
    interfaces_factory.set_language(hdl_language::system_verilog);
}

void sv_visitor::route_resource_statement(const std::shared_ptr<hdl_statement_base> &s) {
    if (classes_factory.is_current_valid()) classes_factory.add_statement(s);
    else if (modules_factory.is_current_valid()) modules_factory.add_statement(s);
    else if (packages_factory.is_current_valid()) packages_factory.add_statement(s);
    else if (interfaces_factory.is_current_valid()) interfaces_factory.add_statement(s);
}

void sv_visitor::route_resource_typedef(const std::string &name, const std::shared_ptr<hdl_type> &type) {
    if (classes_factory.is_current_valid()) classes_factory.add_typedef(name, type);
    else if (packages_factory.is_current_valid()) packages_factory.add_typedef(name, type);
    else if (interfaces_factory.is_current_valid()) interfaces_factory.add_typedef(name, type);
    else modules_factory.add_typedef(name, type);
}

void sv_visitor::route_resource_struct_def(const std::string &name, const std::shared_ptr<hdl_type> &type) {
    if (classes_factory.is_current_valid()) classes_factory.add_struct_def(name, type);
    else if (packages_factory.is_current_valid()) packages_factory.add_struct_def(name, type);
    else if (interfaces_factory.is_current_valid()) interfaces_factory.add_struct_def(name, type);
    else modules_factory.add_struct_def(name, type);
}

void sv_visitor::route_resource_function(
    const hdl_function_statement &f, const std::string &ret_type_name, unsigned int line) {
    if (classes_factory.is_current_valid()) {
        if (semantic_checker.check_class_method(current_file, line, f.get_name())) {
            had_error = true;
            return;
        }
        classes_factory.add_function(f, ret_type_name);
    }
    else if (packages_factory.is_current_valid()) packages_factory.add_function(f, ret_type_name);
    else if (interfaces_factory.is_current_valid()) interfaces_factory.add_function(f, ret_type_name);
    else if (modules_factory.is_current_valid()) modules_factory.add_function(f, ret_type_name);
}

bool sv_visitor::is_known_system_function(const std::string &name) const {
    if (HDL_builtin_function::is_known(name)) return true;

    static const std::set<std::string> known = {
        // Random / distribution functions (recognized, not constant-evaluable)
        "random", "urandom", "urandom_range", "srandom",
        "dist_uniform", "dist_normal", "dist_exponential", "dist_poisson",
        "dist_chi_square", "dist_t", "dist_erlang",
        // Common procedural system tasks that may appear in parse contexts
        "display", "displayb", "displayh", "displayo",
        "write", "writeb", "writeh", "writeo",
        "strobe", "strobeb", "strobeh", "strobeo",
        "monitor", "monitorb", "monitorh", "monitoro", "monitoroff", "monitoron",
        // String-formatting tasks (IEEE 1800-2017 21.3, $sformatf siblings)
        "sformat", "swrite", "swriteb", "swriteh", "swriteo", "psprintf",
        "finish", "stop", "fatal", "error", "warning", "info",
        "time", "realtime", "stime", "printtimescale",
        "readmemh", "readmemb",
        "fopen", "fclose", "fdisplay", "fdisplayb", "fdisplayh", "fdisplayo",
        "fwrite", "fwriteb", "fwriteh", "fwriteo",
        "fstrobe", "fstrobeb", "fstrobeh", "fstrobeo",
        "fmonitor", "fmonitorb", "fmonitorh", "fmonitoro",
        "fscanf", "fread", "fseek", "ftell", "fflush", "feof", "ferror", "rewind",
        "fgetc", "fgets", "ungetc", "fputc", "fputs", "sscanf",
        "system", "value$plusargs", "test$plusargs",
        "assert", "asserton", "assertoff", "assertkill", "assertpasson",
        "cast", "root", "unit", "fatal", "error", "warning", "info",
        "urandom", "urandom_range", "random", "srandom"
    };
    return known.contains(name);
}

void sv_visitor::route_expression_text(const std::string& text) {
    // Loop-body expressions inside functions are owned by f_factory; the
    // loop only owns its header and body list (body statements are handed
    // to it fully built via add_body_stmt).
    const bool f_owns_loop_body = f_factory.is_active() && loops_factory.in_body();
    if(loops_factory.in_loop() && !f_owns_loop_body) {
        loops_factory.add_component(make_loop_aware_value(text));
    }
    // The name making up a data type argument has already been passed to the call
    if (type_engine.in_function_call() && in_type_argument) return;
    if(type_engine.active() || type_engine.is_ranging()){
        type_engine.add_component(sv_parsing_helpers::make_value(text));
    } else if(!in_streaming_slice && !in_type_argument && params_factory.is_component_relevant()){
        params_factory.add_component(make_loop_aware_value(text));
    }
    if (f_factory.is_active() && !in_streaming_slice) {
        f_factory.add_component(make_loop_aware_value(text));
    }
    if(deps_factory.is_valid_dependency()){
        deps_factory.add_connection_element(text);
    }
}

std::shared_ptr<Expression_base> sv_visitor::make_loop_aware_value(const std::string &text) {
    if (!active_genvars.empty() &&
        std::find(active_genvars.begin(), active_genvars.end(), text) != active_genvars.end())
        return std::make_shared<LoopVar_token>(text);
    return sv_parsing_helpers::make_value(text);
}

void sv_visitor::route_expression_component(const std::shared_ptr<Expression_base> &ec) {
    auto clone = [](const std::shared_ptr<Expression_base> &src) -> std::shared_ptr<Expression_base> {
        if (auto lv = std::dynamic_pointer_cast<const LoopVar_token>(src))
            return std::make_shared<LoopVar_token>(*lv);
        if (auto id = std::dynamic_pointer_cast<const Identifier_token>(src))
            return std::make_shared<Identifier_token>(*id);
        if (auto num = std::dynamic_pointer_cast<const Numeric_token>(src))
            return std::make_shared<Numeric_token>(*num);
        if (auto real = std::dynamic_pointer_cast<const Real_token>(src))
            return std::make_shared<Real_token>(*real);
        if (auto time = std::dynamic_pointer_cast<const Time_token>(src))
            return std::make_shared<Time_token>(*time);
        if (auto str = std::dynamic_pointer_cast<const String_token>(src))
            return std::make_shared<String_token>(*str);
        return src;
    };

    bool routed = false;
    const bool f_owns_loop_body = f_factory.is_active() && loops_factory.in_body();
    if(loops_factory.in_loop() && !f_owns_loop_body) {
        loops_factory.add_component(routed ? clone(ec) : ec);
        routed = true;
    }
    if (f_factory.is_active() && !in_streaming_slice) {
        f_factory.add_component(routed ? clone(ec) : ec);
        routed = true;
    }
    if(type_engine.active() || type_engine.is_ranging()){
        type_engine.add_component(routed ? clone(ec) : ec);
        routed = true;
    } else if(!in_streaming_slice && !in_type_argument && params_factory.is_component_relevant()){
        params_factory.add_component(routed ? clone(ec) : ec);
        routed = true;
    }
}


// Assignment-pattern arity and foreach dimension bookkeeping for one variable declaration.
using sv_parsing_helpers::enclosing_scopes;

void sv_visitor::check_variable_declaration_shapes(sv2017::Data_declarationContext *ctx) {
    auto *dti = ctx->data_type_or_implicit();
    auto *vars = ctx->list_of_variable_decl_assignments();
    if (!vars || !dti) return;
    auto *dt = dti->data_type();
    for (auto *decl : vars->variable_decl_assignment()) {
        if (!decl->identifier()) continue;
        const auto name = decl->identifier()->getText();
        const int unpacked = static_cast<int>(decl->variable_dimension().size());
        auto *primitive = dt ? dt->data_type_primitive() : nullptr;
        const bool integral = primitive && primitive->integer_type();
        if (integral || (primitive && primitive->non_integer_type())) {
            const auto scopes = enclosing_scopes(ctx);
            if (!scopes.empty()) {
                semantic_checker.note_array_dims(
                    scopes.front(), name, static_cast<int>(dt->variable_dimension().size()) + unpacked);
            }
        } else {
            semantic_checker.forget_array(name);
        }
        if (!decl->expression() || unpacked > 0 || !dt) continue;
        const int elements = sv_parsing_helpers::positional_pattern_elements(decl->expression()->getText());
        if (elements < 0) continue;
        int expected = -1;
        bool scalar = false;
        if (integral) {
            const auto &dims = dt->variable_dimension();
            if (dims.empty()) scalar = true;
            else expected = sv_parsing_helpers::first_literal_dimension(dims[0]);
        } else if (dt->struct_union() && !dt->struct_union()->KW_UNION() && dt->variable_dimension().empty()) {
            expected = 0;
            for (auto *member : dt->struct_union_member()) {
                if (member->list_of_variable_decl_assignments()) {
                    expected += static_cast<int>(member->list_of_variable_decl_assignments()->variable_decl_assignment().size());
                }
            }
        }
        if (semantic_checker.check_assignment_pattern(
                current_file, decl->getStart()->getLine(), name, elements, expected, scalar)) {
            had_error = true;
        }
    }
}

void sv_visitor::enterEveryRule(antlr4::ParserRuleContext *ctx) {
    check_constant_context(ctx);
    switch (ctx->getRuleIndex()) {
    case sv2017::RuleSeq_block:
    case sv2017::RulePar_block:
    case sv2017::RuleGenerate_begin_end_block:
    case sv2017::RuleModule_declaration:
    case sv2017::RuleInterface_declaration:
    case sv2017::RuleProgram_declaration:
    case sv2017::RuleUdp_declaration:
    case sv2017::RulePackage_declaration:
    case sv2017::RuleInterface_class_declaration:
    case sv2017::RuleChecker_declaration:
    case sv2017::RuleTask_declaration:
    case sv2017::RuleFunction_declaration:
        if (semantic_checker.check_end_label(current_file, sv_parsing_helpers::end_labels(ctx))) had_error = true;
        if (semantic_checker.check_automatic_use(current_file, sv_parsing_helpers::find_automatic_misuse(ctx))) had_error = true;
        break;
    case sv2017::RuleModule_item:
        if (auto *item = static_cast<sv2017::Module_itemContext *>(ctx); item->generate_begin_end_block() != nullptr &&
            semantic_checker.check_bare_generate_block(current_file, item->getStart()->getLine())) had_error = true;
        break;
    case sv2017::RuleDolar_width_timing_check: {
        auto *width = static_cast<sv2017::Dolar_width_timing_checkContext *>(ctx);
        if (semantic_checker.check_width_threshold(current_file, width->getStart()->getLine(),
                                                   width->threshold() != nullptr)) had_error = true;
        break;
    }
    case sv2017::RuleData_type: {
        auto *dt = static_cast<sv2017::Data_typeContext *>(ctx);
        if (dt->KW_ENUM()) {
            if (semantic_checker.check_enum(current_file, sv_parsing_helpers::describe_enum(dt))) had_error = true;
        } else if (dt->struct_union() && dt->KW_PACKED()) {
            if (semantic_checker.check_packed_members(
                    current_file, dt->struct_union()->KW_UNION() ? "union" : "struct",
                    sv_parsing_helpers::describe_packed_members(dt))) {
                had_error = true;
            }
        }
        break;
    }
    case sv2017::RuleNet_declaration: {
        auto *net = static_cast<sv2017::Net_declarationContext *>(ctx);
        if (!net->net_type() || !net->list_of_net_decl_assignments()) break;
        auto *dti = net->data_type_or_implicit();
        auto *dt = dti ? dti->data_type() : nullptr;
        const bool is_string = dt && dt->KW_STRING();
        std::string type_name;
        if (dt && dt->package_or_class_scoped_path()) type_name = dt->package_or_class_scoped_path()->getText();
        for (auto *a : net->list_of_net_decl_assignments()->net_decl_assignment()) {
            bool queue = false;
            for (auto *d : a->unpacked_dimension()) queue = queue || d->getText().starts_with("[$");
            if (semantic_checker.check_net_type(
                    current_file, a->getStart()->getLine(), a->identifier() ? a->identifier()->getText() : "", is_string,
                    type_name, queue)) {
                had_error = true;
            }
        }
        break;
    }
    case sv2017::RuleTf_port_item: {
        auto *port = static_cast<sv2017::Tf_port_itemContext *>(ctx);
        if (port->identifier()) semantic_checker.forget_array(port->identifier()->getText());
        break;
    }
    case sv2017::RuleList_of_tf_variable_identifiers_item: {
        auto *port = static_cast<sv2017::List_of_tf_variable_identifiers_itemContext *>(ctx);
        if (port->identifier()) semantic_checker.forget_array(port->identifier()->getText());
        break;
    }
    case sv2017::RuleData_declaration:
        check_variable_declaration_shapes(static_cast<sv2017::Data_declarationContext *>(ctx));
        break;
    case sv2017::RuleLoop_statement: {
        auto *loop = static_cast<sv2017::Loop_statementContext *>(ctx);
        if (!loop->KW_FOREACH() || !loop->package_or_class_scoped_hier_id_with_select() || !loop->loop_variables()) break;
        const auto name = loop->package_or_class_scoped_hier_id_with_select()->getText();
        if (name.find_first_of(".:[") != std::string::npos) break;
        const int variables = static_cast<int>(loop->loop_variables()->COMMA().size()) + 1;
        if (semantic_checker.check_foreach(
                current_file, loop->getStart()->getLine(), name, variables, enclosing_scopes(ctx))) {
            had_error = true;
        }
        break;
    }
    case sv2017::RuleClass_declaration: {
        auto *cls = static_cast<sv2017::Class_declarationContext *>(ctx);
        if (!cls->identifier().empty()) semantic_checker.note_class_name(cls->identifier()[0]->getText());
        if (semantic_checker.check_end_label(current_file, sv_parsing_helpers::end_labels(ctx))) had_error = true;
        break;
    }
    default:
        break;
    }
}

void sv_visitor::enterModule_declaration(sv2017::Module_declarationContext *ctx) {
    current_declaration_type = "module";
    size_t line_number = ctx->getStart()->getLine();
    auto module_name = ctx->module_header_common()->identifier()->getText();
    modules_factory.new_module(module_name, line_number);
    check_scope_declarations(ctx, false);
}


void sv_visitor::exitModule_declaration(sv2017::Module_declarationContext *ctx) {
    type_engine.clear_type_params();
    auto module_resource = modules_factory.get_module();
    if (semantic_checker.check_module_logic(current_file, *module_resource)) had_error = true;
    entities.push_back(module_resource);
}

void sv_visitor::enterInterface_declaration(sv2017::Interface_declarationContext *ctx) {
    current_declaration_type = "interface";
    size_t line_number = ctx->getStart()->getLine();
    std::string interface_name = ctx->interface_header()->identifier()->getText();
    interfaces_factory.new_interface(interface_name, line_number);
}

void sv_visitor::exitInterface_declaration(sv2017::Interface_declarationContext *ctx) {
    type_engine.clear_type_params();
    entities.push_back(interfaces_factory.get_interface());
}


void sv_visitor::enterModule_or_interface_or_program_or_udp_instantiation(sv2017::Module_or_interface_or_program_or_udp_instantiationContext *ctx) {
    auto id = ctx->identifier();
    auto hier = ctx->hierarchical_instance(0);
    auto inst_name = hier ? hier->name_of_instance() : nullptr;
    if (!id || !hier || !inst_name || !inst_name->identifier()) {
        spdlog::warn("Malformed module instantiation, skipping file");
        had_error = true;
        return;
    }
    std::string module_name = id->getText();
    std::string instance_name = inst_name->identifier()->getText();

    deps_factory.new_dependency(instance_name, module_name, module);
}


void sv_visitor::exitModule_or_interface_or_program_or_udp_instantiation(sv2017::Module_or_interface_or_program_or_udp_instantiationContext *ctx) {
    if(conditionals_factory.is_active()){
        conditionals_factory.add_statement(deps_factory.get_dependency());
    } else if(loops_factory.in_loop()){
        loops_factory.add_statement(deps_factory.get_dependency());
    } else if (modules_factory.is_current_valid()) {
        modules_factory.add_statement(deps_factory.get_dependency());
    } else if (interfaces_factory.is_current_valid()) {
        interfaces_factory.add_statement(deps_factory.get_dependency());
    }

}

void sv_visitor::enterName_of_instance(sv2017::Name_of_instanceContext *ctx) {
    if(!ctx->unpacked_dimension().empty()){
        params_factory.start_param_assignment();
        params_factory.set_type(std::make_shared<HDL_simple_type>());
        params_factory.new_parameter("instance_array_qualifier");
    }
}

void sv_visitor::exitName_of_instance(sv2017::Name_of_instanceContext *ctx) {
    if(!ctx->unpacked_dimension().empty()){
        deps_factory.add_array_quantifier(params_factory.get_parameter());
    }
}

bool sv_visitor::start_argument_type(sv2017::Data_type_or_implicitContext *dti) {
    // Only types whose width is fully known are recorded, as the actuals are
    // truncated to it: not an unknown type name (it would look like a single
    // bit). Dimensions can only be added to a simple type.
    if (auto *dt = dti->data_type()) {
        auto *path = dt->package_or_class_scoped_path();
        bool known_name = path && type_engine.has_type(path->getText());
        if (known_name && !dt->variable_dimension().empty()) {
            const auto base = type_engine.get_type(path->getText());
            known_name = base->is<HDL_simple_type>() &&
                (!base->as<HDL_simple_type>().get_packed_dimensions().empty() ||
                 !base->as<HDL_simple_type>().get_type_name().empty());
        }
        if (!dt->data_type_primitive() && !known_name) return false;
    }
    in_function_argument_decl = true;
    setup_data_type(dti);
    type_engine.start_range();
    return true;
}

std::shared_ptr<hdl_type> sv_visitor::finish_argument_type(sv2017::Data_type_or_implicitContext *dti) {
    in_function_argument_decl = false;
    auto declared = type_engine.finalize_type();
    auto *implicit = dti->implicit_data_type();
    if (implicit && implicit->signing() && declared && declared->is<HDL_simple_type>())
        declared->as<HDL_simple_type>().set_signed(implicit->signing()->getText() == "signed");
    // A packed array of a type is unsigned even when the type is signed
    auto *dt = dti->data_type();
    if (dt && dt->package_or_class_scoped_path() && !dt->variable_dimension().empty() &&
        declared && declared->is<HDL_simple_type>())
        declared->as<HDL_simple_type>().set_signed(false);
    return declared;
}

void sv_visitor::enterTf_port_item(sv2017::Tf_port_itemContext *ctx) {
    if (!f_factory.is_active()) return;
    if (ctx->ASSIGN()) f_factory.start_default_value();
    // Without an identifier the lone name parses as the data type.
    auto *dti = ctx->data_type_or_implicit();
    if (!ctx->identifier() || !dti) return;
    start_argument_type(dti);
}

void sv_visitor::exitTf_port_item(sv2017::Tf_port_itemContext *ctx) {
    auto *dti = ctx->data_type_or_implicit();
    std::optional<std::shared_ptr<hdl_type>> type;
    if (in_function_argument_decl) {
        type = finish_argument_type(dti);
    } else if (ctx->identifier() && dti) {
        type = nullptr; // the type is not one that can be converted to
    } else if (ctx->tf_port_direction()) {
        type = Type_engine::create_primitive_type("logic");
    }
    if (ctx->identifier()) {
        f_factory.add_argument(ctx->identifier()->getText(), type);
    } else if (dti) {
        f_factory.add_argument(dti->getText(), type);
    }
    if (f_factory.is_active() && ctx->ASSIGN()) {
        auto value = f_factory.take_default_value();
        if (value && ctx->identifier()) f_factory.set_argument_default(ctx->identifier()->getText(), value);
    }
}

// Arguments declared in the function body: `input int a, b;`
void sv_visitor::enterTf_port_declaration(sv2017::Tf_port_declarationContext *ctx) {
    pending_argument_type.reset();
    if (!f_factory.is_active()) return;
    auto *dti = ctx->data_type_or_implicit();
    if (!dti) pending_argument_type = Type_engine::create_primitive_type("logic");
    else if (!start_argument_type(dti)) pending_argument_type = nullptr;
}

void sv_visitor::exitTf_port_declaration(sv2017::Tf_port_declarationContext *ctx) {
    pending_argument_type.reset();
    in_function_argument_decl = false;
}

void sv_visitor::enterList_of_tf_variable_identifiers_item(sv2017::List_of_tf_variable_identifiers_itemContext *ctx) {
    if (!f_factory.is_active() || !dynamic_cast<sv2017::Tf_port_declarationContext *>(ctx->parent->parent)) return;
    // The declared type is complete once the first name is reached
    if (!pending_argument_type) {
        auto *declaration = static_cast<sv2017::Tf_port_declarationContext *>(ctx->parent->parent);
        pending_argument_type = finish_argument_type(declaration->data_type_or_implicit());
    }
    in_function_argument_decl = true;
    type_engine.begin_name_dimensions();
    if (ctx->ASSIGN()) f_factory.start_default_value();
}

void sv_visitor::exitList_of_tf_variable_identifiers_item(sv2017::List_of_tf_variable_identifiers_itemContext *ctx) {
    if (!f_factory.is_active() || !dynamic_cast<sv2017::Tf_port_declarationContext *>(ctx->parent->parent)) return;
    std::shared_ptr<Expression_base> value;
    if (ctx->ASSIGN()) value = f_factory.take_default_value();
    const auto dimensions = type_engine.take_name_dimensions();
    in_function_argument_decl = false;
    if (!ctx->identifier()) return;
    const auto name = ctx->identifier()->getText();
    f_factory.add_argument(name, Type_engine::with_name_dimensions(*pending_argument_type, dimensions));
    if (value) f_factory.set_argument_default(name, value);
}

void sv_visitor::enterList_of_arguments_named_item(sv2017::List_of_arguments_named_itemContext *ctx) {
    if (!ctx->identifier()) return;
    const auto name = ctx->identifier()->getText();
    params_factory.set_call_argument_name(name);
    f_factory.set_call_argument_name(name);
}

void sv_visitor::exitTf_port_list(sv2017::Tf_port_listContext *ctx) {
    f_factory.start_body();
}

std::shared_ptr<hdl_type> sv_visitor::resolve_atom_type(sv2017::Data_type_primitiveContext *prim) {
    std::string base;
    if (prim->integer_type()) base = prim->integer_type()->getText();
    else if (prim->non_integer_type()) base = prim->non_integer_type()->getText();
    else base = prim->getText();
    const bool from_registry = type_engine.has_type(base);
    auto resolved = type_engine.resolve_type(base);
    // Apply an explicit signing keyword to the resolved width. Only freshly
    // created primitives are mutated: registry-shared types keep their
    // declared signing.
    if (!from_registry && prim->signing() && resolved && resolved->is<HDL_simple_type>()) {
        resolved->as<HDL_simple_type>().set_signed(prim->signing()->getText() == "signed");
    }
    return resolved;
}

std::shared_ptr<hdl_type> sv_visitor::setup_data_type(sv2017::Data_type_or_implicitContext *dtoi) {
    if (dtoi && dtoi->data_type()) return setup_data_type(dtoi->data_type());
    if (!dtoi) {
        auto implicit = Type_engine::create_primitive_type("implicit");
        type_engine.set_base_type(implicit);
        return implicit;
    }
    type_engine.set_base_type(std::make_shared<HDL_simple_type>());
    return std::make_shared<HDL_simple_type>();
}

std::shared_ptr<hdl_type> sv_visitor::setup_data_type(sv2017::Data_typeContext *dt) {
    type_engine.set_base_type(std::make_shared<HDL_simple_type>());
    if (dt->package_or_class_scoped_path() && !dt->package_or_class_scoped_path()->DOUBLE_COLON().empty()) {
        auto pkg_ctx = dt->package_or_class_scoped_path();
        auto qi = sv_parsing_helpers::parse_qualified_identifier(pkg_ctx);
        auto ext_type = std::make_shared<HDL_external_type>(qi);
        type_engine.set_base_type(ext_type);
        return ext_type;
    }
    if (dt->data_type_primitive()) {
        auto resolved = resolve_atom_type(dt->data_type_primitive());
        type_engine.set_base_type(resolved);
        return resolved;
    }
    std::string type;
    if (dt->package_or_class_scoped_path())
        type = dt->package_or_class_scoped_path()->getText();
    if (type_engine.is_type_param(type)) {
        // keep a reference to the type parameter instead of a copy of its default: the type an instance overrides
        // it with has to reach the parameters declared with it
        auto ref = std::make_shared<HDL_external_type>(qualified_identifier(type));
        type_engine.set_base_type(ref);
        return ref;
    }
    auto resolved = type_engine.resolve_type(type);
    type_engine.set_base_type(resolved);
    return resolved;
}

std::shared_ptr<hdl_type> sv_visitor::resolve_data_type(sv2017::Data_typeContext *dt) {
    if (!dt) return Type_engine::create_primitive_type("implicit");
    if (dt->data_type_primitive()) {
        return resolve_atom_type(dt->data_type_primitive());
    }
    if (dt->package_or_class_scoped_path()) {
        auto pkg_ctx = dt->package_or_class_scoped_path();
        if (!pkg_ctx->DOUBLE_COLON().empty()) {
            auto qi = sv_parsing_helpers::parse_qualified_identifier(pkg_ctx);
            return std::make_shared<HDL_external_type>(qi);
        }
        std::string name = pkg_ctx->getText();
        if (name == "bit" || name == "logic" || name == "reg") {
            return Type_engine::create_primitive_type(name);
        }
        if (type_engine.has_type(name)) {
            return type_engine.get_type(name);
        }
        return nullptr;
    }
    return std::make_shared<HDL_simple_type>();
}

void sv_visitor::maybe_open_composite_type_default(sv2017::Data_typeContext *dt, bool single,
                                                   const std::shared_ptr<HDL_parameter> &p) {
    // Inline composite defaults (`parameter/localparam type T = struct packed
    // {...}`) bypass resolve_data_type, which only handles primitives and
    // named references. Open the composite here so the member events that
    // follow populate it; the finished type is patched onto p at the matching
    // declaration exit. Multi-assignment declarations keep the old behavior.
    if (!single || pending_composite_type_param || !dt || !p) return;
    if (dt->struct_union()) {
        if (dt->struct_union()->KW_STRUCT())
            type_engine.start_composite_type_declaration(Type_engine::struct_type);
        else
            type_engine.start_composite_type_declaration(Type_engine::union_type);
    } else if (dt->KW_ENUM()) {
        type_engine.start_composite_type_declaration(Type_engine::enum_type);
    } else {
        return;
    }
    top_level_struct_started = true;
    pending_composite_type_param = p;
}

void sv_visitor::track_type_param_dimensions(sv2017::Type_assignmentContext *ta,
                                             const std::shared_ptr<HDL_parameter> &p) {
    auto *dt = ta->data_type();
    if (!dt || dt->variable_dimension().empty()) return;
    if (!p->get_type() || !p->get_type()->is<HDL_simple_type>()) return;
    type_params_with_dimensions[ta] = p;
}

void sv_visitor::enterType_assignment(sv2017::Type_assignmentContext *ctx) {
    auto it = type_params_with_dimensions.find(ctx);
    if (it == type_params_with_dimensions.end()) return;
    type_engine.set_base_type(it->second->get_type());
    type_engine.start_range();
}

void sv_visitor::exitType_assignment(sv2017::Type_assignmentContext *ctx) {
    auto it = type_params_with_dimensions.find(ctx);
    if (it == type_params_with_dimensions.end()) return;
    auto p = it->second;
    type_params_with_dimensions.erase(it);
    if (auto t = type_engine.finalize_type()) {
        p->set_type(t);
        type_engine.add_type_param(p->get_name(), t);
    }
}

void sv_visitor::finalize_pending_composite_type_param() {
    if (!pending_composite_type_param) return;
    if (type_engine.active()) {
        if (auto t = type_engine.stop_composite_type_declaration("", true)) {
            pending_composite_type_param->set_type(t);
            // parameters declared with it (`T X`) refer to the type parameter, not to a type named T
            type_engine.add_type_param(pending_composite_type_param->get_name(), t);
        }
    }
    pending_composite_type_param.reset();
}

std::shared_ptr<Expression_base> sv_visitor::build_data_type_expression(sv2017::Data_typeContext *dt) {
    auto base = resolve_data_type(dt);
    if (!base) {
        if (dt->package_or_class_scoped_path()) {
            auto pkg_ctx = dt->package_or_class_scoped_path();
            if (!pkg_ctx->DOUBLE_COLON().empty()) {
                auto qi = sv_parsing_helpers::parse_qualified_identifier(pkg_ctx);
                return std::make_shared<Identifier_token>(qi);
            }
            return std::make_shared<Identifier_token>(qualified_identifier(pkg_ctx->getText()));
        }
        return std::make_shared<Identifier_token>(qualified_identifier(dt->getText()));
    }

    // Preserve the original identifier when the data type is a named type reference
    // (e.g. a typedef or a type parameter), so dependency tracking and override
    // re-resolution keep working on the identifier itself.
    std::string name = "<data_type>";
    if (dt->package_or_class_scoped_path() && !dt->package_or_class_scoped_path()->DOUBLE_COLON().empty()) {
        auto qi = sv_parsing_helpers::parse_qualified_identifier(dt->package_or_class_scoped_path());
        name = qi.print();
    } else if (dt->package_or_class_scoped_path()) {
        name = dt->package_or_class_scoped_path()->getText();
    }
    auto id_token = std::make_shared<Identifier_token>(qualified_identifier(name));
    // Resolved-type placeholder (e.g. $bits argument): carries the type for
    // evaluation but is not a readable value, so no data dependency.
    id_token->set_type_placeholder(true);

    if (base->is<HDL_simple_type>()) {
        auto simple = base->as<HDL_simple_type>();
        std::vector<dimension_t> packed_dims;
        for (auto *vd : dt->variable_dimension()) {
            if (!vd || !vd->array_range_expression()) continue;
            auto re = vd->array_range_expression();
            dimension_t d;
            d.packed = true;
            auto exprs = re->expression();
            d.first_bound = sv_parsing_helpers::make_value(exprs[0]->getText());
            d.second_bound = exprs.size() > 1 ? sv_parsing_helpers::make_value(exprs[1]->getText()) : d.first_bound;
            packed_dims.push_back(d);
        }
        if (!packed_dims.empty()) simple.add_outer_dimensions(packed_dims, {});
        base = std::make_shared<HDL_simple_type>(simple);
    }
    id_token->set_expression_type(base);
    return id_token;
}

void sv_visitor::capture_enum_base(sv2017::Data_typeContext *dt) {
    type_engine.clear_pending_enum_base();
    if (!dt) return;
    auto *eb = dt->enum_base_type();
    if (!eb) return;
    if (auto *scoped = eb->package_or_class_scoped_id()) {
        // Typedef base (e.g. `typedef enum override_t` over
        // `typedef bit[1:0] override_t` in uvm_resource.svh): resolve
        // through the registry so the enum size check sees the real
        // width instead of defaulting to int. Qualified (pkg::t) or
        // not-yet-declared names stay an external reference, which the
        // semantic checker gives the benefit of the doubt (unresolvable
        // bases never fire) instead of misfiring against int/32.
        const bool qualified = !scoped->DOUBLE_COLON().empty();
        const std::string name = qualified ? "" : scoped->getText();
        if (!name.empty() && type_engine.has_type(name)) {
            auto resolved = type_engine.get_type(name);
            if (resolved && resolved->is<HDL_simple_type>()) {
                type_engine.set_pending_enum_base(
                    std::make_shared<HDL_simple_type>(resolved->as<HDL_simple_type>()));
                type_engine.start_range();
                return;
            }
        }
        type_engine.set_pending_enum_base(
            std::make_shared<HDL_external_type>(qualified_identifier(scoped->getText())));
        type_engine.start_range();
        return;
    }
    std::string base;
    if (eb->integer_vector_type()) base = eb->integer_vector_type()->getText();
    else if (eb->integer_atom_type()) base = eb->integer_atom_type()->getText();
    else return;
    if (base.empty()) return;
    auto base_type = Type_engine::create_primitive_type(base);
    if (eb->signing() && base_type->is<HDL_simple_type>())
        base_type->as<HDL_simple_type>().set_signed(true);
    type_engine.set_pending_enum_base(base_type);
    type_engine.start_range();
}

void sv_visitor::track_enum_declaration(sv2017::Data_declarationContext *ctx) {
    if (auto *td = ctx->type_declaration()) {
        if (semantic_checker.check_typedef(current_file, sv_parsing_helpers::describe_typedef(td))) had_error = true;
        if (td->identifier().empty() || !td->data_type()) return;
        semantic_checker.note_typedef(
            td->identifier().back()->getText(), td->data_type()->KW_ENUM() != nullptr);
        return;
    }
    auto *dtoi = ctx->data_type_or_implicit();
    auto *vars = ctx->list_of_variable_decl_assignments();
    if (!dtoi || !dtoi->data_type() || !vars) return;
    auto *dt = dtoi->data_type();
    const std::string type_name =
        dt->package_or_class_scoped_path() ? dt->package_or_class_scoped_path()->getText() : "";
    for (auto *decl : vars->variable_decl_assignment()) {
        if (!decl->identifier()) continue;
        semantic_checker.note_variable(
            decl->identifier()->getText(), type_name, dt->KW_ENUM() != nullptr,
            !decl->variable_dimension().empty());
    }
}

namespace {

// Rule contexts are identified by rule index rather than dynamic_cast: the
// collectors below visit every node of the unit, and a chain of dynamic_casts
// per node dominated the profile of large repositories.
inline antlr4::ParserRuleContext *rule_node(antlr4::tree::ParseTree *node, size_t &rule) {
    if (node->getTreeType() != antlr4::tree::ParseTreeType::RULE) return nullptr;
    auto *ctx = static_cast<antlr4::ParserRuleContext *>(node);
    rule = ctx->getRuleIndex();
    return ctx;
}

// Gather the typedefs, identifiers and wildcard imports of a unit-scope
// description.
void collect_unit_nodes(
    antlr4::tree::ParseTree *node, std::vector<sv2017::Type_declarationContext *> &typedefs,
    std::vector<sv2017::IdentifierContext *> &identifiers, bool &wildcard_import,
    bool nested = false) {
    size_t rule = 0;
    if (!rule_node(node, rule)) return;
    switch (rule) {
    case sv2017::RuleType_declaration:
        // Typedefs inside a class, function or task see that construct's own
        // parameters and locals, so only the names they declare are collected.
        if (!nested) typedefs.push_back(static_cast<sv2017::Type_declarationContext *>(node));
        break;
    case sv2017::RuleIdentifier:
        identifiers.push_back(static_cast<sv2017::IdentifierContext *>(node));
        break;
    case sv2017::RulePackage_import_declaration:
        for (auto *item : static_cast<sv2017::Package_import_declarationContext *>(node)
                              ->package_import_item())
            if (item->MUL()) wildcard_import = true;
        break;
    case sv2017::RuleClass_declaration:
    case sv2017::RuleFunction_declaration:
    case sv2017::RuleTask_declaration:
        nested = true;
        break;
    default:
        break;
    }
    for (auto *child : node->children)
        collect_unit_nodes(child, typedefs, identifiers, wildcard_import, nested);
}

// Every name the file declares, in any scope, for the repository-wide
// resolution of names a single file cannot see.
void collect_declared_names(antlr4::tree::ParseTree *node, std::set<std::string> &out) {
    size_t rule = 0;
    if (!rule_node(node, rule)) return;
    switch (rule) {
    case sv2017::RuleType_declaration: {
        auto *td = static_cast<sv2017::Type_declarationContext *>(node);
        if (!td->identifier().empty()) out.insert(td->identifier().back()->getText());
        break;
    }
    case sv2017::RuleEnum_name_declaration: {
        auto *e = static_cast<sv2017::Enum_name_declarationContext *>(node);
        if (e->identifier()) out.insert(e->identifier()->getText());
        break;
    }
    case sv2017::RuleParam_assignment: {
        auto *p = static_cast<sv2017::Param_assignmentContext *>(node);
        if (p->identifier()) out.insert(p->identifier()->getText());
        break;
    }
    case sv2017::RuleType_assignment: {
        auto *t = static_cast<sv2017::Type_assignmentContext *>(node);
        if (t->identifier()) out.insert(t->identifier()->getText());
        break;
    }
    case sv2017::RuleClass_declaration: {
        auto *c = static_cast<sv2017::Class_declarationContext *>(node);
        if (!c->identifier().empty()) out.insert(c->identifier(0)->getText());
        break;
    }
    default:
        break;
    }
    for (auto *child : node->children) collect_declared_names(child, out);
}

void collect_scoped_paths(
    antlr4::tree::ParseTree *node, std::vector<sv2017::Package_or_class_scoped_pathContext *> &out) {
    size_t rule = 0;
    if (!rule_node(node, rule)) return;
    if (rule == sv2017::RulePackage_or_class_scoped_path)
        out.push_back(static_cast<sv2017::Package_or_class_scoped_pathContext *>(node));
    for (auto *child : node->children) collect_scoped_paths(child, out);
}

} // namespace

void sv_visitor::check_unit_scope_description(sv2017::DescriptionContext *ctx) {
    std::vector<sv2017::Type_declarationContext *> typedefs;
    std::vector<sv2017::IdentifierContext *> identifiers;
    bool wildcard = false;
    collect_unit_nodes(ctx, typedefs, identifiers, wildcard);
    if (wildcard) semantic_checker.note_unit_wildcard_import();

    // `typedef name;` introduces `name` without defining it: it is usable
    // from here on, but the identifier itself must not count as a definition.
    std::set<antlr4::tree::ParseTree *> forward_ids;
    const bool at_unit_item = ctx->package_item() != nullptr;
    for (auto *td : typedefs) {
        const unsigned int line = td->getStart() ? td->getStart()->getLine() : 0;
        if (!at_unit_item) continue;
        if (!td->data_type()) {
            const bool plain_forward = !td->KW_ENUM() && !td->KW_STRUCT() && !td->KW_UNION() &&
                                       !td->identifier_with_bit_select() && td->identifier().size() == 1;
            if (plain_forward) {
                forward_ids.insert(td->identifier(0));
                semantic_checker.declare_unit_forward(td->identifier(0)->getText(), line);
            }
            continue;
        }
        std::vector<sv2017::Package_or_class_scoped_pathContext *> paths;
        collect_scoped_paths(td->data_type(), paths);
        for (auto *path : paths) {
            if (!path->DOUBLE_COLON().empty() || path->KW_DOLAR_ROOT() || path->KW_DOLAR_UNIT() ||
                path->KW_LOCAL() || path->implicit_class_handle() ||
                path->package_or_class_scoped_path_item().size() != 1)
                continue;
            auto *item = path->package_or_class_scoped_path_item(0);
            if (item->parameter_value_assignment() || !item->identifier()) continue;
            if (semantic_checker.check_unit_reference(
                    current_file, line, item->identifier()->getText()))
                had_error = true;
        }
    }
    for (auto *id : identifiers) {
        if (forward_ids.contains(id)) continue;
        semantic_checker.declare_unit_name(id->getText());
    }
}

void sv_visitor::exitSource_text(sv2017::Source_textContext *ctx) {
    for (auto *description : ctx->description()) check_unit_scope_description(description);
    if (semantic_checker.finish_unit_scope(current_file)) had_error = true;
    // A body may live in another compilation file, so a missing extern constraint body is only an error
    // when the tool is given the whole unit (explicit file mode) or runs strict.
    if (semantic_checker.check_random_constructs(
            current_file, sv_parsing_helpers::find_random_misuse(ctx, opts_.strict || opts_.explicit_file_mode)))
        had_error = true;
    declared_names.clear();
    collect_declared_names(ctx, declared_names);
}

void sv_visitor::enterVariable_decl_assignment(sv2017::Variable_decl_assignmentContext *ctx) {
    // Struct members are declared the same way and are handled with their type
    if (!capturing_names() || !dynamic_cast<sv2017::Data_declarationContext *>(ctx->parent->parent)) return;
    if (f_factory.is_active()) pending_function_local_init = f_factory.get_last_value();
    type_engine.begin_name_dimensions();
}

void sv_visitor::exitVariable_decl_assignment(sv2017::Variable_decl_assignmentContext *ctx) {
    if (!capturing_names() || !dynamic_cast<sv2017::Data_declarationContext *>(ctx->parent->parent)) return;
    declared_name_t entry;
    entry.dimensions = type_engine.take_name_dimensions();
    if (!ctx->identifier()) return;
    entry.name = ctx->identifier()->getText();
    // Only if a fresh expression completed during this name, otherwise the last value is stale
    if (f_factory.is_active() && ctx->ASSIGN() && ctx->expression()) {
        auto value = f_factory.get_last_value();
        if (value != pending_function_local_init) entry.initializer = value;
    }
    declaration_names.push_back(entry);
}

void sv_visitor::enterNet_decl_assignment(sv2017::Net_decl_assignmentContext *) {
    if (capturing_module_signal) type_engine.begin_name_dimensions();
}

void sv_visitor::exitNet_decl_assignment(sv2017::Net_decl_assignmentContext *ctx) {
    if (!capturing_module_signal) return;
    auto dimensions = type_engine.take_name_dimensions();
    if (ctx->identifier()) declaration_names.push_back({ctx->identifier()->getText(), dimensions, nullptr});
}

void sv_visitor::add_function_locals(const std::shared_ptr<hdl_type> &type) {
    for (const auto &entry : declaration_names) {
        auto param = std::make_shared<HDL_value_parameter>(entry.name);
        param->set_type(Type_engine::with_name_dimensions(type, entry.dimensions));
        f_factory.add_local_variable(param);
        // Preserve `type x = <expr>;` initializers by desugaring to a bare
        // declaration plus an assignment in body position: the existing
        // solver machinery (deps, substitution, walk_body seeding) then
        // applies unchanged. Not inside loops (loop machinery owns for-init
        // and loop-body decls).
        if (loops_factory.in_loop() || !entry.initializer) continue;
        auto stmt = std::make_shared<hdl_assignment_statement>();
        stmt->set_target(entry.name);
        stmt->set_value(entry.initializer);
        f_factory.add_statement(stmt);
        if (conditionals_factory.is_active()) {
            auto last = f_factory.pop_last();
            if (last) conditionals_factory.add_statement(last);
        }
    }
    pending_function_local_init.reset();
}

void sv_visitor::enterData_declaration(sv2017::Data_declarationContext *ctx) {
    declaration_names.clear();
    track_enum_declaration(ctx);
    // `import pkg::*;` and net declarations also reduce through
    // data_declaration. They are handled by their own visitors
    // (enterPackage_import_declaration files the dependency); there is
    // no variable declarator here, so skip the local/property flows
    // below which would otherwise report "Malformed variable declaration".
    // This matters for function-scoped imports, e.g.
    //   function ...; import prim_mubi_pkg::*; uvm_reg_data_t out; ...
    if (ctx->package_import_declaration() || ctx->net_type_declaration()) {
        capturing_class_property = false;
        return;
    }
    // Class-scope properties (`int x;` directly in a class body) resolve
    // their type with the same setup/range flow as parameters; the matching
    // exit files one HDL_parameter per declarator. Typedefs, function locals
    // and task/constructor bodies are excluded (functions are covered by
    // f_factory, tasks and constructors by in_method_body, neither of which
    // activates the function factory).
    capturing_class_property = false;
    if (!f_factory.is_active() && in_method_body == 0 && !ctx->type_declaration() &&
        classes_factory.is_current_valid()) {
        auto *dtoi = ctx->data_type_or_implicit();
        auto *dt = dtoi && dtoi->data_type() ? dtoi->data_type() : nullptr;
        if (dtoi && dt && !dt->struct_union() && !dt->KW_ENUM()) {
            setup_data_type(dtoi);
            type_engine.start_range();
            capturing_class_property = true;
        }
    }
    // Module-scope reg/logic/bit/... declarations. Composite types keep their
    // existing flows below and are not tracked here yet.
    capturing_module_signal = false;
    if (!ctx->type_declaration() && module_logic_scope_open(ctx)) {
        auto *dtoi = ctx->data_type_or_implicit();
        auto *dt = dtoi && dtoi->data_type() ? dtoi->data_type() : nullptr;
        if (!(dt && (dt->struct_union() || dt->KW_ENUM()))) {
            setup_data_type(dtoi);
            type_engine.start_range();
            capturing_module_signal = true;
        }
    }
    if (f_factory.is_active() && !ctx->type_declaration()) {
        auto dtoi = ctx->data_type_or_implicit();
        auto dt = dtoi && dtoi->data_type() ? dtoi->data_type() : nullptr;
        if (dt && dt->struct_union() &&
            (dt->struct_union()->KW_STRUCT() || dt->struct_union()->KW_UNION())) {
            // Anonymous struct/union local: same composite flow as the module
            // path, finalized into a local instead of a module parameter.
            in_function_composite_decl = true;
            if (dt->struct_union()->KW_STRUCT())
                type_engine.start_composite_type_declaration(Type_engine::struct_type);
            else
                type_engine.start_composite_type_declaration(Type_engine::union_type);
            top_level_struct_started = true;
            return;
        }
        if (dt && dt->KW_ENUM()) {
            // Anonymous enum local: same composite flow, finalized into a
            // local instead of a module parameter.
            in_function_composite_decl = true;
            type_engine.start_composite_type_declaration(Type_engine::enum_type);
            top_level_struct_started = true;
            return;
        }
        if (!(dt && dt->struct_union())) {
            in_function_var_decl = true;
            setup_data_type(ctx->data_type_or_implicit());
            type_engine.start_range();
            return;
        }
    }
    if (ctx->type_declaration()) {
        if (ctx->type_declaration()->data_type() &&
            ctx->type_declaration()->data_type()->struct_union()
        ) {
            if (ctx->type_declaration()->data_type()->struct_union()->KW_STRUCT())
                type_engine.start_composite_type_declaration(Type_engine::struct_type);
            else if (ctx->type_declaration()->data_type()->struct_union()->KW_UNION())
                type_engine.start_composite_type_declaration(Type_engine::union_type);
            top_level_struct_started = true;
        } else if (ctx->type_declaration()->data_type() &&
                   ctx->type_declaration()->data_type()->KW_ENUM()) {
            type_engine.start_composite_type_declaration(Type_engine::enum_type);
            capture_enum_base(ctx->type_declaration()->data_type());
            top_level_struct_started = true;
        } else {
            type_engine.start_simple_type_declaration();
        }
    } else {
        if (ctx->data_type_or_implicit() &&
            ctx->data_type_or_implicit()->data_type()
        ) {
            auto dt = ctx->data_type_or_implicit()->data_type();
            if (dt->struct_union()) {
                in_anonymous_struct = true;
                type_engine.start_composite_type_declaration(Type_engine::struct_type);
                top_level_struct_started = true;
                params_factory.start_param_assignment();
            } else if (dt->KW_ENUM()) {
                type_engine.start_composite_type_declaration(Type_engine::enum_type);
                capture_enum_base(dt);
                in_anonymous_struct = true;
            }
        }
    }
}

void sv_visitor::exitData_declaration(sv2017::Data_declarationContext *ctx) {
    volatile std::string dbg = ctx->getText();
    // See enterData_declaration: imports/net decls carry no declarator.
    if (ctx->package_import_declaration() || ctx->net_type_declaration()) {
        return;
    }
    if (in_function_var_decl || in_function_composite_decl) {
        const bool composite = in_function_composite_decl;
        in_function_var_decl = false;
        in_function_composite_decl = false;
        if (declaration_names.empty()) {
            spdlog::warn("Malformed variable declaration, skipping file");
            had_error = true;
            return;
        }
        auto t = composite ? type_engine.stop_composite_type_declaration("", true) : type_engine.finalize_type();
        if (!t) t = Type_engine::create_primitive_type("implicit");
        add_function_locals(t);
        return;
    }
    if (ctx->type_declaration()) {
        auto name = ctx->type_declaration()->identifier(0)->getText();
        if (type_engine.is_simple_type()) {
            // typedef-of-typedef (e.g. `typedef fmt_t [0:3] opgrp`): hand the
            // visible base to stop_type_declaration so trailing dims fuse
            // onto a copy of it instead of orphaning the base shape.
            // Unresolvable or qualified bases pass null (today's behavior).
            std::shared_ptr<hdl_type> base;
            if (auto *dt = ctx->type_declaration()->data_type();
                dt && dt->package_or_class_scoped_path() &&
                dt->package_or_class_scoped_path()->DOUBLE_COLON().empty()) {
                const std::string base_name = dt->package_or_class_scoped_path()->getText();
                if (!base_name.empty() && type_engine.has_type(base_name))
                    base = type_engine.get_type(base_name);
            } else if (dt && dt->data_type_primitive()) {
                // A typedef of a built in type keeps its kind, width and sign
                base = resolve_atom_type(dt->data_type_primitive());
                auto &simple = base->as<HDL_simple_type>();
                // byte has no dimension of its own, which dimensions added to the new name would need
                if (simple.get_type_name() == "byte")
                    simple.set_packed_dimensions({
                        {std::make_shared<Numeric_token>("7"), std::make_shared<Numeric_token>("0"), true}
                    });
            }
            route_resource_typedef(name, type_engine.stop_type_declaration(name, base));
        } else {
            route_resource_struct_def(name, type_engine.stop_composite_type_declaration(name, false));
        }
    } else {
        if (capturing_module_signal) {
            capturing_module_signal = false;
            emit_module_signals(signal_storage_t::variable, net_type_t::none,
                                ctx->getStart() ? ctx->getStart()->getLine() : 0, ctx);
            return;
        }
        if (capturing_class_property) {
            // Property default values (e.g. `int x = 5;`) are not captured:
            // the matching expressions were never routed to a factory, so
            // only name and resolved type are filed.
            capturing_class_property = false;
            auto t = type_engine.finalize_type();
            if (!t) t = Type_engine::create_primitive_type("implicit");
            auto var_decls = ctx->list_of_variable_decl_assignments();
            if (!var_decls || var_decls->variable_decl_assignment().empty()) {
                spdlog::warn("Malformed class property declaration, skipping declaration");
                had_error = true;
                return;
            }
            for (auto *decl : var_decls->variable_decl_assignment()) {
                if (!decl || !decl->identifier()) {
                    spdlog::warn("Malformed class property declaration, skipping declarator");
                    had_error = true;
                    continue;
                }
                auto prop = std::make_shared<HDL_value_parameter>(decl->identifier()->getText());
                prop->set_type(t);
                classes_factory.add_property(prop);
            }
            return;
        }
        if (ctx->data_type_or_implicit() &&
            ctx->data_type_or_implicit()->data_type()
        ) {
            auto dt = ctx->data_type_or_implicit()->data_type();
            if (dt->struct_union()) {
                in_anonymous_struct = false;
                auto var_decls = ctx->list_of_variable_decl_assignments();
                auto decl = var_decls && !var_decls->variable_decl_assignment().empty() ? var_decls->variable_decl_assignment(0) : nullptr;
                if (!decl || !decl->identifier()) {
                    spdlog::warn("Malformed variable declaration, skipping file");
                    had_error = true;
                    return;
                }
                auto name = decl->identifier()->getText();
                params_factory.stop_param_assignment();
                // A variable declaration is not a parameter declaration: pull
                // any captured initializer off the factory without ever giving
                // it parameter identity via new_parameter()/set_type(), then
                // name and type it directly. Only initialized variables (real
                // elaboration constants) are filed; valueless ones are runtime
                // constructs the solver must never see.
                auto param = params_factory.get_parameter();
                param->set_name(name);
                param->set_type(pending_anon_struct_type);
                if (param->get_expression())
                    route_resource_statement(param);
            } else if (dt->KW_ENUM()) {
                in_anonymous_struct = false;
                type_engine.stop_composite_type_declaration("", true);
            }
        }
    }
}

namespace {
// Scopes in which a declaration or assignment is not a module-body or generate-body item the logic
// tracking can place: case generate (no per-branch capture exists), a begin..end block that is not the
// direct body of a generate if / for (a bare block, or a block inside a block), and procedural blocks,
// tasks and functions (whose declarations are local).
bool in_untracked_scope(antlr4::tree::ParseTree *node) {
    for (auto *p = node ? node->parent : nullptr; p; p = p->parent) {
        if (auto *block = dynamic_cast<sv2017::Generate_begin_end_blockContext *>(p)) {
            auto *owner = block->parent && block->parent->parent ? block->parent->parent : nullptr;
            if (!dynamic_cast<sv2017::Generate_itemContext *>(block->parent) ||
                !(dynamic_cast<sv2017::If_generate_constructContext *>(owner) ||
                  dynamic_cast<sv2017::Loop_generate_constructContext *>(owner)))
                return true;
            continue;
        }
        if (dynamic_cast<sv2017::Case_generate_constructContext *>(p) ||
            dynamic_cast<sv2017::Always_constructContext *>(p) ||
            dynamic_cast<sv2017::Initial_constructContext *>(p) ||
            dynamic_cast<sv2017::Final_constructContext *>(p) ||
            dynamic_cast<sv2017::Seq_blockContext *>(p) ||
            dynamic_cast<sv2017::Par_blockContext *>(p) ||
            dynamic_cast<sv2017::Task_declarationContext *>(p) ||
            dynamic_cast<sv2017::Function_declarationContext *>(p))
            return true;
    }
    return false;
}

net_type_t net_type_from_keyword(const std::string &kw) {
    static const std::unordered_map<std::string, net_type_t> table = {
        {"wire", net_type_t::wire},     {"tri", net_type_t::tri},       {"wand", net_type_t::wand},
        {"wor", net_type_t::wor},       {"triand", net_type_t::triand}, {"trior", net_type_t::trior},
        {"tri0", net_type_t::tri0},     {"tri1", net_type_t::tri1},     {"trireg", net_type_t::trireg},
        {"uwire", net_type_t::uwire},   {"supply0", net_type_t::supply0}, {"supply1", net_type_t::supply1}};
    auto it = table.find(kw);
    return it == table.end() ? net_type_t::none : it->second;
}
}

// Logic is tracked only for plain module bodies. Generate constructs would
// need their condition/loop context attached to every statement, which the
// logic statements do not carry yet, so anything inside one is skipped.
bool sv_visitor::module_logic_scope_open(antlr4::ParserRuleContext *ctx) {
    return modules_factory.is_current_valid() && !classes_factory.is_current_valid() &&
           !packages_factory.is_current_valid() && !interfaces_factory.is_current_valid() &&
           !f_factory.is_active() && in_method_body == 0 && !in_untracked_scope(ctx);
}

void sv_visitor::emit_module_signals(signal_storage_t storage,
                                     net_type_t net, unsigned int line, antlr4::tree::ParseTree *at) {
    auto t = type_engine.finalize_type();
    if (!t) t = Type_engine::create_primitive_type("implicit");
    for (const auto &[name, dimensions, initializer] : declaration_names) {
        auto decl = std::make_shared<hdl_signal_declaration>(name);
        decl->set_storage(storage);
        decl->set_net_type(net);
        decl->set_type(Type_engine::with_name_dimensions(t, dimensions));
        decl->set_line_n(static_cast<int>(line));
        route_logic_statement(decl, at);
    }
}

void sv_visitor::route_logic_statement(const std::shared_ptr<hdl_statement_base> &stmt, antlr4::tree::ParseTree *at) {
    for (auto *p = at ? at->parent : nullptr; p; p = p->parent) {
        if (dynamic_cast<sv2017::Loop_generate_constructContext *>(p)) {
            if (loops_factory.in_loop()) loops_factory.add_statement(stmt);
            return;
        }
        if (dynamic_cast<sv2017::If_generate_constructContext *>(p)) {
            if (conditionals_factory.is_active()) conditionals_factory.add_statement(stmt);
            return;
        }
    }
    route_resource_statement(stmt);
}

void sv_visitor::suspend_generate_state() {
    suspended_generate.emplace_back(std::move(conditionals_factory), std::move(loops_factory));
    conditionals_factory = HDL_conditionals_factory();
    loops_factory = HDL_loops_factory();
}

void sv_visitor::resume_generate_state() {
    if (suspended_generate.empty()) return;
    conditionals_factory = std::move(suspended_generate.back().first);
    loops_factory = std::move(suspended_generate.back().second);
    suspended_generate.pop_back();
}

void sv_visitor::enterNet_type_declaration(sv2017::Net_type_declarationContext *ctx) {
    if (ctx->identifier()) declared_nettypes.insert(ctx->identifier()->getText());
}

void sv_visitor::enterNet_declaration(sv2017::Net_declarationContext *ctx) {
    declaration_names.clear();
    capturing_module_signal = false;
    if (ctx->KW_INTERCONNECT() || !ctx->list_of_net_decl_assignments() || !module_logic_scope_open(ctx)) return;
    if (!ctx->net_type()) {
        // The grammar reads `type_name var;` as the user-defined-nettype form of a net declaration
        // (`identifier list_of_net_decl_assignments`). When the identifier is a data type it is a variable
        // declaration. A delay control, or a name declared by `nettype`, makes it a real net of that nettype,
        // which is not tracked.
        if (ctx->identifier().size() != 1 || ctx->delay_control()) return;
        const auto type_name = ctx->identifier(0)->getText();
        if (declared_nettypes.contains(type_name)) return;
        // A type that is not declared in this file (imported by a wildcard, for instance) stays an external
        // reference for later passes, like a port or parameter type.
        type_engine.set_base_type(type_engine.has_type(type_name)
            ? type_engine.get_type(type_name)
            : std::make_shared<HDL_external_type>(qualified_identifier(type_name)));
        type_engine.start_range();
        capturing_module_signal = true;
        return;
    }
    auto *dtoi = ctx->data_type_or_implicit();
    auto *dt = dtoi && dtoi->data_type() ? dtoi->data_type() : nullptr;
    if (dt && (dt->struct_union() || dt->KW_ENUM())) return;
    setup_data_type(dtoi);
    type_engine.start_range();
    capturing_module_signal = true;
}

void sv_visitor::exitNet_declaration(sv2017::Net_declarationContext *ctx) {
    if (!capturing_module_signal) return;
    capturing_module_signal = false;
    const bool typed_variable = ctx->net_type() == nullptr;
    emit_module_signals(typed_variable ? signal_storage_t::variable : signal_storage_t::net,
                        typed_variable ? net_type_t::none : net_type_from_keyword(ctx->net_type()->getText()),
                        ctx->getStart() ? ctx->getStart()->getLine() : 0, ctx);
}

void sv_visitor::enterContinuous_assign(sv2017::Continuous_assignContext *ctx) {
    if (!module_logic_scope_open(ctx)) return;
    suspend_generate_state();
    f_factory.set_name("__continuous_assign__");
    f_factory.start_body();
    in_continuous_assign = true;
    module_logic_failed = false;
}

void sv_visitor::exitVariable_assignment(sv2017::Variable_assignmentContext *ctx) {
    if (!in_continuous_assign) return;
    f_factory.finish_assignment();
    auto last = f_factory.pop_last();
    auto assignment = std::dynamic_pointer_cast<hdl_assignment_statement>(last);
    if (module_logic_failed || !assignment) {
        module_logic_failed = false;
        return;
    }
    auto stmt = std::make_shared<hdl_continuous_assignment>();
    stmt->set_lvalue(assignment->get_lvalue());
    stmt->set_value(assignment->get_value());
    stmt->set_line_n(ctx->getStart() ? static_cast<int>(ctx->getStart()->getLine()) : 0);
    pending_logic.push_back(stmt);
}

void sv_visitor::exitContinuous_assign(sv2017::Continuous_assignContext *ctx) {
    if (!in_continuous_assign) return;
    in_continuous_assign = false;
    module_logic_failed = false;
    f_factory.get_function();  // releases the scratch collector
    resume_generate_state();
    for (const auto &stmt : pending_logic) route_logic_statement(stmt, ctx);
    pending_logic.clear();
}

void sv_visitor::enterAlways_construct(sv2017::Always_constructContext *ctx) {
    if (!ctx->always_keyword() || !ctx->statement() || !module_logic_scope_open(ctx)) return;
    const auto keyword = ctx->always_keyword()->getText();
    if (keyword == "always_comb") {
        comb_block_kind = procedural_block_kind_t::always_comb;
    } else if (keyword == "always") {
        // Only the wildcard sensitivity is modeled; explicit lists and edge
        // controls are left for the sequential/latch work.
        const auto body = ctx->statement()->getText();
        if (!body.starts_with("@*") && !body.starts_with("@(*)")) return;
        comb_block_kind = procedural_block_kind_t::always_star;
    } else {
        return;
    }
    suspend_generate_state();
    f_factory.set_name("__comb_block__");
    f_factory.start_body();
    in_comb_block = true;
    module_logic_failed = false;
}

namespace {

// A write target the logic tracking can name: a plain identifier of this module, possibly selected or
// part of a concatenation. Hierarchical, package-scoped, pattern and streaming targets are not named.
void collect_lvalue_targets(sv2017::Variable_lvalueContext *lv, std::vector<hdl_lvalue> &out) {
    if (!lv) return;
    if (!lv->variable_lvalue().empty()) {
        for (auto *member : lv->variable_lvalue()) collect_lvalue_targets(member, out);
        return;
    }
    auto *hier = lv->package_or_class_scoped_hier_id_with_select();
    if (!hier || !hier->package_or_class_scoped_path()) return;
    auto *path = hier->package_or_class_scoped_path();
    if (!path->DOUBLE_COLON().empty() || !hier->DOT().empty() || path->package_or_class_scoped_path_item().size() != 1)
        return;
    auto *item = path->package_or_class_scoped_path_item(0);
    if (!item->identifier()) return;
    hdl_lvalue target;
    target.set_target(item->identifier()->getText());
    if (hier->getText().find('[') != std::string::npos)
        target.set_member_selects({concat_member_select{-1, -1, true}});
    out.push_back(std::move(target));
}

// Statement-level assignments of a procedural body, and the names it declares (which shadow the module's).
void collect_block_writes(antlr4::tree::ParseTree *node, std::vector<hdl_lvalue> &writes, std::set<std::string> &locals) {
    size_t rule = 0;
    if (!rule_node(node, rule)) return;
    switch (rule) {
    case sv2017::RuleBlocking_assignment: {
        auto *a = static_cast<sv2017::Blocking_assignmentContext *>(node);
        collect_lvalue_targets(a->operator_assignment() ? a->operator_assignment()->variable_lvalue() : a->variable_lvalue(),
                               writes);
        break;
    }
    case sv2017::RuleNonblocking_assignment:
        collect_lvalue_targets(static_cast<sv2017::Nonblocking_assignmentContext *>(node)->variable_lvalue(), writes);
        break;
    case sv2017::RuleData_declaration: {
        auto *d = static_cast<sv2017::Data_declarationContext *>(node);
        if (auto *list = d->list_of_variable_decl_assignments())
            for (auto *decl : list->variable_decl_assignment())
                if (decl && decl->identifier()) locals.insert(decl->identifier()->getText());
        break;
    }
    case sv2017::RuleFor_variable_declaration_var_assign: {
        auto *d = static_cast<sv2017::For_variable_declaration_var_assignContext *>(node);
        if (d->identifier()) locals.insert(d->identifier()->getText());
        break;
    }
    default:
        break;
    }
    for (auto *child : node->children) collect_block_writes(child, writes, locals);
}

bool is_plain_name(const std::string &text) {
    if (text.empty() || !(std::isalpha(static_cast<unsigned char>(text[0])) || text[0] == '_')) return false;
    return std::all_of(text.begin(), text.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$';
    });
}

// Plain-signal items of a sensitivity list. Anything fancier (selects, expressions, `iff` guards) is left
// out rather than recorded as a misleading name.
void collect_sensitivity(sv2017::Event_expressionContext *list, hdl_procedural_block_statement &block) {
    if (!list) return;
    for (auto *item : list->event_expression_item()) {
        if (item->event_expression()) {
            collect_sensitivity(item->event_expression(), block);
            continue;
        }
        if (item->expression().size() != 1) continue;
        const auto text = item->expression(0)->getText();
        if (!is_plain_name(text)) continue;
        auto edge = sensitivity_edge_t::level;
        if (auto *e = item->edge_identifier()) {
            if (e->KW_POSEDGE()) edge = sensitivity_edge_t::posedge;
            else if (e->KW_NEGEDGE()) edge = sensitivity_edge_t::negedge;
            else edge = sensitivity_edge_t::any_edge;
        }
        block.add_sensitivity(edge, sv_parsing_helpers::make_value(text));
    }
}

// The event control that directly opens an always body (`always @(...) stmt`), not one nested in it.
sv2017::Event_controlContext *top_event_control(sv2017::StatementContext *statement) {
    if (!statement || !statement->statement_item()) return nullptr;
    auto *timed = statement->statement_item()->procedural_timing_control_statement();
    if (!timed || !timed->procedural_timing_control()) return nullptr;
    return timed->procedural_timing_control()->event_control();
}

} // namespace

// Blocks that are not combinational are recorded by what they write, not by their body: enough for the
// driver rules, and free of the expression machinery that clocked and testbench code would otherwise exercise.
// Blocks that write no signal of this module are not recorded.
void sv_visitor::record_write_set_block(
    procedural_block_kind_t kind, antlr4::ParserRuleContext *construct, antlr4::tree::ParseTree *body,
    sv2017::Event_controlContext *sensitivity) {
    if (!module_logic_scope_open(construct)) return;
    std::vector<hdl_lvalue> writes;
    std::set<std::string> locals;
    collect_block_writes(body, writes, locals);
    auto block = std::make_shared<hdl_procedural_block_statement>(kind);
    for (const auto &w : writes) {
        if (locals.contains(w.get_targets().front().get_name())) continue;
        block->add_written(w);
    }
    if (block->get_written().empty()) return;
    block->set_line_n(construct->getStart() ? static_cast<int>(construct->getStart()->getLine()) : 0);
    if (sensitivity) {
        if (sensitivity->event_expression()) collect_sensitivity(sensitivity->event_expression(), *block);
        else if (auto *bare = sensitivity->package_or_class_scoped_hier_id_with_select()) {
            const auto text = bare->getText();
            if (is_plain_name(text)) block->add_sensitivity(sensitivity_edge_t::level, sv_parsing_helpers::make_value(text));
        }
    }
    for (const auto &local : locals) block->add_local_name(local);
    route_logic_statement(block, construct);
}

void sv_visitor::exitInitial_construct(sv2017::Initial_constructContext *ctx) {
    record_write_set_block(procedural_block_kind_t::initial, ctx, ctx->statement_or_null(), nullptr);
}

void sv_visitor::exitAlways_construct(sv2017::Always_constructContext *ctx) {
    if (!in_comb_block) {
        if (!ctx->always_keyword() || !ctx->statement()) return;
        const auto keyword = ctx->always_keyword()->getText();
        auto kind = procedural_block_kind_t::always;
        if (keyword == "always_ff") kind = procedural_block_kind_t::always_ff;
        else if (keyword == "always_latch") kind = procedural_block_kind_t::always_latch;
        record_write_set_block(kind, ctx, ctx->statement(), top_event_control(ctx->statement()));
        return;
    }
    in_comb_block = false;
    auto scratch = f_factory.get_function();
    resume_generate_state();
    if (module_logic_failed) {
        module_logic_failed = false;
        spdlog::debug("Dropping combinational block at line {}: contains constructs that are not modeled",
                      ctx->getStart() ? ctx->getStart()->getLine() : 0);
        return;
    }
    auto block = std::make_shared<hdl_procedural_block_statement>(comb_block_kind);
    block->set_line_n(ctx->getStart() ? static_cast<int>(ctx->getStart()->getLine()) : 0);
    for (const auto &stmt : scratch.get_body()) block->add_statement(stmt);
    for (const auto &local : scratch.get_local_variables()) block->add_local_name(local->get_name());
    route_logic_statement(block, ctx);
}

void sv_visitor::enterStruct_union_member(sv2017::Struct_union_memberContext *ctx) {
    type_engine.open_composite_member();
}

void sv_visitor::exitStruct_union_member(sv2017::Struct_union_memberContext *ctx) {
    auto var_decls = ctx->list_of_variable_decl_assignments();
    auto decl = var_decls && !var_decls->variable_decl_assignment().empty() ? var_decls->variable_decl_assignment(0) : nullptr;
    if (!decl || !decl->identifier()) {
        spdlog::warn("Malformed struct member declaration, skipping file");
        had_error = true;
        return;
    }
    auto name = decl->identifier()->getText();
    type_engine.close_composite_member(name);
}

void sv_visitor::enterEnum_name_declaration(sv2017::Enum_name_declarationContext *ctx) {
    type_engine.open_composite_member();
}

// Explicit `N'...` size prefix of a based literal. The token's binary size
// is 0 for x/z literals, so the declared size is read off the text in
// that case. Returns -1 when no well-formed prefix is present.
static int64_t parse_explicit_literal_size(std::string_view text) {    size_t i = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
    if (i == 0 || i >= text.size() || text[i] != '\'') return -1;
    uint64_t size = 0;
    for (size_t j = 0; j < i; ++j) size = size * 10 + static_cast<uint64_t>(text[j] - '0');
    return static_cast<int64_t>(size);
}

// x/z/? in the digit part (at or after the base letter) of a based
// literal. Scanning from the quote is safe: neither the size prefix nor
// the base letter can contain these characters.
static bool literal_has_unknown_digits(std::string_view text) {
    auto q = text.find('\'');
    if (q == std::string_view::npos) return false;
    for (size_t i = q; i < text.size(); ++i) {
        char c = text[i];
        if (c == 'x' || c == 'X' || c == 'z' || c == 'Z' || c == '?') return true;
    }
    return false;
}

void sv_visitor::exitEnum_name_declaration(sv2017::Enum_name_declarationContext *ctx) {
    type_engine.close_composite_member(ctx->identifier()->getText());
    if (ctx->expression()) {
        // Parse the explicit value with the canonical SV literal parser
        // (Numeric_token via make_value) instead of hand-rolled strtoull
        // logic: base letters, 's marker, underscores, signs and wide
        // values are handled in one place. Non-literal expressions keep
        // auto-increment, as before.
        std::string val_text = ctx->expression()->getText();
        bool neg = false;
        std::string_view view = val_text;
        if (!view.empty() && (view[0] == '-' || view[0] == '+')) {
            neg = view[0] == '-';
            view.remove_prefix(1);
        }
        auto tok = sv_parsing_helpers::make_value(std::string(view));
        if (auto num = std::dynamic_pointer_cast<Numeric_token>(tok)) {
            if (num->is_sized_explicit()) {
                const unsigned int line = ctx->getStart() ? ctx->getStart()->getLine() : 0;
                int64_t lit_size = num->get_size();
                if (lit_size <= 0) lit_size = parse_explicit_literal_size(view);
                if (semantic_checker.check_enum_value(
                        current_file, line, ctx->identifier()->getText(), lit_size,
                        true, literal_has_unknown_digits(view),
                        type_engine.get_current_enum_base())) {
                    had_error = true;
                    return;
                }
            }
            if (num->get_size() != 0) {
                if (auto v = num->get_value(); v.has_value() && v->is_integer()) {
                    uint64_t u = static_cast<uint64_t>(v->get_integer().to_wide());
                    if (neg) u = static_cast<uint64_t>(-static_cast<int64_t>(u));
                    type_engine.set_current_enum_value(u);
                }
            }
        }
    }
}

void sv_visitor::enterData_type_primitive(sv2017::Data_type_primitiveContext *ctx) {
    if (ctx->integer_type()) {
        auto it = ctx->integer_type();
        std::string base_type;
        if (it->integer_vector_type()) {
            base_type = it->integer_vector_type()->getText();
        } else if (it->integer_atom_type()) {
            base_type = it->integer_atom_type()->getText();
        } else {
            base_type = it->getText();
        }
        type_engine.set_type(base_type);
        if (ctx->signing()) {
            type_engine.set_member_signed(ctx->signing()->getText() == "signed");
        }
    }
}

void sv_visitor::enterData_type(sv2017::Data_typeContext *ctx) {
    auto packed =  ctx->KW_PACKED() != nullptr;
    if (type_engine.active() && ctx->struct_union()) {
        if (top_level_struct_started) {
            top_level_struct_started = false;
            if (packed) type_engine.set_packed();
        } else {
            if (ctx->struct_union()->KW_STRUCT())
                type_engine.start_composite_type_declaration(Type_engine::struct_type);
            else if (ctx->struct_union()->KW_UNION())
                type_engine.start_composite_type_declaration(Type_engine::union_type);
            if (packed) type_engine.set_packed();
        }
    } else if (type_engine.active() && packed) {
        type_engine.set_packed();
    }
}

void sv_visitor::exitData_type(sv2017::Data_typeContext *ctx) {
    // A call argument parsed as a data type does not end the enclosing dimension
    if (!type_engine.in_function_call()) type_engine.close_packed_dimensions();
    if (type_engine.active() && ctx->struct_union()) {
        if (type_engine.is_nested()) {
            auto completed = type_engine.stop_composite_type_declaration("", true);
            type_engine.set_current_member_type(completed);
        } else if (in_anonymous_struct) {
            pending_anon_struct_type = type_engine.stop_composite_type_declaration("", true);
        }
    }
}

void sv_visitor::exitInterface_header(sv2017::Interface_headerContext *ctx) {
    std::string interface_name = ctx->identifier()->getText();
    if(modules_factory.is_current_valid()){
        hdl_instance_statement statement;
        statement.set_name("__scoped_declaration__");
        statement.set_type(interface_name);
        statement.set_dependency_class(interface);
        modules_factory.add_statement(std::make_shared<hdl_instance_statement>(statement));
    }

}

std::vector<std::shared_ptr<hdl_statement_base>> sv_visitor::get_entities() {
    return entities;
}

void sv_visitor::enterPrimaryTfCall(sv2017::PrimaryTfCallContext *ctx) {
    const bool collected_declaration =
        in_function_var_decl || in_function_argument_decl || in_function_return_decl || capturing_port_type;
    if (collected_declaration && type_engine.is_ranging() && expression_in_decl_dimensions(ctx)) {
        type_engine.start_function_call(ctx->any_system_tf_identifier()->getText());
        // A lone identifier argument parses as a data type
        if (ctx->data_type()) {
            in_type_argument = true;
            type_engine.add_call_argument(build_data_type_expression(ctx->data_type()));
        }
        return;
    }
    if(params_factory.is_component_relevant() || f_factory.is_active()){
        std::string call_name = ctx->any_system_tf_identifier()->getText();
        if (!call_name.empty() && call_name[0] == '$' && !is_known_system_function(call_name.substr(1))) {
            spdlog::warn("Unknown system function {} encountered while parsing a parameter expression", call_name);
        }
        if (f_factory.is_active()) {
            f_factory.start_function_call(call_name);
        } else {
            params_factory.start_function_call(call_name);
        }
        if(ctx->data_type()){
            auto scoped_ctx = ctx->data_type()->package_or_class_scoped_path();
            if (scoped_ctx && !scoped_ctx->DOUBLE_COLON().empty()) {
                auto qi = sv_parsing_helpers::parse_qualified_identifier(scoped_ctx);
                auto ec = std::make_shared<Identifier_token>(qi);
                ec->set_type_placeholder(true);
                ec->set_expression_type(std::make_shared<HDL_external_type>(qi));
                if (f_factory.is_active()) {
                    f_factory.add_call_argument(ec);
                } else {
                    params_factory.add_component(ec, true);
                }
            } else{
                in_type_argument = true;
                auto ec = build_data_type_expression(ctx->data_type());
                if (f_factory.is_active()) {
                    f_factory.add_call_argument(ec);
                } else {
                    params_factory.add_component(ec, true);
                }
            }

        }
    }
}

void sv_visitor::enterCast_separator(sv2017::Cast_separatorContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.advance_cast();
    } else {
        params_factory.advance_cast();
    }
}

void sv_visitor::enterPrimaryCast2(sv2017::PrimaryCast2Context *ctx) {
    auto primary_text = ctx->primary()->getText();

    // Check if the identifier is a known type/struct/typedef
    if (type_engine.has_type(primary_text)) {
        if (f_factory.is_active()) {
            f_factory.start_cast(false);
            f_factory.set_cast_type(primary_text);
        } else {
            params_factory.start_cast(false);
            params_factory.set_cast_type(primary_text);
        }
    } else if (auto pos = primary_text.find("::"); pos != std::string::npos &&
               is_package_typedef(primary_text.substr(0, pos), primary_text.substr(pos + 2))) {
        // `pkg::Type'(x)`: package-qualified type cast. Takes the same type
        // path as a bare typedef (keeping the prefix for later resolution);
        // anything else with `::` stays a size cast (e.g. `pkg::PARAM'(x)`).
        if (f_factory.is_active()) {
            f_factory.start_cast(false);
            f_factory.set_cast_type(primary_text);
        } else {
            params_factory.start_cast(false);
            params_factory.set_cast_type(primary_text);
        }
    } else {
        auto expression_size = primary_text.starts_with("(") || primary_text.contains("::");
        if (f_factory.is_active()) {
            f_factory.start_cast(expression_size);
        } else {
            params_factory.start_cast(expression_size);
        }
    }
}

void sv_visitor::exitPrimaryCast2(sv2017::PrimaryCast2Context *ctx) {
    if (f_factory.is_active()) {
        f_factory.stop_cast();
    } else {
        params_factory.stop_cast();
    }
}

void sv_visitor::enterPrimaryCast(sv2017::PrimaryCastContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.start_cast(false);
    } else {
        params_factory.start_cast(false);
    }
    std::string cast_type;

    if (ctx->signing()) {
        cast_type = ctx->signing()->getText();
    }else if (ctx->integer_type()) {
        cast_type = ctx->integer_type()->getText();
    } else if (ctx->non_integer_type()) {
        cast_type = ctx->non_integer_type()->getText();
    }
    if (f_factory.is_active()) {
        f_factory.set_cast_type(cast_type);
    } else {
        params_factory.set_cast_type(cast_type);
    }
}

void sv_visitor::exitPrimaryCast(sv2017::PrimaryCastContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.stop_cast();
    } else {
        params_factory.stop_cast();
    }
}

void sv_visitor::enterClass_declaration(sv2017::Class_declarationContext *ctx) {
    classes_factory.new_class(ctx->identifier(0)->getText(), ctx->getStart()->getLine());
    // `extends base` / `extends pkg::base`: track the target, stripping any
    // parameter specialization (`base #(8)`). Interface classes extend
    // interface types instead, which have no single base — left empty.
    if (auto *base = ctx->class_type()) {
        std::string base_name = base->getText();
        if (auto pos = base_name.find_first_of("#("); pos != std::string::npos)
            base_name.resize(pos);
        if (!base_name.empty()) classes_factory.set_base_class(base_name);
    }
}

void sv_visitor::file_finished_class(const std::shared_ptr<hdl_class_statement> &cls) {
    if (classes_factory.is_current_valid()) classes_factory.add_nested_class(cls);
    else if (modules_factory.is_current_valid()) modules_factory.add_statement(cls);
    else if (packages_factory.is_current_valid()) packages_factory.add_statement(cls);
    else if (interfaces_factory.is_current_valid()) interfaces_factory.add_statement(cls);
    else entities.push_back(cls);
}

void sv_visitor::exitClass_declaration(sv2017::Class_declarationContext *ctx) {
    file_finished_class(classes_factory.get_class());
}

void sv_visitor::enterClass_method(sv2017::Class_methodContext *ctx) {
    if (!ctx->KW_PURE()) return;
    // class_method <- class_item <- class_declaration
    auto *item = dynamic_cast<sv2017::Class_itemContext *>(ctx->parent);
    auto *cls = item ? dynamic_cast<sv2017::Class_declarationContext *>(item->parent) : nullptr;
    if (!cls) return;
    if (semantic_checker.check_pure_virtual_method(
            current_file, ctx->getStart()->getLine(), cls->identifier(0)->getText(),
            cls->KW_VIRTUAL() != nullptr)) {
        had_error = true;
    }
}

void sv_visitor::enterInterface_class_declaration(sv2017::Interface_class_declarationContext *ctx) {
    classes_factory.new_class(ctx->identifier(0)->getText(), ctx->getStart()->getLine());
}

void sv_visitor::exitInterface_class_declaration(sv2017::Interface_class_declarationContext *ctx) {
    file_finished_class(classes_factory.get_class());
}

void sv_visitor::check_scope_declarations(antlr4::ParserRuleContext *scope, bool is_tf_scope) {
    if (semantic_checker.check_scope_declarations(
            current_file, sv_parsing_helpers::collect_scope_declarations(scope), is_tf_scope)) {
        had_error = true;
    }
}

void sv_visitor::enterTask_declaration(sv2017::Task_declarationContext *ctx) {
    check_scope_declarations(ctx, true);
    in_method_body++;
}

void sv_visitor::exitTask_declaration(sv2017::Task_declarationContext *ctx) {
    if (in_method_body > 0) in_method_body--;
}

void sv_visitor::enterClass_constructor_declaration(sv2017::Class_constructor_declarationContext *ctx) {
    in_method_body++;
}

void sv_visitor::exitClass_constructor_declaration(sv2017::Class_constructor_declarationContext *ctx) {
    if (in_method_body > 0) in_method_body--;
}


void sv_visitor::exitPrimaryTfCall(sv2017::PrimaryTfCallContext *ctx) {
    std::string call_name = ctx->any_system_tf_identifier()->getText();
    if(call_name=="$readmemh" || call_name=="$readmemb"){
        auto args = ctx->list_of_arguments();
        auto exprs = args ? args->expression() : std::vector<sv2017::ExpressionContext*>{};
        if (exprs.empty()) {
            spdlog::warn("{} call has no arguments, ignoring memory initialization", call_name);
            return;
        }
        std::string data_file = exprs[0]->getText();
        data_file.erase(std::remove(data_file.begin(), data_file.end(), '\\'), data_file.end());
        data_file.erase(std::remove(data_file.begin(), data_file.end(), '"'), data_file.end());
        std::filesystem::path p = data_file;
        std::string ext = p.extension().string();
        for (auto &c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if(ext == ".dat" || ext == ".mem" || ext == ".hex"){
            auto stmt = std::make_shared<hdl_instance_statement>();
            stmt->set_name("__init_file__");
            // Full literal as written (not the stem): the resolver matches
            // by stem for staging, and reports the literal when the file is
            // absent from the repository (e.g. toolchain-generated images).
            stmt->set_type(data_file);
            stmt->set_dependency_class(memory_init);
            route_resource_statement(stmt);
        }
    }
    in_type_argument = false;
    if (type_engine.in_function_call()) {
        type_engine.stop_function_call();
        return;
    }
    if(params_factory.is_component_relevant()) {
        params_factory.stop_function_call();
    }
    if (f_factory.is_active()) {
        f_factory.stop_function_call();
    }
}

void sv_visitor::enterList_of_arguments(sv2017::List_of_argumentsContext *ctx) {
    // The data_type portion of a system-task call is over once the real
    // argument list starts; stop suppressing expression routing there.
    in_type_argument = false;
}

void sv_visitor::enterPackage_declaration(sv2017::Package_declarationContext *ctx) {
    size_t line_number = ctx->getStart()->getLine();
    auto package_name = ctx->identifier()[0]->getText();
    packages_factory.new_package(package_name, line_number);
}

void sv_visitor::exitPackage_declaration(sv2017::Package_declarationContext *ctx) {
    auto package = packages_factory.get_package();
    entities.push_back(package);
}

void sv_visitor::enterPackage_import_declaration(sv2017::Package_import_declarationContext *ctx) {
    // `import pkg::*` / `import pkg::item` — file-level statements on the hdl_file.
    for (auto *item : ctx->package_import_item()) {
        auto stmt = std::make_shared<hdl_import_stmt>();
        if (!item->identifier().empty())
            stmt->set_package(item->identifier(0)->getText());
        if (item->MUL()) {
            stmt->set_wildcard(true);
        } else if (item->identifier().size() > 1) {
            stmt->set_item(item->identifier(1)->getText());
        }
        file_imports.push_back(stmt);
    }
}

void sv_visitor::exitPackage_or_class_scoped_path(sv2017::Package_or_class_scoped_pathContext *ctx) {
    if (type_engine.active() && ctx->DOUBLE_COLON().empty()) {
        type_engine.set_type(ctx->getText());
    }
    if (type_engine.active() && !ctx->DOUBLE_COLON().empty() &&
        dynamic_cast<sv2017::Data_typeContext *>(ctx->parent)) {
        // A package-scoped member type is resolved against the package by the solver
        type_engine.set_current_member_type(std::make_shared<HDL_external_type>(
            sv_parsing_helpers::parse_qualified_identifier(ctx)));
    }
    if(!ctx->DOUBLE_COLON().empty()){
        // Inside a class the reference is already captured precisely where it
        // belongs (property type, method body): filing the module-oriented
        // package edge as well would only duplicate it.
        if (classes_factory.is_current_valid()) return;
        auto qi = sv_parsing_helpers::parse_qualified_identifier(ctx);
        auto pkg_prefix = qi.get_package_prefix();
        std::string prefix_str = pkg_prefix.empty() ? "" : pkg_prefix.back();
        auto stmt = std::make_shared<hdl_instance_statement>();
        stmt->set_name(qi.get_name());
        stmt->set_type(prefix_str);
        stmt->set_dependency_class(package);
        route_resource_statement(stmt);
    }
}

void sv_visitor::enterParameter_declaration(sv2017::Parameter_declarationContext *ctx) {
    if (ctx->list_of_type_assignments()) {
        in_param_declaration = true;
        auto tas = ctx->list_of_type_assignments()->type_assignment();
        for (auto *ta : tas) {
            std::string name = ta->identifier()->getText();
            auto p = std::make_shared<HDL_type_parameter>(name);
            if (auto *dt = ta->data_type()) {
                if (dt->struct_union() || dt->KW_ENUM()) {
                    maybe_open_composite_type_default(dt, tas.size() == 1, p);
                    if (pending_composite_type_param == p) {
                        route_resource_statement(p);
                        continue;
                    }
                }
                auto resolved = resolve_data_type(dt);
                if (resolved)
                    p->set_type(resolved);
                else {
                    auto pscp = dt->package_or_class_scoped_path();
                    if (!pscp) {
                        spdlog::warn("Malformed type parameter, skipping file");
                        had_error = true;
                        return;
                    }
                    p->set_raw_value(std::make_shared<Type_ref>(qualified_identifier(pscp->getText())));
                }
            }
            route_resource_statement(p);
            track_type_param_dimensions(ta, p);
            // without a default the type is only known from the instance, parameters declared with it still refer to it
            if (!ta->data_type()
                || (p->get_type() && p->get_type()->is<HDL_simple_type>()
                    && (p->get_type()->as<HDL_simple_type>().get_signed()
                        || !p->get_type()->as<HDL_simple_type>().get_packed_dimensions().empty())))
                type_engine.add_type_param(name, p->get_type());
        }
        return;
    }
    in_param_declaration = true;
    if (!ctx->list_of_param_assignments()) {
        spdlog::warn("Encountered non existent list of parameter declarations");
        had_error = true;
        return;
    }
    auto resolved = setup_data_type(ctx->data_type_or_implicit());
    type_engine.start_range();
    type_engine.begin_param_list();
    params_factory.set_type(resolved);
}

void sv_visitor::exitParameter_declaration(sv2017::Parameter_declarationContext *ctx) {
    type_engine.end_param_list();
    finalize_pending_composite_type_param();
    params_factory.set_type(std::make_shared<HDL_simple_type>() );
    in_param_declaration = false;
}

void sv_visitor::enterParameter_port_declaration(sv2017::Parameter_port_declarationContext *ctx) {
    if (ctx->data_type()) {
        // `T X = 1` in a parameter port list: set up the declared type, like parameter_declaration does
        in_param_declaration = true;
        auto resolved = setup_data_type(ctx->data_type());
        type_engine.start_range();
        type_engine.begin_param_list();
        params_factory.set_type(resolved);
        return;
    }
    if (ctx->KW_TYPE()) {
        auto tas = ctx->list_of_type_assignments()->type_assignment();
        for (auto *ta : tas) {
            std::string name = ta->identifier()->getText();
            auto p = std::make_shared<HDL_type_parameter>(name);
            if (auto *dt = ta->data_type()) {
                if (dt->struct_union() || dt->KW_ENUM()) {
                    maybe_open_composite_type_default(dt, tas.size() == 1, p);
                    if (pending_composite_type_param == p) {
                        route_resource_statement(p);
                        continue;
                    }
                }
                auto resolved = resolve_data_type(dt);
                if (resolved)
                    p->set_type(resolved);
                else {
                    auto pscp = dt->package_or_class_scoped_path();
                    if (!pscp) {
                        spdlog::warn("Malformed type parameter, skipping file");
                        had_error = true;
                        return;
                    }
                    p->set_raw_value(std::make_shared<Type_ref>(qualified_identifier(pscp->getText())));
                }
            }
            route_resource_statement(p);
            track_type_param_dimensions(ta, p);
            // without a default the type is only known from the instance, parameters declared with it still refer to it
            if (!ta->data_type()
                || (p->get_type() && p->get_type()->is<HDL_simple_type>()
                    && (p->get_type()->as<HDL_simple_type>().get_signed()
                        || !p->get_type()->as<HDL_simple_type>().get_packed_dimensions().empty())))
                type_engine.add_type_param(name, p->get_type());
        }
    }
}

void sv_visitor::exitParameter_port_declaration(sv2017::Parameter_port_declarationContext *ctx) {
    if (ctx->data_type()) {
        in_param_declaration = false;
        type_engine.end_param_list();
    }
    finalize_pending_composite_type_param();
}

void sv_visitor::enterParameter_override(sv2017::Parameter_overrideContext *ctx) {
    skip_current_defparam = false;
    auto list = ctx->list_of_defparam_assignments();
    if (list && !list->defparam_assignment().empty()) {
        auto da = list->defparam_assignment(0);
        if (da) {
            auto hi = da->hierarchical_identifier();
            if (hi) {
                std::string text = hi->getText();
                // Only $root. can reach here ($unit. hierarchical prefixes
                // are invalid SystemVerilog and rejected by the grammar).
                if (text.starts_with("$root.")) {
                    spdlog::warn("Unsupported defparam scope qualifier '{}' ignored", text);
                    skip_current_defparam = true;
                } else {
                    pending_defparam_path.clear();
                    size_t start = 0;
                    while (true) {
                        auto dot = text.find('.', start);
                        if (dot == std::string::npos) break;
                        pending_defparam_path.push_back(text.substr(start, dot - start));
                        start = dot + 1;
                    }
                    pending_defparam_param = text.substr(start);
                }
            }
        }
    }
    params_factory.start_param_assignment();
    params_factory.new_parameter("defparam_value");
}

void sv_visitor::exitParameter_override(sv2017::Parameter_overrideContext *ctx) {
    auto param = params_factory.get_parameter();
    params_factory.stop_param_assignment();
    if (skip_current_defparam) {
        skip_current_defparam = false;
        return;
    }

    auto stmt = std::make_shared<hdl_parameter_override_statement>();
    stmt->set_instance_path(pending_defparam_path);
    stmt->set_parameter_name(pending_defparam_param);
    stmt->set_value(param->get_expression());
    pending_defparam_path.clear();
    pending_defparam_param.clear();
    route_resource_statement(stmt);
}

bool sv_visitor::expression_in_decl_dimensions(antlr4::tree::ParseTree *node) {
    for (auto *p = node ? node->parent : nullptr; p; p = p->parent) {
        if (dynamic_cast<sv2017::Variable_dimensionContext *>(p) ||
            dynamic_cast<sv2017::Packed_dimensionContext *>(p) ||
            dynamic_cast<sv2017::Unpacked_dimensionContext *>(p))
            return true;
    }
    return false;
}

bool sv_visitor::is_top_call_argument(antlr4::tree::ParseTree *node) {
    auto *p = node ? node->parent : nullptr;
    return dynamic_cast<sv2017::List_of_argumentsContext *>(p) != nullptr ||
           dynamic_cast<sv2017::List_of_arguments_named_itemContext *>(p) != nullptr;
}

bool sv_visitor::is_package_typedef(const std::string &prefix, const std::string &name) {
    // Packages are the only owners of package-qualified typedefs: modules and
    // interfaces never declare `prefix::name`. The old resource branch could
    // only false-positive on a module/package name collision.
    for (const auto &e : entities) {
        if (auto pkg = std::dynamic_pointer_cast<hdl_package_statement>(e)) {
            if (pkg->getName() == prefix && pkg->get_typedefs().contains(name))
                return true;
        }
    }
    return false;
}

namespace {
    // An expression with an operator is a level of its own, a prefix operator included: in `a == -1` the
    // `-` belongs to the `1`, not to the comparison
    bool expression_nests(sv2017::ExpressionContext *ctx) {
        return ctx->primary() == nullptr || ctx->unary_operator() != nullptr;
    }
}

void sv_visitor::enterExpression(sv2017::ExpressionContext *ctx) {
    // Initializers of module-scope signals are not tracked yet; only the
    // [...] dimension bounds feed the type engine.
    if (capturing_module_signal && !expression_in_decl_dimensions(ctx)) return;
    if (auto *list = dynamic_cast<sv2017::List_of_argumentsContext *>(ctx->parent)) {
        // The position of a positional argument is the number of commas before it
        size_t position = 0;
        for (auto *child : list->children) {
            if (child == ctx) break;
            if (child->getText() == ",") ++position;
        }
        params_factory.skip_to_call_argument(position);
        f_factory.skip_to_call_argument(position);
    }
    // Initializers of function-local variables belong to the function, even
    // though ranging is still active for the declaration: only [...] dimension
    // bounds stay on the type-engine path.
    bool function_local_init = (in_function_var_decl || in_function_composite_decl || in_function_argument_decl) && !expression_in_decl_dimensions(ctx);
    if ((type_engine.active() || type_engine.is_ranging()) && !function_local_init) {
        type_engine.start_expression(expression_nests(ctx));
    } else if(!in_streaming_slice && !in_type_argument && (params_factory.is_component_relevant()|| params_factory.is_param_assignment() || params_factory.is_param_override())) {
        if (auto primary = dynamic_cast<sv2017::PrimaryAssigContext*>(ctx->primary())) {
            if (primary->assignment_pattern_expression()) return;
        }
        if (is_top_call_argument(ctx)) params_factory.start_call_argument();
        params_factory.start_expression_new(expression_nests(ctx));
        if(ctx->QUESTIONMARK()){
            params_factory.start_ternary_operator();
        }
    } else if (f_factory.is_active() && !in_streaming_slice) {
            if (is_top_call_argument(ctx)) f_factory.start_call_argument();
            f_factory.start_expression(expression_nests(ctx));
            if(ctx->QUESTIONMARK()){
                f_factory.start_ternary();
            }
    }
    if (deps_factory.is_valid_dependency()) {
        deps_factory.start_expression(expression_nests(ctx));
    }
}

void sv_visitor::exitExpression(sv2017::ExpressionContext *ctx) {
    if (capturing_module_signal && !expression_in_decl_dimensions(ctx)) return;
    bool function_local_init = (in_function_var_decl || in_function_composite_decl || in_function_argument_decl) && !expression_in_decl_dimensions(ctx);
    if ((type_engine.active() || type_engine.is_ranging()) && !function_local_init) {
        type_engine.stop_expression(expression_nests(ctx));
    } else if(!in_streaming_slice && !in_type_argument && (params_factory.is_component_relevant() || params_factory.is_param_assignment() || params_factory.is_param_override())) {
        if (auto primary = dynamic_cast<sv2017::PrimaryAssigContext*>(ctx->primary())) {
            if (primary->assignment_pattern_expression()) return;
        }
        std::string type;
        if(ctx->QUESTIONMARK()){
            params_factory.stop_ternary();
        }
        params_factory.stop_expression_new(expression_nests(ctx));
        if (is_top_call_argument(ctx)) params_factory.stop_call_argument();
    }else if (f_factory.is_active() && !in_streaming_slice) {
        if(ctx->QUESTIONMARK()){
            f_factory.stop_ternary();
        }
        f_factory.stop_expression(expression_nests(ctx));
        if (is_top_call_argument(ctx)) f_factory.stop_call_argument();
        // Nested sub-expressions exit here too, while assignment_value still
        // holds the previous statement's value: only take the condition once
        // the outermost expression just completed (level back to 0 outside
        // any [...] selection, whose own level-0 closings are index parts).
        if (conditionals_factory.is_active() && !conditionals_factory.has_condition()
            && f_factory.get_expression_level() == 0 && !f_factory.in_selection())
            conditionals_factory.set_condition(f_factory.get_last_value());
        // Case-item values complete here one by one; collect them for the
        // branch condition built when the item body starts.
        if (!case_stack.empty() && case_stack.back().in_values
            && f_factory.get_expression_level() == 0 && !f_factory.in_selection()) {
            if (auto v = f_factory.get_last_value())
                case_stack.back().item_values.push_back(v);
        }
    }
    if (deps_factory.is_valid_dependency()) {
        deps_factory.stop_expression(expression_nests(ctx));
    }
}

void sv_visitor::enterConditional_statement(sv2017::Conditional_statementContext *) {
    if (!conditionals_factory.is_active())
        conditionals_factory.new_conditional();
    else if (conditionals_factory.in_else_branch())
        conditionals_factory.add_branch();
    else
        conditionals_factory.push_nested();
}

void sv_visitor::exitConditional_statement(sv2017::Conditional_statementContext *) {
    auto stmt = conditionals_factory.get_conditional();
    if (stmt.is_empty()) return;
    auto ptr = std::make_shared<hdl_conditional_statement>(stmt);
    if (loops_factory.in_loop())
        loops_factory.add_statement(ptr);
    else if (f_factory.is_active())
        f_factory.add_statement(ptr);
}

void sv_visitor::enterCase_statement(sv2017::Case_statementContext *ctx) {
    // Plain `case` in function bodies desugars to an if/else-if chain.
    // casex/casez, matches and inside keep previous behavior, as do cases
    // outside functions. The conditional is activated lazily at the first
    // item body so the selector itself is never taken as a condition.
    if (!f_factory.is_active() || !ctx->case_keyword() || !ctx->case_keyword()->KW_CASE()) return;
    case_stack.push_back({});
}

void sv_visitor::exitCase_statement(sv2017::Case_statementContext *) {
    if (case_stack.empty()) return;
    case_stack.pop_back();
    auto stmt = conditionals_factory.get_conditional();
    if (stmt.is_empty()) return;
    auto ptr = std::make_shared<hdl_conditional_statement>(stmt);
    if (loops_factory.in_loop())
        loops_factory.add_statement(ptr);
    else if (f_factory.is_active())
        f_factory.add_statement(ptr);
}

void sv_visitor::enterCase_item(sv2017::Case_itemContext *ctx) {
    if (case_stack.empty() || !f_factory.is_active()) return;
    auto &frame = case_stack.back();
    frame.in_values = true;
    frame.is_default = ctx->KW_DEFAULT() != nullptr;
    frame.item_values.clear();
    if (!frame.selector) frame.selector = f_factory.get_last_value();
}

void sv_visitor::enterStatement_or_null(sv2017::Statement_or_nullContext *ctx) {
    if (loops_factory.in_while_capture() || loops_factory.in_repeat_capture())
        loops_factory.begin_loop_body();
    if (loops_factory.in_do_capture()) do_capture_depth++;
    if (!case_stack.empty() && case_stack.back().in_values) {
        auto &frame = case_stack.back();
        frame.in_values = false;
        if (!frame.cond_started) {
            frame.cond_started = true;
            if (!conditionals_factory.is_active())
                conditionals_factory.new_conditional();
            else
                conditionals_factory.push_nested();
        }
        conditionals_factory.add_branch();
        if (frame.is_default) {
            conditionals_factory.set_condition(std::make_shared<Numeric_token>("1"));
        } else if (frame.selector && !frame.item_values.empty()) {
            std::shared_ptr<Expression_base> cond;
            for (auto &v : frame.item_values) {
                auto eq = std::make_shared<Expression_v2>();
                eq->set_lhs(frame.selector);
                eq->set_rhs(v);
                eq->set_operation(Expression_v2::case_equal);
                if (!cond) {
                    cond = eq;
                } else {
                    auto or_expr = std::make_shared<Expression_v2>();
                    or_expr->set_lhs(cond);
                    or_expr->set_rhs(eq);
                    or_expr->set_operation(Expression_v2::logical_or);
                    cond = or_expr;
                }
            }
            conditionals_factory.set_condition(cond);
        }
        frame.item_values.clear();
    }
    if (conditionals_factory.is_active())
        conditionals_factory.enter_body_item();
}

void sv_visitor::exitStatement_or_null(sv2017::Statement_or_nullContext *) {
    if (conditionals_factory.is_active())
        conditionals_factory.exit_body_item();
    if (loops_factory.in_do_capture()) {
        if (do_capture_depth > 0) {
            do_capture_depth--;
            if (do_capture_depth == 0) loops_factory.begin_do_condition();
        }
    }
}

void sv_visitor::exitPrimaryLit(sv2017::PrimaryLitContext *ctx) {
    auto text = ctx->getText();
    route_expression_text(text);
    if(deps_factory.is_valid_dependency() && deps_factory.is_in_port()) {
        deps_factory.start_scalar_net(text);
    }
}

void sv_visitor::enterPrimaryPath(sv2017::PrimaryPathContext *ctx) {
    auto dbg = ctx->getText();
    if(deps_factory.is_valid_dependency()){
        if(!deps_factory.is_interface()) {
            deps_factory.add_connection_element(ctx->getText());
            if(deps_factory.is_in_port()) {
                deps_factory.start_scalar_net(ctx->getText());
            }
        }
    }
}


void sv_visitor::exitPrimaryPath(sv2017::PrimaryPathContext *ctx) {
    std::shared_ptr<Expression_base> ec;

    auto scoped_ctx = ctx->package_or_class_scoped_path();
    std::vector<std::string> dot_chain;
    {
        auto node = ctx->parent;
        while (node) {
            if (auto dot = dynamic_cast<sv2017::PrimaryDotContext *>(node)) {
                dot_chain.push_back(dot->identifier()->getText());
                node = dot->parent;
            } else if (dynamic_cast<sv2017::PrimaryBitSelectContext *>(node) ||
                       dynamic_cast<sv2017::PrimaryIndexContext *>(node)) {
                // Indexed struct-array field read (TAB[i].field): the index
                // sits between the base and the dot, so skip it while
                // collecting the enclosing field chain.
                node = node->parent;
            } else {
                break;
            }
        }
    }
    if (scoped_ctx && !scoped_ctx->DOUBLE_COLON().empty()) {
        auto base = sv_parsing_helpers::parse_qualified_identifier(scoped_ctx);
        if (dot_chain.empty()) {
            ec = std::make_shared<Identifier_token>(base);
        } else {
            // Package-qualified dotted selection (pkg::S.F): keep the package
            // prefix and hang the fields off the instance, mirroring the
            // non-:: branch below. The :: branch previously dropped the
            // fields, so pkg::S.F read as pkg::S.
            std::vector<std::string> instance = {base.get_name()};
            for (size_t i = 0; i + 1 < dot_chain.size(); ++i)
                instance.push_back(dot_chain[i]);
            qualified_identifier qi(dot_chain.back());
            qi.set_package_prefix(base.get_package_prefix());
            qi.set_instance_prefix(instance);
            ec = std::make_shared<Identifier_token>(qi);
        }
    } else {
        if (dot_chain.empty()) {
            ec = make_loop_aware_value(ctx->getText());
        } else if (scoped_ctx) {
            auto leaf = scoped_ctx->getText();
            qualified_identifier qi(dot_chain.back());
            std::vector<std::string> instance = {leaf};
            for (size_t i = 0; i < dot_chain.size() - 1; ++i)
                instance.push_back(dot_chain[i]);
            qi.set_instance_prefix(instance);
            ec = std::make_shared<Identifier_token>(qi);
        } else {
            spdlog::warn("Malformed primary path, skipping file");
            had_error = true;
            return;
        }
    }

    route_expression_component(ec);
}

void sv_visitor::process_operation(Expression_v2::expression_operator op) {
    params_factory.set_operation(op);
    type_engine.set_operation(op);
    const bool f_owns_loop_body = f_factory.is_active() && loops_factory.in_body();
    if (loops_factory.in_loop() && !f_owns_loop_body) loops_factory.set_operation(op);
    if (f_factory.is_active() && !in_streaming_slice) f_factory.set_operation(op);
    if (deps_factory.is_valid_dependency()) deps_factory.set_operation(op);
}

void sv_visitor::exitOperator_plus_minus(sv2017::Operator_plus_minusContext *ctx) {

    if (ctx->PLUS())  process_operation(Expression_v2::expression_operator::add);
    if (ctx->MINUS()) process_operation(Expression_v2::expression_operator::subtract);
}

void sv_visitor::exitOperator_mul_div_mod(sv2017::Operator_mul_div_modContext *ctx) {

    if (ctx->DIV()) process_operation(Expression_v2::expression_operator::divide);
    if (ctx->MOD()) process_operation(Expression_v2::expression_operator::modulo);
    if (ctx->MUL()) process_operation(Expression_v2::expression_operator::multiply);

}


void sv_visitor::exitOperator_shift(sv2017::Operator_shiftContext *ctx) {

    if (ctx->SHIFT_LEFT()) process_operation(Expression_v2::expression_operator::logic_shift_left);
    if (ctx->SHIFT_RIGHT()) process_operation(Expression_v2::expression_operator::logic_shift_right);
    if (ctx->ARITH_SHIFT_LEFT()) process_operation(Expression_v2::expression_operator::arithmetic_shift_left);
    if (ctx->ARITH_SHIFT_RIGHT()) process_operation(Expression_v2::expression_operator::arithmetic_shift_right);
}

void sv_visitor::exitUnary_operator(sv2017::Unary_operatorContext *ctx) {

    if (ctx->PLUS()) process_operation(Expression_v2::expression_operator::add);
    if (ctx->MINUS()) process_operation(Expression_v2::expression_operator::subtract);

    if (auto um = ctx->unary_module_path_operator()) {
        if (um->NOT()) process_operation(Expression_v2::expression_operator::logic_neg);
        if (um->NEG()) process_operation(Expression_v2::expression_operator::bitwise_neg);
        if (um->AMPERSAND()) process_operation(Expression_v2::expression_operator::reduction_and);
        if (um->NAND()) process_operation(Expression_v2::expression_operator::reduction_nand);
        if (um->BAR()) process_operation(Expression_v2::expression_operator::reduction_or);
        if (um->NOR()) process_operation(Expression_v2::expression_operator::reduction_nor);
        if (um->XOR()) process_operation(Expression_v2::expression_operator::reduction_xor);
        if (um->NXOR() || um->XORN()) process_operation(Expression_v2::expression_operator::reduction_xnor);
    }
}

void sv_visitor::exitOperator_cmp(sv2017::Operator_cmpContext *ctx) {

    if (ctx->GT()) process_operation(Expression_v2::expression_operator::greater);
    if (ctx->GE()) process_operation(Expression_v2::expression_operator::greater_equal);
    if (ctx->LT())  process_operation(Expression_v2::expression_operator::less);
    if (ctx->LE()) process_operation(Expression_v2::expression_operator::less_equal);
}

void sv_visitor::exitOperator_eq_neq(sv2017::Operator_eq_neqContext *ctx) {
    if (ctx->EQ()) process_operation(Expression_v2::expression_operator::equal);
    if (ctx->NE()) process_operation(Expression_v2::expression_operator::not_equal);
    if (ctx->CASE_EQ()) process_operation(Expression_v2::expression_operator::case_equal);
    if (ctx->CASE_NE()) process_operation(Expression_v2::expression_operator::case_not_equal);
    if (ctx->WILDCARD_EQ()) process_operation(Expression_v2::expression_operator::wildcard_equal);
    if (ctx->WILDCARD_NE()) process_operation(Expression_v2::expression_operator::wildcard_not_equal);
}

void sv_visitor::exitOperator_bitwise_and(sv2017::Operator_bitwise_andContext *ctx) {
    process_operation(Expression_v2::expression_operator::bitwise_and);
}

void sv_visitor::exitOperator_bitwise_or(sv2017::Operator_bitwise_orContext *ctx) {
    process_operation(Expression_v2::expression_operator::bitwise_or);
}

void sv_visitor::exitOperator_xor(sv2017::Operator_xorContext *ctx) {

    if (ctx->XOR()) process_operation(Expression_v2::expression_operator::bitwise_xor);
    if (ctx->XORN()|| ctx->NXOR()) process_operation(Expression_v2::expression_operator::bitwise_xnor);

}

void sv_visitor::exitOperator_power(sv2017::Operator_powerContext *ctx) {
    process_operation(Expression_v2::expression_operator::power);
}

void sv_visitor::exitOperator_log_and(sv2017::Operator_log_andContext *ctx) {
    process_operation(Expression_v2::expression_operator::logical_and);
};
void sv_visitor::exitOperator_log_or(sv2017::Operator_log_orContext *ctx) {
    process_operation(Expression_v2::expression_operator::logical_or);
};

void sv_visitor::enterAnsi_port_declaration(sv2017::Ansi_port_declarationContext *ctx) {
    // Enum-typed ports (module headers) and direction-less enum declarations
    // in interface bodies both reduce to ansi_port_declaration instead of
    // data_declaration. Track the composite like enterData_declaration does
    // so member checks see the real base; the finished type is discarded on
    // exit (anonymous) to keep the filed model unchanged.
    auto *novdt = ctx ? ctx->net_or_var_data_type() : nullptr;
    auto *dtoi = novdt ? novdt->data_type_or_implicit() : nullptr;
    auto *dt = dtoi ? dtoi->data_type() : nullptr;
    if (dt && dt->KW_ENUM()) {
        type_engine.start_composite_type_declaration(Type_engine::enum_type);
        capture_enum_base(dt);
        ansi_port_enum_open = true;
    }
    start_port_type(ctx);
}

void sv_visitor::start_port_type(sv2017::Ansi_port_declarationContext *ctx) {
    // Interface and explicit `.port(expr)` forms carry no data type, a port without a direction is one of them
    if (current_declaration_type != "module" || ctx->DOT() || !ctx->port_direction()) return;
    auto *novdt = ctx->net_or_var_data_type();
    auto *dtoi = novdt ? novdt->data_type_or_implicit() : nullptr;
    if (!dtoi && ctx->variable_dimension().empty()) return;
    auto *dt = dtoi ? dtoi->data_type() : nullptr;
    // Anonymous struct and enum ports are not collected
    if (dt && (dt->struct_union() || dt->KW_ENUM())) return;

    std::shared_ptr<hdl_type> base = std::make_shared<HDL_simple_type>();
    if (dt) {
        base = resolve_data_type(dt);
        // Bare typedef name (e.g. an imported package type): keep an external
        // placeholder for the solver to resolve, like parameter types.
        auto *path = dt->package_or_class_scoped_path();
        if (!base && path && path->DOUBLE_COLON().empty())
            base = std::make_shared<HDL_external_type>(qualified_identifier(path->getText()));
        if (!base) return;
    } else if (auto *implicit = dtoi ? dtoi->implicit_data_type() : nullptr; implicit && implicit->signing()) {
        base->as<HDL_simple_type>().set_signed(implicit->signing()->getText() == "signed");
    }
    type_engine.set_base_type(base);
    type_engine.start_range();
    capturing_port_type = true;
}

void sv_visitor::exitPort_identifier(sv2017::Port_identifierContext *ctx) {
    if (capturing_port_type && dynamic_cast<sv2017::Ansi_port_declarationContext *>(ctx->parent))
        type_engine.begin_name_dimensions();
}

void sv_visitor::exitAnsi_port_declaration(sv2017::Ansi_port_declarationContext *ctx) {
    if (ansi_port_enum_open) {
        ansi_port_enum_open = false;
        if (type_engine.active()) type_engine.stop_composite_type_declaration("", true);
    }
    if(current_declaration_type == "module"){
        std::string port_name = ctx->port_identifier()->getText();
        HDL_port port;
        port.direction = raw_port;
        if(!ctx->port_direction()){
            if(ctx->DOT()){
                port.direction = interface_port;
                if(ctx->identifier().size() >= 2) {
                    port.if_info.type =ctx->identifier(0)->getText();
                    port.if_info.modport = ctx->identifier(1)->getText();
                }
            } else if(ctx->net_or_var_data_type()){
                port.direction  = interface_port;
                port.if_info.type = ctx->net_or_var_data_type()->getText();
            } else{
                port.direction = raw_port;
            }
        } else{
            std::string dir_s = ctx->port_direction()->getText();
            if(dir_s=="input")
                port.direction = input_port;
            else if(dir_s=="output")
                port.direction = output_port;
            else if(dir_s=="inout")
                port.direction = inout_port;
        }
        // Capture the declared data type so type queries on ports and their
        // fields (e.g. $bits(csr_param_i.stride)) can resolve statically.
        if (capturing_port_type) {
            const auto dimensions = type_engine.take_name_dimensions();
            auto type = type_engine.finalize_type();
            if (port.direction != interface_port)
                port.type = Type_engine::with_name_dimensions(type, dimensions);
        } else if (auto *novdt = ctx->net_or_var_data_type(); novdt && port.direction != interface_port && !ctx->DOT()) {
            // The members and dimensions of anonymous struct and enum ports are not collected
            auto *dtoi = novdt->data_type_or_implicit();
            if (auto *dt = dtoi ? dtoi->data_type() : nullptr; dt && (dt->struct_union() || dt->KW_ENUM()))
                port.type = resolve_data_type(dt);
        }
        capturing_port_type = false;
        modules_factory.add_port(port_name, port);
    }
}

void sv_visitor::enterNamed_port_connection(sv2017::Named_port_connectionContext *ctx) {
    if(deps_factory.is_valid_dependency()){
        if(ctx->port_concatenation_connection()){
            deps_factory.start_concat_port(ctx->identifier()->getText());
        }
        if(ctx->port_replication_connection()) {
            deps_factory.start_replication_port(ctx->identifier()->getText());
        }
        deps_factory.start_port();
    }
}

void sv_visitor::exitNamed_port_connection(sv2017::Named_port_connectionContext *ctx) {
    if (!ctx->identifier()) {
        if (ctx->MUL()) {
            deps_factory.set_wildcard(true);
            return;
        }
        else {
            spdlog::warn("Encountered a named port connection without an identifier, this is not supported yet");
            had_error = true;
            return;
        }
    }
    auto port_name = ctx->identifier()->getText();

    deps_factory.stop_port();
    if(ctx->port_expression_connection()){\
        if(deps_factory.is_valid_dependency()){
            deps_factory.add_port(ctx->identifier()->getText());
        }
    }
    if(ctx->port_concatenation_connection()){
        if(deps_factory.is_valid_dependency()){
            deps_factory.stop_concat_port();
        }
    }
    if(ctx->port_replication_connection()){
        if(deps_factory.is_valid_dependency()){
            deps_factory.add_port(ctx->identifier()->getText());
        }
    }
}

void sv_visitor::enterNamed_parameter_assignment(sv2017::Named_parameter_assignmentContext *ctx) {
    params_factory.start_instance_parameter_assignment(ctx->identifier()->getText());
    params_factory.start_param_override();
}

void sv_visitor::exitNamed_parameter_assignment(sv2017::Named_parameter_assignmentContext *ctx) {
    params_factory.stop_param_override();
    auto param = params_factory.get_parameter();
    auto t = type_engine.finalize_dimensions();
    param->set_type(t);
    if(deps_factory.is_valid_dependency()){
        deps_factory.add_parameter(param);
    }
}

void sv_visitor::enterParam_assignment(sv2017::Param_assignmentContext *ctx) {
    auto p_n = ctx->identifier()->getText();
    params_factory.start_param_assignment();
    params_factory.new_parameter(p_n);
}


void sv_visitor::exitParam_assignment(sv2017::Param_assignmentContext *ctx) {
    params_factory.stop_param_assignment();


    auto p_n = ctx->identifier()->getText();
    if(params_factory.in_packed_context()) {
        params_factory.stop_packed_assignment();
    }else if(ctx->replication_assignment()){
        params_factory.start_packed_assignment();
        params_factory.stop_packed_assignment();
    }
    // Class header parameters (`class C #(parameter int N = 4)`) and class
    // body parameters are filed as properties of the open class; everywhere
    // else the parameter goes to the enclosing resource as before.
    auto param = params_factory.get_parameter();
    auto t = type_engine.finalize_type();
    if (!t) {
        t = Type_engine::create_primitive_type("implicit");
    }
    param->set_type(t);
    if (classes_factory.is_current_valid()) classes_factory.add_property(param);
    else route_resource_statement(param);
}


void sv_visitor::enterAssignment_pattern(sv2017::Assignment_patternContext *ctx) {
    if (!ctx->replication_assignment()) params_factory.start_initialization_list();
}

void sv_visitor::enterStructure_pattern_key(sv2017::Structure_pattern_keyContext *ctx) {

    if (ctx->identifier() && !ctx->assignment_pattern_key()) {
        params_factory.record_literal_key(ctx->getText());
    } else if (ctx->assignment_pattern_key() && ctx->assignment_pattern_key()->KW_DEFAULT()) {
        // Record `default:` like any other key so keyed+default patterns
        // (e.g. '{a: 1, default: '0}, IEEE 1800-2017 §10.9.1) keep their
        // shape; the backend fills unmentioned members with the default.
        // Without this the key is dropped, the literal looks mixed
        // keyed/positional downstream, and the keys are wrongly ignored.
        // Type-keys (tagged union patterns) stay unrecorded as before.
        params_factory.record_literal_key("default");
    }
}

void sv_visitor::exitAssignment_pattern(sv2017::Assignment_patternContext *ctx) {
    bool default_assignment = false;
    if(!ctx->structure_pattern_key().empty()){
        if(ctx->structure_pattern_key()[0]->assignment_pattern_key()){
            if(ctx->structure_pattern_key()[0]->assignment_pattern_key()->KW_DEFAULT()){
                default_assignment = true;
            }
        }
    }

    // Pure `'{default: X}` keeps the legacy unkeyed shape (single value
    // broadcast downstream); only mixed keyed+default patterns retain the
    // recorded `default` key for member-wise placement.
    if (default_assignment && ctx->structure_pattern_key().size() == 1 &&
        !ctx->replication_assignment()) {
        params_factory.clear_literal_keys();
    }

    if (!ctx->replication_assignment()) params_factory.stop_initialization_list(default_assignment);
}


void sv_visitor::exitPrimaryBitSelect(sv2017::PrimaryBitSelectContext *ctx) {
    params_factory.close_array_index();
}


// Literal `[msb:lsb]` bounds shared with the concatenation handling below.
static concat_member_select parse_literal_bounds(const std::string &hi_s, const std::string &lo_s);


void sv_visitor::exitPrimaryIndex(sv2017::PrimaryIndexContext *ctx) {
    if(deps_factory.is_valid_dependency()){
        deps_factory.add_connection_element(ctx->getText());
    }
}

void sv_visitor::enterPrimaryDot(sv2017::PrimaryDotContext *ctx) {
    if(deps_factory.is_valid_dependency()) {
        deps_factory.start_interface();
        if(!deps_factory.in_concatenation() || deps_factory.is_in_replication()) {
            if(deps_factory.is_in_port()) {
                deps_factory.start_scalar_net(ctx->getText());
            }
        }
    }
    if(params_factory.is_component_relevant()|| f_factory.is_active()) {
        instance_prefix = ctx->primary()->getText();
        instance_item = ctx->identifier()->getText();
    }

}

void sv_visitor::exitPrimaryDot(sv2017::PrimaryDotContext *ctx) {
    if(deps_factory.is_valid_dependency()){
        deps_factory.add_connection_element(ctx->getText());
        deps_factory.stop_interface();
    }
}

void sv_visitor::enterReplication_value(sv2017::Replication_valueContext *ctx) {
    if(deps_factory.is_valid_dependency() && deps_factory.is_in_replication()) {
        deps_factory.advance_replication();
    }
}

void sv_visitor::enterPrimaryCall(sv2017::PrimaryCallContext *ctx) {
    if(params_factory.is_component_relevant()) {
        std::string call_text = ctx->primary()->getText();
        auto pos = call_text.find("::");
        if (pos != std::string::npos) {
            std::string prefix = call_text.substr(0, pos);
            std::string func_name = call_text.substr(pos + 2);
            params_factory.start_function_assignment(func_name);
            params_factory.set_function_package_prefix(prefix);
        } else {
            params_factory.start_function_assignment(call_text);
        }
    } else if (f_factory.is_active()) {
        std::string call_text = ctx->primary()->getText();
        auto pos = call_text.find("::");
        if (pos != std::string::npos) {
            f_factory.start_function_call(call_text.substr(pos + 2));
            f_factory.set_function_package_prefix(call_text.substr(0, pos));
        } else {
            f_factory.start_function_call(call_text);
        }
    }
}


void sv_visitor::exitPrimaryCall(sv2017::PrimaryCallContext *ctx) {
    if(params_factory.is_component_relevant()) {
        params_factory.stop_function_assignment();
    } else if (f_factory.is_active()) {
        f_factory.stop_function_call();
    }
}

void sv_visitor::enterConstant_param_expression(sv2017::Constant_param_expressionContext *ctx) {
    type_engine.stop_range();
    if(ctx->concatenation()){
        params_factory.start_packed_assignment();
    }
}

void sv_visitor::enterBit_select(sv2017::Bit_selectContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.start_bit_selection();
    } else {
        params_factory.start_bit_selection();
    }

    deps_factory.start_bit_selection();
}

void sv_visitor::exitBit_select(sv2017::Bit_selectContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.stop_bit_selection();
    } else {
        params_factory.stop_bit_selection();
    }

    deps_factory.stop_bit_selection();
}

void sv_visitor::exitFirst_range_identifier(sv2017::First_range_identifierContext *ctx) {
    type_engine.advance_range();
}


void sv_visitor::exitRange_separator(sv2017::Range_separatorContext *ctx) {
    if(deps_factory.is_valid_dependency()) {
        if(ctx->PLUS()) {
            deps_factory.advance_array_range_phase( "+");
        } else if(ctx->MINUS()) {
            deps_factory.advance_array_range_phase( "-");
        } else {
            deps_factory.advance_array_range_phase("");
        }
    }
    type_engine.advance_range();
}

void sv_visitor::enterRange_expression(sv2017::Range_expressionContext *ctx) {
    type_engine.open_range();
}

void sv_visitor::exitRange_expression(sv2017::Range_expressionContext *ctx) {
   type_engine.close_range();
}

// `x[msb:lsb]` read in an expression. Only PrimaryIndex parents qualify (the
// rule also serves declarations and constraints); indexed part-selects (`+:`,
// `-:`) keep whole-var behavior.
static bool is_range_read(sv2017::Array_range_expressionContext *ctx) {
    auto *separator = ctx->range_separator();
    return dynamic_cast<sv2017::PrimaryIndexContext *>(ctx->parent) != nullptr &&
        separator != nullptr && separator->PLUS() == nullptr && separator->MINUS() == nullptr;
}

void sv_visitor::enterArray_range_expression(sv2017::Array_range_expressionContext *ctx) {
    type_engine.open_range();
    if(deps_factory.is_valid_dependency()) {
        deps_factory.start_array_range();
    }
    if (is_range_read(ctx)) {
        if (f_factory.is_active()) f_factory.start_range_select();
        else if (params_factory.is_component_relevant()) params_factory.start_range_select();
    }
}

void sv_visitor::exitArray_range_expression(sv2017::Array_range_expressionContext *ctx) {
    if (is_range_read(ctx)) {
        if (f_factory.is_active()) f_factory.stop_range_select();
        else if (params_factory.is_component_relevant()) params_factory.stop_range_select();
    }
    type_engine.close_range();
    if(deps_factory.is_valid_dependency()) {
        deps_factory.stop_array_range();
    }
}

void sv_visitor::enterUnpacked_dimension(sv2017::Unpacked_dimensionContext *ctx) {
    type_engine.close_packed_dimensions();
    type_engine.start_unpacked_dimension_declaration();
}

void sv_visitor::enterVariable_dimension(sv2017::Variable_dimensionContext *ctx) {

    if (type_engine.active() && type_engine.is_ranging()) {
        if (type_engine.innermost_composite_packed()) return;
    }
    bool packed_ctx = false;
    if (auto *dt = dynamic_cast<sv2017::Data_typeContext *>(ctx->parent)) {
        if (dt->data_type_primitive()) packed_ctx = true;
        // Dimensions written after a type name are packed ones too. Only
        // function locals, arguments and results rely on it so far.
        else if (dt->package_or_class_scoped_path() &&
                 (in_function_var_decl || in_function_argument_decl || in_function_return_decl)) packed_ctx = true;
    } else if (dynamic_cast<sv2017::Enum_base_typeContext *>(ctx->parent)) {
        packed_ctx = true;
    }
    if (packed_ctx) return;
    type_engine.close_packed_dimensions();
    // A lone name parses as the key type of an associative array. When it is no known type it is the size
    // of `[N]`, which is the range [0:N-1]
    if (auto *key = ctx->data_type(); type_engine.is_ranging() && key && key->package_or_class_scoped_path() &&
        !type_engine.has_type(key->package_or_class_scoped_path()->getText())) {
        auto *path = key->package_or_class_scoped_path();
        type_engine.open_range();
        type_engine.start_expression();
        std::shared_ptr<Expression_base> size = sv_parsing_helpers::make_value(path->getText());
        if (!path->DOUBLE_COLON().empty())
            size = std::make_shared<Identifier_token>(sv_parsing_helpers::parse_qualified_identifier(path));
        type_engine.add_component(size);
        type_engine.stop_expression();
        type_engine.close_range();
    }
}


void sv_visitor::exitConcatenation_item(sv2017::Concatenation_itemContext *ctx) {
    if(deps_factory.is_valid_dependency()) {
        deps_factory.add_concatenation_net();
    }
}


void sv_visitor::enterReplication(sv2017::ReplicationContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.start_replication();
    } else {
        params_factory.start_replication();
    }
    if(deps_factory.is_valid_dependency()) {
        deps_factory.start_replication();
    }
}



void sv_visitor::exitReplication(sv2017::ReplicationContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.stop_replication();
    } else {
        params_factory.stop_replication();
    }
    if(deps_factory.is_valid_dependency()) {
        deps_factory.stop_replication();
    }
}

void sv_visitor::enterReplication_assignment(sv2017::Replication_assignmentContext *ctx) {
    type_engine.stop_range();
    params_factory.start_replication_assignment();
}

void sv_visitor::exitReplication_assignment(sv2017::Replication_assignmentContext *ctx) {
    params_factory.stop_replication_assignment();
}

void sv_visitor::enterConcatenation(sv2017::ConcatenationContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.start_concat();
    } else {
        params_factory.start_concatenation();
    }
}

void sv_visitor::exitConcatenation(sv2017::ConcatenationContext *ctx) {
    if(f_factory.is_active()){
        f_factory.stop_concat();
    } else {
        params_factory.stop_concatenation();
    }
}

void sv_visitor::enterStreaming_concatenation(sv2017::Streaming_concatenationContext *ctx) {
    in_streaming_slice = ctx->slice_size() != nullptr;
    if (f_factory.is_active()) {
        if (ctx->stream_operator()) {
            if (ctx->stream_operator()->SHIFT_LEFT())
                f_factory.set_stream_direction(Streaming::left);
            else
                f_factory.set_stream_direction(Streaming::right);
        }
        return;
    }
    if (ctx->stream_operator()) {
        if (ctx->stream_operator()->SHIFT_LEFT())
            params_factory.set_stream_direction(Streaming::left);
        else
            params_factory.set_stream_direction(Streaming::right);
    }
}

void sv_visitor::exitStreaming_concatenation(sv2017::Streaming_concatenationContext *ctx) {
    in_streaming_slice = false;
}

void sv_visitor::enterStream_concatenation(sv2017::Stream_concatenationContext *ctx) {
    in_streaming_slice = false;
    if (f_factory.is_active()) {
        f_factory.start_streaming();
        return;
    }
    params_factory.start_streaming();
}

void sv_visitor::exitStream_concatenation(sv2017::Stream_concatenationContext *ctx) {
    if (f_factory.is_active()) {
        f_factory.stop_streaming();
        return;
    }
    params_factory.stop_streaming();
}

void sv_visitor::exitSlice_size(sv2017::Slice_sizeContext *ctx) {
    std::string text = ctx->getText();
    if (f_factory.is_active()) {
        f_factory.set_stream_slice_size(sv_parsing_helpers::make_value(text));
        return;
    }
    params_factory.set_stream_slice_size(sv_parsing_helpers::make_value(text));
}


void sv_visitor::exitData_type_or_implicit(sv2017::Data_type_or_implicitContext *ctx) {
    if(!in_param_declaration) {
        params_factory.clear_expression();
    }
}

void sv_visitor::enterLocal_parameter_declaration(sv2017::Local_parameter_declarationContext *ctx) {
    if (ctx->list_of_type_assignments()) {
        in_param_declaration = true;
        auto tas = ctx->list_of_type_assignments()->type_assignment();
        for (auto *ta : tas) {
            std::string name = ta->identifier()->getText();
            auto p = std::make_shared<HDL_type_parameter>(name);
            if (auto *dt = ta->data_type()) {
                if (dt->struct_union() || dt->KW_ENUM()) {
                    maybe_open_composite_type_default(dt, tas.size() == 1, p);
                    if (pending_composite_type_param == p) {
                        route_resource_statement(p);
                        continue;
                    }
                }
                auto resolved = resolve_data_type(dt);
                if (resolved)
                    p->set_type(resolved);
                else {
                    auto pscp = dt->package_or_class_scoped_path();
                    if (!pscp) {
                        spdlog::warn("Malformed type parameter, skipping file");
                        had_error = true;
                        return;
                    }
                    p->set_raw_value(std::make_shared<Type_ref>(qualified_identifier(pscp->getText())));
                }
            }
            route_resource_statement(p);
            track_type_param_dimensions(ta, p);
            // without a default the type is only known from the instance, parameters declared with it still refer to it
            if (!ta->data_type()
                || (p->get_type() && p->get_type()->is<HDL_simple_type>()
                    && (p->get_type()->as<HDL_simple_type>().get_signed()
                        || !p->get_type()->as<HDL_simple_type>().get_packed_dimensions().empty())))
                type_engine.add_type_param(name, p->get_type());
        }
        return;
    }
    in_param_declaration = true;
    auto resolved = setup_data_type(ctx->data_type_or_implicit());
    type_engine.start_range();
    type_engine.begin_param_list();
    params_factory.set_type(resolved);
}

void sv_visitor::exitLocal_parameter_declaration(sv2017::Local_parameter_declarationContext *ctx) {
    type_engine.end_param_list();
    finalize_pending_composite_type_param();
    params_factory.set_type(std::make_shared<HDL_simple_type>() );
    in_param_declaration = false;
}

void sv_visitor::enterLoop_generate_construct(sv2017::Loop_generate_constructContext *) {
    loops_factory.new_loop();
}

void sv_visitor::exitLoop_generate_construct(sv2017::Loop_generate_constructContext *) {
    auto finished = loops_factory.get_loop_statement();
    // The matching genvar was pushed in enterGenvar_initialization; the
    // grammar guarantees one initialization per loop construct.
    if (!active_genvars.empty()) active_genvars.pop_back();
    if (conditionals_factory.is_active())
        conditionals_factory.add_statement(finished);
    else if (loops_factory.in_loop())
        // Nested generate loop: back into the restored outer loop body.
        loops_factory.add_body_stmt(finished);
    else if (modules_factory.is_current_valid())
        modules_factory.add_statement(finished);
    else if (interfaces_factory.is_current_valid())
        interfaces_factory.add_statement(finished);
}

void sv_visitor::enterGenvar_initialization(sv2017::Genvar_initializationContext *ctx) {
    std::string id = ctx->identifier()->getText();
    active_genvars.push_back(id);
    loops_factory.set_phase(HDL_loops_factory::init);
    params_factory.start_param_assignment();
    params_factory.new_parameter(id);
}

void sv_visitor::exitGenvar_initialization(sv2017::Genvar_initializationContext *ctx) {
    auto param = params_factory.get_parameter();
    params_factory.stop_param_assignment();
    loops_factory.set_loop_init(*param);
    loops_factory.advance_phase();
}

void sv_visitor::enterGenvar_expression(sv2017::Genvar_expressionContext *ctx) {
    params_factory.start_param_assignment();
    params_factory.new_parameter("genvar_expr");
}

void sv_visitor::exitGenvar_expression(sv2017::Genvar_expressionContext *ctx) {
    auto param = params_factory.get_parameter();
    auto ex = param ? param->get_expression() : nullptr;
    bool was_end = loops_factory.in_end_condition();
    loops_factory.advance_phase();
    if (ex) {
        if (was_end) {
            Expression_v2 e;
            if (ex->is<Expression_v2>()) e = ex->as<Expression_v2>();
            else e.set_lhs(ex);
            loops_factory.set_end_condition(e);

        } else if (ex->is<Expression_v2>()) {
            loops_factory.add_expression(ex->as<Expression_v2>());
        } else {
            Expression_v2 e;
            e.set_lhs(ex);
            loops_factory.add_expression(e);
        }
    }
    params_factory.stop_param_assignment();
}

void sv_visitor::enterConstant_expression(sv2017::Constant_expressionContext *ctx) {
    // The default value of a port is not part of its type
    if (capturing_port_type && dynamic_cast<sv2017::Ansi_port_declarationContext *>(ctx->parent))
        type_engine.stop_range();
    if (conditionals_factory.is_active()) {
        params_factory.start_param_assignment();
        params_factory.new_parameter("if_cond");
    }
}

void sv_visitor::exitConstant_expression(sv2017::Constant_expressionContext *) {
    if (conditionals_factory.is_active()) {
        auto param = params_factory.get_parameter();
        conditionals_factory.set_condition(param->get_expression());
        params_factory.stop_param_assignment();
    }
}

void sv_visitor::enterIf_generate_construct(sv2017::If_generate_constructContext *) {
    if (!conditionals_factory.is_active())
        conditionals_factory.new_conditional();
    else if (conditionals_factory.in_else_branch())
        conditionals_factory.add_branch();
    else
        conditionals_factory.push_nested();
}

void sv_visitor::enterGenerate_item(sv2017::Generate_itemContext *) {
    if (conditionals_factory.is_active())
        conditionals_factory.enter_body_item();
}

void sv_visitor::exitGenerate_item(sv2017::Generate_itemContext *) {
    if (conditionals_factory.is_active())
        conditionals_factory.exit_body_item();
}

void sv_visitor::exitIf_generate_construct(sv2017::If_generate_constructContext *) {
    auto stmt = conditionals_factory.get_conditional();
    if (stmt.is_empty()) return;
    auto ptr = std::make_shared<hdl_conditional_statement>(stmt);
    if (loops_factory.in_loop())
        loops_factory.add_statement(ptr);
    else if (modules_factory.is_current_valid())
        modules_factory.add_statement(ptr);
    else if (interfaces_factory.is_current_valid())
        interfaces_factory.add_statement(ptr);
}

void sv_visitor::enterUntyped_function_declaration(sv2017::Untyped_function_declarationContext *ctx) {
    // Error-recovered trees may lack the declaration common block (e.g.
    // template placeholder garbage): never dereference blindly.
    auto common = ctx->task_and_function_declaration_common();
    if (!common || common->identifier().empty() || !common->identifier()[0]) {
        spdlog::warn("Malformed function declaration, skipping file");
        had_error = true;
        return;
    }
    auto name = common->identifier()[0]->getText();
    f_factory.set_name(name);
    // Without a port list the body starts right away, arguments included
    if (!common->LPAREN()) f_factory.start_body();
}

void sv_visitor::enterFunction_data_type_or_implicit(sv2017::Function_data_type_or_implicitContext *ctx) {
    pending_return_type.reset();
    if (!dynamic_cast<sv2017::Function_declarationContext *>(ctx->parent)) return;
    auto *dv = ctx->data_type_or_void();
    auto *dt = dv ? dv->data_type() : nullptr;
    if (dt) {
        // Integral built-ins and known type names: the result is converted to
        // them. Anything else is routed by name, or has no width to record.
        auto *primitive = dt->data_type_primitive();
        auto *path = dt->package_or_class_scoped_path();
        const bool integral = primitive && primitive->integer_type();
        const bool known_name = path && type_engine.has_type(path->getText()) &&
            type_engine.get_type(path->getText())->is<HDL_simple_type>();
        if (!integral && !known_name) return;
        in_function_return_decl = true;
        setup_data_type(dt);
    } else if (ctx->implicit_data_type()) {
        in_function_return_decl = true;
        type_engine.set_base_type(std::make_shared<HDL_simple_type>());
    } else {
        return;
    }
    type_engine.start_range();
}

void sv_visitor::exitFunction_data_type_or_implicit(sv2017::Function_data_type_or_implicitContext *ctx) {
    if (!in_function_return_decl) return;
    in_function_return_decl = false;
    auto declared = type_engine.finalize_type();
    auto *implicit = ctx->implicit_data_type();
    if (implicit && implicit->signing() && declared && declared->is<HDL_simple_type>())
        declared->as<HDL_simple_type>().set_signed(implicit->signing()->getText() == "signed");
    pending_return_type = declared;
}

void sv_visitor::exitFunction_declaration(sv2017::Function_declarationContext *ctx) {
    check_scope_declarations(ctx, true);
    auto func_type = ctx->function_data_type_or_implicit();
    if (func_type && pending_return_type) f_factory.set_return_type(pending_return_type);
    pending_return_type.reset();
    std::string ret_type_name;
    if (func_type) {
        auto dv = func_type->data_type_or_void();
        if (dv && !dv->KW_VOID()) {
            auto dt = dv->data_type();
            if (dt && dt->package_or_class_scoped_path()) {
                ret_type_name = dt->package_or_class_scoped_path()->getText();
                f_factory.set_return_type_name(ret_type_name);
            } else if (auto *primitive = dt ? dt->data_type_primitive() : nullptr;
                       primitive && primitive->non_integer_type()) {
                f_factory.set_return_type(Type_engine::create_primitive_type(primitive->non_integer_type()->getText()));
            }
        }
    }
    auto func = f_factory.get_function();
    if (classes_factory.is_current_valid() || modules_factory.is_current_valid() ||
        packages_factory.is_current_valid() || interfaces_factory.is_current_valid()) {
        const unsigned int line = ctx && ctx->getStart() ? ctx->getStart()->getLine() : 0;
        route_resource_function(func, ret_type_name, line);
    } else {
        entities.push_back(std::make_shared<hdl_function_statement>(func));
    }
}

void sv_visitor::enterLoop_statement(sv2017::Loop_statementContext *ctx) {
    if(f_factory.is_active()) {
        HDL_loops_factory::capture_form_t form = HDL_loops_factory::for_form;
        if (ctx->KW_DO()) form = HDL_loops_factory::do_while_form;
        else if (ctx->KW_WHILE()) form = HDL_loops_factory::while_form;
        else if (ctx->KW_REPEAT()) form = HDL_loops_factory::repeat_form;
        loops_factory.new_loop(form);
    }
}


void sv_visitor::exitLoop_statement(sv2017::Loop_statementContext *ctx) {
    if(f_factory.is_active()) {
        bool captured = false;
        if (loops_factory.in_while_capture()) {
            auto while_stmt = loops_factory.get_while_statement();
            if (while_stmt) { f_factory.add_statement(while_stmt); captured = true; }
        } else if (loops_factory.in_repeat_capture()) {
            auto repeat_stmt = loops_factory.get_repeat_statement();
            if (repeat_stmt) { f_factory.add_statement(repeat_stmt); captured = true; }
        } else if (loops_factory.in_do_capture()) {
            // Post-checked predicate captured in the end-phase slot.
            loops_factory.finish_do_condition();
            auto do_stmt = loops_factory.get_do_while_statement();
            if (do_stmt) { f_factory.add_statement(do_stmt); captured = true; }
        }
        if (!captured) f_factory.add_loop(loops_factory.get_loop_statement());
        if (!loops_factory.in_loop()) loops_factory.clear();
        if (conditionals_factory.is_active()) {
            auto last = f_factory.pop_last();
            if (last) conditionals_factory.add_statement(last);
        }
    }
}

void sv_visitor::exitStatement_item(sv2017::Statement_itemContext *ctx) {}

void sv_visitor::exitAssignment_operator(sv2017::Assignment_operatorContext *ctx) {
    if (!f_factory.is_active()) return;
    static const std::map<std::string, Expression_v2::expression_operator> compound_operators = {
        {"+=", Expression_v2::add}, {"-=", Expression_v2::subtract},
        {"*=", Expression_v2::multiply}, {"/=", Expression_v2::divide}, {"%=", Expression_v2::modulo},
        {"&=", Expression_v2::bitwise_and}, {"|=", Expression_v2::bitwise_or}, {"^=", Expression_v2::bitwise_xor},
        {"<<=", Expression_v2::logic_shift_left}, {">>=", Expression_v2::logic_shift_right},
        {"<<<=", Expression_v2::arithmetic_shift_left}, {">>>=", Expression_v2::arithmetic_shift_right}
    };
    const auto op = compound_operators.find(ctx->getText());
    if (op == compound_operators.end()) return;
    if (loops_factory.in_step_expression()) loops_factory.set_step_operator(op->second);
    else f_factory.set_compound_operator(op->second);
}


void sv_visitor::enterFor_initialization(sv2017::For_initializationContext *ctx) {
    if(f_factory.is_active()) {
        loops_factory.set_phase(HDL_loops_factory::init);
        if(!ctx->for_variable_declaration().empty()) {
            auto var_assigns = ctx->for_variable_declaration()[0]->for_variable_declaration_var_assign();
            if (var_assigns.empty() || !var_assigns[0]->identifier()) {
                spdlog::warn("Malformed for-loop variable declaration, skipping file");
                had_error = true;
                return;
            }
            loops_factory.add_loop_variable(var_assigns[0]->identifier()->getText());
        }
    }
}

void sv_visitor::exitFor_initialization(sv2017::For_initializationContext *ctx) {
    sv2017BaseListener::exitFor_initialization(ctx);
}

void sv_visitor::enterFor_end_expression(sv2017::For_end_expressionContext *ctx) {
    if(f_factory.is_active()) {
        loops_factory.set_phase(HDL_loops_factory::end);
        params_factory.start_param_assignment();
        params_factory.new_parameter("for_end_expr");
    }
}

void sv_visitor::exitFor_end_expression(sv2017::For_end_expressionContext *ctx) {
    if(f_factory.is_active()) {
        auto param = params_factory.get_parameter();
        auto ex = param->get_expression();
        if (!ex) {
            spdlog::warn("Malformed for-loop end expression, skipping file");
            had_error = true;
            return;
        }
        if (ex->is<Expression_v2>()) {
            loops_factory.add_expression(ex->as<Expression_v2>());
        } else {
            Expression_v2 e;
            e.set_lhs(ex);
            loops_factory.add_expression(e);
        }
        params_factory.stop_param_assignment();
    }
}

void sv_visitor::enterFor_step(sv2017::For_stepContext *ctx) {
    if(f_factory.is_active()) {
        loops_factory.set_phase(HDL_loops_factory::step);
    }
}

void sv_visitor::exitFor_step(sv2017::For_stepContext *ctx) {
    if(f_factory.is_active()) {
        loops_factory.set_phase(HDL_loops_factory::body);
    }
}

void sv_visitor::capture_increment_step(
    sv2017::Variable_lvalueContext *target, sv2017::Inc_or_dec_operatorContext *op) {
    if (!f_factory.is_active() || !loops_factory.in_definition()) return;
    loops_factory.add_component(sv_parsing_helpers::make_value(target->getText()));
    loops_factory.set_operation(op->INCR() ? Expression_v2::add : Expression_v2::subtract);
    loops_factory.add_component(std::make_shared<Numeric_token>("1"));
}

void sv_visitor::finish_increment_statement(antlr4::ParserRuleContext *ctx, sv2017::Inc_or_dec_operatorContext *op) {
    // Increments used inside a larger expression are not statements of their own.
    if (!f_factory.is_active() || !dynamic_cast<sv2017::Statement_itemContext *>(ctx->parent)) return;
    f_factory.finish_increment(op->INCR() ? Expression_v2::add : Expression_v2::subtract);
    route_function_assignment();
}

void sv_visitor::enterInc_or_dec_expressionPost(sv2017::Inc_or_dec_expressionPostContext *ctx) {
    capture_increment_step(ctx->variable_lvalue(), ctx->inc_or_dec_operator());
}

void sv_visitor::exitInc_or_dec_expressionPost(sv2017::Inc_or_dec_expressionPostContext *ctx) {
    finish_increment_statement(ctx, ctx->inc_or_dec_operator());
}

void sv_visitor::enterInc_or_dec_expressionPre(sv2017::Inc_or_dec_expressionPreContext *ctx) {
    capture_increment_step(ctx->variable_lvalue(), ctx->inc_or_dec_operator());
}

void sv_visitor::exitInc_or_dec_expressionPre(sv2017::Inc_or_dec_expressionPreContext *ctx) {
    finish_increment_statement(ctx, ctx->inc_or_dec_operator());
}

void sv_visitor::route_function_assignment() {
    if (conditionals_factory.is_active()) {
        auto last = f_factory.pop_last();
        if (last) conditionals_factory.add_statement(last);
    } else if (loops_factory.in_loop() && loops_factory.in_body()) {
        auto last = f_factory.pop_last();
        if (last) loops_factory.add_body_stmt(last);
    }
}

void sv_visitor::exitBlocking_assignment(sv2017::Blocking_assignmentContext *ctx) {
    // Plain `lv = expr` reduces through operator_assignment, not the ASSIGN alternative.
    auto *op = ctx->operator_assignment();
    auto *lvalue = op ? op->variable_lvalue() : ctx->variable_lvalue();
    auto *rvalue = op ? op->expression() : ctx->expression();
    if (lvalue && rvalue && (!op || op->assignment_operator()->getText() == "=") &&
        semantic_checker.check_assignment(
            current_file, ctx->getStart()->getLine(), lvalue->getText(), rvalue->getText())) {
        had_error = true;
    }
    if(f_factory.is_active()) {
        f_factory.finish_assignment();
        route_function_assignment();
    }

}

void sv_visitor::enterJump_statement(sv2017::Jump_statementContext *ctx) {
    // `return expr;` assigns to the function itself. Only `return` carries a
    // value; `break`/`continue` are not supported in constant evaluation.
    if (!f_factory.is_active() || !ctx->expression() || !ctx->KW_RETURN()) return;
    f_factory.start_return();
}

void sv_visitor::exitJump_statement(sv2017::Jump_statementContext *ctx) {
    if (!f_factory.is_active() || !ctx->expression() || !ctx->KW_RETURN()) return;
    f_factory.finish_assignment();
    if (conditionals_factory.is_active()) {
        auto last = f_factory.pop_last();
        if (last) conditionals_factory.add_statement(last);
    } else if (loops_factory.in_loop() && loops_factory.in_body()) {
        auto last = f_factory.pop_last();
        if (last) loops_factory.add_body_stmt(last);
    }
}

// Streaming-concatenation unpack target (`{<<bit{A[, B...]}} = X`): the
// bit-slicing write semantics are not modeled, but for dependency purposes
// every member is written and the whole RHS is read. Approximating with an
// assignment to the first plain-identifier member keeps those edges (the
// known UVM do_pack/do_unpack single-member shape is exact up to slicing)
// instead of dropping the file. Returns true when handled; exotic shapes
// (no plain member, loop headers) fall through to the drop path.
bool sv_visitor::handle_streaming_lvalue(sv2017::Variable_lvalueContext *ctx) {
    auto streaming = ctx->streaming_concatenation();
    if (streaming == nullptr) return false;
    // A streaming lvalue under a foreach loop is necessarily in its body
    // (foreach headers declare no assignments). This matters because
    // foreach bodies never reach body phase (no phase handler), so the
    // generic header check below would misfire on them (UVM array-field
    // macros expand unpacks inside foreach bodies).
    bool under_foreach = false;
    for (auto *p = ctx->parent; p != nullptr; p = p->parent) {
        if (auto *loop = dynamic_cast<sv2017::Loop_statementContext *>(p)) {
            under_foreach = (loop->KW_FOREACH() != nullptr);
            break;
        }
    }
    if (!under_foreach && loops_factory.in_loop() && !loops_factory.in_body()) return false;
    auto inner = streaming->stream_concatenation();
    if (inner == nullptr || inner->stream_expression().empty()) return false;
    auto is_plain_dotted_id = [](const std::string &text) {
        if (text.empty()) return false;
        auto is_start = [](char c) {
            return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '$';
        };
        auto is_part = [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$';
        };
        size_t i = 0;
        if (!is_start(text[i])) return false;
        ++i;
        while (i < text.size() && is_part(text[i])) ++i;
        while (i < text.size()) {
            if (text[i] != '.' || ++i >= text.size() || !is_start(text[i])) return false;
            ++i;
            while (i < text.size() && is_part(text[i])) ++i;
        }
        return true;
    };
    std::string first;
    for (auto *member : inner->stream_expression()) {
        if (member == nullptr || member->expression() == nullptr) return false;
        // A `with` range selects part of the member; the identifier is
        // still the written object, so it stays a usable target.
        std::string text = member->expression()->getText();
        if (first.empty()) {
            if (!is_plain_dotted_id(text)) return false;
            first = text;
        }
    }
    if (!is_plain_dotted_id(first)) return false;
    if (inner->stream_expression().size() > 1 && !unsupported_lvalue_warned) {
        unsupported_lvalue_warned = true;
        const std::string where =
            current_file.empty() ? "<unknown file>" : current_file;
        spdlog::warn("Multi-member streaming-concatenation lvalue at {}:{}, "
                     "approximating as assignment to '{}'",
                     where, ctx->getStart() ? ctx->getStart()->getLine() : 0, first);
    }
    // Same target construction as the hierarchical path: instance prefix is
    // all-but-last segment, name is last.
    std::vector<std::string> segments;
    size_t pos = 0;
    while (true) {
        auto dot = first.find('.', pos);
        segments.push_back(first.substr(pos, dot == std::string::npos ? dot : dot - pos));
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    qualified_identifier target_qi(segments.back());
    if (segments.size() > 1) {
        std::vector<std::string> inst(segments.begin(), segments.end() - 1);
        target_qi.set_instance_prefix(inst);
    }
    f_factory.start_assignment(target_qi);
    return true;
}

// Literal `[msb:lsb]` bounds from two bound texts (`getText` is
// whitespace-free by ANTLR construction). Anything non-literal yields no
// bounds; a present-but-non-literal select is marked dynamic so evaluation
// never mistakes the member for a bare one (declaration lookup would give
// a bogus width for a slice).
static concat_member_select parse_literal_bounds(const std::string &hi_s, const std::string &lo_s) {
    const auto is_digits = [](const std::string &s) {
        return !s.empty() && std::all_of(s.begin(), s.end(),
                                         [](char c) { return c >= '0' && c <= '9'; });
    };
    if (!is_digits(hi_s) || !is_digits(lo_s)) return {.dynamic_select = true};
    try {
        return {static_cast<int64_t>(std::stoll(hi_s)),
                static_cast<int64_t>(std::stoll(lo_s))};
    } catch (const std::exception &) {
        return {.dynamic_select = true};
    }
}

// Literal `[msb:lsb]` bounds of a concatenation member. Ranges live in the
// hier-id rule's trailing range group, not in bit_select() (single-bit
// only there). Anything else (bare, single-bit, part-selects, multiple
// selects) yields no bounds: single-bit members ride the stored index
// expression exactly like single assignments, the rest fall back.
static concat_member_select parse_concat_member_select(
    sv2017::Package_or_class_scoped_hier_id_with_selectContext *hier) {
    if (hier == nullptr || hier->COLON() == nullptr) return {};
    if (hier->operator_plus_minus() != nullptr) return {.dynamic_select = true};
    const auto bounds = hier->expression();
    if (bounds.size() != 2 || bounds[0] == nullptr || bounds[1] == nullptr)
        return {.dynamic_select = true};
    return parse_literal_bounds(bounds[0]->getText(), bounds[1]->getText());
}

// Concatenation lvalue (`{a[1:0], b[0]} = X`, the dasm bit-scatter shape).
// Members are collected depth-first into the factory's concat frame
// (nested concatenations recurse) and emitted as one multi-target statement
// at assignment end, where evaluation unpacks the shared RHS across them.
// Streaming-concatenation and assignment-pattern members cannot be
// represented and decline to the drop path, as do loop headers (a
// concatenation cannot initialize a loop) and nonblocking parents (which
// have no assignment-completion path at all). Returns true when handled.
bool sv_visitor::handle_concatenation_lvalue(sv2017::Variable_lvalueContext *ctx) {
    const auto members = ctx->variable_lvalue();
    if (members.empty()) return false;
    bool under_foreach = false;
    bool under_nonblocking = false;
    for (auto *p = ctx->parent; p != nullptr; p = p->parent) {
        if (auto *loop = dynamic_cast<sv2017::Loop_statementContext *>(p)) {
            under_foreach = (loop->KW_FOREACH() != nullptr);
            break;
        }
        if (dynamic_cast<sv2017::Nonblocking_assignmentContext *>(p) != nullptr) {
            under_nonblocking = true;
            break;
        }
    }
    if (under_nonblocking) return false;
    if (!under_foreach && loops_factory.in_loop() && !loops_factory.in_body()) return false;
    // Support inspection first: every member must be a plain hierarchical
    // identifier or a nested concatenation of those. Anything else declines
    // the whole statement so no partial write is ever recorded. Handled
    // statements stay silent here; precision loss (if any) is reported at
    // evaluation, where values exist to judge it.
    std::vector<sv2017::Variable_lvalueContext *> fringe(members.begin(), members.end());
    bool writable_found = false;
    while (!fringe.empty()) {
        auto *cur = fringe.front();
        fringe.erase(fringe.begin());
        auto *hier = cur->package_or_class_scoped_hier_id_with_select();
        if (hier != nullptr && hier->package_or_class_scoped_path() != nullptr) {
            writable_found = true;
            continue;
        }
        const auto nested = cur->variable_lvalue();
        if (nested.empty()) return false;
        fringe.insert(fringe.begin(), nested.begin(), nested.end());
    }
    if (!writable_found) return false;
    f_factory.start_concat_lvalue();
    return true;
}

void sv_visitor::enterVariable_lvalue(sv2017::Variable_lvalueContext *ctx) {
    if(f_factory.is_active()) {
        auto hier = ctx->package_or_class_scoped_hier_id_with_select();
        if (!hier || !hier->package_or_class_scoped_path()) {
            if (!opts_.strict && handle_streaming_lvalue(ctx)) return;
            if (!opts_.strict && handle_concatenation_lvalue(ctx)) return;
            if (in_continuous_assign || in_comb_block) {
                // Logic tracking is best effort: drop just this construct.
                module_logic_failed = true;
                return;
            }
            // Graceful degradation: the grammar accepts concatenation,
            // assignment-pattern and streaming-concatenation lvalues, but the
            // write path only models hierarchical identifiers. Warn once per
            // file (UVM pack macros expand to the same streaming target
            // several times) and drop the file via had_error as before.
            const size_t line = ctx->getStart() ? ctx->getStart()->getLine() : 0;
            if (!unsupported_lvalue_warned) {
                unsupported_lvalue_warned = true;
                std::string text = ctx->getText();
                if (text.size() > 120) text = text.substr(0, 120) + "...";
                const std::string where =
                    current_file.empty() ? "<unknown file>" : current_file;
                if (ctx->streaming_concatenation() != nullptr) {
                    spdlog::warn("Streaming-concatenation lvalue '{}' at {}:{}, "
                                 "dropping file (bit-pack write semantics not modeled; "
                                 "known UVM do_pack pattern)",
                                 text, where, line);
                } else {
                    spdlog::warn("Unsupported lvalue '{}' at {}:{}, dropping file",
                                 text, where, line);
                }
            }
            had_error = true;
            return;
        }
        auto leaf = hier->package_or_class_scoped_path()->getText();
        std::vector<std::string> dotted;
        for (size_t i = 0; i < hier->DOT().size(); ++i) {
            auto bit_sel = hier->identifier_with_bit_select(i);
            if (bit_sel && bit_sel->identifier())
                dotted.push_back(bit_sel->identifier()->getText());
        }
        // Concatenation members bypass loop-phase handling: a concatenation
        // cannot legally initialize a loop, and body recording dominates.
        // Member `[...]` capture is driven by add_concat_target/close_lvalue
        // in the factory frame (see start_concat_lvalue); literal ranges are
        // captured as bounds for evaluation-time unpacking.
        if (f_factory.in_concat_lvalue()) {
            qualified_identifier target_qi(dotted.empty() ? leaf : dotted.back());
            if (!dotted.empty()) {
                std::vector<std::string> inst = {leaf};
                inst.insert(inst.end(), dotted.begin(), dotted.end() - 1);
                target_qi.set_instance_prefix(inst);
            }
            f_factory.add_concat_target(target_qi, parse_concat_member_select(hier));
            return;
        }
        // Loop headers (init/end/step) still belong to loops_factory
        // (start_assignment is a body-phase-only no-op there; only the init
        // component matters). Loop bodies inside functions are fully owned
        // by f_factory and handed to the loop via add_body_stmt at
        // exitBlocking_assignment time.
        const bool loop_header = loops_factory.in_loop() && !loops_factory.in_body();
        if(loop_header) {
            if (loops_factory.in_initialization()) {
                auto var_name = leaf;
                for (auto &d : dotted) var_name += "." + d;
                auto var_token = sv_parsing_helpers::make_value(var_name);
                loops_factory.add_component(var_token);
            }
        } else {
            // Structured target mirroring the read representation
            // (exitPrimaryPath): instance = all-but-last segment, name =
            // last. Writes and reads therefore meet by qualified_identifier
            // equality with no solver-side string handling.
            qualified_identifier target_qi(dotted.empty() ? leaf : dotted.back());
            if (!dotted.empty()) {
                std::vector<std::string> inst = {leaf};
                inst.insert(inst.end(), dotted.begin(), dotted.end() - 1);
                target_qi.set_instance_prefix(inst);
            }
            // A single lvalue with literal bounds unpacks through the concat
            // frame exactly like a one-member concatenation (strict is
            // deliberately not consulted: single assignments were never
            // gated). Loop headers and nonblocking parents decline, as there
            // is no assignment-completion path for the frame there.
            auto single_bounds = parse_concat_member_select(hier);
            if (single_bounds.has_bounds() && !loop_header) {
                bool under_nonblocking = false;
                for (auto *p = ctx->parent; p != nullptr; p = p->parent) {
                    if (dynamic_cast<sv2017::Nonblocking_assignmentContext *>(p) != nullptr) {
                        under_nonblocking = true;
                        break;
                    }
                }
                if (!under_nonblocking) {
                    f_factory.start_concat_lvalue();
                    f_factory.add_concat_target(target_qi, single_bounds);
                    return;
                }
            }
            f_factory.start_assignment(target_qi);
        }

    }
}

void sv_visitor::exitVariable_lvalue(sv2017::Variable_lvalueContext *ctx) {
    // close_lvalue pairs with f_factory.start_assignment, which now runs for
    // loop bodies too; loop headers never start an f_assignment. Concat
    // members always close: they bypass loop-phase handling on entry, so
    // their per-member index slots must be stashed on exit regardless.
    const bool loop_header = loops_factory.in_loop() && !loops_factory.in_body();
    if(f_factory.is_active() && (!loop_header || f_factory.in_concat_lvalue())) {
        if (!f_factory.in_concat_lvalue() && ctx->getText().find('[') != std::string::npos)
            f_factory.mark_lvalue_selected();
        f_factory.close_lvalue();
    }
}


void sv_visitor::exitGenvar_iteration(sv2017::Genvar_iterationContext *ctx) {
   if(ctx->inc_or_dec_operator()) {
       auto str = ctx->identifier()->getText();
       loops_factory.add_component(sv_parsing_helpers::make_value(str));
       if(ctx->inc_or_dec_operator()->INCR()){
           loops_factory.set_operation(Expression_v2::add);
       } else if(ctx->inc_or_dec_operator()->DECR()){
           loops_factory.set_operation(Expression_v2::subtract);
       }
       loops_factory.add_component(std::make_shared<Numeric_token>("1"));
   }
    if (!ctx->genvar_expression()) loops_factory.advance_phase();
}





