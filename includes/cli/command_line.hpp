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

#ifndef ANANKE_COMMAND_LINE_HPP
#define ANANKE_COMMAND_LINE_HPP

#include <string>
#include <CLI/CLI.hpp>

#include "ananke.hpp"

// Declares every ananke command line option on app, bound to the fields of opts
// (which must outlive app).
//
// The shell completion is generated from these declarations: an option taking a
// path must have a FILE or DIR type name (CLI::ExistingFile and friends set it),
// one accepting a fixed set of values a "{a,b,...}" type name.
void define_command_line(CLI::App &app, ananke::CLI_opt &opts, const std::string &version);

#endif //ANANKE_COMMAND_LINE_HPP
