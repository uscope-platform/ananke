//  Copyright 2025 Filippo Savi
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
#include "analysis/HDL_ast_builder_v2.hpp"
#include "crash_context.hpp"

#include <algorithm>
#include <iterator>
#include <set>

#include "analysis/loop_solver.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"
#include "data_model/HDL/statement/hdl_statements.hpp"
#include "data_model/HDL/types/hdl_type.hpp"
#include "data_model/hdl_file.hpp"

namespace {
    std::string format_module_chain(const std::vector<scope_frame> &chain) {
        std::string ret;
        for (size_t i = 0; i < chain.size(); i++) {
            if (i) ret += " -> ";
            ret += chain[i].module;
        }
        return ret;
    }

    // Copy-on-write accessor for the current scope frame: ancestor frames are
    // shared with already-created child work orders, so clone before mutating
    // when the back frame is shared.
    param_map_t & mutable_frame(work_order &wo) {
        auto &back = wo.scope_chain.back().params;
        if (back.use_count() != 1) back = std::make_shared<param_map_t>(*back);
        return *back;
    }

    // Implicit generate-indexed array ports: rewrite the index to the current
    // iteration. Operates on node-owned nets only, stmt untouched. No-op when
    // the node has no array ports.
    void apply_generate_index(const std::shared_ptr<hdl_ast_node> &node, hdl_integer idx) {
        bool found = false;
        for (auto &[port_name, nets] : node->get_ports()) {
            for (auto &n : nets) {
                if (n.is_array()) { found = true; break; }
            }
            if (found) break;
        }
        if (!found) return;
        std::unordered_map<std::string, std::vector<HDL_net>> new_ports;
        for (auto &[port_name, nets] : node->get_ports()) {
            std::vector<HDL_net> port_content;
            port_content.reserve(nets.size());
            for (auto &n : nets) {
                if (n.is_array()) {
                    auto new_net = n;
                    Expression_v2 n_idx;
                    n_idx.set_lhs(std::make_shared<Numeric_token>(std::variant<hdl_integer, double>(idx), 0));
                    new_net.set_index({n_idx});
                    port_content.emplace_back(std::move(new_net));
                } else {
                    port_content.push_back(n);
                }
            }
            new_ports.emplace(port_name, std::move(port_content));
        }
        node->set_ports(std::move(new_ports));
    }
}
HDL_ast_builder_v2::HDL_ast_builder_v2(const std::shared_ptr<settings_store> &s, const std::shared_ptr<data_store> &d,
                                       const Depfile &d_f, int max_recursion_depth)
    : max_recursion_depth(max_recursion_depth) {
    s_store = s;
    d_store = d;
    dep_file = d_f;
    if (d_store) d_store->set_deconfliction(d_f.deconfliction);
}

std::vector<std::shared_ptr<hdl_ast_node>> HDL_ast_builder_v2::build_ast(const std::vector<std::string> &modules) {
    std::vector<std::shared_ptr<hdl_ast_node>> ret;
    ret.reserve(modules.size());
    pass_manager m(d_store);
    for(auto &item:modules){
        auto ast = build_ast(item);
        m.apply_passes(ast);
        ret.push_back(std::move(ast));
    }


    return ret;
}

std::shared_ptr<hdl_ast_node> HDL_ast_builder_v2::build_ast(const std::string &top_level_module) {

        // Fresh flow: drop the previous flow's solved packages.
        parameter_solver::reset_packages();

        auto top = std::make_shared<hdl_ast_node>();
        top->set_name("TL");
        top->set_type(top_level_module);
        top->set_dependency_class(module);

        if (top_level_module.empty()) return top;
        std::stack< work_order> working_stack;
        working_stack.push({
           top,
            "TL",
            {},
            {},
            {{top_level_module, std::make_shared<param_map_t>()}}
        });
        while (!working_stack.empty()) {
            auto wo = std::move(working_stack.top());
            auto working_instance = wo.node;
            working_stack.pop();

            auto type = working_instance->get_type();

            if(
                dep_file.is_module_excluded(type) ||
                d_store->is_primitive(type)
            ) continue;

            std::string res_path;
                auto res_opt = d_store->get_elaboratable(type, res_path);
                // An instance selecting a specific architecture (`entity foo(rtl)`)
                // elaborates that architecture's implementation resource.
                if (res_opt.has_value() && !working_instance->get_architecture().empty()) {
                    auto arch_res = d_store->get_HDL_resource(type, working_instance->get_architecture());
                    if (arch_res.has_value()) res_opt = arch_res;
                }

                if (!res_opt.has_value()) {
                    std::string inst_path;
                    for (auto n = working_instance; n; n = n->get_parent()) {
                        inst_path = inst_path.empty() ? n->get_name() : n->get_name() + "." + inst_path;
                    }
                    auto parent = working_instance->get_parent();
                    spdlog::error("Definition of module '{}' not found while AST building "
                                  "(instance '{}' in module '{}', hierarchy '{}'). "
                                  "If it is a vendor primitive or an out-of-tree block, add it to "
                                  "'excluded_modules' in the Depfile; otherwise check that its file is "
                                  "parsed (parse errors, `ifdef gating or .mkignore exclusion)",
                                  type, working_instance->get_name(),
                                  parent ? parent->get_type() : "<top>", inst_path);
                    continue;
                }
                auto res = res_opt.value();
                crash_ctx.set(type, res_path);

                // Resolve file-level `use`/`import` statements: record the package
                // dependency and hand the imports to the solver, which solves the
                // packages once (single union retrieve) and pulls the imported
                // constants into the solving context unqualified, so
                // `N := WIDTH` after `use pkg.all` resolves. Imported constants
                // are never attached to the node.
                std::vector<package_import> imports;
                std::map<std::string, hdl_function_statement> imported_functions;
                std::map<std::string, std::shared_ptr<hdl_type>> imported_types;
                if (auto file = d_store->get_file<hdl_file>(res_path)) {
                    for (auto &stmt : file.value().get_content()) {
                        auto imp = std::dynamic_pointer_cast<hdl_import_stmt>(stmt);
                        if (!imp) continue;
                        working_instance->add_package_dependency(imp->get_package());
                        // Selective imports resolve to the item's owner so values
                        // and types agree with the solver under duplicate package
                        // names; wildcards keep first-match (cross-file merging
                        // belongs to the later ImportScope stage).
                        auto pkg = imp->is_wildcard()
                            ? d_store->get_package(imp->get_package())
                            : d_store->get_package_member_owner(imp->get_package(), imp->get_item());
                        package_import pi;
                        pi.package_name = imp->get_package();
                        pi.wildcard = imp->is_wildcard();
                        pi.item = imp->is_wildcard() ? "" : imp->get_item();
                        if (pkg.has_value()) pi.package = pkg.value();
                        imports.push_back(std::move(pi));
                        if (!pkg.has_value()) continue;
                        for (auto &[name, fn] : pkg.value()->get_functions())
                            if (imp->is_wildcard() || imp->get_item() == name)
                                imported_functions[name] = fn;
                        for (auto &[name, t] : pkg.value()->get_typedefs())
                            if (imp->is_wildcard() || imp->get_item() == name)
                                imported_types[name] = t;
                    }
                }

                spdlog::trace("Processing dependency {} in module {}",working_instance->get_name(), type);
                auto current_param_values = parameter_solver::override_parameters(wo, d_store, imports, imported_functions, imported_types);
                if (!wo.scope_chain.empty()) wo.scope_chain.back().params = std::make_shared<param_map_t>(std::move(current_param_values));

                std::vector<work_order> child_wo;
                wo.interfaces_map.clear();
                for (auto &[port_name, port_net] :wo.node->get_ports()) {
                    auto port_spec = res->get_port_specs()[port_name];
                    if (port_spec.direction == interface_port) {
                        wo.interfaces_map[port_name] = port_spec.if_info.type;
                    }
                }
                for (auto &stmt : res->get_statements()) {
                    auto processed = process_statement(stmt, wo);
                    if (!processed) {
                        if (processed.error() == recursive_module) {
                            spdlog::error("Skipping cyclic module hierarchy rooted at {}::{}", working_instance->get_type(), working_instance->get_name());
                        } else {
                            spdlog::warn("An error happened while processing instance {}::{}", working_instance->get_type(), working_instance->get_name());
                        }
                        continue;
                    }
                    child_wo.insert(child_wo.end(), std::make_move_iterator(processed.value().begin()), std::make_move_iterator(processed.value().end()));
                }
                apply_parameter_overrides(res->get_statements(), wo.pending_overrides, child_wo);
                for (auto &c:child_wo| std::views::reverse) {
                    working_stack.push(std::move(c));
                }
        }
    return top;
}

std::expected<std::vector<work_order>, solver_errors> HDL_ast_builder_v2::process_statement(
    const std::shared_ptr<hdl_statement_base> &stmt,
    work_order &wo,
    bool active
) {
    if (auto inst = std::dynamic_pointer_cast<hdl_instance_statement>(stmt))
        return process_instance(inst, wo, active);
    if (auto loop = std::dynamic_pointer_cast<hdl_loop_statement>(stmt))
        return process_loop(*loop, wo);
    if (auto cond = std::dynamic_pointer_cast<hdl_conditional_statement>(stmt))
        return process_conditional(*cond, wo);
    return {};
}

std::expected<std::vector<work_order>, solver_errors> HDL_ast_builder_v2::process_instance(
    const std::shared_ptr<hdl_instance_statement> &inst,
    work_order &wo,
    bool active
) {
    std::vector<work_order> orders;
    auto dc = inst->get_dependency_class();
    if (dc != module && dc != interface) return orders;
    auto child = std::make_shared<hdl_ast_node>(*inst);
    child->set_parent(wo.node);
    child->set_active(active);
    const auto &type = inst->get_type();
    auto &scope_chain = wo.scope_chain;
    const auto &params = scope_chain.back().params;
    auto recursion_depth = std::count_if(scope_chain.begin(), scope_chain.end(),
        [&](const auto &frame) { return frame.module == type; });
    if (recursion_depth >= max_recursion_depth) {
        spdlog::error("Recursive module hierarchy detected at depth {} (limit {}): {} -> {}",
                      recursion_depth + 1, max_recursion_depth, format_module_chain(scope_chain), type);
        return std::unexpected{recursive_module};
    }
    if (dep_file.is_module_excluded(type) || d_store->is_primitive(type)) child->set_dependency_class(primitive);
    // Instantiation syntax cannot tell a module from an interface: the instance is always recorded as `module`.
    // Reclassify it once the type resolves to an interface (get_elaboratable prefers a resource over an interface).
    else if (!d_store->get_HDL_resource(type).has_value() && d_store->get_interface(type).has_value())
        child->set_dependency_class(interface);
    // The node shares the quantifier pointer with the resource statement: detach
    // to a node-owned shallow copy (shares raw_value, own solved_value) before
    // evaluating, so per-iteration values never alias each other or the stmt.
    if (inst->get_array_quantifier()) {
        child->add_array_quantifier(std::make_shared<HDL_value_parameter>(*inst->get_array_quantifier()));
    }
    if (auto q = child->get_array_quantifier()) {
        auto value = q->evaluate(*params);
        if (!value.has_value()) return std::unexpected{value.error()};
        q->set_value(value.value());
    }
    auto child_chain = scope_chain;
    child_chain.push_back({type, std::make_shared<param_map_t>()});
    wo.node->add_child(child);
    bool recurses = recursion_depth > 0;

    if (recurses && !params->empty()) {
        for (size_t i = 0; i + 1 < scope_chain.size(); ++i) {
            if (scope_chain[i].module == type && *scope_chain[i].params == *params)
                return orders;
        }
    }

    if (!active && recurses) return orders;
    orders.push_back({
       child,
        wo.path + "." + wo.node->get_name(),
        wo.interfaces_map,
       {},
        std::move(child_chain)
    });
    return orders;
}

void HDL_ast_builder_v2::elaborate_loop_locals(
    const std::shared_ptr<hdl_resource_statement> &resource,
    work_order &iter_wo
) {
    auto &ctx = mutable_frame(iter_wo);

    // Mirror solve_complex_overrides: seed bare package constants
    // (e.g. FP_ENCODINGS, NUM_FP_FORMATS) so per-iteration re-evaluation
    // of loop-dependent params sees the same scope as module-scope solve.
    // Only adds keys missing from ctx; per-iteration values are untouched.
    if (auto overlaid = overlay_unambiguous_scope(ctx)) {
        ctx = std::move(*overlaid);
    }

    std::set<std::string> elaborated;
    const auto params = resource->get_parameter_statements();
    std::unordered_map<std::string, parameter_deps_t> dep_cache;
    for (const auto &param : params) {
        if (param) dep_cache.emplace(param->get_name(), param->get_dependencies());
    }
    for (size_t pass = 0; pass <= params.size(); ++pass) {
        bool progress = false;
        for (const auto &param : params) {
            const auto &p_name = param->get_name();
            if (elaborated.contains(p_name)) continue;
            if (!depends_on_loop(dep_cache.at(p_name), elaborated)) continue;
            // a type parameter has no value to elaborate, dependents only need its name to be known
            auto value_param = std::dynamic_pointer_cast<HDL_value_parameter>(param);
            auto v = value_param ? value_param->evaluate(ctx) : std::expected<resolved_parameter, solver_errors>(resolved_parameter(0));
            if (!v.has_value() || v->is_undefined()) continue;
            ctx[param->get_identifier()] = v.value();
            elaborated.insert(p_name);
            progress = true;
        }
        if (!progress) break;
    }
}

std::expected<std::vector<work_order>, solver_errors> HDL_ast_builder_v2::process_loop(
    const hdl_loop_statement &loop,
    work_order &wo
) {
    // Bounds validation lives in solve_loop (null init, empty name, null
    // end/iteration all yield no indices); empty means nothing to unroll.
    auto indices = loop_solver::solve_loop(loop, *wo.scope_chain.back().params);
    if (indices.empty()) return {};
    auto loop_var_name = loop.get_init()->get_name();

    std::vector<work_order> orders;
    auto res_opt = d_store->get_elaboratable(wo.node->get_type());
    for (auto &body_stmt : loop.get_body()) {
        for (auto &idx : indices) {
            // Per-iteration elaboration context: same frame as wo, with the
            // loop variable bound to the current index.
            work_order iter_wo = wo;
            mutable_frame(iter_wo)[qualified_identifier(loop_var_name)] = resolved_parameter(idx);
            if (res_opt.has_value()) elaborate_loop_locals(res_opt.value(), iter_wo);

            // Single node-creation path: the loop only supplies the
            // per-iteration context; instances, nested loops and conditionals
            // all go through process_statement.
            auto w = process_statement(body_stmt, iter_wo);
            if (!w) return std::unexpected{w.error()};
            if (std::dynamic_pointer_cast<hdl_instance_statement>(body_stmt)) {
                for (auto &cwo : w.value()) apply_generate_index(cwo.node, idx);
            }
            orders.insert(orders.end(), std::make_move_iterator(w.value().begin()), std::make_move_iterator(w.value().end()));
        }
    }
    return orders;
}

std::expected<std::vector<work_order>, solver_errors> HDL_ast_builder_v2::process_conditional(
    const hdl_conditional_statement &cond,
    work_order &wo
) {
    std::vector<work_order> orders;
    bool any_matched = false;
    for (auto &branch : cond.get_branches()) {
        bool selected = false;
        if (branch.condition) {
            auto result = branch.condition->evaluate(*wo.scope_chain.back().params);
            selected = result.has_value() && result.value().is_integer() && result.value().get_integer() != 0;
        }
        any_matched = any_matched || selected;
        for (auto &body_stmt : branch.body) {
            auto w = process_statement(body_stmt, wo, selected);
            if (!w) return std::unexpected{w.error()};
            orders.insert(orders.end(), std::make_move_iterator(w.value().begin()), std::make_move_iterator(w.value().end()));
        }
    }
    for (auto &body_stmt : cond.get_else_body()) {
        auto w = process_statement(body_stmt, wo, !any_matched);
        if (!w) return std::unexpected{w.error()};
        orders.insert(orders.end(), std::make_move_iterator(w.value().begin()), std::make_move_iterator(w.value().end()));
    }
    return orders;
}

void HDL_ast_builder_v2::apply_parameter_overrides(
    const std::vector<std::shared_ptr<hdl_statement_base>> &statements,
    const std::vector<pending_parameter_override> &inherited,
    std::vector<work_order> &child_wo
) {
    // Resolve each override one level at a time against the child work orders.
    // If the remaining path is exhausted, the override is injected onto the
    // target instance's node; otherwise it is forwarded to the matching child
    // work order for the next level.
    auto find_child = [&](const std::string &name) -> work_order* {
        for (auto &wo : child_wo) {
            if (wo.node->get_name() == name) return &wo;
        }
        return nullptr;
    };

    auto handle = [&](const std::vector<std::string> &path, const std::string &pname,
                      const std::shared_ptr<Expression_base> &value) {
        if (path.empty()) return;
        auto child = find_child(path[0]);
        if (!child) {
            spdlog::warn("defparam target path not found, ignoring");
            return;
        }
        if (path.size() == 1) {
            auto p = std::make_shared<HDL_value_parameter>(pname);
            p->set_raw_value(value);
            child->node->add_parameter(p);
        } else {
            pending_parameter_override po;
            po.path.assign(path.begin() + 1, path.end());
            po.parameter_name = pname;
            po.value = value;
            child->pending_overrides.push_back(po);
        }
    };

    for (const auto &stmt : statements) {
        auto dp = std::dynamic_pointer_cast<hdl_parameter_override_statement>(stmt);
        if (!dp) continue;
        handle(dp->get_instance_path(), dp->get_parameter_name(), dp->get_value());
    }

    for (const auto &po : inherited) {
        handle(po.path, po.parameter_name, po.value);
    }
}
