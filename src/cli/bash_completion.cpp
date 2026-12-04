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

#include "cli/bash_completion.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace {

    struct value_hint {
        std::string kind = "text";
        std::string choices;
    };

    // Case statement bodies of the generated lookup functions
    struct completion_tables {
        std::ostringstream commands;
        std::ostringstream options;
        std::ostringstream subcommands;
    };

    std::string shell_quote(const std::string &s) {
        std::string res = "'";
        for (char c : s) {
            if (c == '\'') res += "'\\''";
            else res += c;
        }
        return res + "'";
    }

    value_hint get_value_hint(const CLI::Option &opt) {
        // The type name is a ':' separated list made of the declared name
        // followed by the description of each validator
        const std::string type = opt.get_type_name();

        if (auto open = type.find('{'); open != std::string::npos) {
            if (auto close = type.find('}', open); close != std::string::npos) {
                std::string choices = type.substr(open + 1, close - open - 1);
                std::ranges::replace(choices, ',', ' ');
                return {"choice", choices};
            }
        }

        std::istringstream stream(type);
        std::string token;
        while (std::getline(stream, token, ':')) {
            if (token.starts_with("DIR")) return {"dir", ""};
            if (token.starts_with("FILE") || token.starts_with("PATH")) return {"file", ""};
        }
        return {};
    }

    // Option groups are nameless subcommands whose content belongs to the parent
    void collect_command(const CLI::App &app, std::vector<const CLI::Option *> &options,
                         std::vector<const CLI::App *> &subcommands) {
        for (const auto *opt : app.get_options()) {
            if (!opt->get_positional() || opt->nonpositional()) options.push_back(opt);
        }
        for (const auto *sub : app.get_subcommands([](const CLI::App *) { return true; })) {
            if (!sub->get_name().empty()) {
                subcommands.push_back(sub);
                continue;
            }
            const auto first = options.size();
            collect_command(*sub, options, subcommands);
            // the group's own --help would be listed twice
            options.erase(std::remove(options.begin() + first, options.end(), sub->get_help_ptr()), options.end());
        }
    }

    void add_command(const CLI::App &app, const std::string &path, completion_tables &tables) {
        std::vector<const CLI::Option *> options;
        std::vector<const CLI::App *> subcommands;
        collect_command(app, options, subcommands);

        std::string option_words;
        for (const auto *opt : options) {
            std::vector<std::string> names;
            for (const auto &n : opt->get_snames()) names.push_back("-" + n);
            for (const auto &n : opt->get_lnames()) names.push_back("--" + n);
            if (names.empty()) continue;

            std::string pattern;
            for (const auto &name : names) {
                option_words += (option_words.empty() ? "" : " ") + name;
                pattern += (pattern.empty() ? "" : "|") + shell_quote(path + ":" + name);
            }

            // Flags take no value, so they need no entry in the value table
            if (opt->get_items_expected_max() == 0) continue;
            const auto hint = get_value_hint(*opt);
            tables.options << "        " << pattern << ")\n"
                           << "            kind=" << hint.kind
                           << " multi=" << (opt->get_items_expected_max() > 1 ? 1 : 0)
                           << " choices=" << shell_quote(hint.choices) << " ;;\n";
        }

        std::string subcommand_words;
        for (const auto *sub : subcommands) {
            std::vector<std::string> names = {sub->get_name()};
            names.insert(names.end(), sub->get_aliases().begin(), sub->get_aliases().end());

            const std::string sub_path = path + "/" + sub->get_name();
            std::string pattern;
            for (const auto &name : names) {
                subcommand_words += (subcommand_words.empty() ? "" : " ") + name;
                pattern += (pattern.empty() ? "" : "|") + shell_quote(path + ":" + name);
            }
            tables.subcommands << "        " << pattern << ") cmd=" << shell_quote(sub_path) << " ;;\n";
            add_command(*sub, sub_path, tables);
        }

        tables.commands << "        " << shell_quote(path) << ")\n"
                        << "            option_words=" << shell_quote(option_words) << "\n"
                        << "            subcommand_words=" << shell_quote(subcommand_words) << " ;;\n";
    }

    // Walks the words before the cursor to find the active (sub)command and the
    // option still expecting a value, then completes the word under the cursor.
    // @F@ is replaced with the function name, @P@ with the program name.
    constexpr const char *completion_driver = R"BASH(
@F@() {
    local cur=${COMP_WORDS[COMP_CWORD]}
    local cmd=@P@ word i
    local pending=0 received=0 options_ended=0
    local kind multi choices option_words subcommand_words
    local value_kind='' value_multi=0 value_choices=''
    COMPREPLY=()

    for ((i = 1; i < COMP_CWORD; i++)); do
        word=${COMP_WORDS[i]}
        # bash splits --option=value into three words
        [[ $word == '=' ]] && continue
        if ((pending && !received)); then
            received=1
            ((value_multi)) || pending=0
        elif [[ $word == '--' ]]; then
            pending=0 options_ended=1
        elif ((!options_ended)) && [[ $word == -?* ]]; then
            pending=0 received=0
            if @F@_option "$cmd" "$word"; then
                pending=1 value_kind=$kind value_multi=$multi value_choices=$choices
            fi
        elif @F@_subcommand "$word"; then
            pending=0
        elif ((pending)); then
            received=1
        fi
    done

    [[ $cur == '=' ]] && cur=''

    if ((pending && received)) && [[ $cur == -* ]]; then
        pending=0
    fi

    if ((pending)); then
        case $value_kind in
            file) @F@_paths -f "$cur" ;;
            dir) @F@_paths -d "$cur" ;;
            choice) @F@_words "$value_choices" "$cur" ;;
        esac
    elif ((options_ended)); then
        @F@_paths -f "$cur"
    else
        @F@_command "$cmd"
        if [[ $cur == -* || -z $subcommand_words ]]; then
            @F@_words "$option_words" "$cur"
        else
            @F@_words "$subcommand_words" "$cur"
        fi
    fi
}

@F@_words() {
    local match
    while IFS= read -r match; do
        COMPREPLY+=("$match")
    done < <(compgen -W "$1" -- "$2")
}

@F@_paths() {
    local match
    while IFS= read -r match; do
        COMPREPLY+=("$match")
    done < <(compgen "$1" -- "$2")
    # let readline quote the names and append / to directories
    compopt -o filenames 2>/dev/null
}

complete -F @F@ @P@
)BASH";

    std::string replace_all(std::string text, const std::string &from, const std::string &to) {
        for (auto pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos + to.size())) {
            text.replace(pos, from.size(), to);
        }
        return text;
    }
}

std::string generate_bash_completion(const CLI::App &app, const std::string &program) {
    std::string function = "_" + program;
    std::ranges::replace_if(function, [](unsigned char c) { return !std::isalnum(c); }, '_');

    completion_tables tables;
    add_command(app, program, tables);

    std::ostringstream script;
    script << "# bash completion for " << program << "\n"
           << "# Generated by `" << program << " --bash-completion`, do not edit.\n\n"
           << "# Describes the value taken by option $2 of command $1, fails for flags\n"
           << function << "_option() {\n"
           << "    case \"$1:$2\" in\n"
           << tables.options.str()
           << "        *) return 1 ;;\n"
           << "    esac\n"
           << "}\n\n"
           << "# Enters subcommand $1 of the current command, fails if there is none\n"
           << function << "_subcommand() {\n"
           << "    case \"$cmd:$1\" in\n"
           << tables.subcommands.str()
           << "        *) return 1 ;;\n"
           << "    esac\n"
           << "}\n\n"
           << "# Lists the options and subcommands of command $1\n"
           << function << "_command() {\n"
           << "    case \"$1\" in\n"
           << tables.commands.str()
           << "    esac\n"
           << "}\n"
           << replace_all(replace_all(completion_driver, "@F@", function), "@P@", program);
    return script.str();
}
