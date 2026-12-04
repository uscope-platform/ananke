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

#ifndef ANANKE_BASH_COMPLETION_HPP
#define ANANKE_BASH_COMPLETION_HPP

#include <string>
#include <CLI/CLI.hpp>

// Renders a self contained bash completion script for the options and
// subcommands declared on app, registered for the command called program.
// Option values are completed according to the option type name: FILE or PATH
// complete files, DIR directories, "{a,b,...}" the listed words; any other
// value is left to the user. Positional arguments are not completed.
std::string generate_bash_completion(const CLI::App &app, const std::string &program);

#endif //ANANKE_BASH_COMPLETION_HPP
