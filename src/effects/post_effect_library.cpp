// Copyright 2026 BamboUI Contributors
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
//
// SPDX-License-Identifier: Apache-2.0

#include <bamboo/effects/PostEffectLibrary.hpp>

#include <bamboo/core/log.hpp>
#include <bamboo/json/json.hpp>
#include <bamboo/ui/theme.hpp>

#include "assets/embedded_assets.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace bamboo::effects {

namespace {

namespace fs = std::filesystem;
constexpr std::string_view kEffectAssetRoot = "shaders/effects";

uint64_t hash_text(std::string_view text, uint64_t seed = 1469598103934665603ull) {
    uint64_t h = seed;
    for (const unsigned char c : text) {
        h ^= uint64_t(c);
        h *= 1099511628211ull;
    }
    return h;
}

std::string fingerprint(const std::string& text) { return std::to_string(hash_text(text)); }

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool parse_hex(std::string_view text, std::array<float, 4>& out) {
    if (text.size() < 4 || text.front() != '#') return false;
    text.remove_prefix(1);
    if (text.size() != 3 && text.size() != 6 && text.size() != 8) return false;
    for (char c : text) if (hex_digit(c) < 0) return false;
    auto byte = [&](size_t i) { return float(hex_digit(text[i]) * 16 + hex_digit(text[i + 1])); };
    if (text.size() == 3) {
        out = {float(hex_digit(text[0]) * 17) / 255.0f,
               float(hex_digit(text[1]) * 17) / 255.0f,
               float(hex_digit(text[2]) * 17) / 255.0f, 1.0f};
        return true;
    }
    out = {byte(0) / 255.0f, byte(2) / 255.0f, byte(4) / 255.0f,
           text.size() == 8 ? byte(6) / 255.0f : 1.0f};
    return true;
}

std::string basename_of(std::string_view path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string_view::npos ? std::string(path)
                                           : std::string(path.substr(slash + 1));
}

std::vector<fs::path> executable_roots() {
    std::vector<fs::path> roots;
#if defined(__unix__) || defined(__APPLE__)
    std::error_code error;
    const fs::path self = fs::read_symlink("/proc/self/exe", error);
    if (!error) {
        roots.push_back(self.parent_path());
        roots.push_back(self.parent_path().parent_path());
    }
#endif
    return roots;
}

std::vector<fs::path> resolve_roots(std::string_view asset_root) {
    std::vector<fs::path> roots;
    if (!asset_root.empty()) {
        roots.emplace_back(fs::path(asset_root));
    } else {
        roots.emplace_back(kEffectAssetRoot);
        for (const fs::path& root : executable_roots()) roots.push_back(root / kEffectAssetRoot);
    }
    std::vector<fs::path> unique;
    for (const fs::path& root : roots) {
        std::error_code error;
        const fs::path canonical = fs::weakly_canonical(root, error);
        if (error) continue;
        if (std::find(unique.begin(), unique.end(), canonical) != unique.end()) continue;
        unique.push_back(canonical);
    }
    return unique;
}

bool read_text(const fs::path& path, std::string* text) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    text->assign((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    return true;
}

} // namespace

bool resolve_post_color(std::string_view text, std::array<float, 4>& out) {
    const std::string t(text);
    if (parse_hex(t, out)) return true;
    const Theme& th = Theme::current();
    auto put = [&](Color c) {
        out = {float(c.r) / 255.0f, float(c.g) / 255.0f, float(c.b) / 255.0f,
               float(c.a) / 255.0f};
    };
    if (t == "bg") { put(th.bg); return true; }
    if (t == "surface") { put(th.surface); return true; }
    if (t == "surface_alt") { put(th.surface_alt); return true; }
    if (t == "fg") { put(th.fg); return true; }
    if (t == "fg_muted") { put(th.fg_muted); return true; }
    if (t == "border") { put(th.border); return true; }
    if (t == "primary") { put(th.primary); return true; }
    if (t == "danger") { put(th.danger); return true; }
    if (t == "success") { put(th.success); return true; }
    return false;
}

std::optional<PostEffectManifest> parse_post_effect_manifest(
    std::string_view json_text, std::span<const EffectSourceFile> source_files,
    std::string* error) {
    auto fail = [&](std::string message) -> std::optional<PostEffectManifest> {
        if (error) *error = std::move(message);
        return std::nullopt;
    };
    json::Parser parser(json_text);
    std::string parse_error;
    auto root = parser.parse(&parse_error);
    if (!root || root->kind != json::Value::Kind::Object) {
        return fail("post effect manifest: invalid JSON: " + parse_error);
    }
    PostEffectManifest m;
    auto required_string = [&](std::string_view key, std::string& out) {
        const json::Value* v = root->get(key);
        if (!v || v->kind != json::Value::Kind::String || v->string.empty()) {
            fail("post effect manifest: missing \"" + std::string(key) + "\"");
            return false;
        }
        out = v->string;
        return true;
    };
    if (!required_string("id", m.id) || !required_string("name", m.name) ||
        !required_string("description", m.description) ||
        !required_string("attribution", m.attribution) ||
        !required_string("license", m.license)) {
        return std::nullopt;
    }
    const json::Value* schema = root->get("schema");
    if (!schema || schema->kind != json::Value::Kind::Number || int(schema->number) != 1) {
        return fail("post effect manifest: unsupported schema (expected 1)");
    }
    if (const json::Value* v = root->get("resolution_scale")) {
        if (v->kind != json::Value::Kind::Number ||
            v->number < double(kPostResolutionScaleMin) ||
            v->number > double(kPostResolutionScaleMax)) {
            return fail("post effect manifest: resolution_scale must be in [0.125, 4]");
        }
        m.resolution_scale = float(v->number);
    }
    const json::Value* passes = root->get("passes");
    if (!passes || passes->kind != json::Value::Kind::Array || passes->array.empty()) {
        return fail("post effect manifest: \"passes\" array is required");
    }
    if (passes->array.size() > size_t(kPostMaxPasses)) {
        return fail("post effect manifest: at most 12 passes are supported per barrier");
    }
    for (size_t i = 0; i < passes->array.size(); ++i) {
        const json::Value& pass = passes->array[i];
        if (pass.kind != json::Value::Kind::Object) return fail("post effect pass must be an object");
        const json::Value* shader = pass.get("shader");
        if (!shader || shader->kind != json::Value::Kind::String || shader->string.empty()) {
            return fail("post effect pass needs \"shader\"");
        }
        PostEffectPass out;
        out.file_name = shader->string;
        const std::string wanted = basename_of(out.file_name);
        const EffectSourceFile* found = nullptr;
        for (const EffectSourceFile& src : source_files) {
            if (src.name == out.file_name || basename_of(src.name) == wanted) {
                found = &src;
                break;
            }
        }
        if (!found) {
            return fail("post effect pass shader '" + out.file_name + "' not found");
        }
        out.wgsl = found->wgsl;
        if (const json::Value* v = pass.get("vertex"); v && v->kind == json::Value::Kind::String)
            out.vertex_entry = v->string;
        if (const json::Value* v = pass.get("fragment"); v && v->kind == json::Value::Kind::String)
            out.fragment_entry = v->string;
        if (out.wgsl.find("fn " + out.vertex_entry + "(") == std::string::npos ||
            out.wgsl.find("fn " + out.fragment_entry + "(") == std::string::npos) {
            return fail("post effect pass '" + out.file_name + "' lacks entry function(s)");
        }
        m.passes.push_back(std::move(out));
    }
    const json::Value* uniforms = root->get("uniforms");
    if (!uniforms || uniforms->kind != json::Value::Kind::Object || uniforms->object.empty()) {
        return fail("post effect manifest: \"uniforms\" object is required");
    }
    std::array<uint32_t, kPostParamSlots> used{};
    for (const auto& [name, u] : uniforms->object) {
        if (u.kind != json::Value::Kind::Object) return fail("post uniform '" + name + "' must be an object");
        PostUniformSpec spec;
        spec.name = name;
        const json::Value* type = u.get("type");
        if (!type || type->kind != json::Value::Kind::String ||
            (type->string != "number" && type->string != "color")) {
            return fail("post uniform '" + name + "': type must be number|color");
        }
        spec.type = type->string == "color" ? PostUniformType::Color : PostUniformType::Number;
        const json::Value* slot = u.get("slot");
        const json::Value* component = u.get("component");
        if (!slot || !component || slot->kind != json::Value::Kind::Number ||
            component->kind != json::Value::Kind::Number || slot->number < 0 ||
            slot->number >= kPostParamSlots || component->number < 0 || component->number > 3) {
            return fail("post uniform '" + name + "': invalid slot/component");
        }
        spec.slot = int(slot->number);
        spec.component = int(component->number);
        if (spec.type == PostUniformType::Color && spec.component != 0) {
            return fail("post uniform '" + name + "': color needs component 0");
        }
        const uint32_t bits = spec.type == PostUniformType::Color ? 0xFu : (1u << spec.component);
        if (used[spec.slot] & bits) return fail("post uniform '" + name + "': overlapping slot");
        used[spec.slot] |= bits;
        const json::Value* def = u.get("default");
        if (!def) return fail("post uniform '" + name + "': missing default");
        if (spec.type == PostUniformType::Number) {
            if (def->kind != json::Value::Kind::Number) {
                return fail("post uniform '" + name + "': numeric default required");
            }
            spec.default_number = float(def->number);
            if (const json::Value* mn = u.get("min"); mn && mn->kind == json::Value::Kind::Number)
                spec.min_value = float(mn->number);
            if (const json::Value* mx = u.get("max"); mx && mx->kind == json::Value::Kind::Number)
                spec.max_value = float(mx->number);
            if (spec.min_value > spec.max_value) return fail("post uniform '" + name + "': min > max");
            m.default_params[spec.slot][spec.component] =
                std::clamp(spec.default_number, spec.min_value, spec.max_value);
        } else {
            if (def->kind != json::Value::Kind::String || def->string.empty()) {
                return fail("post uniform '" + name + "': color default must be a string");
            }
            std::array<float, 4> col{};
            if (!parse_hex(def->string, col)) {
                return fail("post uniform '" + name + "': invalid hex color");
            }
            spec.default_color = def->string;
            m.default_params[spec.slot] = col;
        }
        m.uniforms.push_back(std::move(spec));
    }
    uint64_t hash = hash_text(json_text);
    for (const PostEffectPass& p : m.passes) hash = hash_text(p.wgsl, hash);
    m.asset_hash = hash;
    m.valid = true;
    return m;
}

std::vector<PostEffectLibrary::DiskFile> PostEffectLibrary::scan() const {
    std::vector<DiskFile> files;
    for (const fs::path& root : m_roots) {
        std::error_code error;
        if (!fs::is_directory(root, error)) continue;
        for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied,
                                       error),
             end;
             it != end; it.increment(error)) {
            if (error) break;
            if (!it->is_directory(error)) continue;
            const fs::path manifest = it->path() / "effect.json";
            if (!fs::is_regular_file(manifest, error)) continue;
            DiskFile file;
            file.path = manifest.string();
            if (!read_text(manifest, &file.text)) continue;
            std::string combined = file.text;
            json::Parser parser(file.text);
            std::string err;
            auto parsed = parser.parse(&err);
            if (parsed) {
                if (const json::Value* passes = parsed->get("passes");
                    passes && passes->kind == json::Value::Kind::Array) {
                    for (const json::Value& p : passes->array) {
                        const json::Value* sh = p.get("shader");
                        if (!sh || sh->kind != json::Value::Kind::String) continue;
                        std::string wgsl;
                        if (read_text(it->path() / sh->string, &wgsl)) combined += wgsl;
                    }
                }
            }
            file.hash = fingerprint(combined);
            files.push_back(std::move(file));
        }
    }
    std::sort(files.begin(), files.end(),
              [](const DiskFile& a, const DiskFile& b) { return a.path < b.path; });
    return files;
}

void PostEffectLibrary::apply(const std::vector<DiskFile>& files) {
    std::map<std::string, PostEffectManifest, std::less<>> previous = std::move(m_effects);
    m_effects.clear();
    const auto restore_previous = [&](std::string_view source_path) {
        for (const auto& [id, old] : previous) {
            if (old.source_path == source_path) {
                m_effects[id] = old;
                return;
            }
        }
    };
    for (const assets::EmbeddedEffect& embedded : assets::effects()) {
        std::vector<EffectSourceFile> sources;
        for (const assets::EmbeddedFile& file : embedded.passes) {
            sources.push_back({basename_of(file.path), std::string(file.text)});
        }
        std::string error;
        auto parsed = parse_post_effect_manifest(embedded.json, sources, &error);
        if (!parsed) {
            BAMBOO_WARN("post effect '%s' invalid: %s", embedded.path, error.c_str());
            restore_previous(embedded.path);
            continue;
        }
        parsed->source_path = embedded.path;
        m_effects[parsed->id] = std::move(*parsed);
    }
    for (const DiskFile& file : files) {
        const fs::path manifest_path(file.path);
        const fs::path dir = manifest_path.parent_path();
        std::vector<EffectSourceFile> sources;
        std::string combined = file.text;
        json::Parser parser(file.text);
        std::string err;
        auto parsed_json = parser.parse(&err);
        if (parsed_json) {
            if (const json::Value* passes = parsed_json->get("passes");
                passes && passes->kind == json::Value::Kind::Array) {
                for (const json::Value& p : passes->array) {
                    const json::Value* sh = p.get("shader");
                    if (!sh || sh->kind != json::Value::Kind::String) continue;
                    std::string wgsl;
                    if (read_text(dir / sh->string, &wgsl)) {
                        sources.push_back({sh->string, wgsl});
                        combined += wgsl;
                    }
                }
            }
        }
        std::string error;
        auto parsed = parse_post_effect_manifest(file.text, sources, &error);
        if (!parsed) {
            BAMBOO_WARN("post effect '%s' invalid: %s", file.path.c_str(), error.c_str());
            restore_previous(file.path);
            continue;
        }
        parsed->source_path = file.path;
        m_effects[parsed->id] = std::move(*parsed);
    }
    ++m_version;
}

void PostEffectLibrary::load(std::string_view asset_root) {
    m_roots = resolve_roots(asset_root);
    const std::vector<DiskFile> files = scan();
    m_hashes.clear();
    for (const DiskFile& file : files) m_hashes[file.path] = file.hash;
    apply(files);
}

bool PostEffectLibrary::reload_if_changed() {
    const std::vector<DiskFile> files = scan();
    std::map<std::string, std::string, std::less<>> hashes;
    for (const DiskFile& file : files) hashes[file.path] = file.hash;
    if (hashes == m_hashes) return false;
    apply(files);
    m_hashes = std::move(hashes);
    BAMBOO_INFO("post effects: %zu effect(s) after reload", m_effects.size());
    return true;
}

const PostEffectManifest* PostEffectLibrary::find(std::string_view id) const {
    const auto it = m_effects.find(std::string(id));
    return it == m_effects.end() ? nullptr : &it->second;
}

std::vector<const PostEffectManifest*> PostEffectLibrary::effects() const {
    std::vector<const PostEffectManifest*> out;
    out.reserve(m_effects.size());
    for (const auto& [id, effect] : m_effects) {
        (void)id;
        out.push_back(&effect);
    }
    return out;
}

PostEffectLibrary& library() {
    static PostEffectLibrary instance;
    return instance;
}

bool poll_assets(bool force) {
    static auto last = std::chrono::steady_clock::now() - std::chrono::seconds(2);
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - last < std::chrono::seconds(1)) return false;
    last = now;
    PostEffectLibrary& lib = library();
    if (lib.size() == 0) lib.load();
    return lib.reload_if_changed();
}

} // namespace bamboo::effects
