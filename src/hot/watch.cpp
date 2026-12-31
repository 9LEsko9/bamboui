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

#include "watch.hpp"

#include <algorithm>
#include <cstring>
#include <set>
#include <system_error>

#if defined(__linux__)
#include <sys/inotify.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace bamboo::hot {
namespace {

// Build outputs and vendor trees are never sources of an app edit; walking
// them would make every poll scale with the build directory.
bool skip_directory(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    if (name.empty()) return false;
    if (name == ".git" || name == "node_modules" || name == ".cache" ||
        name == "third_party" || name == "out") {
        return true;
    }
    return name.rfind("build", 0) == 0 || name.rfind(".bamboo", 0) == 0;
}

double steady_ms() {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

} // namespace

bool watched_extension(const std::string& path) {
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos) return false;
    const std::string extension = path.substr(dot);
    return extension == ".cpp" || extension == ".cc" || extension == ".cxx" ||
           extension == ".hpp" || extension == ".hh" || extension == ".h" ||
           extension == ".hxx" || extension == ".inl" || extension == ".json" ||
           extension == ".wgsl";
}

Watcher::Watcher(std::vector<std::string> roots, double debounce_ms)
    : m_debounce_ms(debounce_ms) {
    for (const std::string& root : roots) {
        std::error_code error;
        if (root.empty() || !std::filesystem::exists(root, error)) continue;
        m_roots.emplace_back(root);
    }

#if defined(__linux__)
    // A directory tree is what an app is: watch every directory under each
    // root, so an edit anywhere is an event instead of a scheduled rescan.
    m_notify = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_notify >= 0) {
        for (const std::filesystem::path& root : m_roots) {
            std::error_code error;
            if (std::filesystem::is_regular_file(root, error)) {
                watch_tree(root.parent_path(), 0);
            } else {
                watch_tree(root, 0);
            }
        }
        m_event_based = !m_watches.empty();
    }
    if (!m_event_based && m_notify >= 0) {
        ::close(m_notify);
        m_notify = -1;
    }
#endif

    prime();
}

Watcher::~Watcher() {
#if defined(__linux__)
    if (m_notify >= 0) ::close(m_notify);
    m_notify = -1;
#endif
}

#if defined(__linux__)
void Watcher::watch_tree(const std::filesystem::path& dir, int depth) {
    if (m_notify < 0 || depth > 12) return;
    constexpr uint32_t mask = IN_CLOSE_WRITE | IN_MODIFY | IN_ATTRIB | IN_CREATE |
                              IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM;
    const int watch = ::inotify_add_watch(m_notify, dir.c_str(), mask);
    if (watch >= 0) m_watches[watch] = dir;

    std::error_code error;
    std::filesystem::recursive_directory_iterator entry(
        dir, std::filesystem::directory_options::follow_directory_symlink |
                 std::filesystem::directory_options::skip_permission_denied,
        error);
    if (error) return;
    std::set<std::filesystem::path> visited;
    if (const auto canonical = std::filesystem::weakly_canonical(dir, error); !error) {
        visited.insert(canonical);
    }
    const std::filesystem::recursive_directory_iterator end;
    for (; entry != end; entry.increment(error)) {
        if (error) {
            error.clear();
            continue;
        }
        std::error_code type_error;
        if (!entry->is_directory(type_error)) continue;
        if (skip_directory(entry->path())) {
            entry.disable_recursion_pending();
            continue;
        }
        const auto canonical = std::filesystem::weakly_canonical(entry->path(), type_error);
        if (type_error || !visited.insert(canonical).second) {
            entry.disable_recursion_pending();
            continue;
        }
        const int sub = ::inotify_add_watch(m_notify, entry->path().c_str(), mask);
        if (sub >= 0) m_watches[sub] = entry->path();
    }
}

bool Watcher::drain() {
    bool changed = false;
    alignas(inotify_event) char buffer[8192];
    for (;;) {
        const ssize_t count = ::read(m_notify, buffer, sizeof buffer);
        if (count <= 0) {
            if (count < 0 && errno == EINTR) continue;
            break;
        }
        for (char* at = buffer; at < buffer + count;) {
            const auto* event = reinterpret_cast<const inotify_event*>(at);
            at += sizeof(inotify_event) + event->len;

            if (event->mask & IN_Q_OVERFLOW) {
                changed = true;
                continue;
            }
            const auto it = m_watches.find(event->wd);
            if (event->mask & IN_IGNORED) {
                m_watches.erase(event->wd);
                continue;
            }
            if (it == m_watches.end()) continue;

            if (event->mask & IN_ISDIR) {
                // A new directory must be watched too, or edits inside it are
                // invisible until restart.
                if ((event->mask & (IN_CREATE | IN_MOVED_TO)) && event->len > 0) {
                    const std::filesystem::path created = it->second / event->name;
                    std::error_code error;
                    if (std::filesystem::is_directory(created, error) &&
                        !skip_directory(created)) {
                        watch_tree(created, 1);
                    }
                }
                continue;
            }
            if (event->len == 0 || !watched_extension(std::string(event->name))) continue;
            changed = true;
        }
    }
    return changed;
}
#endif

bool Watcher::changed() {
#if defined(__linux__)
    if (m_event_based) return drain();
#endif
    return scan();
}

void Watcher::prime() {
    m_stamps.clear();
    changed(); // discard whatever the tree looks like now
    m_pending = false;
    m_last_edit_ms = 0.0;
}

bool Watcher::scan() {
    std::map<std::string, std::filesystem::file_time_type> current;
    std::set<std::filesystem::path> visited;
    for (const std::filesystem::path& root : m_roots) {
        std::error_code error;
        if (std::filesystem::is_regular_file(root, error)) {
            const auto stamp = std::filesystem::last_write_time(root, error);
            if (error) continue;
            const std::string key = root.string();
            current[key] = stamp;
            continue;
        }

        // Symlinked source trees are common in monorepos; follow them but let
        // errors (permissions, dangling links) end that branch quietly.
        std::filesystem::recursive_directory_iterator entry(
            root, std::filesystem::directory_options::follow_directory_symlink |
                      std::filesystem::directory_options::skip_permission_denied,
            error);
        if (error) continue;
        if (const auto canonical = std::filesystem::weakly_canonical(root, error); !error) {
            visited.insert(canonical);
        }
        const std::filesystem::recursive_directory_iterator end;
        for (; entry != end; entry.increment(error)) {
            if (error) {
                error.clear();
                continue;
            }
            const std::filesystem::path& path = entry->path();
            if (entry->is_directory(error)) {
                if (skip_directory(path)) {
                    entry.disable_recursion_pending();
                    continue;
                }
                std::error_code canonical_error;
                const auto canonical = std::filesystem::weakly_canonical(path, canonical_error);
                if (canonical_error || !visited.insert(canonical).second) {
                    entry.disable_recursion_pending();
                }
                continue;
            }
            if (!entry->is_regular_file(error) || !watched_extension(path.string())) {
                continue;
            }

            const auto stamp = entry->last_write_time(error);
            if (error) {
                error.clear();
                continue;
            }
            const std::string key = path.string();
            current[key] = stamp;
        }
    }
    const bool changed_now = current != m_stamps;
    m_stamps.swap(current);
    return changed_now;
}

bool Watcher::poll() {
    if (changed()) {
        m_pending = true;
        m_last_change = std::chrono::steady_clock::now();
        m_last_edit_ms = steady_ms();
        return false;
    }
    if (!m_pending) return false;

    const auto elapsed = std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - m_last_change)
                             .count();
    if (elapsed < m_debounce_ms) return false;
    m_pending = false;
    return true;
}

void Watcher::mark_clean() {
    changed();
    m_pending = false;
}

} // namespace bamboo::hot
