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

#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/hdl_ast_node.hpp"
#include "data_model/HDL/statement/hdl_instance_statement.hpp"

#include <sstream>

hdl_ast_node::hdl_ast_node(const hdl_instance_statement &stmt) {
    name = stmt.get_name();
    type = stmt.get_type();
    architecture = stmt.get_architecture();
    dep_class = stmt.get_dependency_class();
    wildcard_assignment = stmt.get_wildcard();
    groups = stmt.get_channel_groups();
    array_quantifier = stmt.get_array_quantifier();

    parameters = stmt.get_parameters();
    ports_map = stmt.get_ports();
}

hdl_ast_node::hdl_ast_node(const hdl_ast_node &c) {
    name = c.name;
    type = c.type;
    architecture = c.architecture;
    dep_class = c.dep_class;
    parameters = c.parameters;
    ports_map = c.ports_map;
    wildcard_assignment = c.wildcard_assignment;
    groups = c.groups;
    array_quantifier = c.array_quantifier;

    parent = c.parent;
    child_instances = c.child_instances;
    package_dependencies = c.package_dependencies;
    data_dependencies = c.data_dependencies;
    leaf_module_top = c.leaf_module_top;
    bus_address = c.bus_address;
    processors = c.processors;
    proxy_specs = c.proxy_specs;
    proxy_ast = c.proxy_ast;
    array_index = c.array_index;
    if_specs = c.if_specs;
    leaf_module_prefix = c.leaf_module_prefix;
}

void hdl_ast_node::add_port_connection(const std::string& port_name, std::vector<HDL_net> value) {
    ports_map[port_name] = std::move(value);
}

void hdl_ast_node::add_parameter(const std::shared_ptr<HDL_parameter> &p) {
    for (auto &e : parameters) {
        if (e->get_name() == p->get_name()) { e = p; return; }
    }
    parameters.push_back(p);
}

void hdl_ast_node::set_parameters(const std::vector<std::shared_ptr<HDL_parameter>> &p) {
    parameters = p;
}

const std::vector<std::shared_ptr<HDL_parameter>> &hdl_ast_node::get_parameters() const {
    return parameters;
}

std::shared_ptr<HDL_parameter> hdl_ast_node::find_parameter(const std::string &s) const {
    for (const auto &e : parameters) {
        if (e->get_name() == s) return e;
    }
    return nullptr;
}

std::shared_ptr<HDL_value_parameter> hdl_ast_node::find_value_parameter(const std::string &s) const {
    return std::dynamic_pointer_cast<HDL_value_parameter>(find_parameter(s));
}

std::vector<std::shared_ptr<HDL_value_parameter>> hdl_ast_node::get_value_parameters() const {
    std::vector<std::shared_ptr<HDL_value_parameter>> out;
    for (const auto &e : parameters) {
        if (auto v = std::dynamic_pointer_cast<HDL_value_parameter>(e)) out.push_back(v);
    }
    return out;
}

std::vector<std::shared_ptr<HDL_type_parameter>> hdl_ast_node::get_type_parameters() const {
    std::vector<std::shared_ptr<HDL_type_parameter>> out;
    for (const auto &e : parameters) {
        if (auto t = std::dynamic_pointer_cast<HDL_type_parameter>(e)) out.push_back(t);
    }
    return out;
}

bool hdl_ast_node::has_parameter(const std::string &s) const {
    return find_parameter(s) != nullptr;
}

bool operator==(const hdl_ast_node &lhs, const hdl_ast_node &rhs) {
    bool ret = true;

    ret &= lhs.name == rhs.name;
    ret &= lhs.type == rhs.type;
    ret &= lhs.architecture == rhs.architecture;
    ret &= lhs.dep_class == rhs.dep_class;
    ret &= lhs.ports_map == rhs.ports_map;
    if (lhs.parameters.size() != rhs.parameters.size()) return false;
    for (size_t i = 0; i < lhs.parameters.size(); i++) {
        const auto &l = lhs.parameters[i];
        const auto &r = rhs.parameters[i];
        ret &= (!l && !r) || (l && r && *l == *r);
    }
    ret &= lhs.wildcard_assignment == rhs.wildcard_assignment;
    ret &= lhs.groups == rhs.groups;

    ret &= (!lhs.array_quantifier && !rhs.array_quantifier) ||
        (lhs.array_quantifier && rhs.array_quantifier && *lhs.array_quantifier == *rhs.array_quantifier);

    ret &= lhs.child_instances == rhs.child_instances;
    ret &= lhs.bus_address == rhs.bus_address;
    ret &= lhs.data_dependencies == rhs.data_dependencies;
    ret &= lhs.package_dependencies == rhs.package_dependencies;
    ret &= lhs.leaf_module_top == rhs.leaf_module_top;
    ret &= lhs.processors == rhs.processors;
    ret &= lhs.proxy_specs == rhs.proxy_specs;
    ret &= lhs.array_index == rhs.array_index;
    ret &= lhs.if_specs == rhs.if_specs;
    ret &= lhs.leaf_module_prefix == rhs.leaf_module_prefix;
    return ret;
}

nlohmann::json hdl_ast_node::dump() {
    nlohmann::json ret;
    ret["instance_name"] = name;
    ret["instance_type"] = type;
    ret["wildcard_assignment"] = wildcard_assignment;

    std::unordered_map<std::string, std::vector<std::string>> port_map_dump = {};
    for(auto &[pname, nets] : ports_map) {
        for(auto &n : nets) {
            port_map_dump[pname].push_back(n.get_full_name());
        }
    }
    ret["ports_map"] = port_map_dump;

    std::map<std::string, nlohmann::json> params_vect;
    for (const auto &param : parameters) {
        params_vect.insert({param->get_name(), param->dump()});
    }
    ret["parameters"] = params_vect;

    std::vector<nlohmann::json> children;
    children.reserve(child_instances.size());
    for(auto &child:child_instances) {
        children.push_back(child->dump());
    }
    ret["children"] = children;

    if(!bus_address.empty()) ret["address"] = bus_address;
    if(!leaf_module_top.empty()) ret["leaf_module_top"] = leaf_module_top;
    if(!leaf_module_prefix.empty()) ret["leaf_module_prefix"] = leaf_module_prefix;
    if(!proxy_specs.interface.empty() || !proxy_specs.module.empty()) {
        ret["proxy"] = nlohmann::json{
            {"module", proxy_specs.module},
            {"interface", proxy_specs.interface}
        };
    }
    return ret;
}

std::string hdl_ast_node::dump_structure() {
    std::ostringstream oss;
    oss << name << ":" << type << "\n";
    for (const auto &dep: get_dependencies()) {
        oss << dump_structure(dep, "    ");
    }
    return oss.str();
}

std::string hdl_ast_node::dump_structure(const std::shared_ptr<hdl_ast_node> &ast, const std::string &prefix) {
    std::ostringstream oss;
    oss << prefix << ast->get_name() << ":" << ast->get_type() << "\n";
    for (const auto &dep: ast->get_dependencies()) {
        oss << prefix + dump_structure(dep, "    ");
    }
    return oss.str();
}
