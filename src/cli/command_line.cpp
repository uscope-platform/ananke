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

#include "cli/command_line.hpp"

void define_command_line(CLI::App &app, ananke::CLI_opt &opts, const std::string &version) {

    app.set_version_flag("--version", version);

    app.add_option("-D,--depfile", opts.target, "Target Depfile")->check(CLI::ExistingFile);
    app.add_flag("--X",opts.generate_xilinx,"Generate Xilinx Makefile");
    app.add_flag("--A",opts.generate_app_definition,"Generate application definition file");
    app.add_flag("--P",opts.generate_periph_definition,"Generate Peripherals definition file");
    app.add_flag("--L",opts.generate_lattice,"Generate Lattice Makefile");
    app.add_flag("--V",opts.generate_verilator,"Generate Verilator simulation script");
    app.add_flag("--S",opts.synth_design,"synthetize design");
    app.add_flag("--k",opts.keep_makefile, "if set to true does not remove the makefile after use");
    app.add_option("--profile", opts.profile, "Select a tool profile to use");
    app.add_option("--new_app",opts.new_app_name, "Setup a new blank application");
    app.add_option("--lang",opts.new_app_lang, "Specify the language for the new app")->type_name("{sv,vhdl}");
    app.add_flag("--measure-runtime",opts.measure_runtime, "Measure the runtime of the current program invocation");
    app.add_flag("--no-cache",opts.no_cache, "Run the program without touching the repository cache");
    app.add_flag("--refresh-cache",opts.refresh_cache, "Refresh the repository cache and exit");
    app.add_flag("--clear-cache",opts.clear_cache, "Clear HDL cache");
    app.add_flag("--wait_profiler", opts.wait_profiler, "Wait for the profiler to be ready before executing");
    app.add_flag("--trace", opts.trace, "Enable extended internal state tracing");
    app.add_flag("--strict", opts.strict, "Reject non-compliant syntax instead of applying lenient workarounds");
    app.add_flag("--no-semantic-checks", opts.no_semantic_checks, "Skip LRM semantic rule checks (faster, for dependency-only runs)");
    app.add_option("--cache_dir", opts.cache_dir, "Specify a non-default repository cache file")->type_name("DIR");
    app.add_flag("--no_open", opts.no_open, "Do not open the generated project");
    app.add_flag("--makefile_only", opts.makefile_only, "Only generate the setup script and not the project");
    app.add_flag("--sim_script", opts.generate_sim_script, "Generate simulation script for the chosen platform");
    app.add_flag("--synth_script", opts.generate_synth_script, "Generate Synthesis script for the chosen platform");
    app.add_flag("--dump_ast", opts.dump_ast, "Dump AST to /tmp/ast.json");
    app.add_option("--parse",opts.parse_targets, "Specify a list of files to parse")->type_name("FILE");
    app.add_option("--parse-define",opts.parse_defines, "Macro defines for --parse (NAME or NAME=value, repeatable)");
    app.add_option("--parse-incdir",opts.parse_incdirs, "Include directories for --parse (repeatable)")->type_name("DIR");
    app.add_option("--parse-top",opts.parse_top, "Top module name for --parse elaboration mode");
    app.add_option("--parse-mode",opts.parse_mode, "Mode for --parse: preprocessing, parsing or elaboration")
        ->type_name("{preprocessing,parsing,elaboration}");
    app.add_flag("--bash-completion", opts.print_bash_completion, "Print the bash completion script and exit");

    app.callback([&opts]() {
        if (opts.makefile_only && !opts.generate_xilinx && !opts.generate_lattice && !opts.generate_verilator) {
            throw CLI::ValidationError("--makefile_only", "requires a backend to be selected: --X, --L or --V");
        }
    });
}
