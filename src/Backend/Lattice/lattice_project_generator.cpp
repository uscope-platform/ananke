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

#include "Backend/Lattice/lattice_project_generator.hpp"

#include <fmt/format.h>

#include <filesystem>

void lattice_project_generator::write_makefile(std::ostream &output) {
    generate_project(output);
    output << R"(prj_close)" <<std::endl;
}

void lattice_project_generator::generate_sim_script(std::ostream &output) {

    std::string define_args;
    for (const auto &[name, value] : data.defines) {
        define_args += "{+define+" + name + "=" + value + "} ";
    }

    output << R"(vlib work)" <<std::endl;
    for(const auto& str:data.synth_sources){
        output << fmt::format(R"(vlog {}{})", define_args, str) <<std::endl;
    }
    for(const auto& str:data.package_synth_sources){
        output << fmt::format(R"(vlog {}{})", define_args, str) <<std::endl;
    }

    for (const auto &file:data.package_sim_sources) {
        if (!data.package_synth_sources.contains(file))
            output << fmt::format(R"(vlog {}{})", define_args, file) <<std::endl;;
    }

    for (const auto &file:data.sim_sources) {
        if (!data.synth_sources.contains(file))
            output << fmt::format(R"(vlog {}{})", define_args, file) <<std::endl;
    }

    output << R"(vlib vsim -c -voptargs="+acc" work.)"<<data.tb_tl <<std::endl;
    output << R"(add log -r /*)"<<data.tb_tl <<std::endl;
    output << R"(run 500us)"<<data.tb_tl <<std::endl;
}

void lattice_project_generator::generate_synth_script(std::ostream &output) {
    generate_project(output);
    output << R"(prj_run Synthesis -impl "impl1")" <<std::endl;
    output << R"(prj_run Map -impl "impl1")" <<std::endl;
    output << R"(prj_run PAR -impl "impl1")" <<std::endl;
    output << R"(prj_run Export -impl "impl1")" <<std::endl;
    output << R"(prj_save)" <<std::endl;
    output << R"(prj_close)" <<std::endl;
}

void lattice_project_generator::generate_project(std::ostream &output) {

    output << "set build_dir \"build\"" <<std::endl;
    output << R"(if {![file exists $build_dir]} {)" <<std::endl;
    output << R"(    file mkdir $build_dir)" <<std::endl;
    output << R"(})" <<std::endl;
    std::string device = !data.target_part.empty() ? data.target_part : data.board_part;
    output << fmt::format(R"(prj_create -name "{}" -impl "impl1" -dev "{}" -dir "$build_dir")", data.name, device) <<std::endl;
    for(const auto& str:data.synth_sources){
        output << fmt::format(R"(prj_add_source {})", str) <<std::endl;
    }
    for(const auto& str:data.package_synth_sources){
        output << fmt::format(R"(prj_add_source {})", str) <<std::endl;
    }
    for(const auto& str:data.constraints_sources){
        output << fmt::format(R"(prj_add_source {})", str) <<std::endl;
    }
    output << R"(prj_set_impl_opt -impl "impl1" {top} {)"<<data.synth_tl<< "}" <<std::endl;
    auto language = detect_hdl_language();
    if(language == "vhdl"){
        output << R"(prj_set_impl_opt -impl "impl1" {VhdlStandard} {VHDL-2008})" <<std::endl;
    } else if(language == "sv"){
        output << R"(prj_set_impl_opt -impl "impl1" {VerilogStandard} {System Verilog})" <<std::endl;
    }

    if (!data.commons_dir.empty()){
        output << R"(prj_set_impl_opt -impl "impl1" {include path} {)";
        for (int i = 0; i < data.commons_dir.size(); i++) {
            output << base_dir + data.commons_dir[i];
            if (i != data.commons_dir.size() - 1) output << ";";
        }
        output << R"(})" <<std::endl;
    }

    if (!data.defines.empty()){
        // A Tcl list of key=value elements; braces keep quotes and spaces literal.
        output << R"(prj_set_impl_opt -impl "impl1" {VERILOG_DIRECTIVES} [list)";
        for (const auto &[name, value] : data.defines) {
            output << " {" << name << "=" << value << "}";
        }
        output << "]" <<std::endl;
    }

    std::set<std::string> sourced_scripts;
    for(const auto& scr:data.scripts){
        if(scr.name.empty() || scr.path.empty()) {
            continue;
        }
        if(scr.function_mode) {
            if(!sourced_scripts.contains(scr.path)) {
                output << "source " << scr.path << std::endl;
            }
            if(!scr.name.empty()) {
                output << scr.name;
                for(const auto &[var_name, val] : scr.variables) {
                    output << " " << val ;
                }
                output << std::endl;
            }
        } else {
            if(!sourced_scripts.contains(scr.path)) {
                output << "source " << scr.path << std::endl;
            }
        }
        sourced_scripts.insert(scr.path);
    }

    output << R"(prj_save)" <<std::endl;

}

std::string lattice_project_generator::detect_hdl_language() {
    for(const auto& str:data.synth_sources){
        if(std::filesystem::path(str).extension() == ".vhd" || std::filesystem::path(str).extension() == ".vhdl"){
            return "vhdl";
        }
    }
    for(const auto& str:data.package_synth_sources){
        if(std::filesystem::path(str).extension() == ".vhd" || std::filesystem::path(str).extension() == ".vhdl"){
            return "vhdl";
        }
    }
    return "sv";
}
