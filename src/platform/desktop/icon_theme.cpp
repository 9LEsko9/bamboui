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

#include <bamboo/platform/desktop/IconTheme.hpp>
#include <bamboo/platform/desktop/DesktopEntry.hpp>
#include <bamboo/platform/desktop/IconImage.hpp>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#endif

#if !defined(_WIN32)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace bamboo::desktop {
namespace {

namespace fs = std::filesystem;

// Named protocol/environment constants (XDG Base Directory spec, packaging
// markers and desktop cache tools) instead of magic strings in the logic.
constexpr const char* kHomeEnv = "HOME";
constexpr const char* kXdgDataHomeEnv = "XDG_DATA_HOME";
constexpr const char* kXdgDataDirsEnv = "XDG_DATA_DIRS";
constexpr const char* kXdgConfigHomeEnv = "XDG_CONFIG_HOME";
constexpr const char* kXdgCacheHomeEnv = "XDG_CACHE_HOME";
constexpr const char* kDefaultDataHomeRel = ".local/share";
constexpr const char* kDefaultConfigHomeRel = ".config";
constexpr const char* kDefaultCacheHomeRel = ".cache";
constexpr const char* kDefaultDataDirs = "/usr/local/share:/usr/share";
constexpr const char* kDefaultDataDirLocal = "/usr/local/share";
constexpr const char* kDefaultDataDirSystem = "/usr/share";
constexpr const char* kFlatpakIdEnv = "FLATPAK_ID";
constexpr const char* kSnapEnv = "SNAP";
constexpr const char* kAppImageEnv = "APPIMAGE";
constexpr const char* kUpdateDesktopDatabaseTool = "update-desktop-database";
constexpr const char* kGtkUpdateIconCacheTool = "gtk-update-icon-cache";
constexpr const char* kHicolorIndexTheme = "index.theme";
constexpr const char* kApplicationsDir = "applications";
constexpr const char* kIconsDir = "icons";
constexpr const char* kHicolorDir = "hicolor";
constexpr const char* kMetainfoDir = "metainfo";
constexpr const char* kBambooStateDir = "bamboo";
constexpr const char* kDesktopIntegrationStateDir = "desktop-integration";

std::string env_value(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

std::string home_dir() {
    const std::string home = env_value(kHomeEnv);
    return home.empty() ? std::string(".") : home;
}

bool is_absolute_path(const std::string& path) {
    if (path.empty()) return false;
    return fs::path(path).is_absolute();
}

std::string fallback_xdg(const char* var, const char* suffix) {
    const std::string value = env_value(var);
    if (!value.empty() && is_absolute_path(value)) return value;
    return (fs::path(home_dir()) / suffix).string();
}

bool read_file_bytes(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream ss;
    ss << file.rdbuf();
    out = ss.str();
    return true;
}

bool file_exists(const fs::path& path) {
    std::error_code ec;
    return fs::exists(path, ec);
}

bool write_atomic(const fs::path& target, const std::string& bytes, std::string* error) {
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            if (error) *error = "cannot create directory " + target.parent_path().string() +
                                ": " + ec.message();
            return false;
        }
    }
    static std::atomic<unsigned long long> counter{0};
    const std::string suffix = ".tmp." + std::to_string(++counter);
    const fs::path tmp = target.string() + suffix;
    {
        std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error) *error = "cannot write temporary file " + tmp.string();
            return false;
        }
        file.write(bytes.data(), std::streamsize(bytes.size()));
        file.flush();
        if (!file) {
            if (error) *error = "write failed for " + tmp.string();
            fs::remove(tmp, ec);
            return false;
        }
    }
#if defined(_WIN32)
    if (!MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING |
                                                   MOVEFILE_WRITE_THROUGH)) {
        ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
    }
#else
    fs::rename(tmp, target, ec);
#endif
    if (ec) {
        if (error) *error = "cannot rename " + tmp.string() + " -> " + target.string() +
                            ": " + ec.message();
        std::error_code ignored;
        fs::remove(tmp, ignored);
        return false;
    }
    return true;
}

bool safe_relative(const std::string& rel) {
    if (rel.empty()) return false;
    fs::path p(rel);
    if (p.is_absolute()) return false;
    for (const auto& part : p) {
        if (part == "..") return false;
    }
    return true;
}

std::string managed_svg(std::string svg) {
    if (svg.find(defaults::managed_xml_marker) != std::string::npos) return svg;
    const std::string comment = "<!-- " + std::string(defaults::managed_xml_marker) + " -->\n";
    if (svg.starts_with("<?xml")) {
        const std::size_t end = svg.find("?>");
        if (end != std::string::npos) {
            const std::size_t insert = end + 2;
            std::string out = svg.substr(0, insert);
            out += "\n";
            out += comment;
            out += svg.substr(insert);
            return out;
        }
    }
    return comment + svg;
}

bool svg_is_managed(std::string_view svg) {
    return svg.find(defaults::managed_xml_marker) != std::string_view::npos;
}

bool metainfo_is_managed(std::string_view xml) {
    return xml.find(defaults::managed_xml_marker) != std::string_view::npos;
}

std::string state_relpath(std::string_view app_id) {
    return std::string(kBambooStateDir) + "/" + kDesktopIntegrationStateDir + "/" + std::string(app_id) + ".manifest";
}

bool read_state_manifest(const fs::path& data_home, std::string_view app_id,
                         std::vector<std::string>& paths) {
    paths.clear();
    std::string text;
    if (!read_file_bytes((data_home / state_relpath(app_id)).string(), text)) {
        return false;
    }
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (safe_relative(line)) paths.push_back(line);
    }
    return true;
}

std::string render_state_manifest(const std::vector<std::string>& relpaths) {
    std::ostringstream out;
    out << "# " << defaults::managed_xml_marker << "\n";
    for (const auto& rel : relpaths) out << rel << "\n";
    return out.str();
}

#if !defined(_WIN32)
void run_tool_best_effort(const char* tool, const std::vector<std::string>& args) {
    if (!tool || !*tool) return;
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(tool));
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, tool, nullptr, nullptr, argv.data(), environ);
    if (rc != 0) return;
    int status = 0;
    // The tools finish in milliseconds; avoid hanging a hung external process.
    // waitpid is fine for the short-lived cache helpers.
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }
}
#endif

void refresh_caches(const fs::path& data_home) {
#if !defined(_WIN32)
    const fs::path apps = data_home / kApplicationsDir;
    if (file_exists(apps)) {
        run_tool_best_effort(kUpdateDesktopDatabaseTool,
                             {"-q", apps.string()});
    }
    const fs::path hicolor = data_home / kIconsDir / kHicolorDir;
    // gtk-update-icon-cache requires an index.theme; the per-user hicolor
    // directory inherits the system theme and usually has none.
    if (file_exists(hicolor) && file_exists(hicolor / kHicolorIndexTheme)) {
        run_tool_best_effort(kGtkUpdateIconCacheTool,
                             {"-q", "-t", "-f", hicolor.string()});
    }
#else
    (void)data_home;
#endif
}

struct PlannedFile {
    std::string relpath;
    std::string bytes;
    enum class Kind { Desktop, Metainfo, Svg, Png } kind = Kind::Png;
};

bool check_managed_file(const PlannedFile& file, const fs::path& target,
                        const std::set<std::string>& old_state, bool force,
                        std::string* error) {
    if (!file_exists(target)) return true;
    std::string existing;
    if (!read_file_bytes(target.string(), existing)) {
        if (error) *error = "cannot read existing file: " + target.string();
        return false;
    }
    if (existing == file.bytes) return true;
    if (force) return true;
    bool owned = old_state.count(file.relpath) > 0;
    if (file.kind == PlannedFile::Kind::Desktop) {
        owned = desktop_entry_is_managed(existing);
    } else if (file.kind == PlannedFile::Kind::Metainfo) {
        owned = metainfo_is_managed(existing);
    } else if (file.kind == PlannedFile::Kind::Svg) {
        owned = svg_is_managed(existing);
    }
    if (!owned) {
        if (error) {
            *error = "refusing to overwrite unmanaged file " + target.string() +
                     " (use force to replace it)";
        }
        return false;
    }
    return true;
}

void parse_desktop_icon(std::string_view content, std::string& icon_name) {
    std::istringstream in{std::string(content)};
    std::string line;
    bool in_main = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "[Desktop Entry]") {
            in_main = true;
            continue;
        }
        if (!line.empty() && line[0] == '[') {
            in_main = false;
            continue;
        }
        if (in_main && line.starts_with("Icon=")) {
            icon_name = line.substr(5);
            return;
        }
    }
}

} // namespace

XdgPaths xdg_paths_from_env() {
    XdgPaths paths;
    paths.data_home = fallback_xdg(kXdgDataHomeEnv, kDefaultDataHomeRel);
    paths.config_home = fallback_xdg(kXdgConfigHomeEnv, kDefaultConfigHomeRel);
    paths.cache_home = fallback_xdg(kXdgCacheHomeEnv, kDefaultCacheHomeRel);
    paths.data_dirs = xdg_data_dirs_from_env();
    return paths;
}

std::string xdg_data_home_from_env() {
    return fallback_xdg(kXdgDataHomeEnv, kDefaultDataHomeRel);
}

std::vector<std::string> xdg_data_dirs_from_env() {
    const std::string raw = env_value(kXdgDataDirsEnv);
    const std::string effective = raw.empty() ? std::string(kDefaultDataDirs) : raw;
    std::vector<std::string> dirs;
    std::size_t start = 0;
    while (start <= effective.size()) {
        const std::size_t colon = effective.find(':', start);
        const std::size_t end = colon == std::string::npos ? effective.size() : colon;
        if (end > start) {
            const std::string part = effective.substr(start, end - start);
            if (is_absolute_path(part)) dirs.push_back(part);
        }
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    if (dirs.empty()) {
        dirs = {kDefaultDataDirLocal, kDefaultDataDirSystem};
    }
    return dirs;
}

PackagingEnvironment detect_packaging_environment() {
    if (!env_value(kFlatpakIdEnv).empty()) return PackagingEnvironment::Flatpak;
    if (!env_value(kSnapEnv).empty()) return PackagingEnvironment::Snap;
    if (!env_value(kAppImageEnv).empty()) return PackagingEnvironment::AppImage;
    return PackagingEnvironment::None;
}

const char* packaging_environment_name(PackagingEnvironment env) {
    switch (env) {
    case PackagingEnvironment::Flatpak: return "flatpak";
    case PackagingEnvironment::Snap: return "snap";
    case PackagingEnvironment::AppImage: return "appimage";
    case PackagingEnvironment::None:
    default: return "none";
    }
}

std::string packaging_environment_detail() {
    switch (detect_packaging_environment()) {
    case PackagingEnvironment::Flatpak: return std::string(kFlatpakIdEnv) + "=" + env_value(kFlatpakIdEnv);
    case PackagingEnvironment::Snap: return std::string(kSnapEnv) + "=" + env_value(kSnapEnv);
    case PackagingEnvironment::AppImage: return std::string(kAppImageEnv) + "=" + env_value(kAppImageEnv);
    case PackagingEnvironment::None:
    default: return {};
    }
}

bool desktop_entry_is_managed(std::string_view content) {
    const std::string needle = std::string(defaults::managed_marker_key) + "=" +
                               defaults::managed_marker_value;
    std::istringstream in{std::string(content)};
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == needle) return true;
    }
    return false;
}

std::vector<std::string> hicolor_icon_relpaths(const AppIdentity& identity) {
    std::vector<std::string> paths;
    const std::string icon_name = resolved_icon_name(identity);
    std::set<int> sizes;
    for (const auto& bitmap : identity.icon.bitmaps) {
        if (bitmap.width > 0) sizes.insert(bitmap.width);
    }
    for (int size : sizes) {
        paths.push_back("icons/hicolor/" + std::to_string(size) + "x" +
                        std::to_string(size) + "/apps/" + icon_name + ".png");
    }
    if (!identity.icon.svg.empty()) {
        paths.push_back("icons/hicolor/scalable/apps/" + icon_name + ".svg");
    }
    if (!identity.icon.symbolic_svg.empty()) {
        paths.push_back("icons/hicolor/symbolic/apps/" + icon_name + "-symbolic.svg");
    }
    return paths;
}

DesktopInstallResult install_desktop_integration(const AppIdentity& identity,
                                                 const DesktopInstallOptions& options) {
    DesktopInstallResult result;
    const PackagingEnvironment packaged = detect_packaging_environment();
    if (packaged != PackagingEnvironment::None && !options.allow_packaged) {
        result.ok = true;
        result.skipped = true;
        result.message = "skipped: running inside " +
                         std::string(packaging_environment_name(packaged)) + " (" +
                         packaging_environment_detail() + ")";
        return result;
    }
    if (!valid_app_id(identity.app_id)) {
        result.message = "invalid app_id: " + identity.app_id;
        return result;
    }
    const DesktopOptions& d = identity.desktop;
    if (d.name.empty() || d.comment.empty()) {
        result.message = "identity.desktop.name and comment are required";
        return result;
    }
    if (identity.icon.bitmaps.empty() && identity.icon.svg.empty() &&
        identity.icon.symbolic_svg.empty()) {
        result.message = "identity has no icon bitmaps or SVG";
        return result;
    }

    const fs::path data_home(xdg_data_home_from_env());
    const std::string icon_name = resolved_icon_name(identity);
    std::vector<PlannedFile> planned;

    {
        PlannedFile f;
        f.relpath = "applications/" + desktop_file_name(identity.app_id);
        f.bytes = render_desktop_entry(identity, true);
        f.kind = PlannedFile::Kind::Desktop;
        planned.push_back(std::move(f));
    }
    if (!identity.icon.svg.empty()) {
        PlannedFile f;
        f.relpath = "icons/hicolor/scalable/apps/" + icon_name + ".svg";
        f.bytes = managed_svg(identity.icon.svg);
        f.kind = PlannedFile::Kind::Svg;
        planned.push_back(std::move(f));
    }
    if (!identity.icon.symbolic_svg.empty()) {
        PlannedFile f;
        f.relpath = "icons/hicolor/symbolic/apps/" + icon_name + "-symbolic.svg";
        f.bytes = managed_svg(identity.icon.symbolic_svg);
        f.kind = PlannedFile::Kind::Svg;
        planned.push_back(std::move(f));
    }
    {
        std::set<int> seen_sizes;
        std::vector<const IconBitmap*> bitmaps;
        for (const auto& bitmap : identity.icon.bitmaps) {
            if (!bitmap.valid()) {
                result.message = "invalid icon bitmap (" +
                                 std::to_string(bitmap.width) + "x" +
                                 std::to_string(bitmap.height) + ")";
                return result;
            }
            if (!seen_sizes.insert(bitmap.width).second) {
                result.message = "duplicate icon bitmap size " +
                                 std::to_string(bitmap.width);
                return result;
            }
            bitmaps.push_back(&bitmap);
        }
        std::sort(bitmaps.begin(), bitmaps.end(),
                  [](const IconBitmap* a, const IconBitmap* b) {
                      return a->width < b->width;
                  });
        for (const IconBitmap* bitmap : bitmaps) {
            PlannedFile f;
            f.relpath = "icons/hicolor/" + std::to_string(bitmap->width) + "x" +
                        std::to_string(bitmap->height) + "/apps/" + icon_name + ".png";
            std::vector<std::uint8_t> png;
            if (!encode_png_bitmap(*bitmap, png)) {
                result.message = "failed to encode PNG for size " +
                                 std::to_string(bitmap->width);
                return result;
            }
            f.bytes.assign(png.begin(), png.end());
            f.kind = PlannedFile::Kind::Png;
            planned.push_back(std::move(f));
        }
    }
    {
        PlannedFile f;
        f.relpath = "metainfo/" + metainfo_file_name(identity.app_id);
        f.bytes = render_metainfo_xml(identity, true);
        f.kind = PlannedFile::Kind::Metainfo;
        planned.push_back(std::move(f));
    }

    std::vector<std::string> old_paths;
    read_state_manifest(data_home, identity.app_id, old_paths);
    std::set<std::string> old_set(old_paths.begin(), old_paths.end());

    // Preflight ownership checks before writing anything.
    for (const auto& file : planned) {
        if (!safe_relative(file.relpath)) {
            result.message = "internal error: unsafe relative path " + file.relpath;
            return result;
        }
        std::string check_error;
        if (!check_managed_file(file, data_home / file.relpath, old_set,
                                options.force, &check_error)) {
            result.message = check_error;
            return result;
        }
    }

    std::vector<std::string> new_relpaths;
    new_relpaths.push_back(state_relpath(identity.app_id));
    for (const auto& file : planned) {
        new_relpaths.push_back(file.relpath);
        std::string write_error;
        if (!write_atomic(data_home / file.relpath, file.bytes, &write_error)) {
            result.message = write_error;
            return result;
        }
        result.files.push_back((data_home / file.relpath).string());
    }
    std::sort(new_relpaths.begin(), new_relpaths.end());
    {
        std::string state_error;
        if (!write_atomic(data_home / state_relpath(identity.app_id),
                          render_state_manifest(new_relpaths), &state_error)) {
            result.message = state_error;
            return result;
        }
        result.files.push_back((data_home / state_relpath(identity.app_id)).string());
    }

    // Remove stale files from a previous install of the same app id.
    const std::set<std::string> new_set(new_relpaths.begin(), new_relpaths.end());
    for (const auto& old_rel : old_paths) {
        if (new_set.count(old_rel) || !safe_relative(old_rel)) continue;
        if (old_rel.rfind("applications/", 0) != 0 &&
            old_rel.rfind("icons/", 0) != 0 &&
            old_rel.rfind("metainfo/", 0) != 0) {
            continue;
        }
        std::error_code ec;
        fs::remove(data_home / old_rel, ec);
    }

    if (options.refresh_caches) refresh_caches(data_home);
    result.ok = true;
    result.message = "installed desktop integration for " + identity.app_id;
    return result;
}

DesktopInstallResult remove_desktop_integration(const std::string& app_id,
                                                const DesktopInstallOptions& options) {
    DesktopInstallResult result;
    const PackagingEnvironment packaged = detect_packaging_environment();
    if (packaged != PackagingEnvironment::None && !options.allow_packaged) {
        result.ok = true;
        result.skipped = true;
        result.message = "skipped: running inside " +
                         std::string(packaging_environment_name(packaged)) + " (" +
                         packaging_environment_detail() + ")";
        return result;
    }
    if (!valid_app_id(app_id)) {
        result.message = "invalid app_id: " + app_id;
        return result;
    }
    const fs::path data_home(xdg_data_home_from_env());
    std::vector<std::string> paths;
    const bool had_state = read_state_manifest(data_home, app_id, paths);
    if (had_state && !paths.empty()) {
        for (const auto& rel : paths) {
            if (!safe_relative(rel)) continue;
            if (rel.rfind("applications/", 0) != 0 &&
                rel.rfind("icons/", 0) != 0 &&
                rel.rfind("metainfo/", 0) != 0) {
                continue;
            }
            const fs::path target = data_home / rel;
            if (!file_exists(target)) continue;
            std::string existing;
            read_file_bytes(target.string(), existing);
            bool owned = true;
            if (rel.rfind("applications/", 0) == 0) {
                owned = desktop_entry_is_managed(existing);
            } else if (rel.rfind("metainfo/", 0) == 0) {
                owned = metainfo_is_managed(existing);
            } else if (rel.ends_with(".svg")) {
                owned = svg_is_managed(existing);
            }
            if (!owned && !options.force) {
                result.message = "refusing to remove unmanaged file " +
                                 target.string() + " (use force to remove it)";
                return result;
            }
            std::error_code ec;
            fs::remove(target, ec);
            if (!ec) result.files.push_back(target.string());
        }
        std::error_code ec;
        fs::remove(data_home / state_relpath(app_id), ec);
        result.files.push_back((data_home / state_relpath(app_id)).string());
    } else {
        // Fallback: remove a managed desktop file and its referenced icon set.
        const fs::path desktop_path = data_home / "applications" / desktop_file_name(app_id);
        if (file_exists(desktop_path)) {
            std::string content;
            if (!read_file_bytes(desktop_path.string(), content) ||
                (!desktop_entry_is_managed(content) && !options.force)) {
                result.message = "refusing to remove unmanaged file " +
                                 desktop_path.string() + " (use force to remove it)";
                return result;
            }
            std::string icon_name = app_id;
            parse_desktop_icon(content, icon_name);
            std::error_code ec;
            fs::remove(desktop_path, ec);
            if (!ec) result.files.push_back(desktop_path.string());
            const fs::path meta = data_home / "metainfo" / metainfo_file_name(app_id);
            if (file_exists(meta)) {
                std::string meta_content;
                if ((read_file_bytes(meta.string(), meta_content) &&
                     metainfo_is_managed(meta_content)) || options.force) {
                    fs::remove(meta, ec);
                    if (!ec) result.files.push_back(meta.string());
                }
            }
            const fs::path hicolor = data_home / kIconsDir / kHicolorDir;
            if (file_exists(hicolor)) {
                for (const auto& entry : fs::directory_iterator(hicolor, ec)) {
                    if (!entry.is_directory()) continue;
                    const std::string name = entry.path().filename().string();
                    if (name == "scalable" || name == "symbolic") continue;
                    const fs::path png = entry.path() / "apps" / (icon_name + ".png");
                    if (file_exists(png)) {
                        fs::remove(png, ec);
                        if (!ec) result.files.push_back(png.string());
                    }
                }
            }
            for (const auto& svg : {hicolor / "scalable" / "apps" / (icon_name + ".svg"),
                                    hicolor / "symbolic" / "apps" / (icon_name + "-symbolic.svg")}) {
                if (file_exists(svg)) {
                    fs::remove(svg, ec);
                    if (!ec) result.files.push_back(svg.string());
                }
            }
        }
    }
    if (options.refresh_caches) refresh_caches(data_home);
    result.ok = true;
    result.message = result.files.empty() ? "nothing to remove for " + app_id
                                          : "removed desktop integration for " + app_id;
    return result;
}

} // namespace bamboo::desktop
