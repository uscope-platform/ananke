// Copyright 2021 University of Nottingham Ningbo China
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

#include <iostream>

#include "main.hpp"
#include "cli/bash_completion.hpp"
#include "cli/command_line.hpp"
#include "crash_context.hpp"
#include "version.hpp"

struct MainProfiler {
    MainProfiler() { LOG_TIMEPOINT("Application Start"); }
    ~MainProfiler() { LOG_TIMEPOINT("Application end"); }
};

int main(int argc, char *argv[]){

    install_crash_handler();

    // Command line interface

    ananke::CLI_opt opts;

    CLI::App app("Ananke FPGA build system version 2.0");

    define_command_line(app, opts, ANANKE_COMMIT_ID);

    CLI11_PARSE(app, argc, argv);

    // Handled before the engine is built: it must not touch settings or cache.
    if (opts.print_bash_completion) {
        std::cout << generate_bash_completion(app, "ananke");
        return 0;
    }

    MainProfiler profiler;

    try {
        ananke engine(opts);
        if (auto rc = engine.clear_cache()) return *rc;
        if (auto rc = engine.generate_new_app()) return *rc;
        auto parsing_result = engine.directed_parsing();
        if (!opts.parse_targets.empty()) {
            // Stateless single-shot check (sv-tests adapter): report the
            // parse result directly without repository walk or Depfile flow.
            if (!parsing_result) return parsing_result.error();
            return 0;
        }

        if (auto rc = engine.load_data_cache()) return *rc;
        LOG_TIMEPOINT("Cache loaded");
        if (auto rc = engine.build_flow()) return *rc;
    } catch (const std::exception &e) {
        std::cerr << "\nFATAL: " << e.what() << std::endl;
        if (!crash_ctx.entity.empty()) {
            std::cerr << "While processing: " << crash_ctx.entity;
            if (!crash_ctx.file.empty()) std::cerr << " (" << crash_ctx.file << ")";
            if (!crash_ctx.parameter.empty()) std::cerr << " parameter: " << crash_ctx.parameter;
            std::cerr << std::endl;
        }
        return 1;
    } catch (...) {
        std::cerr << "\nFATAL: unknown exception" << std::endl;
        if (!crash_ctx.entity.empty()) {
            std::cerr << "While processing: " << crash_ctx.entity;
            if (!crash_ctx.file.empty()) std::cerr << " (" << crash_ctx.file << ")";
            if (!crash_ctx.parameter.empty()) std::cerr << " parameter: " << crash_ctx.parameter;
            std::cerr << std::endl;
        }
        return 1;
    }

    return 0;
}