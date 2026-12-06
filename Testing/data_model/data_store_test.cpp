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

#include <gtest/gtest.h>

#include "data_model/data_store.hpp"
#include "data_model/HDL/types/HDL_external_type.hpp"
#include "data_model/HDL/types/HDL_simple_type.hpp"
#include "data_model/HDL/types/HDL_struct_type.hpp"
#include "data_model/HDL/types/HDL_union_type.hpp"
#include "data_model/HDL/types/HDL_enum_type.hpp"
#include "data_model/HDL/parameters/components/token/Type_ref.hpp"
#include "data_model/HDL/parameters/components/token/LoopVar_token.hpp"
#include "data_model/HDL/parameters/HDL_parameter.hpp"
#include "data_model/HDL/parameters/HDL_value_parameter.hpp"
#include "data_model/HDL/parameters/common/qualified_identifier.hpp"
#include "data_model/HDL/statement/hdl_function_statement.hpp"
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>


TEST( data_store_test , evict_constr) {

    auto *store_1 = new data_store(true, "/tmp/test_data_store");
    Constraints test_constr("test");

    store_1->store_file({"/test/constraint/file", "hash", {test_constr}});
    store_1->evict_file("/test/constraint/file");
    std::string n = "test";
    auto test_item = store_1->get_constraint(n);

    delete store_1;
    EXPECT_FALSE(test_item);

}


TEST( data_store_test , evict_script) {

    auto *store_1 = new data_store(true, "/tmp/test_data_store");
    script_specs s;
    s.name = "test";
    s.type = "py";
    Script test_scr(s);

    store_1->store_file({"/test/script", "", {test_scr}});
    store_1->evict_file("/test/script");
    std::string n = "test";
    auto test_item = store_1->get_script(n);
    delete store_1;
    EXPECT_FALSE(test_item);

}


TEST( data_store_test , evict_data_file) {

    auto *store_1 = new data_store(true, "/tmp/test_data_store");
    DataFile test_df("test","/data/file/path");

    store_1->store_file({"/data/file/path", "hash", {test_df}});
    store_1->evict_file("/data/file/path");
    std::string n = "test";
    auto test_item = store_1->get_data_file(n);

    delete store_1;
    ASSERT_FALSE(test_item);

}


TEST( data_store_test , evict_hdl_entity) {

    auto *store_1 = new data_store(true, "/tmp/test_data_store");
    auto test_entity = std::make_shared<hdl_resource_statement>();
    test_entity->set_name("test");
    test_entity->set_line_n(15);
    hdl_file f;
    f.set_content({test_entity});
    store_1->store_file({"/test/path", "test_hash", f});
    store_1->evict_file("/test/path");
    std::string n = "test";
    auto  test_item = store_1->get_HDL_resource(n);

    delete store_1;
    ASSERT_FALSE(test_item.has_value());

}


TEST( data_store_test , ser_des_data_File) {


    DataFile data_out("test", "/test/path");

    std::stringstream os;
    {
        cereal::BinaryOutputArchive archive_out(os);
        archive_out(data_out);
    }

    std::string json_str = os.str();
    std::stringstream is(json_str);
    DataFile data_in;
    cereal::BinaryInputArchive archive_in(is);
    archive_in(data_in);
    ASSERT_EQ(data_out, data_in);

}





TEST( data_store_test , store_resource_vect) {

    auto *store = new data_store(true, "/tmp/test_data_store");
    auto test_res_1 = std::make_shared<hdl_resource_statement>();
    auto test_res_2 = std::make_shared<hdl_resource_statement>();
    test_res_1->set_name("test_1");
    test_res_2->set_name("test_2");
    hdl_file f;
    f.set_content({test_res_1,test_res_2});
    store->store_file({
        "/bin/sh",
        "test_hash",
        f
    });
    std::string name = "test_1";
    auto test_result_1 = store->get_HDL_resource(name);
    ASSERT_TRUE(test_result_1.has_value());
    name = "test_2";
    auto test_result_2 = store->get_HDL_resource(name);
    ASSERT_TRUE(test_result_2.has_value());

    store->evict_file("/bin/sh");

    delete store;
    ASSERT_EQ(test_res_1, test_result_1.value());
    ASSERT_EQ(test_res_2, test_result_2.value());
}

TEST( data_store_test , store_hdl_vect) {

    auto *store = new data_store(true, "/tmp/test_data_store");
    auto test_file_1 = std::make_shared<hdl_resource_statement>();
    auto test_file_2 = std::make_shared<hdl_resource_statement>();
    test_file_1->set_name("test_1");
    test_file_2->set_name("test_2");
    hdl_file f;
    f.set_content({test_file_1, test_file_2});
    store->store_file({
       "/bin/sh",
       "test_hash",
       f
    });
    std::string name = "test_1";
    auto test_result_1 = store->get_HDL_resource(name);
    ASSERT_TRUE(test_result_1.has_value());
    name = "test_2";
    auto test_result_2 = store->get_HDL_resource(name);
    ASSERT_TRUE(test_result_1.has_value());

    store->evict_file("/bin/sh");

    delete store;
    ASSERT_EQ(test_file_1, test_result_1);
    ASSERT_EQ(test_file_2, test_result_2);
}


TEST( data_store_test , constr_clean_up) {

    auto *store_1 = new data_store(true, "/tmp/test_data_store");
    Constraints test_constr("test");
    test_constr.set_path("/test");
    store_1->store_file({"/test/constraint/file", "hash", {test_constr}});
    delete store_1;
    auto *store_2 = new data_store(true, "/tmp/test_data_store");
    std::string name = "test";
    auto result = store_2->get_constraint(name);
    ASSERT_FALSE(result);
    store_2->evict_file("/test");
    delete store_2;

}


TEST( data_store_test , data_file_clean_up) {

    auto *store_1 = new data_store(true,"/tmp/test_data_store");
    DataFile test_df("test","/data/file/path");
    store_1->store_file({"/data/file/path", "hash", {test_df}});
    delete store_1;
    auto *store_2 = new data_store(true,"/tmp/test_data_store");
    std::string name = "test";
    auto result = store_2->get_script(name);
    ASSERT_FALSE(result);
    delete store_2;

}

TEST( data_store_test , script_clean_up) {

    auto *store_1 = new data_store(true, "/tmp/test_data_store");
    script_specs s;
    s.name = "test";
    s.type = "py";
    Script test_scr(s);
    test_scr.set_path("/test");
    store_1->store_file({"/test", "hash", {test_scr}});
    delete store_1;
    auto *store_2 = new data_store(true,"/tmp/test_data_store");
    std::string name = "test";
    auto result = store_2->get_script(name);
    ASSERT_FALSE(result);
    store_2->evict_file("/test");
    delete store_2;

}

TEST( data_store_test , resource_clean_up) {

    auto *store_1 = new data_store(true,"/tmp/test_data_store");

    auto test_entity = std::make_shared<hdl_resource_statement>();
    test_entity->set_name("test");
    test_entity->set_line_n(15);
    hdl_file f;
    f.set_content({test_entity});
    store_1->store_file({"/test", "hash", f});
    delete store_1;
    auto *store_2 = new data_store(true,"/tmp/test_data_store");
    std::string name = "test";
    auto result = store_2->get_HDL_resource(name);
    ASSERT_FALSE(result.has_value());
    store_2->evict_file("/test");
    delete store_2;

}


TEST( data_store_test , polymorphic_types_round_trip ) {
    // Every polymorphic subtype of hdl_type and Expression_base must be
    // registered with cereal (CEREAL_REGISTER_TYPE + the polymorphic relation,
    // with the binary archive header included in the same TU), otherwise saving
    // the cache throws "unregistered polymorphic type". Round-trip each through
    // the same BinaryOutputArchive/InputArchive pair the cache uses.
    auto round_trip_hdl_type = [](std::shared_ptr<hdl_type> out) {
        std::stringstream ss;
        {
            cereal::BinaryOutputArchive archive_out(ss);
            archive_out(out);
        }
        std::stringstream is(ss.str());
        std::shared_ptr<hdl_type> in;
        {
            cereal::BinaryInputArchive archive_in(is);
            archive_in(in);
        }
        return in;
    };

    EXPECT_TRUE(round_trip_hdl_type(std::make_shared<HDL_simple_type>())->is<HDL_simple_type>());
    EXPECT_TRUE(round_trip_hdl_type(std::make_shared<HDL_struct_type>())->is<HDL_struct_type>());
    EXPECT_TRUE(round_trip_hdl_type(std::make_shared<HDL_union_type>())->is<HDL_union_type>());
    EXPECT_TRUE(round_trip_hdl_type(std::make_shared<HDL_enum_type>())->is<HDL_enum_type>());
    EXPECT_TRUE(round_trip_hdl_type(std::make_shared<HDL_external_type>(qualified_identifier("foo")))->is<HDL_external_type>());

    // Type_ref is a polymorphic Expression_base subclass.
    std::shared_ptr<Expression_base> tr_out = std::make_shared<Type_ref>(qualified_identifier("foo"));
    std::stringstream ss;
    {
        cereal::BinaryOutputArchive archive_out(ss);
        archive_out(tr_out);
    }
    std::stringstream is(ss.str());
    std::shared_ptr<Expression_base> tr_in;
    {
        cereal::BinaryInputArchive archive_in(is);
        archive_in(tr_in);
    }
    ASSERT_TRUE(tr_in != nullptr);
    EXPECT_TRUE(tr_in->is<Type_ref>());

    // LoopVar_token is a polymorphic Expression_base subclass.
    std::shared_ptr<Expression_base> lv_out = std::make_shared<LoopVar_token>("g");
    std::stringstream lss;
    {
        cereal::BinaryOutputArchive archive_out(lss);
        archive_out(lv_out);
    }
    std::stringstream lis(lss.str());
    std::shared_ptr<Expression_base> lv_in;
    {
        cereal::BinaryInputArchive archive_in(lis);
        archive_in(lv_in);
    }
    ASSERT_TRUE(lv_in != nullptr);
    EXPECT_TRUE(lv_in->is<LoopVar_token>());
    EXPECT_FALSE(lv_in->is<Identifier_token>());
    EXPECT_TRUE(lv_in->as<LoopVar_token>().get_dependencies().loop_vars.contains(qualified_identifier("g")));
}

TEST( data_store_test , corrupted_cache_recovery ) {
    std::filesystem::create_directories("/tmp/ananke_ds_corrupt");
    {
        std::ofstream ofs("/tmp/ananke_ds_corrupt/unified_cache", std::ios::binary);
        ofs << "\x01\x02\x03 garbage not cereal data";
    }
    // Should not throw, should start with an empty cache.
    data_store ds(false, "/tmp/ananke_ds_corrupt");
    EXPECT_FALSE(ds.contains("anything"));
    std::filesystem::remove_all("/tmp/ananke_ds_corrupt");
}

TEST( data_store_test , persistent_cache_schema_round_trip ) {
    auto dir = "/tmp/ananke_ds_schema";
    std::filesystem::create_directories(dir);
    std::string stored_path = dir + std::string("/schema_test.sv");
    {
        std::ofstream ofs(stored_path);
        ofs << "// test";
    }

    {
        data_store store(false, dir);
        auto test_res = std::make_shared<hdl_resource_statement>();
        test_res->set_name("schema_test");
        hdl_file f;
        f.set_content({test_res});
        store.store_file({stored_path, "test_hash", f});
    } // destructor persists the cache stamped with the current schema hash

    {
        data_store store(false, dir);
        EXPECT_TRUE(store.contains(stored_path));
        auto res = store.get_HDL_resource("schema_test");
        ASSERT_TRUE(res.has_value());
        EXPECT_EQ(res.value()->getName(), "schema_test");
    }

    std::filesystem::remove_all(dir);
}

TEST( data_store_test , persistent_cache_schema_mismatch_discarded ) {
    auto dir = "/tmp/ananke_ds_schema_mismatch";
    std::filesystem::create_directories(dir);

    // Cache written with a stale schema fingerprint must be discarded on load.
    std::unordered_map<std::string, data_store::cached_item> bogus_cache;
    {
        std::ofstream ofs(dir + std::string("/unified_cache"), std::ios::binary);
        cereal::BinaryOutputArchive oa(ofs);
        oa(std::string("stale_schema_fingerprint"), bogus_cache);
    }

    data_store store(false, dir);
    EXPECT_FALSE(store.contains("anything"));

    std::filesystem::remove_all(dir);
}

TEST( data_store_test , duplicate_resource_name_lists_all) {
    // Two files contributing a same-named resource: the enumerating lookup
    // must surface both, while the single-pick lookup still resolves.
    // (The single pick warns; log output is not asserted here.)
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto dup_a = std::make_shared<hdl_resource_statement>();
    dup_a->set_name("dup");
    auto dup_b = std::make_shared<hdl_resource_statement>();
    dup_b->set_name("dup");
    hdl_file fa;
    fa.set_content({dup_a});
    hdl_file fb;
    fb.set_content({dup_b});
    store->store_file({"/path/one", "hash_one", fa});
    store->store_file({"/path/two", "hash_two", fb});

    auto all = store->get_all_HDL_resources("dup");
    ASSERT_EQ(all.size(), 2);

    auto single = store->get_HDL_resource("dup");
    ASSERT_TRUE(single.has_value());
    EXPECT_EQ(single.value()->getName(), "dup");

    auto missing = store->get_all_HDL_resources("nope");
    EXPECT_TRUE(missing.empty());
    EXPECT_FALSE(store->get_HDL_resource("nope").has_value());

    delete store;
}

TEST( data_store_test , duplicate_resource_deconfliction) {
    // With two same-named resources, the deconfliction map selects by
    // source path; a stale entry falls back to first-match; no entry keeps
    // the old first-match behavior.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto dup_a = std::make_shared<hdl_resource_statement>();
    dup_a->set_name("dup");
    auto dup_b = std::make_shared<hdl_resource_statement>();
    dup_b->set_name("dup");
    hdl_file fa;
    fa.set_content({dup_a});
    hdl_file fb;
    fb.set_content({dup_b});
    store->store_file({"/path/one", "hash_one", fa});
    store->store_file({"/path/two", "hash_two", fb});

    store->set_deconfliction({{"dup", "/path/two"}});
    auto picked = store->get_HDL_resource("dup");
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(picked.value(), dup_b);

    store->set_deconfliction({{"dup", "two"}});
    picked = store->get_HDL_resource("dup");
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(picked.value(), dup_b);

    store->set_deconfliction({{"dup", "/nowhere/nothing.sv"}});
    picked = store->get_HDL_resource("dup");
    ASSERT_TRUE(picked.has_value());

    store->set_deconfliction({});
    picked = store->get_HDL_resource("dup");
    ASSERT_TRUE(picked.has_value());

    delete store;
}

namespace {
std::shared_ptr<hdl_package_statement> make_package(const std::string &name) {
    auto pkg = std::make_shared<hdl_package_statement>();
    pkg->set_name(name);
    return pkg;
}

// Captures spdlog output for the duration of the guard's lifetime.
struct log_capture {
    std::ostringstream stream;
    std::shared_ptr<spdlog::sinks::ostream_sink_mt> sink =
        std::make_shared<spdlog::sinks::ostream_sink_mt>(stream);
    log_capture() { spdlog::default_logger()->sinks().push_back(sink); }
    ~log_capture() {
        auto &sinks = spdlog::default_logger()->sinks();
        sinks.erase(std::remove(sinks.begin(), sinks.end(), sink), sinks.end());
    }
    size_t count(const std::string &needle) const {
        size_t n = 0, pos = 0;
        const auto &s = stream.str();
        while ((pos = s.find(needle, pos)) != std::string::npos) { ++n; pos += needle.size(); }
        return n;
    }
};

void store_package(data_store *store, const std::string &path,
                   const std::shared_ptr<hdl_package_statement> &pkg) {
    hdl_file f;
    f.set_content({pkg});
    store->store_file({path, "hash", f});
}
}

TEST( data_store_test , package_owner_unique_match) {
    // Two same-named packages where only one declares each member kind: the
    // owner lookups must return the declaring package by identity.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto decoy = make_package("test_pkg");
    auto real = make_package("test_pkg");

    auto wanted_param = std::make_shared<HDL_value_parameter>("WANTED");
    decoy->add_statement(wanted_param);
    auto other_param = std::make_shared<HDL_value_parameter>("OTHER");
    real->add_statement(other_param);

    hdl_function_statement func;
    func.set_name("buildit");
    real->add_function(func);
    real->add_typedef("wanted_t", std::make_shared<HDL_simple_type>());

    store_package(store, "/path/decoy", decoy);
    store_package(store, "/path/real", real);

    auto param_owner = store->get_package_param_owner("test_pkg", qualified_identifier("WANTED"));
    ASSERT_TRUE(param_owner.has_value());
    EXPECT_EQ(param_owner.value(), decoy);

    auto func_owner = store->get_package_function_owner("test_pkg", "buildit");
    ASSERT_TRUE(func_owner.has_value());
    EXPECT_EQ(func_owner.value(), real);

    auto typedef_owner = store->get_package_typedef_owner("test_pkg", "wanted_t");
    ASSERT_TRUE(typedef_owner.has_value());
    EXPECT_EQ(typedef_owner.value(), real);

    // Declared nowhere: falls back to the legacy pick so downstream
    // missing-handling is unchanged.
    auto no_owner = store->get_package_param_owner("test_pkg", qualified_identifier("MISSING"));
    ASSERT_TRUE(no_owner.has_value());
    EXPECT_EQ(no_owner.value()->getName(), "test_pkg");

    delete store;
}

TEST( data_store_test , explicit_deconfliction_stays_silent) {
    // A configured pick is asked for, so it must not warn — even across
    // repeated lookups — while still resolving to the mapped file.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto dup_a = std::make_shared<hdl_resource_statement>();
    dup_a->set_name("dup");
    auto dup_b = std::make_shared<hdl_resource_statement>();
    dup_b->set_name("dup");
    hdl_file fa;
    fa.set_content({dup_a});
    hdl_file fb;
    fb.set_content({dup_b});
    store->store_file({"/path/one", "hash_one", fa});
    store->store_file({"/path/two", "hash_two", fb});
    store->set_deconfliction({{"dup", "/path/two"}});

    log_capture logs;
    for (int i = 0; i < 3; ++i) {
        auto picked = store->get_HDL_resource("dup");
        ASSERT_TRUE(picked.has_value());
        EXPECT_EQ(picked.value(), dup_b);
    }
    EXPECT_EQ(logs.count("Multiple resources"), 0);

    delete store;
}

TEST( data_store_test , conflict_reported_despite_resolution) {
    // A successfully disambiguated conflict must still surface once — and
    // exactly once no matter how many lookups run.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto decoy = make_package("test_pkg");
    auto real = make_package("test_pkg");
    real->add_statement(std::make_shared<HDL_value_parameter>("WANTED"));
    store_package(store, "/path/decoy", decoy);
    store_package(store, "/path/real", real);

    log_capture logs;
    for (int i = 0; i < 3; ++i) {
        auto owner = store->get_package_param_owner("test_pkg", qualified_identifier("WANTED"));
        ASSERT_TRUE(owner.has_value());
        EXPECT_EQ(owner.value(), real);
    }
    EXPECT_EQ(logs.count("Multiple packages named 'test_pkg'"), 1);

    delete store;
}

TEST( data_store_test , package_owner_ambiguous_falls_back) {
    // Declared in both: no unique owner, legacy pick (still resolves).
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto first = make_package("test_pkg");
    auto second = make_package("test_pkg");
    first->add_statement(std::make_shared<HDL_value_parameter>("X"));
    second->add_statement(std::make_shared<HDL_value_parameter>("X"));
    store_package(store, "/path/first", first);
    store_package(store, "/path/second", second);

    auto owner = store->get_package_param_owner("test_pkg", qualified_identifier("X"));
    ASSERT_TRUE(owner.has_value());
    EXPECT_EQ(owner.value()->getName(), "test_pkg");

    delete store;
}

TEST( data_store_test , include_file_hashes_round_trip ) {
    // Index-only `.h` header hashes must survive a cache flush/reload, so
    // include-change invalidation works across runs.
    auto dir = "/tmp/ananke_ds_hhash";
    std::filesystem::create_directories(dir);
    {
        data_store store(false, dir);
        store.set_include_file_hashes({{"/some/defs.h", "aa:bb"}, {"/other/g.h", "cc"}});
    }
    {
        data_store store(false, dir);
        const auto &m = store.get_include_file_hashes();
        ASSERT_EQ(m.size(), 2u);
        EXPECT_EQ(m.at("/some/defs.h"), "aa:bb");
        EXPECT_EQ(m.at("/other/g.h"), "cc");
    }
    std::filesystem::remove_all(dir);
}

TEST( data_store_test , store_cache_never_throws ) {    // Point store_path at an existing regular file so directory creation fails;
    // the constructor and the destructor's store_cache must not throw.
    std::filesystem::create_directories("/tmp/ananke_ds_nodir");
    {
        std::ofstream ofs("/tmp/ananke_ds_nodir/blocker");
        ofs << "x";
    }
    {
        data_store ds(false, "/tmp/ananke_ds_nodir/blocker");
        (void)ds;
    }
    std::filesystem::remove_all("/tmp/ananke_ds_nodir");
}

namespace {
// Stores a resource under `path`, recording that `path` `includes `dep`
// (empty `dep` records no edge).
void store_resource_with_include(data_store *store, const std::string &path,
                                 const std::shared_ptr<hdl_resource_statement> &res,
                                 const std::string &dep = "") {
    hdl_file f;
    f.set_content({res});
    if (dep.empty()) {
        store->store_file({path, "hash", f});
    } else {
        store->store_file({path, "hash", f,
                           {include_dependency{dep, include_resolution::regular}}});
    }
}

std::shared_ptr<hdl_resource_statement> make_resource(const std::string &name) {
    auto r = std::make_shared<hdl_resource_statement>();
    r->set_name(name);
    return r;
}
}

TEST( data_store_test , include_shadowed_duplicate_is_silent) {
    // A module defined in def.sv and `included by top.sv is parsed twice
    // (standalone + inlined): one logical definition, not a conflict. The
    // lookup must resolve silently to the defining file.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto def = make_resource("shadowed");
    auto top = make_resource("shadowed");
    store_resource_with_include(store, "/path/def.sv", def);
    store_resource_with_include(store, "/path/top.sv", top, "/path/def.sv");

    log_capture logs;
    auto picked = store->get_HDL_resource("shadowed");
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(picked.value(), def);
    EXPECT_EQ(logs.count("Multiple resources"), 0);

    delete store;
}

TEST( data_store_test , include_shadowed_duplicate_suffix_match) {
    // Recorded include paths may be relative while scanned paths are
    // absolute: the edge must still match by suffix.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto def = make_resource("shadowed_suffix");
    auto top = make_resource("shadowed_suffix");
    store_resource_with_include(store, "/repo/tb/def.sv", def);
    store_resource_with_include(store, "/repo/tb/top.sv", top, "tb/def.sv");

    log_capture logs;
    auto picked = store->get_HDL_resource("shadowed_suffix");
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(picked.value(), def);
    EXPECT_EQ(logs.count("Multiple resources"), 0);

    delete store;
}

TEST( data_store_test , include_shadowed_transitive_chain) {
    // A includes B includes C defining the module: all three cache entries
    // hold the definition, but only C is canonical.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto a = make_resource("chained");
    auto b = make_resource("chained");
    auto c = make_resource("chained");
    store_resource_with_include(store, "/path/c.sv", c);
    store_resource_with_include(store, "/path/b.sv", b, "/path/c.sv");
    store_resource_with_include(store, "/path/a.sv", a, "/path/b.sv");

    log_capture logs;
    auto picked = store->get_HDL_resource("chained");
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(picked.value(), c);
    EXPECT_EQ(logs.count("Multiple resources"), 0);

    delete store;
}

TEST( data_store_test , unrelated_duplicate_still_warns) {
    // Control: two independent definitions with no include edge between
    // them must still report the conflict exactly once.
    auto *store = new data_store(true, "/tmp/test_data_store");
    store_resource_with_include(store, "/path/one.sv", make_resource("real_dup"));
    store_resource_with_include(store, "/path/two.sv", make_resource("real_dup"));

    log_capture logs;
    for (int i = 0; i < 3; ++i) {
        EXPECT_TRUE(store->get_HDL_resource("real_dup").has_value());
    }
    EXPECT_EQ(logs.count("Multiple resources"), 1);

    delete store;
}

TEST( data_store_test , partial_shadowing_still_warns) {
    // One genuine duplicate plus an includer copy: the shadow is dropped,
    // but the remaining real conflict must still warn.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto def = make_resource("partial");
    auto other = make_resource("partial");
    auto top = make_resource("partial");
    store_resource_with_include(store, "/path/def.sv", def);
    store_resource_with_include(store, "/path/other.sv", other);
    store_resource_with_include(store, "/path/top.sv", top, "/path/def.sv");

    log_capture logs;
    auto picked = store->get_HDL_resource("partial");
    ASSERT_TRUE(picked.has_value());
    EXPECT_TRUE(picked.value() == def || picked.value() == other);
    EXPECT_EQ(logs.count("Multiple resources"), 1);

    delete store;
}

TEST( data_store_test , include_shadowed_package_owner_is_silent) {
    // Same shadowing for packages: the owner lookup must resolve to the
    // defining file without the duplicate-package report.
    auto *store = new data_store(true, "/tmp/test_data_store");
    auto def = make_package("shadow_pkg");
    def->add_statement(std::make_shared<HDL_value_parameter>("WANTED"));
    auto top = make_package("shadow_pkg");
    hdl_file fdef, ftop;
    fdef.set_content({def});
    ftop.set_content({top});
    store->store_file({"/path/def.sv", "hash", fdef});
    store->store_file({"/path/top.sv", "hash", ftop,
                       {include_dependency{"/path/def.sv", include_resolution::regular}}});

    log_capture logs;
    auto owner = store->get_package_param_owner("shadow_pkg", qualified_identifier("WANTED"));
    ASSERT_TRUE(owner.has_value());
    EXPECT_EQ(owner.value(), def);
    EXPECT_EQ(logs.count("Multiple packages"), 0);

    delete store;
}

TEST( data_store_test , multiple_profiles_are_isolated) {
    // One store holds several profiles: resources, hashes, fingerprints and
    // deconfliction must not leak across profiles.
    auto *store = new data_store(true, "/tmp/test_data_store", "prof_a");
    EXPECT_EQ(store->get_active_profile(), "prof_a");

    hdl_file fa;
    fa.set_content({make_resource("mod_a")});
    store->store_file({"/repo/a.sv", "hash_a", fa});
    store->set_deconfliction({{"dup", "/repo/a.sv"}});
    store->set_macro_table_fingerprint("fp_a");
    store->set_include_config_fingerprint("cfg_a");
    store->set_include_file_hashes({{"/h.h", "aa"}});

    store->set_active_profile("prof_b");
    EXPECT_TRUE(store->get_HDL_resource("mod_a") == std::nullopt);
    EXPECT_FALSE(store->contains("/repo/a.sv"));
    EXPECT_EQ(store->get_hash("/repo/a.sv"), "");
    EXPECT_TRUE(store->get_macro_table_fingerprint().empty());

    hdl_file fb;
    fb.set_content({make_resource("mod_b")});
    store->store_file({"/repo/b.sv", "hash_b", fb});
    store->set_macro_table_fingerprint("fp_b");

    // Back on A: B's data is invisible and A's fingerprints survived.
    store->set_active_profile("prof_a");
    ASSERT_TRUE(store->get_HDL_resource("mod_a").has_value());
    EXPECT_FALSE(store->get_HDL_resource("mod_b").has_value());
    EXPECT_EQ(store->get_macro_table_fingerprint(), "fp_a");
    EXPECT_EQ(store->get_include_config_fingerprint(), "cfg_a");
    ASSERT_EQ(store->get_include_file_hashes().size(), 1u);

    auto profiles = store->get_profiles();
    EXPECT_TRUE(std::find(profiles.begin(), profiles.end(), "prof_a") != profiles.end());
    EXPECT_TRUE(std::find(profiles.begin(), profiles.end(), "prof_b") != profiles.end());
    EXPECT_TRUE(store->has_profile("prof_b"));
    EXPECT_FALSE(store->has_profile("nope"));

    delete store;
}

TEST( data_store_test , multiple_profiles_persist_and_clear_selectively) {
    const std::string dir = "/tmp/ananke_ds_multiprof";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    // Real files so clean_up_caches does not evict them on reload.
    const std::string pa = dir + "/a.sv";
    const std::string pb = dir + "/b.sv";
    { std::ofstream ofs(pa); ofs << "// a"; }
    { std::ofstream ofs(pb); ofs << "// b"; }
    {
        data_store store(false, dir, "prof_a");
        hdl_file fa;
        fa.set_content({make_resource("mod_a")});
        store.store_file({pa, "hash_a", fa});
        store.set_active_profile("prof_b");
        hdl_file fb;
        fb.set_content({make_resource("mod_b")});
        store.store_file({pb, "hash_b", fb});
    }
    {
        data_store store(false, dir, "prof_a");
        ASSERT_TRUE(store.get_HDL_resource("mod_a").has_value());
        EXPECT_FALSE(store.get_HDL_resource("mod_b").has_value());
        store.set_active_profile("prof_b");
        ASSERT_TRUE(store.get_HDL_resource("mod_b").has_value());
        EXPECT_FALSE(store.get_HDL_resource("mod_a").has_value());
        // Drop A only: B must survive a reload.
        store.clear_profile("prof_a");
        EXPECT_FALSE(store.has_profile("prof_a"));
        EXPECT_TRUE(store.has_profile("prof_b"));
    }
    {
        data_store store(false, dir, "prof_b");
        EXPECT_TRUE(store.get_HDL_resource("mod_b").has_value());
        EXPECT_FALSE(store.has_profile("prof_a"));
    }
    // Static per-profile clear keeps the sibling profile.
    data_store::clear_cache(dir, "prof_b");
    {
        data_store store(false, dir, "prof_b");
        EXPECT_FALSE(store.get_HDL_resource("mod_b").has_value());
    }
    std::filesystem::remove_all(dir);
}
