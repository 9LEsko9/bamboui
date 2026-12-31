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

#include <bamboo/scene3d/SceneLibrary.hpp>

#include <bamboo/core/log.hpp>
#include <bamboo/json/json.hpp>

#include "assets/embedded_assets.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace bamboo::scene3d {

namespace {
namespace fs = std::filesystem;
constexpr std::string_view kSceneAssetRoot = "scenes";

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

bool parse_hex(Color& out, std::string_view text) {
    if (text.size() < 4 || text[0] != '#') return false;
    text.remove_prefix(1);
    if (text.size() != 3 && text.size() != 6 && text.size() != 8) return false;
    for (char c : text) if (hex_digit(c) < 0) return false;
    auto byte = [&](size_t i) { return uint8_t(hex_digit(text[i]) * 16 + hex_digit(text[i + 1])); };
    if (text.size() == 3) {
        out = Color{uint8_t(hex_digit(text[0]) * 17), uint8_t(hex_digit(text[1]) * 17),
                    uint8_t(hex_digit(text[2]) * 17), 255};
        return true;
    }
    out = Color{byte(0), byte(2), byte(4), text.size() == 8 ? byte(6) : uint8_t(255)};
    return true;
}

bool read_vec3(const json::Value* v, Vec3& out) {
    if (!v || v->kind != json::Value::Kind::Array || v->array.size() != 3) return false;
    for (const json::Value& item : v->array) {
        if (item.kind != json::Value::Kind::Number) return false;
    }
    out = {float(v->array[0].number), float(v->array[1].number), float(v->array[2].number)};
    return true;
}

float number_or(const json::Value& obj, std::string_view key, float fallback) {
    const json::Value* v = obj.get(key);
    if (v && v->kind == json::Value::Kind::Number) return float(v->number);
    return fallback;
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
        roots.emplace_back(kSceneAssetRoot);
        for (const fs::path& root : executable_roots()) roots.push_back(root / kSceneAssetRoot);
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

std::string scene_id_from_json(std::string_view text) {
    json::Parser parser(text);
    auto root = parser.parse(nullptr);
    if (!root || root->kind != json::Value::Kind::Object) return {};
    const json::Value* id = root->get("id");
    return id && id->kind == json::Value::Kind::String ? id->string : std::string{};
}
} // namespace

std::optional<Scene3D> load_scene_json(std::string_view json_text, std::string* error,
                                       std::string_view source_path) {
    auto fail = [&](std::string message) -> std::optional<Scene3D> {
        if (error) *error = std::string(source_path) + ": " + std::move(message);
        return std::nullopt;
    };
    json::Parser parser(json_text);
    std::string parse_error;
    auto root = parser.parse(&parse_error);
    if (!root || root->kind != json::Value::Kind::Object) {
        return fail("invalid JSON: " + parse_error);
    }
    Scene3D scene;
    if (const json::Value* id = root->get("id"); id && id->kind == json::Value::Kind::String)
        scene.id = id->string;
    if (scene.id.empty()) return fail("missing id");
    if (const json::Value* bg = root->get("background");
        bg && bg->kind == json::Value::Kind::String) {
        if (!parse_hex(scene.background, bg->string)) return fail("invalid background color");
    }
    if (const json::Value* ambient = root->get("ambient")) {
        if (ambient->kind != json::Value::Kind::Object) return fail("ambient must be an object");
        if (const json::Value* col = ambient->get("color");
            col && col->kind == json::Value::Kind::String) {
            if (!parse_hex(scene.ambient, col->string)) return fail("invalid ambient.color");
        }
        scene.ambient_intensity = number_or(*ambient, "intensity", scene.ambient_intensity);
    }
    scene.resolution_scale = number_or(*root, "resolution_scale", scene.resolution_scale);
    scene.paint_hz = number_or(*root, "paint_hz", scene.paint_hz);
    const json::Value* camera = root->get("camera");
    if (!camera || camera->kind != json::Value::Kind::Object) return fail("missing camera");
    if (const json::Value* proj = camera->get("projection");
        proj && proj->kind == json::Value::Kind::String) {
        if (proj->string == "ortho") scene.camera.projection = Projection::Orthographic;
        else if (proj->string == "perspective") scene.camera.projection = Projection::Perspective;
        else return fail("camera.projection must be perspective|ortho");
    }
    scene.camera.fov_deg = number_or(*camera, "fov", scene.camera.fov_deg);
    scene.camera.ortho_height = number_or(*camera, "ortho_height", scene.camera.ortho_height);
    scene.camera.near_plane = number_or(*camera, "near", scene.camera.near_plane);
    scene.camera.far_plane = number_or(*camera, "far", scene.camera.far_plane);
    if (!read_vec3(camera->get("position"), scene.camera.position)) return fail("camera.position needs 3 numbers");
    if (!read_vec3(camera->get("target"), scene.camera.target)) return fail("camera.target needs 3 numbers");
    if (const json::Value* up = camera->get("up"); up && !read_vec3(up, scene.camera.up))
        return fail("camera.up needs 3 numbers");

    if (const json::Value* lights = root->get("lights")) {
        if (lights->kind != json::Value::Kind::Array) return fail("lights must be an array");
        for (const json::Value& l : lights->array) {
            if (l.kind != json::Value::Kind::Object) return fail("light must be an object");
            Light light;
            if (const json::Value* type = l.get("type"); type && type->kind == json::Value::Kind::String) {
                if (type->string == "point") light.type = LightType::Point;
                else if (type->string == "directional") light.type = LightType::Directional;
                else return fail("light.type must be directional|point");
            }
            if (const json::Value* dir = l.get("direction")) {
                if (!read_vec3(dir, light.direction)) return fail("light.direction needs 3 numbers");
            }
            if (const json::Value* pos = l.get("position")) {
                if (!read_vec3(pos, light.position)) return fail("light.position needs 3 numbers");
            }
            if (const json::Value* col = l.get("color");
                col && col->kind == json::Value::Kind::String) {
                if (!parse_hex(light.color, col->string)) return fail("invalid light.color");
            }
            light.intensity = number_or(l, "intensity", light.intensity);
            light.range = number_or(l, "range", light.range);
            scene.lights.push_back(light);
        }
    }

    const json::Value* objects = root->get("objects");
    if (!objects || objects->kind != json::Value::Kind::Array || objects->array.empty())
        return fail("objects array is required");
    for (const json::Value& o : objects->array) {
        if (o.kind != json::Value::Kind::Object) return fail("object must be an object");
        SceneObject obj;
        const json::Value* mesh_v = o.get("mesh");
        if (!mesh_v || mesh_v->kind != json::Value::Kind::String)
            return fail("object.mesh is required");
        obj.mesh = mesh::primitive(mesh_v->string);
        if (!obj.mesh) return fail("unsupported mesh '" + mesh_v->string + "'");
        if (const json::Value* name = o.get("name"); name && name->kind == json::Value::Kind::String)
            obj.name = name->string;
        if (const json::Value* pos = o.get("position")) {
            if (!read_vec3(pos, obj.position)) return fail("object.position needs 3 numbers");
        }
        if (const json::Value* rot = o.get("rotation")) {
            if (!read_vec3(rot, obj.rotation)) return fail("object.rotation needs 3 numbers");
        }
        if (const json::Value* spin = o.get("spin")) {
            if (!read_vec3(spin, obj.spin)) return fail("object.spin needs 3 numbers");
        }
        if (const json::Value* scale = o.get("scale")) {
            if (!read_vec3(scale, obj.scale)) return fail("object.scale needs 3 numbers");
        }
        if (const json::Value* params = o.get("params")) {
            if (params->kind != json::Value::Kind::Array) return fail("object.params must be an array");
            for (size_t i = 0; i < params->array.size() && i < 4; ++i) {
                if (params->array[i].kind != json::Value::Kind::Number)
                    return fail("object.params entries must be numbers");
                obj.params[i] = float(params->array[i].number);
            }
        }
        const json::Value* mat = o.get("material");
        if (!mat || mat->kind != json::Value::Kind::Object) return fail("object.material is required");
        const json::Value* kind = mat->get("kind");
        if (!kind || kind->kind != json::Value::Kind::String)
            return fail("object.material.kind is required");
        if (kind->string == "lit") obj.material.kind = MaterialKind::Lit;
        else if (kind->string == "unlit") obj.material.kind = MaterialKind::Unlit;
        else if (kind->string == "custom") obj.material.kind = MaterialKind::Custom;
        else return fail("material.kind must be lit|unlit|custom");
        if (const json::Value* col = mat->get("color");
            col && col->kind == json::Value::Kind::String) {
            if (!parse_hex(obj.material.color, col->string)) return fail("invalid material.color");
        }
        obj.material.metallic = number_or(*mat, "metallic", obj.material.metallic);
        obj.material.roughness = number_or(*mat, "roughness", obj.material.roughness);
        obj.material.emissive = number_or(*mat, "emissive", obj.material.emissive);
        if (obj.material.kind == MaterialKind::Custom) {
            const json::Value* fw = mat->get("fragment_wgsl");
            if (!fw || fw->kind != json::Value::Kind::String || fw->string.empty())
                return fail("custom material needs fragment_wgsl");
            if (fw->string.find("fn fs_main(") == std::string::npos ||
                fw->string.find("@fragment") == std::string::npos)
                return fail("custom fragment_wgsl must define @fragment fn fs_main(");
            obj.material.fragment_wgsl = fw->string;
        }
        if (const json::Value* instances = o.get("instances")) {
            if (instances->kind != json::Value::Kind::Array)
                return fail("object.instances must be an array");
            for (const json::Value& inst : instances->array) {
                if (inst.kind != json::Value::Kind::Object) return fail("instance must be an object");
                Vec3 p{0, 0, 0}, r{0, 0, 0}, s{1, 1, 1};
                if (const json::Value* v = inst.get("position"); v && !read_vec3(v, p))
                    return fail("instance.position needs 3 numbers");
                if (const json::Value* v = inst.get("rotation"); v && !read_vec3(v, r))
                    return fail("instance.rotation needs 3 numbers");
                if (const json::Value* v = inst.get("scale"); v && !read_vec3(v, s))
                    return fail("instance.scale needs 3 numbers");
                obj.instances.push_back(Mat4::translation(p) * Mat4::rotation_euler(r.x, r.y, r.z) *
                                        Mat4::scale(s));
            }
            if (obj.instances.empty()) return fail("object.instances cannot be empty");
        }
        scene.objects.push_back(std::move(obj));
    }
    return scene;
}

std::vector<SceneLibrary::DiskFile> SceneLibrary::scan() const {
    std::vector<DiskFile> files;
    for (const fs::path& root : m_roots) {
        std::error_code error;
        if (!fs::is_directory(root, error)) continue;
        for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, error),
             end;
             it != end; it.increment(error)) {
            if (error) break;
            if (!it->is_regular_file(error)) continue;
            if (it->path().extension() != ".json") continue;
            DiskFile file;
            file.path = it->path().string();
            if (!read_text(it->path(), &file.text)) continue;
            file.hash = fingerprint(file.text);
            files.push_back(std::move(file));
        }
    }
    std::sort(files.begin(), files.end(),
              [](const DiskFile& a, const DiskFile& b) { return a.path < b.path; });
    return files;
}

void SceneLibrary::apply(const std::vector<DiskFile>& files) {
    std::map<std::string, Scene3D, std::less<>> previous = std::move(m_scenes);
    m_scenes.clear();
    const auto restore_previous = [&](std::string_view id) {
        const auto it = previous.find(std::string(id));
        if (it != previous.end()) m_scenes[it->first] = it->second;
    };
    for (const assets::EmbeddedScene& embedded : assets::scenes()) {
        std::string error;
        auto parsed = load_scene_json(embedded.json, &error, embedded.path);
        if (!parsed) {
            BAMBOO_WARN("scene '%s' invalid: %s", embedded.path, error.c_str());
            restore_previous(scene_id_from_json(embedded.json));
            continue;
        }
        m_scenes[parsed->id] = std::move(*parsed);
    }
    for (const DiskFile& file : files) {
        std::string error;
        auto parsed = load_scene_json(file.text, &error, file.path);
        if (!parsed) {
            BAMBOO_WARN("%s", error.c_str());
            restore_previous(scene_id_from_json(file.text));
            continue;
        }
        m_scenes[parsed->id] = std::move(*parsed);
    }
    ++m_version;
}

void SceneLibrary::load(std::string_view asset_root) {
    m_roots = resolve_roots(asset_root);
    const std::vector<DiskFile> files = scan();
    m_hashes.clear();
    for (const DiskFile& file : files) m_hashes[file.path] = file.hash;
    apply(files);
}

bool SceneLibrary::reload_if_changed() {
    const std::vector<DiskFile> files = scan();
    std::map<std::string, std::string, std::less<>> hashes;
    for (const DiskFile& file : files) hashes[file.path] = file.hash;
    if (hashes == m_hashes) return false;
    apply(files);
    m_hashes = std::move(hashes);
    BAMBOO_INFO("scenes: %zu scene(s) after reload", m_scenes.size());
    return true;
}

const Scene3D* SceneLibrary::find(std::string_view id) const {
    const auto it = m_scenes.find(std::string(id));
    return it == m_scenes.end() ? nullptr : &it->second;
}

std::vector<const Scene3D*> SceneLibrary::scenes() const {
    std::vector<const Scene3D*> out;
    out.reserve(m_scenes.size());
    for (const auto& [id, scene] : m_scenes) {
        (void)id;
        out.push_back(&scene);
    }
    return out;
}

SceneLibrary& library() {
    static SceneLibrary instance;
    return instance;
}

bool poll_assets(bool force) {
    static auto last = std::chrono::steady_clock::now() - std::chrono::seconds(2);
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - last < std::chrono::seconds(1)) return false;
    last = now;
    SceneLibrary& lib = library();
    if (lib.size() == 0) lib.load();
    return lib.reload_if_changed();
}

} // namespace bamboo::scene3d
