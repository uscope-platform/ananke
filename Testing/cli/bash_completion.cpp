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

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>

#include "cli/bash_completion.hpp"
#include "cli/command_line.hpp"

namespace {

    std::string quote(const std::string &s) {
        std::string res = "'";
        for (char c : s) {
            if (c == '\'') res += "'\\''";
            else res += c;
        }
        return res + "'";
    }

    // Sources the completion script in a real bash, from inside dir, and returns
    // the candidates offered for the last of words.
    std::vector<std::string> complete(const std::string &script, const std::filesystem::path &dir,
                                      const std::vector<std::string> &words) {
        const auto driver = dir.parent_path() / (dir.filename().string() + ".sh");
        {
            std::ofstream ofs(driver);
            ofs << script << "\ncd " << quote(dir.string()) << " || exit 1\nCOMP_WORDS=(";
            for (const auto &w : words) ofs << quote(w) << " ";
            ofs << ")\nCOMP_CWORD=" << words.size() - 1 << "\n_ananke\n"
                << "for c in \"${COMPREPLY[@]}\"; do printf '%s\\n' \"$c\"; done\n";
        }

        const std::string command = "bash --norc --noprofile " + quote(driver.string());
        FILE *pipe = popen(command.c_str(), "r");
        if (pipe == nullptr) return {"<popen failed>"};
        std::string output;
        char buffer[256];
        while (fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
        if (pclose(pipe) != 0) return {"<bash failed>"};
        std::filesystem::remove(driver);

        std::vector<std::string> res;
        std::istringstream stream(output);
        for (std::string line; std::getline(stream, line);) {
            if (!line.empty()) res.push_back(line);
        }
        std::ranges::sort(res);
        return res;
    }

    class bash_completion : public ::testing::Test {
    protected:
        void SetUp() override {
            dir = std::filesystem::temp_directory_path() /
                  ("ananke_completion_" + std::to_string(getpid()));
            std::filesystem::remove_all(dir);
            std::filesystem::create_directories(dir / "rtl");
            std::ofstream(dir / "Depfile") << "{}";
            std::ofstream(dir / "with space.sv") << "";
            define_command_line(app, opts, "test");
            script = generate_bash_completion(app, "ananke");
        }

        void TearDown() override { std::filesystem::remove_all(dir); }

        std::vector<std::string> run(const std::vector<std::string> &words) {
            return complete(script, dir, words);
        }

        std::filesystem::path dir;
        CLI::App app{"test"};
        ananke::CLI_opt opts;
        std::string script;
    };

    using words = std::vector<std::string>;
    const words all_paths = {"Depfile", "rtl", "with space.sv"};
}

TEST_F(bash_completion, offers_every_option) {
    const auto offered = run({"ananke", "-"});
    size_t expected = 0;
    for (const auto *opt : std::as_const(app).get_options()) {
        for (const auto &name : opt->get_snames()) {
            EXPECT_TRUE(std::ranges::binary_search(offered, "-" + name)) << name;
            expected++;
        }
        for (const auto &name : opt->get_lnames()) {
            EXPECT_TRUE(std::ranges::binary_search(offered, "--" + name)) << name;
            expected++;
        }
    }
    EXPECT_EQ(offered.size(), expected);
}

TEST_F(bash_completion, filters_options_by_prefix) {
    EXPECT_EQ(run({"ananke", "--parse-"}),
              (words{"--parse-define", "--parse-incdir", "--parse-mode", "--parse-top"}));
}

TEST_F(bash_completion, completes_file_options) {
    EXPECT_EQ(run({"ananke", "-D", ""}), all_paths);
    EXPECT_EQ(run({"ananke", "--depfile", "Dep"}), words{"Depfile"});
    EXPECT_EQ(run({"ananke", "--parse", "wi"}), words{"with space.sv"});
}

TEST_F(bash_completion, completes_directory_options) {
    EXPECT_EQ(run({"ananke", "--cache_dir", ""}), words{"rtl"});
    EXPECT_EQ(run({"ananke", "--parse-incdir", ""}), words{"rtl"});
}

TEST_F(bash_completion, completes_fixed_values) {
    EXPECT_EQ(run({"ananke", "--lang", ""}), (words{"sv", "vhdl"}));
    EXPECT_EQ(run({"ananke", "--parse-mode", "p"}), (words{"parsing", "preprocessing"}));
}

TEST_F(bash_completion, completes_values_after_equals_sign) {
    EXPECT_EQ(run({"ananke", "--lang", "="}), (words{"sv", "vhdl"}));
    EXPECT_EQ(run({"ananke", "--lang", "=", "v"}), words{"vhdl"});
    EXPECT_EQ(run({"ananke", "--lang", "=", "sv", "--no-c"}), words{"--no-cache"});
}

TEST_F(bash_completion, leaves_free_text_values_alone) {
    EXPECT_TRUE(run({"ananke", "--profile", ""}).empty());
    EXPECT_TRUE(run({"ananke", "--new_app", "-"}).empty());
}

TEST_F(bash_completion, resumes_options_after_a_value) {
    EXPECT_EQ(run({"ananke", "--lang", "sv", "--tr"}), words{"--trace"});
    EXPECT_EQ(run({"ananke", "--trace", "--lang", ""}), (words{"sv", "vhdl"}));
}

TEST_F(bash_completion, keeps_completing_list_options) {
    EXPECT_EQ(run({"ananke", "--parse", "Depfile", ""}), all_paths);
    EXPECT_EQ(run({"ananke", "--parse", "Depfile", "--parse-t"}), words{"--parse-top"});
}

TEST_F(bash_completion, completes_subcommands) {
    CLI::App tree{"test"};
    std::string kind;
    tree.add_flag("--verbose");
    auto *build = tree.add_subcommand("build", "");
    build->add_option("--kind", kind)->check(CLI::IsMember({"fast", "full"}));
    tree.add_subcommand("clean", "");
    auto *group = build->add_option_group("hidden_group");
    group->add_flag("--grouped");
    script = generate_bash_completion(tree, "ananke");

    EXPECT_EQ(run({"ananke", ""}), (words{"build", "clean"}));
    EXPECT_EQ(run({"ananke", "--v"}), words{"--verbose"});
    EXPECT_EQ(run({"ananke", "build", "-"}), (words{"--grouped", "--help", "--kind", "-h"}));
    EXPECT_EQ(run({"ananke", "build", "--kind", ""}), (words{"fast", "full"}));
}
