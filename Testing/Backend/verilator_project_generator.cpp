// Copyright 2026 Filippo Savi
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

#include <gtest/gtest.h>
#include "Backend/Verilator/verilator_project_generator.hpp"

static const std::string vpg_settings_path = "/tmp/test_verilator_settings_store";
static const std::string vpg_settings_file = vpg_settings_path + "/settings";

std::shared_ptr<settings_store> vpg_setup_settings(const std::string &tool_path = "/usr/bin/verilator") {
    std::filesystem::create_directories(vpg_settings_path);
    std::ofstream ofs(vpg_settings_file);
    ofs << R"({"verilator_path":")" << tool_path << R"(","profiles": {"test_profile": {"hdl_store":"/tmp/rb", "defines": ["FOO", "BAR=1"]}}})";
    ofs.flush();
    ofs.close();
    std::error_code ec;
    std::filesystem::resize_file(vpg_settings_file, std::filesystem::file_size(vpg_settings_file, ec), ec);
    return std::make_shared<settings_store>(false, vpg_settings_path, "test_profile");
}

void vpg_clean_settings() {
    std::filesystem::remove_all(vpg_settings_file);
    std::filesystem::remove_all(vpg_settings_path);
}

static project_data vpg_base_data() {
    project_data d;
    d.name = "test_proj";
    d.synth_sources = {"/test/synth/dut.sv"};
    d.package_synth_sources = {"/test/synth/pkg.sv"};
    d.sim_sources = {"/test/sim/tb_top.sv", "/test/sim/test_tb_top.cpp"};
    d.package_sim_sources = {"/test/sim/sim_pkg.sv"};
    d.tb_tl = "tb_top";
    d.synth_tl = "dut";
    d.commons_dir = {"/include"};
    d.repo_dir = "/tmp/tb";
    return d;
}

TEST(verilator_project_gen, harness_flow) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    // Xilinx-only helper and non-unit files must not reach the command line.
    d.synth_sources.insert("/test/synth/glbl.v");
    d.package_synth_sources.insert("/test/synth/header.vh");
    d.synth_sources.insert("/test/synth/rtl.vhd");
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_NE(script.find("--cc"), std::string::npos);
    EXPECT_NE(script.find("--exe"), std::string::npos);
    EXPECT_NE(script.find("test_tb_top.cpp"), std::string::npos);
    EXPECT_NE(script.find("--top-module"), std::string::npos);
    EXPECT_NE(script.find("tb_top"), std::string::npos);
    // Verilator predefines VERILATOR itself; passing it trips REDEFMACRO.
    EXPECT_EQ(script.find("+define+VERILATOR"), std::string::npos);
    EXPECT_NE(script.find("+define+FOO"), std::string::npos);
    EXPECT_NE(script.find("+define+BAR=1"), std::string::npos);
    EXPECT_NE(script.find("+incdir+/tmp/rb/include"), std::string::npos);
    EXPECT_NE(script.find("dut.sv"), std::string::npos);
    EXPECT_NE(script.find("-Wno-UNOPTFLAT"), std::string::npos);
    EXPECT_NE(script.find("V${TOP}.mk"), std::string::npos);
    EXPECT_EQ(script.find("glbl.v"), std::string::npos);
    EXPECT_EQ(script.find("header.vh"), std::string::npos);
    EXPECT_EQ(script.find("rtl.vhd"), std::string::npos);
    EXPECT_EQ(script.find("--binary"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, binary_fallback_without_harness) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_NE(script.find("--binary"), std::string::npos);
    EXPECT_NE(script.find("--timing"), std::string::npos);
    EXPECT_EQ(script.find("--exe"), std::string::npos);
    EXPECT_EQ(script.find("--cc"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, verilator_path_override) {
    {
        auto s_store = vpg_setup_settings("/opt/verilator/bin/verilator");
        verilator_project_generator gen(s_store);
        project_data d = vpg_base_data();
        gen.set_data(d);
        std::ostringstream out;
        gen.generate_sim_script(out);
        EXPECT_NE(out.str().find("/opt/verilator/bin/verilator"), std::string::npos);
        vpg_clean_settings();
    }
    {
        // No verilator_path configured: fall back to PATH resolution.
        std::filesystem::create_directories(vpg_settings_path);
        std::ofstream ofs(vpg_settings_file);
        ofs << R"({"profiles": {"test_profile": {"hdl_store":"/tmp/rb"}}})";
        ofs.flush();
        ofs.close();
        auto s_store = std::make_shared<settings_store>(false, vpg_settings_path, "test_profile");
        verilator_project_generator gen(s_store);
        project_data d = vpg_base_data();
        gen.set_data(d);
        std::ostringstream out;
        gen.generate_sim_script(out);
        EXPECT_NE(out.str().find("${VERILATOR:-\"verilator\"}"), std::string::npos);
        vpg_clean_settings();
    }
}

TEST(verilator_project_gen, write_makefile_emits_sim_script) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    gen.set_data(d);

    std::ostringstream mk, sim;
    gen.write_makefile(mk);
    gen.generate_sim_script(sim);
    EXPECT_EQ(mk.str(), sim.str());
    vpg_clean_settings();
}

TEST(verilator_project_gen, explicit_harness_from_depfile) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv", "/test/sim/ignored.cpp"};
    d.package_sim_sources = {};
    // Absolute entries verbatim, relative entries against the repo base.
    d.sim_harness = {"/test/sim/custom_main.cpp", "rel/other.cpp"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_NE(script.find("--cc"), std::string::npos);
    EXPECT_NE(script.find("--exe"), std::string::npos);
    EXPECT_NE(script.find("custom_main.cpp"), std::string::npos);
    EXPECT_NE(script.find("/tmp/rb/rel/other.cpp"), std::string::npos);
    // Explicit option is authoritative: closure .cpp stays out, no fallback.
    EXPECT_EQ(script.find("ignored.cpp"), std::string::npos);
    EXPECT_EQ(script.find("--binary"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, define_headers_first) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv"};
    d.package_sim_sources = {};
    d.sim_harness = {};
    d.header_units = {"/test/defs/common.vh", "/test/sim/auto.vh"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    auto pos_common = script.find("/test/defs/common.vh");
    auto pos_auto = script.find("auto.vh");
    auto pos_dut = script.find("dut.sv");
    EXPECT_NE(pos_common, std::string::npos);
    EXPECT_NE(pos_auto, std::string::npos);
    // Leading units precede all regular units, in flow-resolved order.
    EXPECT_LT(pos_common, pos_auto);
    EXPECT_LT(pos_auto, pos_dut);
    vpg_clean_settings();
}

TEST(verilator_project_gen, posix_source_safe_script) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    // POSIX-only: no bashisms, portable phase banners.
    EXPECT_EQ(script.find("echo -e"), std::string::npos);
    EXPECT_EQ(script.find("\nset -e\n"), std::string::npos);
    EXPECT_EQ(script.find("[["), std::string::npos);
    EXPECT_NE(script.find("printf '"), std::string::npos);
    // No global `set -e` (it leaks into sourcing shells); every fallible
    // command carries an inline source-safe guard instead.
    EXPECT_NE(script.find("return 1 2>/dev/null || exit 1"), std::string::npos);
    EXPECT_NE(script.find("mkdir -p \"$OBJ_DIR\" \"$RUN_DIR\" || { sim_err"), std::string::npos);
    EXPECT_NE(script.find("--Mdir \"$OBJ_DIR\" || { sim_err"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, explicit_sim_defines_override) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv"};
    d.package_sim_sources = {};
    d.sim_harness = {};
    // Explicit list wins over flow-resolved units entirely, and files that
    // are also closure units are emitted exactly once, leading.
    d.sim_defines = {"/test/defs/forced.vh", "/test/synth/dut.sv"};
    d.header_units = {"/test/sim/auto.vh"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    auto pos_forced = script.find("/test/defs/forced.vh");
    auto pos_dut = script.find("dut.sv");
    EXPECT_NE(pos_forced, std::string::npos);
    EXPECT_NE(pos_dut, std::string::npos);
    EXPECT_LT(pos_forced, pos_dut);
    EXPECT_EQ(script.find("auto.vh"), std::string::npos);
    // dut.sv appears exactly once despite being a synth unit too.
    size_t count = 0, at = 0;
    while ((at = script.find("dut.sv", at)) != std::string::npos) { ++count; ++at; }
    EXPECT_EQ(count, 1u);
    vpg_clean_settings();
}

static stored_macro_def vpg_def(const std::string &name, const std::string &value) {
    stored_macro_def d;
    d.name = name;
    d.is_function = false;
    d.value = value;
    return d;
}

TEST(verilator_project_gen, resolve_leading_units_from_macro_table) {
    // VeeR miniature: common_defines.vh defines RV_X plus TEC, which
    // pd_defines.vh also defines with a different body (genuine conflict).
    // veer_types.sv consumes RV_X, TEC, its own guard and a profile global.
    std::unordered_map<std::string, std::vector<stored_macro_def>> defs = {
        {"/repo/snapshots/common_defines.vh", {vpg_def("RV_X", "8"), vpg_def("TEC", "clockhdr")}},
        {"/repo/snapshots/pd_defines.vh", {vpg_def("TEC", "CKLNQD12")}},
        {"/repo/design/veer_types.sv", {vpg_def("VT_GUARD", "")}},
        {"/repo/tb/tb_top.sv", {}},
    };
    std::unordered_map<std::string, std::vector<std::string>> needs = {
        {"/repo/design/veer_types.sv", {"RV_X", "TEC", "VT_GUARD", "G"}},
        {"/repo/tb/tb_top.sv", {"RV_X"}},
    };
    std::unordered_map<std::string, std::vector<std::string>> includes = {
        {"/repo/tb/tb_top.sv", {"/repo/tb/dasm.svi"}},
    };
    std::set<std::string> closure = {"/repo/design/veer_types.sv", "/repo/tb/tb_top.sv"};
    std::set<std::string> profile = {"G"};

    auto leading = verilator_project_generator::resolve_leading_units(defs, needs, includes, closure, profile);

    // Only common_defines.vh: TEC is conflicted, the guard is self-satisfied,
    // the profile global needs no file.
    ASSERT_EQ(leading.size(), 1u);
    EXPECT_EQ(leading[0], "/repo/snapshots/common_defines.vh");
}

TEST(verilator_project_gen, resolve_leading_units_order_and_skips) {    std::unordered_map<std::string, std::vector<stored_macro_def>> defs = {
        {"/repo/defs/b.vh", {vpg_def("M_B", "1")}},
        {"/repo/defs/a.vh", {vpg_def("M_A", "2")}},
        {"/repo/defs/hdr.vh", {vpg_def("M_H", "3")}},
    };
    std::unordered_map<std::string, std::vector<std::string>> needs = {
        {"/repo/rtl/user.sv", {"M_B", "M_A", "M_H"}},
    };
    // hdr.vh is `included by the closure: +incdir covers it, no leading slot.
    // mod.vh is in the closure and never included: leads as a closure header.
    std::unordered_map<std::string, std::vector<std::string>> includes = {
        {"/repo/rtl/user.sv", {"/repo/defs/hdr.vh"}},
    };
    std::set<std::string> closure = {"/repo/rtl/user.sv", "/repo/rtl/mod.vh"};

    auto leading = verilator_project_generator::resolve_leading_units(
        defs, needs, includes, closure, {});

    ASSERT_EQ(leading.size(), 3u);
    EXPECT_EQ(leading[0], "/repo/defs/a.vh");
    EXPECT_EQ(leading[1], "/repo/defs/b.vh");
    EXPECT_EQ(leading[2], "/repo/rtl/mod.vh");
}

TEST(verilator_project_gen, extra_include_dirs_covers_includers) {
    // VeeR shape: tb_top.sv includes dasm.svi relatively; testbench/ must
    // end up on +incdir even though no auto-discovered edge points there.
    std::set<std::string> closure = {
        "/repo/design/veer.sv",
        "/repo/design/include/veer_types.sv",
        "/repo/testbench/tb_top.sv",
    };
    std::vector<std::string> existing = {"design/include", "/repo_snapshots"};
    auto extra = verilator_project_generator::extra_include_dirs("/repo", closure, existing);

    // design/include is already covered (both path conventions match);
    // design/ and testbench/ are added, sorted and deterministic.
    ASSERT_EQ(extra.size(), 2u);
    EXPECT_EQ(extra[0], "/design");
    EXPECT_EQ(extra[1], "/testbench");
}

TEST(verilator_project_gen, extra_include_dirs_skips_covered_and_outside) {    std::set<std::string> closure = {
        "/repo/design/a.sv",
        "/other/tree/b.sv",
        "/repo/top.sv",
    };
    // design/ already covered (both conventions); /other is outside the repo.
    auto extra = verilator_project_generator::extra_include_dirs(
        "/repo", closure, {"/design"});

    ASSERT_EQ(extra.size(), 1u);
    EXPECT_EQ(extra[0], "/");
}

TEST(verilator_project_gen, included_sources_not_positional) {
    // VeeR shape: tb_top.sv includes axi_lsu_dma_bridge.sv, which is also in
    // the closure (instantiated). Emitting both would be a fatal MODDUP under
    // Verilator's single compilation unit; the include compiles it once.
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv", "/test/sim/axi_lsu_dma_bridge.sv", "/test/sim/ahb_sif.sv"};
    d.package_sim_sources = {};
    d.sim_harness = {};
    d.included_sources = {"/test/sim/axi_lsu_dma_bridge.sv"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_EQ(script.find("axi_lsu_dma_bridge.sv"), std::string::npos);
    EXPECT_NE(script.find("tb_top.sv"), std::string::npos);
    EXPECT_NE(script.find("ahb_sif.sv"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, missing_data_stimulus_check_emitted) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv"};
    d.package_sim_sources = {};
    d.sim_harness = {};
    // AST-reported absent images (e.g. toolchain-generated program.hex).
    d.missing_data_files = {"program.hex", "mem/init.hex"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_NE(script.find("HEX"), std::string::npos);
    EXPECT_NE(script.find("$RUN_DIR/program.hex"), std::string::npos);
    EXPECT_NE(script.find("$RUN_DIR/mem/init.hex"), std::string::npos);
    EXPECT_NE(script.find("required stimulus 'program.hex'"), std::string::npos);
    EXPECT_NE(script.find("HEX=/path/to/image stages it as program.hex"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, unresolved_sim_libs_are_rejected_before_any_output) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.cmake_targets = {{"known", "/r/known"}, {"dup", "/r/one"}, {"dup", "/r/two"}};
    d.sim_libs = {"known", "missing", "dup"};
    try {
        gen.set_data(d);
        FAIL() << "set_data accepted unresolvable sim_libs";
    } catch (const std::runtime_error &e) {
        const std::string msg = e.what();
        EXPECT_NE(msg.find("CMake library target 'missing' not found"), std::string::npos);
        EXPECT_NE(msg.find("CMake library target 'dup' is declared in more than one place"), std::string::npos);
    }
    vpg_clean_settings();
}

TEST(verilator_project_gen, resolved_sim_libs_are_accepted) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.cmake_targets = {{"known", "/r/known"}};
    d.sim_libs = {"known"};
    EXPECT_NO_THROW(gen.set_data(d));
    d.sim_libs = {};
    EXPECT_NO_THROW(gen.set_data(d));
    vpg_clean_settings();
}

static project_data vpg_systemc_data() {
    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv"};
    d.package_sim_sources = {};
    d.sim_harness = {"/test/sim/test.cpp"};
    d.cmake_targets = {{"sctb", "/lib/systemc"}, {"helper", "/lib/systemc"}, {"other", "/lib/other"}};
    d.sim_libs = {"sctb", "helper", "other"};
    return d;
}

// Everything the script does after the stimulus staging, as written.
static std::string vpg_cmake_phases(const std::string &script) {
    const auto start = script.find("printf '\\n\\033[1;33m>>> PHASE 1: CMAKE CONFIGURE");
    return start == std::string::npos ? std::string() : script.substr(start);
}

TEST(verilator_project_gen, systemc_flow_uses_cmake) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);
    gen.set_data(vpg_systemc_data());

    std::ostringstream out;
    gen.generate_sim_script(out);

    const std::string expected = R"EXPECTED(printf '\n\033[1;33m>>> PHASE 1: CMAKE CONFIGURE <<<\033[0m\n'
CMAKE=${CMAKE:-cmake}
SYSTEMC_PREFIX="${SYSTEMC_HOME:-"$(brew --prefix systemc 2>/dev/null || true)"}"
CMAKE_DIR="$OBJ_DIR/cmake"
mkdir -p "$CMAKE_DIR" || { sim_err "cannot create the CMake project directory"; return 1 2>/dev/null || exit 1; }
cat > "$CMAKE_DIR/CMakeLists.txt" <<'ANANKE_CMAKE_EOF'
# Generated by ananke --V for project test_proj
cmake_minimum_required(VERSION 3.20)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
project(ananke_sim CXX)
find_package(verilator REQUIRED)
add_subdirectory("/lib/systemc" "lib_1" EXCLUDE_FROM_ALL)
add_subdirectory("/lib/other" "lib_2" EXCLUDE_FROM_ALL)
add_executable(sim
    "/test/sim/test.cpp")
target_link_libraries(sim PRIVATE sctb helper other)
verilate(sim SYSTEMC
    PREFIX Vtb_top
    TOP_MODULE tb_top
    SOURCES
        "/test/synth/pkg.sv"
        "/test/synth/dut.sv"
        "/test/sim/tb_top.sv"
    INCLUDE_DIRS
        "/tmp/rb/include"
    VERILATOR_ARGS
        --no-timing
        --autoflush
        "-Wno-UNOPTFLAT"
        "+define+BAR=1"
        "+define+FOO")
ANANKE_CMAKE_EOF
"$CMAKE" -S "$CMAKE_DIR" -B "$OBJ_DIR/build" ${SYSTEMC_PREFIX:+-DCMAKE_PREFIX_PATH="$SYSTEMC_PREFIX"} || { sim_err "CMake configure failed"; return 1 2>/dev/null || exit 1; }

printf '\n\033[1;33m>>> PHASE 2: BUILD <<<\033[0m\n'
NPROC="${NPROC:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)}"
"$CMAKE" --build "$OBJ_DIR/build" --parallel "$NPROC" || { sim_err "model build failed"; return 1 2>/dev/null || exit 1; }

printf '\n\033[1;33m>>> PHASE 3: RUN <<<\033[0m\n'
cp "$OBJ_DIR/build/sim" "$RUN_DIR/" || { sim_err "cannot stage model binary"; return 1 2>/dev/null || exit 1; }
( cd "$RUN_DIR" && "./sim" "$@" ) || { sim_err "simulation run failed"; return 1 2>/dev/null || exit 1; }
)EXPECTED";

    EXPECT_EQ(vpg_cmake_phases(out.str()), expected);
    vpg_clean_settings();
}

TEST(verilator_project_gen, systemc_flow_passes_the_verilator_section) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);
    project_data d = vpg_systemc_data();
    d.verilator.cflags = {"-std=c++14", "-O2", "-DFOO"};
    d.verilator.waivers = {"WIDTH"};
    d.verilator.autoflush = true;
    d.verilator.extra_args = {"-Wno-fatal"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();
    EXPECT_NE(script.find("--autoflush"), std::string::npos);
    EXPECT_NE(script.find("-CFLAGS \"-O2 -DFOO\""), std::string::npos);
    EXPECT_EQ(script.find("-std="), std::string::npos);
    EXPECT_NE(script.find("\"-Wno-WIDTH\""), std::string::npos);
    EXPECT_NE(script.find("\"-Wno-fatal\""), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, systemc_flow_finds_systemc_through_settings_or_the_environment) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);
    gen.set_data(vpg_systemc_data());
    std::ostringstream out;
    gen.generate_sim_script(out);
    // no configured tool: SYSTEMC_HOME, then Homebrew
    EXPECT_NE(out.str().find("SYSTEMC_PREFIX=\"${SYSTEMC_HOME:-\"$(brew --prefix systemc"), std::string::npos);
    EXPECT_NE(out.str().find("-DCMAKE_PREFIX_PATH="), std::string::npos);
    vpg_clean_settings();

    std::filesystem::create_directories(vpg_settings_path);
    std::ofstream ofs(vpg_settings_file);
    ofs << R"({"verilator_path":"/usr/bin/verilator","systemc_path":"/opt/sc","profiles": {"test_profile": {"hdl_store":"/tmp/rb"}}})";
    ofs.close();
    auto configured = std::make_shared<settings_store>(false, vpg_settings_path, "test_profile");
    verilator_project_generator gen2(configured);
    gen2.set_data(vpg_systemc_data());
    std::ostringstream out2;
    gen2.generate_sim_script(out2);
    ASSERT_TRUE(configured->has_tool("systemc"));
    EXPECT_NE(out2.str().find("SYSTEMC_PREFIX=\"${SYSTEMC_HOME:-\"/opt/sc\"}\""), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, sim_libs_need_a_harness) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);
    project_data d = vpg_systemc_data();
    d.sim_harness = {};
    d.sim_sources = {"/test/sim/tb_top.sv"};
    EXPECT_THROW(gen.set_data(d), std::runtime_error);
    vpg_clean_settings();
}

TEST(verilator_project_gen, no_sim_libs_keeps_the_verilator_flow) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);
    project_data d = vpg_systemc_data();
    d.sim_libs = {};
    gen.set_data(d);
    std::ostringstream out;
    gen.generate_sim_script(out);
    EXPECT_NE(out.str().find("PHASE 1: VERILATE"), std::string::npos);
    EXPECT_NE(out.str().find("make -j"), std::string::npos);
    EXPECT_EQ(out.str().find("CMakeLists.txt"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, custom_tool_options) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.sim_sources = {"/test/sim/tb_top.sv"};
    d.package_sim_sources = {};
    d.sim_harness = {};
    d.verilator.cflags = {"-std=c++17", "-O2"};
    d.verilator.waivers = {};
    d.verilator.make_args = {};
    d.verilator.autoflush = false;
    d.verilator.extra_args = {"--x-initial", "fast"};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_NE(script.find("-CFLAGS \"-std=c++17 -O2\""), std::string::npos);
    EXPECT_EQ(script.find("-Wno-"), std::string::npos);
    EXPECT_EQ(script.find("--autoflush"), std::string::npos);
    EXPECT_NE(script.find("\"--x-initial\""), std::string::npos);
    EXPECT_NE(script.find("\"fast\""), std::string::npos);
    EXPECT_EQ(script.find("OPT_FAST"), std::string::npos);
    vpg_clean_settings();
}

TEST(verilator_project_gen, depfile_defines_override_profile) {
    auto s_store = vpg_setup_settings();
    verilator_project_generator gen(s_store);

    project_data d = vpg_base_data();
    d.defines = {{"BAR", "2"}, {"FP_STYLE", "\"RTL\""}};
    gen.set_data(d);

    std::ostringstream out;
    gen.generate_sim_script(out);
    auto script = out.str();

    EXPECT_NE(script.find("+define+FOO"), std::string::npos);
    EXPECT_NE(script.find("+define+BAR=2"), std::string::npos);
    EXPECT_EQ(script.find("+define+BAR=1"), std::string::npos);
    // The quotes of a string macro are escaped for the shell.
    EXPECT_NE(script.find(R"("+define+FP_STYLE=\"RTL\"")"), std::string::npos);
    vpg_clean_settings();
}
