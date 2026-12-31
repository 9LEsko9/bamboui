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

#include <bamboo/devtools/devtools.hpp>

#include <bamboo/core/log.hpp>

#include "inspector.hpp"
#include "protocol.hpp"
#include "server.hpp"
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <thread>

#if defined(__unix__) || defined(__APPLE__)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace bamboo::devtools {

namespace {

std::unique_ptr<detail::Server> g_server;
uint64_t g_seq = 0;
double g_last_publish = 0.0;

double now_seconds() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

std::string capability_token() {
    try {
        std::random_device random;
        std::string token;
        token.reserve(64);
        for (int i = 0; i < 8; ++i) {
            char part[9];
            std::snprintf(part, sizeof(part), "%08x", random());
            token += part;
        }
        return token;
    } catch (...) {
        return {};
    }
}

// ── snapshot serialization ─────────────────────────────────────────────────

void field_number(std::string& out, std::string_view key, double value, int decimals = 1) {
    char buffer[64];
    const std::string name(key);
    std::snprintf(buffer, sizeof(buffer), "%s=%.*f\t", name.c_str(), decimals, value);
    out += buffer;
}

void field_int(std::string& out, std::string_view key, int value) {
    out += key;
    out += '=';
    out += std::to_string(value);
    out += '\t';
}

void field_text(std::string& out, std::string_view key, std::string_view value) {
    out += key;
    out += '=';
    out += protocol::escape(value);
    out += '\t';
}

// Node labels come from user text, which can be long and can carry newlines.
std::string_view clip(std::string_view value, size_t limit) { return value.substr(0, limit); }

void forward_log(LogLevel level, std::string_view text) {
    if (!g_server) return;
    std::string line = "log\tlevel=";
    line += std::to_string(int(level));
    line += "\ttext=";
    line += protocol::escape(text);
    line += '\n';
    g_server->send(std::move(line));
}

// ── process spawn ──────────────────────────────────────────────────────────

std::filesystem::path devtools_binary() {
    if (const char* explicit_path = std::getenv("BAMBOO_DEVTOOLS_BIN")) {
        if (*explicit_path) return std::filesystem::path(explicit_path);
    }
#if defined(__unix__) || defined(__APPLE__)
    std::error_code error;
    const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) {
        const std::filesystem::path sibling = self.parent_path() / "bamboo_devtools";
        if (std::filesystem::exists(sibling)) return sibling;
    }
#endif
    return {};
}

bool spawn_window(int port, std::string_view token) {
#if defined(__unix__) || defined(__APPLE__)
    static bool ignore_pipe = false;
    if (!ignore_pipe) {
        ::signal(SIGPIPE, SIG_IGN);
        ignore_pipe = true;
    }
    const std::filesystem::path binary = devtools_binary();
    const std::string port_argument = "--port=" + std::to_string(port);
    const std::string token_argument = "--token=" + std::string(token);
    const pid_t pid = ::fork();
    if (pid < 0) return false;
    if (pid == 0) {
        // Detach: the inspector outlives a reload of the app's own sources and
        // must not share its stdio. Fork once more and let the intermediate
        // die so init reparents (and reaps) the inspector instead of leaving
        // a zombie under the app when it eventually exits.
        ::setsid();
        const pid_t leaf = ::fork();
        if (leaf < 0) ::_exit(127);
        if (leaf > 0) ::_exit(0);
        // An inspector must never open an inspector of its own: a spawn chain
        // would follow the env flag that started this one.
        ::unsetenv("BAMBOO_DEVTOOLS");
        if (std::FILE* sink = std::fopen("/dev/null", "w")) {
            ::dup2(fileno(sink), STDOUT_FILENO);
            ::dup2(fileno(sink), STDERR_FILENO);
            std::fclose(sink);
        }
        if (!binary.empty()) {
            ::execl(binary.c_str(), "bamboo_devtools", port_argument.c_str(),
                    token_argument.c_str(),
                    static_cast<char*>(nullptr));
        }
        ::execlp("bamboo_devtools", "bamboo_devtools", port_argument.c_str(),
                 token_argument.c_str(),
                 static_cast<char*>(nullptr));
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    return true;
#else
    (void)port;
    (void)token;
    return false;
#endif
}

} // namespace

bool enabled() {
    const char* value = std::getenv("BAMBOO_DEVTOOLS");
    return value && *value && std::strcmp(value, "0") != 0;
}

bool attached() { return g_server != nullptr; }

bool window_closed() { return g_server != nullptr && g_server->window_closed(); }

int port() { return g_server ? g_server->port() : 0; }

bool picking() { return detail::picking(); }
void set_picking(bool on) { detail::set_picking(on); }
NodeId selected() { return detail::selected(); }
void select(NodeId id) { detail::select(id); }
bool layout_overlay() { return detail::layout_overlay(); }
void set_layout_overlay(bool on) { detail::set_layout_overlay(on, true); }

bool open() {
    if (g_server) return true;
    const std::string token = capability_token();
    if (token.empty()) {
        BAMBOO_WARN("devtools: could not generate an authentication token");
        return false;
    }
    auto server = std::make_unique<detail::Server>(token);
    if (!server->start()) {
        BAMBOO_WARN("devtools: could not open a loopback listener");
        return false;
    }
    g_server = std::move(server);
    set_log_sink(forward_log);
    if (!spawn_window(g_server->port(), token)) {
        BAMBOO_WARN("devtools: inspector window could not be started on this platform");
    }
    if (const char* overlay = std::getenv("BAMBOO_DEVTOOLS_LAYOUT_OVERLAY")) {
        if (*overlay && std::atoi(overlay) != 0) detail::set_layout_overlay(true);
    }
    BAMBOO_INFO("devtools: inspector on 127.0.0.1:%d (F12 toggles)", g_server->port());
    return true;
}

void close() {
    if (!g_server) return;
    detail::reset();
    g_server->publish(std::string("bye\n"));
    // Give the window a moment to read the goodbye before the socket closes.
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    g_server->stop();
    g_server.reset();
    set_log_sink({});
}

bool toggle() {
    if (g_server) {
        close();
        return false;
    }
    return open();
}

void publish(const Frame& frame, std::string_view title, float scale) {
    if (!g_server) return;
    // An inspector reads a tree, not a frame rate: ~25 snapshots per second is
    // enough to watch a drag and keeps serialization off the hot path.
    const double now = now_seconds();
    if (now - g_last_publish < 0.04) return;
    g_last_publish = now;

    std::string out;
    out.reserve(128 + frame.node_count() * 96);
    out += "frame\tseq=";
    out += std::to_string(++g_seq);
    out += '\t';
    field_number(out, "w", frame.viewport().w);
    field_number(out, "h", frame.viewport().h);
    field_number(out, "scale", scale, 2);
    field_text(out, "title", title);
    // The picker travels with every frame instead of as its own message: the
    // window always needs both, and one line keeps them consistent.
    field_int(out, "hover", int(detail::hovered()));
    field_int(out, "sel", int(detail::selected()));
    field_text(out, "update", update_mode_name(frame.update_mode()));
    field_int(out, "overlay", detail::layout_overlay() ? 1 : 0);
    out += '\n';

    for (NodeId id = 0; id < frame.node_count(); ++id) {
        const Node& node = frame.node(id);
        // The inspector's own highlight is not part of the app's tree.
        if (node.inspector_chrome) continue;
        out += "node\t";
        field_int(out, "id", int(id));
        field_int(out, "parent", node.parent == kInvalidNode ? int(id) : int(node.parent));
        field_int(out, "kind", int(node.kind));
        field_number(out, "x", node.rect.x);
        field_number(out, "y", node.rect.y);
        field_number(out, "w", node.rect.w);
        field_number(out, "h", node.rect.h);
        field_int(out, "dir", int(node.style.direction));
        field_number(out, "gap", node.style.gap);
        field_number(out, "pad", node.style.padding.left);
        field_int(out, "shape", int(node.shape_paint.kind));
        field_int(out, "caret", int(node.caret));
        field_int(out, "focused", node.focused ? 1 : 0);
        bool overflow = false;
        float overflow_px = 0.0f;
        if (node.parent != kInvalidNode && node.parent != id &&
            node.parent < frame.node_count() &&
            !frame.node(node.parent).inspector_chrome &&
            rect_overflows_parent(node.rect, frame.node(node.parent).rect)) {
            const Rect& parent_rect = frame.node(node.parent).rect;
            overflow = true;
            overflow_px = std::max(
                {parent_rect.x - node.rect.x, parent_rect.y - node.rect.y,
                 node.rect.x + node.rect.w - (parent_rect.x + parent_rect.w),
                 node.rect.y + node.rect.h - (parent_rect.y + parent_rect.h)});
            overflow_px = std::max(0.0f, overflow_px);
        }
        field_int(out, "overflow", overflow ? 1 : 0);
        if (overflow) field_number(out, "overflow_px", overflow_px);
        if (!node.key.empty()) field_text(out, "key", clip(node.key, 48));
        if (!node.text.empty()) field_text(out, "text", clip(node.text, 96));
        out += '\n';
    }
    out += "end\n";
    g_server->publish(std::move(out));
}

namespace detail {

void send_to_window(std::string line) {
    if (g_server) g_server->send(std::move(line));
}

bool take_command(std::string& line) { return g_server && g_server->take(line); }

} // namespace detail

} // namespace bamboo::devtools
