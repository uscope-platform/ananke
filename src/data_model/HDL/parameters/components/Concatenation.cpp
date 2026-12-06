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

#include "data_model/HDL/parameters/components/Concatenation.hpp"
#include "data_model/HDL/parameters/components/token/Identifier_token.hpp"
#include "data_model/HDL/parameters/components/token/Numeric_token.hpp"
#include <spdlog/spdlog.h>
#include <cereal/types/polymorphic.hpp>
#include <cereal/archives/binary.hpp>

CEREAL_REGISTER_TYPE(Concatenation)
CEREAL_REGISTER_POLYMORPHIC_RELATION(Expression_base, Concatenation)

namespace {
// Join up to max_names, appending "+N more" when truncated so huge structs
// don't flood the log.
std::string join_names(const std::vector<std::string> &names, size_t max_names = 10) {
    std::string out;
    const size_t n = std::min(names.size(), max_names);
    for (size_t i = 0; i < n; ++i) {
        if (i) out += ", ";
        out += names[i];
    }
    if (names.size() > max_names) {
        out += " + " + std::to_string(names.size() - max_names) + " more";
    }
    return out;
}

// Single-line rendering of a (fully-keyed) literal for diagnostics, capped
// so huge initializers don't flood the log.
std::string describe_literal(const Concatenation &c, size_t max_len = 160) {
    std::string s = c.print();
    if (!s.empty() && s.back() == '\n') s.pop_back();
    if (s.size() > max_len) s = s.substr(0, max_len) + "...";
    return s;
}

// Values in written order, without keys: shows how a mixed literal is
// actually packed once the keys are ignored. print() can't be used here —
// it indexes keys per component, which misaligns (and misleads) for mixed
// literals. Capped for log sanity.
std::string print_values_only(const Concatenation &c, size_t max_len = 160) {
    std::string out = "'{";
    const auto comps = c.get_components();
    for (size_t i = 0; i < comps.size(); ++i) {
        if (i) out += ", ";
        std::string v = comps[i] ? comps[i]->print() : "?";
        if (!v.empty() && v.back() == '\n') v.pop_back();
        if (v.size() > 60) v = v.substr(0, 60) + "...";
        if (out.size() + v.size() > max_len) {
            out += "... (" + std::to_string(comps.size() - i) + " more)";
            break;
        }
        out += v;
    }
    out += "}";
    return out;
}

// Sizing derivation shared by evaluate/resolve when an incoming container
// type is present: per-component narrowing computed into locals instead of
// mutating members.
struct concat_expected_sizing {    bool packing = false;
    std::vector<uint64_t> unpacked_dimension;
    std::vector<int64_t> unpacked_left;
    std::vector<int64_t> unpacked_right;
    int64_t container_size = 0;
    std::vector<struct_member_resolved_type> fields_sizes;
    std::vector<std::optional<resolved_type>> child_sizing;
};

// Adds an array component to the array being built by a literal. For a one
// dimensional target its elements are appended, otherwise it becomes one entry of
// the outermost dimension. Without a target type a lone component is kept as is.
std::optional<array_value<hdl_integer>> append_array(
    const array_value<hdl_integer> &built,
    const array_value<hdl_integer> &item,
    size_t target_rank
) {
    using array = array_value<hdl_integer>;
    if (target_rank == 1) return array::join(built, item);
    if (item.empty()) return built;
    if (built.empty()) return target_rank == 0 ? std::optional(item) : array::wrap({item});
    if (built.rank() == item.rank()) return array::wrap({built, item});
    const auto row = array::wrap({item});
    if (!row) return std::nullopt;
    return array::join(built, *row);
}

concat_expected_sizing derive_concat_sizing(const resolved_type &s, size_t n_components) {
    concat_expected_sizing d;
    d.child_sizing.resize(n_components);
    if (s.struct_sizes.empty()) {
        resolved_type content_sizes;
        d.unpacked_dimension = s.unpacked_sizes;
        d.unpacked_left = s.unpacked_left;
        d.unpacked_right = s.unpacked_right;
        if (!s.packed_sizes.empty() || !s.unpacked_sizes.empty()) {
            if (!s.unpacked_sizes.empty()) {
                // Dimensions are listed outermost first: this literal fills the
                // first one and every component gets the remaining ones.
                if (s.unpacked_sizes.size() > 1) {
                    content_sizes.unpacked_sizes.insert(content_sizes.unpacked_sizes.end(), s.unpacked_sizes.begin() + 1, s.unpacked_sizes.end());
                    if (s.unpacked_left.size() == s.unpacked_sizes.size() && s.unpacked_right.size() == s.unpacked_sizes.size()) {
                        content_sizes.unpacked_left.assign(s.unpacked_left.begin() + 1, s.unpacked_left.end());
                        content_sizes.unpacked_right.assign(s.unpacked_right.begin() + 1, s.unpacked_right.end());
                    }
                }
                content_sizes.packed_sizes = s.packed_sizes;
                content_sizes.packed_ascending = s.packed_ascending;
                d.container_size = static_cast<int64_t>(s.unpacked_sizes.front());
                d.packing = false;
            } else {
                d.container_size = static_cast<int64_t>(packed_width(s));
                d.packing = true;
                content_sizes.packed_sizes.insert(content_sizes.packed_sizes.end(), s.packed_sizes.begin(), s.packed_sizes.end());
                content_sizes.packed_ascending.insert(content_sizes.packed_ascending.end(), s.packed_ascending.begin(), s.packed_ascending.end());
            }
            for (auto &cs : d.child_sizing) cs = content_sizes;
        } else {
            d.container_size = 32;
            d.packing = true;
        }
    } else {
        d.packing = s.packed_struct;
        d.container_size = static_cast<int64_t>(packed_width(s));
        d.fields_sizes = s.struct_sizes;
        if (!s.unpacked_sizes.empty()) {
            d.packing = false;
            resolved_type element;
            element.packed_sizes.push_back(packed_width(s));
            element.packed_ascending.push_back(false);
            element.packed_struct = true;
            element.struct_sizes = s.struct_sizes;
            d.unpacked_dimension = s.unpacked_sizes;
            d.unpacked_left = s.unpacked_left;
            d.unpacked_right = s.unpacked_right;
            for (auto &cs : d.child_sizing) cs = element;
            d.fields_sizes.clear();
            return d;
        }
        if (s.packed_sizes.size() > 1) {
            // A packed array of structs: each component is one element of the outermost dimension
            struct_member_resolved_type element;
            element.packed_sizes.assign(s.packed_sizes.begin() + 1, s.packed_sizes.end());
            element.members = s.struct_sizes;
            d.fields_sizes.assign(s.packed_sizes.front(), element);
            for (size_t i = 0; i < std::min<size_t>(s.packed_sizes.front(), n_components); i++) {
                resolved_type rt;
                rt.packed_sizes = element.packed_sizes;
                rt.struct_sizes = element.members;
                rt.packed_struct = true;
                d.child_sizing[i] = rt;
            }
            return d;
        }
        size_t n = std::min(s.struct_sizes.size(), n_components);
        for (size_t i = 0; i < n; i++) {
            resolved_type rt;
            rt.packed_sizes = s.struct_sizes[i].packed_sizes;
            rt.unpacked_sizes = s.struct_sizes[i].unpacked_sizes;
            rt.struct_sizes = s.struct_sizes[i].members;
            if (!s.struct_sizes[i].members.empty()) {
                rt.packed_struct = true;
            }
            d.child_sizing[i] = rt;
        }
    }
    return d;
}

// A list of values takes the bounds its container declares, the first one going to the left bound
void apply_container_bounds(std::expected<resolved_parameter, solver_errors> &value, const std::optional<resolved_type> &container) {
    if (!value.has_value() || !container) return;
    value = value->with_bounds(unpacked_bounds(*container));
}
}

Concatenation::Concatenation(const Concatenation &other) {

    components = other.components;
    default_initialization = other.default_initialization;
    component_keys = other.component_keys;
}

bool Concatenation::reorder_by_member_names(const std::vector<std::string> &member_names) {
    if (component_keys.empty()) return true;
    // Every message below names the literal, the keys and the struct members,
    // so the offending source can be found by grep.
    // Split off `default:` entries (IEEE 1800-2017 §10.9.1): keyed members
    // combined with `default:` is legal — members not mentioned take the
    // default value. `default` can't be a member name (reserved keyword), so
    // it is an unambiguous sentinel. True keyed/positional mixing is rejected
    // by the grammar, so fewer keys than values means `default:` entries
    // (or exotic type-keys, handled as malformed below).
    std::shared_ptr<Expression_base> default_value;
    bool multiple_defaults = false;
    std::vector<std::string> keys;
    std::vector<std::shared_ptr<Expression_base>> vals;
    keys.reserve(components.size());
    vals.reserve(components.size());
    for (size_t i = 0; i < components.size(); ++i) {
        const std::string k = i < component_keys.size() ? component_keys[i] : "";
        if (k == "default") {
            if (default_value) multiple_defaults = true;
            else default_value = components[i];
        } else {
            keys.push_back(k);
            vals.push_back(components[i]);
        }
    }
    if (multiple_defaults) {
        spdlog::warn("Struct literal has multiple `default:` entries: {}; using the first",
                     describe_literal(*this));
    }
    // Fill base: the default value when present, else zero (normal for
    // partial keyed literals). Shared across slots like the zero below is —
    // plain values are never mutated by remap, only nested keyed literals.
    auto fill = default_value ? default_value : std::make_shared<Numeric_token>("0");
    if (default_value) {
        std::vector<std::shared_ptr<Expression_base>> ordered(member_names.size(), fill);
        std::vector<bool> placed(member_names.size(), false);
        for (size_t i = 0; i < keys.size(); ++i) {
            if (keys[i].empty()) {
                spdlog::warn("Struct literal mixes keyed/`default:` members with unkeyed values; ignoring "
                             "the keys and packing positionally into struct ({}): {}",
                             join_names(member_names), describe_literal(*this));
                return false;
            }
            size_t pos = 0;
            bool found = false;
            for (; pos < member_names.size(); ++pos) {
                if (member_names[pos] == keys[i]) { found = true; break; }
            }
            if (!found) {
                spdlog::warn("Struct literal key '{}' is not a member of struct ({}): {}; ignoring the "
                             "keys and packing positionally",
                             keys[i], join_names(member_names), describe_literal(*this));
                return false;
            }
            if (placed[pos]) {
                spdlog::warn("Struct literal key '{}' appears twice: {}; ignoring the keys and packing "
                             "positionally", keys[i], describe_literal(*this));
                return false;
            }
            placed[pos] = true;
            ordered[pos] = vals[i];
        }
        components = std::move(ordered);
        component_keys.clear();
        return true;
    }
    if (component_keys.size() != components.size()) {
        if (component_keys.size() < components.size()) {
            spdlog::warn("Struct literal mixes keyed members with unkeyed values ({} of {} values keyed: {}); "
                         "ignoring the keys and packing values in written order {} into struct ({}), so keyed "
                         "values can land in the wrong fields. Give every value a member key (a single "
                         "`default:` covers the rest)",
                         component_keys.size(), components.size(), join_names(component_keys),
                         print_values_only(*this), join_names(member_names));
        } else {
            spdlog::warn("Struct literal has more keys ({}) than values ({}): {}; ignoring the keys and "
                         "packing positionally into struct ({})",
                         component_keys.size(), components.size(), describe_literal(*this),
                         join_names(member_names));
        }
        return false;
    }
    if (component_keys.size() > member_names.size()) {
        spdlog::warn("Struct literal has {} keys ({}) for a {}-member struct ({}): {}; ignoring the keys "
                     "and packing positionally",
                     component_keys.size(), join_names(component_keys), member_names.size(),
                     join_names(member_names), describe_literal(*this));
        return false;
    }
    // Missing members default to zero (normal for partial keyed literals).
    auto zero = std::make_shared<Numeric_token>("0");
    std::vector<std::shared_ptr<Expression_base>> ordered(member_names.size(), zero);
    std::vector<bool> placed(member_names.size(), false);
    for (size_t i = 0; i < component_keys.size(); ++i) {
        size_t pos = 0;
        bool found = false;
        for (; pos < member_names.size(); ++pos) {
            if (member_names[pos] == component_keys[i]) { found = true; break; }
        }
        if (!found) {
            spdlog::warn("Struct literal key '{}' is not a member of struct ({}): {}; ignoring the keys "
                         "and packing positionally",
                         component_keys[i], join_names(member_names), describe_literal(*this));
            return false;
        }
        if (placed[pos]) {
            spdlog::warn("Struct literal key '{}' appears twice: {}; ignoring the keys and packing "
                         "positionally", component_keys[i], describe_literal(*this));
            return false;
        }
        placed[pos] = true;
        ordered[pos] = components[i];
    }
    components = std::move(ordered);
    component_keys.clear();
    return true;
}

Concatenation::Concatenation(Concatenation &&other) noexcept {
    components = other.components;
    default_initialization = other.default_initialization;
    component_keys = std::move(other.component_keys);
}

parameter_deps_t Concatenation::get_dependencies() const{
    parameter_deps_t result;
    for (auto &comp:components) {
        result.merge(comp->get_dependencies());
    }
    return result;
}

void Concatenation::propagate_function(const hdl_function_def_ptr &def) {
    for (auto &comp:components) {
        comp->propagate_function(def);
    }
}

std::expected<resolved_parameter, solver_errors> Concatenation::evaluate(const std::map<qualified_identifier, resolved_parameter> &context, const std::optional<resolved_type> &expected_type){
    std::expected<resolved_parameter, solver_errors> result;
    auto concat_size = components.size();
    // Self-determined packed evaluation: SystemVerilog concatenations are
    // packed by construction, but without a container type the default below
    // is unpacked (an int array), which breaks packed operators over the
    // result (e.g. `$clog2({a,b} ^ {c,d})`, whose argument carries no
    // container). When the concatenation is self-determined packed, retry
    // through the packing path; anything else falls through unchanged.
    if (!expected_type && !default_initialization && !components.empty()) {
        if (auto self = resolve_expression_type(context, std::nullopt);
            self && !self->is_real && !self->packed_sizes.empty() && self->unpacked_sizes.empty()) {
            if (auto packed = evaluate(context, self); packed.has_value() && packed->is_integer())
                return packed;
        }
    }
    // Sizing comes only from the incoming container type (see
    // derive_concat_sizing); without one the construction defaults apply.
    concat_expected_sizing cur;
    cur.child_sizing.resize(components.size());
    if (expected_type) cur = derive_concat_sizing(*expected_type, components.size());
    // A struct literal with more or fewer components than the type has
    // members silently scrambles (positional assembly) or drops data.
    // `default:` fills the rest by design and is exempt.
    if (!cur.fields_sizes.empty() && !default_initialization &&
        cur.fields_sizes.size() != concat_size) {
        // When keys are still attached the reorder failed (or there was no
        // struct type to reorder against): render values-only so the message
        // doesn't imply a key-to-field mapping that isn't happening.
        const std::string shown = component_keys.empty() ? describe_literal(*this)
                                                        : print_values_only(*this);
        spdlog::warn("Struct literal has {} values for a {}-member struct; packing positionally: {}",
                     concat_size, cur.fields_sizes.size(), shown);
    }
    if (cur.packing) {
        std::vector<int64_t> sizes;
        std::vector<hdl_integer> values;
        for (int i = 0;i<concat_size; i++) {
            int src = concat_size-i-1;
            auto value_opt = components[src]->evaluate(context, cur.child_sizing[src]);
            if (!value_opt.has_value()) return std::unexpected{missing_value};
            auto raw_value = value_opt.value();
            const bool member_array = !cur.fields_sizes.empty() && (size_t)src < cur.fields_sizes.size()
                && !cur.fields_sizes[src].unpacked_sizes.empty();
            if (!raw_value.is_integer()) {
                if (!raw_value.is_int_array() || !member_array) return std::unexpected{wrong_type};
                int64_t piece = 1;
                for (auto &ps : cur.fields_sizes[src].packed_sizes) piece *= ps;
                if (piece <= 0) return std::unexpected{wrong_type};
                const auto flat = raw_value.get_int_array().by_index();
                if (flat.empty()) return std::unexpected{missing_value};
                for (auto it = flat.rbegin(); it != flat.rend(); ++it) {
                    values.push_back(*it);
                    sizes.push_back(piece);
                }
                continue;
            }
            values.push_back(raw_value.get_integer());

            if (!cur.fields_sizes.empty() && (size_t)src < cur.fields_sizes.size()) {
                int64_t w = 1;
                for (auto &ps : cur.fields_sizes[src].packed_sizes) w *= ps;
                sizes.push_back(w);
            } else {
                auto comp_t = components[src]->resolve_expression_type(context, cur.child_sizing[src]);
                int64_t w = comp_t ? static_cast<int64_t>(packed_width(*comp_t)) : 0;
                if (w <= 0) w = raw_value.get_integer().get_size();
                sizes.push_back(w);
            }
        }
        result = pack_values(values, sizes);
        result = result->get_integer().truncate_to(cur.container_size);
    } else {
        if (components.empty())return std::unexpected{missing_value};

        auto v = components[0]->evaluate(context, cur.child_sizing[0]);
        if (!v.has_value()) return std::unexpected{missing_value};
        // A list with a real in it is a list of reals, the integers in it converted
        auto real_list = [&]() -> std::expected<resolved_parameter, solver_errors> {
            std::vector<double> reals;
            for (int64_t i = 0;i<concat_size; i++) {
                int64_t idx = i;
                auto value_opt = components[idx]->evaluate(context, cur.child_sizing[idx]);
                if (!value_opt.has_value()) return std::unexpected{missing_value};
                if (value_opt.value().is_real()) reals.push_back(value_opt.value().get_real());
                else if (value_opt.value().is_integer()) reals.push_back(value_opt.value().get_integer().to_double());
                else return std::unexpected{wrong_type};
            }
            return resolved_parameter(array_value<double>::from_list(reals));
        };
        bool any_real = v.value().is_real();
        for (size_t i = 1; i < components.size() && !any_real && v.value().is_integer(); ++i) {
            auto other = components[i]->evaluate(context, cur.child_sizing[i]);
            any_real = other.has_value() && other.value().is_real();
        }
        if (any_real) {
            result = real_list();
        } else if (v.value().is_string()) {
            std::vector<std::string> strings;
            for (int64_t i = 0;i<concat_size; i++) {
                int64_t idx = i;
                auto value_opt = components[idx]->evaluate(context, cur.child_sizing[idx]);
                if (!value_opt.has_value()) return std::unexpected{missing_value};
                if (!value_opt.value().is_string()) {
                    spdlog::warn("Concatenating mixed string and non-string components, defaulting to 0");
                    return std::unexpected{wrong_type};
                }
                strings.push_back(value_opt.value().get_string());
            }
            result = resolved_parameter(array_value<std::string>::from_list(strings));
        } else {
            array_value<hdl_integer> result_array;
            for (int64_t i = 0;i<concat_size; i++) {
                int64_t idx = i;
                auto value_opt = components[idx]->evaluate(context, cur.child_sizing[idx]);
                if (!value_opt.has_value()) return std::unexpected{missing_value};
                std::optional<array_value<hdl_integer>> appended;
                if (value_opt.value().is_integer()) {
                    // a scalar given for an array member (`default:`) fills every element of it
                    int64_t copies = 1;
                    if (!cur.fields_sizes.empty() && (size_t)idx < cur.fields_sizes.size())
                        for (auto n : cur.fields_sizes[idx].unpacked_sizes) copies *= n;
                    appended = array_value<hdl_integer>::join(
                        result_array,
                        array_value<hdl_integer>::from_list(std::vector<hdl_integer>(copies, value_opt.value().get_integer())));
                } else if (value_opt.value().is_int_array()) {
                    appended = append_array(result_array, value_opt.value().get_int_array(), cur.unpacked_dimension.size());
                } else {
                    spdlog::warn("Concatenating unsupported component type, defaulting to 0");
                    return std::unexpected{wrong_type};
                }
                if (!appended.has_value()) {
                    spdlog::warn("Concatenation of arrays with incompatible shapes, defaulting to empty");
                    return std::unexpected{missing_value};
                }
                result_array = std::move(appended.value());
            }
            result = resolved_parameter(result_array);
        }
    }
    if (default_initialization) {
        if (!result.has_value()) return result;
        auto dims = cur.unpacked_dimension;
        if (dims.empty()) dims = {1};
        for (auto d : dims) {
            if (d == 0) {
                spdlog::warn("Array default initialization with a zero dimension is not supported, defaulting to 0");
                return std::unexpected{missing_value};
            }
        }
        if(result.value().is_int_array()) {
            const auto values = result.value().get_int_array();
            if (values.empty()) return std::unexpected{missing_arguments};
            // for an unpacked struct the default fills every member, an array member element by element
            if (!cur.fields_sizes.empty() && !cur.packing) {
                uint64_t elements = 0;
                for (const auto &member : cur.fields_sizes) {
                    uint64_t count = 1;
                    for (auto n : member.unpacked_sizes) count *= n;
                    elements += count;
                }
                dims = {elements};
            }
            result = resolved_parameter(array_value<hdl_integer>::zero_based(dims, values.elements().front()));
            apply_container_bounds(result, expected_type);
            return result;
        }
        if(result.value().is_real_array()) {
            const auto values = result.value().get_real_array();
            if (values.empty()) return std::unexpected{missing_arguments};
            result = resolved_parameter(array_value<double>::zero_based(dims, values.elements().front()));
            apply_container_bounds(result, expected_type);
            return result;
        }
        if(result.value().is_string_array()) {
            const auto values = result.value().get_string_array();
            if (values.empty()) return std::unexpected{missing_arguments};
            result = resolved_parameter(array_value<std::string>::zero_based(dims, values.elements().front()));
            apply_container_bounds(result, expected_type);
            return result;
        }
    }
    if (!cur.packing) apply_container_bounds(result, expected_type);
    return result;
}

std::string Concatenation::print()  const{
    std::ostringstream oss;
    oss << "{";
    for (int i = 0; i< components.size(); i++) {
        if (!component_keys.empty() && i < (int)component_keys.size() && !component_keys[i].empty())
            oss << component_keys[i] << ": ";
        oss << components[i]->print();
        if (components.size() == 1) break;
        if (i<components.size()-1) oss <<", ";
    }
    oss <<"}\n";
    return oss.str();
}

std::optional<resolved_type> Concatenation::resolve_expression_type(
    const std::map<qualified_identifier, resolved_parameter> &context, const std::optional<resolved_type> &expected_type) const {
    // Sizing comes only from the incoming container type (see
    // derive_concat_sizing); without one the construction defaults apply.
    bool packing_l = false;
    std::vector<uint64_t> unpacked_dimension_l;
    std::vector<int64_t> unpacked_left_l;
    std::vector<int64_t> unpacked_right_l;
    std::vector<std::optional<resolved_type>> child_sizing(components.size());
    if (expected_type) {
        auto derived = derive_concat_sizing(*expected_type, components.size());
        packing_l = derived.packing;
        unpacked_dimension_l = std::move(derived.unpacked_dimension);
        unpacked_left_l = std::move(derived.unpacked_left);
        unpacked_right_l = std::move(derived.unpacked_right);
        child_sizing = std::move(derived.child_sizing);
    }
    resolved_type result;
    uint64_t total_bits = 0;
    bool all_real = true;
    for (size_t ci = 0; ci < components.size(); ci++) {
        auto comp_t = components[ci]->resolve_expression_type(context, child_sizing[ci]);
        if (!comp_t) return std::nullopt;
        if (!comp_t->is_real) all_real = false;
        for (auto ps : comp_t->packed_sizes) total_bits += ps;
    }
    if (all_real && !components.empty()) {
        result.is_real = true;
        return result;
    }
    if (packing_l || unpacked_dimension_l.empty()) {
        result.packed_sizes.push_back(total_bits);
        result.packed_ascending.push_back(false);
        result.packed_left.push_back(static_cast<int64_t>(total_bits) - 1);
        result.packed_right.push_back(0);
        return result;
    }
    if (!unpacked_dimension_l.empty()) {
        result.unpacked_sizes = unpacked_dimension_l;
        result.unpacked_left = unpacked_left_l;
        result.unpacked_right = unpacked_right_l;
        // Without declared bounds the dimensions count down to zero
        if (result.unpacked_left.size() != unpacked_dimension_l.size() || result.unpacked_right.size() != unpacked_dimension_l.size()) {
            result.unpacked_left.clear();
            result.unpacked_right.clear();
            for (const auto size : unpacked_dimension_l) {
                result.unpacked_left.push_back(static_cast<int64_t>(size) - 1);
                result.unpacked_right.push_back(0);
            }
        }
    } else {
        result.unpacked_sizes.push_back(components.size());
        result.unpacked_left.push_back(0);
        result.unpacked_right.push_back(static_cast<int64_t>(components.size()) - 1);
    }
    if (total_bits > 0) {
        result.packed_sizes.push_back(total_bits);
        result.packed_ascending.push_back(false);
        result.packed_left.push_back(static_cast<int64_t>(total_bits) - 1);
        result.packed_right.push_back(0);
    }
    return result;
}

