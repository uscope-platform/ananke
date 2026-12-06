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


#include "analysis/topological_sorter.hpp"
#include "data_model/HDL/types/HDL_struct_type.hpp"
#include "data_model/HDL/types/HDL_union_type.hpp"

#include <unordered_map>

void topological_sorter::analyze(const std::vector<std::shared_ptr<HDL_parameter>> &params, const std::map<qualified_identifier, resolved_parameter> & context, const std::set<std::string> &parent_scoped) {

    std::unordered_map<std::string, std::shared_ptr<HDL_parameter>> by_name;
    for (auto &parameter : params) {
        if (parameter) by_name[parameter->get_name()] = parameter;
    }

    for (auto &parameter : params) {
        if (!parameter) continue;
        const auto &name = parameter->get_name();
        auto deps_list = parameter->get_dependencies();
        // `T X = ...` uses the type T: it has to wait for the type parameter of that name. Typedefs and other
        // type names are not nodes of this graph and are dropped by the by_name check below.
        deps_list.data.insert(deps_list.types.begin(), deps_list.types.end());
        if (!topo_map.contains(qualified_identifier(name))) topo_map[qualified_identifier(name)] = {};
        // a type parameter waits for the values its default uses (`type T = logic [W-1:0]`), and so does
        // everything declared with T: the dimensions are evaluated where T is used
        const bool is_type_param = parameter->is_type_param();
        for (auto &dep:deps_list.data) {

            // Own-scope defaults must wait for the own definition even when
            // the context already holds a same-named background value (e.g.
            // the parent frame): it will be overwritten, so it cannot
            // satisfy the dependency. Parent-scope (override) expressions
            // keep the old rule: their bare names are parent values.
            const bool own_scoped = !parent_scoped.contains(name);
            if (own_scoped || !context.contains(dep)) {
                qualified_identifier effective_dep = dep;
                for (auto &inst : dep.get_instance()) {
                    if (by_name.contains(inst)) {
                        auto sp = by_name.at(inst);
                        if (sp && sp->get_type() && (sp->get_type()->is<HDL_struct_type>() || sp->get_type()->is<HDL_union_type>())) {
                            effective_dep = qualified_identifier(inst);
                        }
                        break;
                    }
                }
                if (!by_name.contains(effective_dep.get_name())) continue;
                // a same-name override (.T(T)) is a type-position reference to the parent's T, never a
                // dependency on itself: recording it would self-loop the sort into a false circular dependency
                if (is_type_param && effective_dep.get_name() == name && effective_dep.get_instance().empty()) continue;
                // A parent-scoped override of X referencing a bare X (.X(X))
                // names the parent's X, never itself. When the parent value
                // is not in the context it must not self-loop the sort into a
                // false "circular dependency"; it falls through to the
                // unresolved-value path instead.
                if (!own_scoped && effective_dep.get_name() == name && effective_dep.get_instance().empty()) continue;
                topo_map[effective_dep].dependents.insert(qualified_identifier(name));
                topo_map[qualified_identifier(name)].dependencies.insert(effective_dep);
            }

        }
    }
}

std::optional<qualified_identifier> topological_sorter::get_next() {
    for (auto  &[node_name, node_content]:topo_map) {
        if (node_content.dependencies.empty()) {
            return node_name;
        }
    }
    return {};
}

void topological_sorter::purge(const qualified_identifier &id) {
    for (auto  &dep:topo_map[id].dependents) {
      topo_map[dep].dependencies.erase(id);
    }
    topo_map.erase(id);
}

bool topological_sorter::empty() const {
    return topo_map.empty();
}

std::vector<qualified_identifier> topological_sorter::get_remaining_nodes() const {
    std::vector<qualified_identifier> remaining;
    for (const auto &[node_name, node] : topo_map) {
        remaining.push_back(node_name);
    }
    return remaining;
}
