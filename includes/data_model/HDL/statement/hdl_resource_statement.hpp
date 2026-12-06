//  Copyright  2026 University of Nottingham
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

#ifndef ANANKE_HDL_RESOURCE_STATEMENT_HPP
#define ANANKE_HDL_RESOURCE_STATEMENT_HPP

#include <unordered_map>
#include <map>
#include <vector>
#include <memory>
#include <string>

#include "data_model/HDL/statement/hdl_statement_base.hpp"
#include "data_model/HDL/HDL_definitions.hpp"
#include "data_model/HDL/HDL_net.hpp"
#include "data_model/HDL/HDL_port.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/parameters/HDL_type_parameter.hpp"
#include "data_model/HDL/types/hdl_type.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/statement/hdl_function_statement.hpp"
#include "data_model/documentation/module_documentation.hpp"
#include "data_model/documentation/processor_instance.hpp"
#include <cereal/types/unordered_map.hpp>

class hdl_resource_statement : public hdl_statement_base {
public:
    hdl_resource_statement();
    explicit hdl_resource_statement(const std::string &n) { name = n; }
    hdl_resource_statement(const hdl_resource_statement &c);

    parameter_deps_t get_dependencies() const override;
    bool equals(const hdl_statement_base& other) const override;
    std::string print() const override;

    void add_typedef(const std::string &tname, const std::shared_ptr<hdl_type> &type) { typedefs.insert({tname, type}); }
    std::map<std::string, std::shared_ptr<hdl_type>> get_typedefs() { return typedefs; }

    void add_statement(const std::shared_ptr<hdl_statement_base> &s) { statements.push_back(s); }
    const std::vector<std::shared_ptr<hdl_statement_base>>& get_statements() const { return statements; }

    // Parameter declarations in declaration order. This is the source of
    // truth for declarations.
    std::vector<std::shared_ptr<HDL_parameter>> get_parameter_statements() const {
        std::vector<std::shared_ptr<HDL_parameter>> out;
        for (const auto &s : statements) {
            if (auto p = std::dynamic_pointer_cast<HDL_parameter>(s)) out.push_back(p);
        }
        return out;
    }

    // `parameter type T` declarations, with the type each is bound to (the unbound ones are left out)
    std::map<std::string, std::shared_ptr<hdl_type>> get_bound_type_parameters() const {
        std::map<std::string, std::shared_ptr<hdl_type>> out;
        for (const auto &s : statements) {
            if (auto p = std::dynamic_pointer_cast<HDL_type_parameter>(s); p && p->get_type())
                out[p->get_name()] = p->get_type();
        }
        return out;
    }

    void set_name(const std::string &n) { name = n; }

    void set_architecture(const std::string &a) { architecture = a; }
    std::string get_architecture() const { return architecture; }
    const std::string &getName() const { return name; }

    void set_language(hdl_language l) { language = l; }
    [[nodiscard]] hdl_language get_language() const { return language; }

    void set_line_n(unsigned int n) { line_n = n; }
    [[nodiscard]] unsigned int get_line_n() const { return line_n; }

    [[nodiscard]] std::unordered_map<std::string, HDL_port> get_port_specs() const { return port_specs; }
    void set_ports(std::unordered_map<std::string, HDL_port> p_s) { port_specs = std::move(p_s); }
    void add_ports(const std::string &p_n, HDL_port spec) { port_specs[p_n] = spec; }

    void add_processor_doc(processor_instance &p) { processor_docs.push_back(p); }
    std::vector<processor_instance> get_processor_doc() { return processor_docs; }
    bool has_processors() { return !processor_docs.empty(); }

    void add_function(const hdl_function_statement &f) {
        statements.push_back(std::make_shared<hdl_function_statement>(f));
    }
    std::unordered_map<std::string, hdl_function_statement> get_functions();
    std::optional<hdl_function_statement> get_function(const std::string &fname);
    // Stable shared handle to the stored definition. Unlike get_function
    // (which returns a copy), the pointed-to statement stays alive as long as
    // anyone holds the handle, so call sites can link it without cloning.
    std::shared_ptr<const hdl_function_statement> get_function_shared(const std::string &fname) const;

    void set_documentation(module_documentation &d) { doc = d; }
    module_documentation get_documentation() const { return doc; }

    bool is_empty();

    friend bool operator<(const hdl_resource_statement& lhs, const hdl_resource_statement& rhs);
    friend bool operator==(const hdl_resource_statement& lhs, const hdl_resource_statement& rhs);
    friend void PrintTo(const hdl_resource_statement& res, std::ostream* os);

    template<class Archive>
    void serialize(Archive & ar) {
        ar(name, port_specs, doc, processor_docs,
            line_n, typedefs, statements, architecture, language);
    }

private:
    std::string name;
    std::string architecture;
    unsigned int line_n = 0;
    hdl_language language = hdl_language::unknown;
    std::unordered_map<std::string, HDL_port> port_specs;
    std::vector<processor_instance> processor_docs;
    std::map<std::string, std::shared_ptr<hdl_type>> typedefs;
    std::vector<std::shared_ptr<hdl_statement_base>> statements;
    module_documentation doc;
};

#endif //ANANKE_HDL_RESOURCE_STATEMENT_HPP
