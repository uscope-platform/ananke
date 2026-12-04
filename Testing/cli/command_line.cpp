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

#include <gtest/gtest.h>

#include <string>

#include "cli/command_line.hpp"

namespace {
    void parse(const std::string &arguments) {
        ananke::CLI_opt opts;
        CLI::App app("test");
        define_command_line(app, opts, "test");
        app.parse(arguments);
    }
}

TEST(command_line, makefile_only_needs_a_backend) {
    EXPECT_THROW(parse("--makefile_only"), CLI::ValidationError);
    EXPECT_THROW(parse("--makefile_only --A"), CLI::ValidationError);
}

TEST(command_line, makefile_only_accepts_any_backend) {
    EXPECT_NO_THROW(parse("--makefile_only --X"));
    EXPECT_NO_THROW(parse("--makefile_only --L"));
    EXPECT_NO_THROW(parse("--V --makefile_only"));
}
