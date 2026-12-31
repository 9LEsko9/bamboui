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

#include "client.hpp"

#include <chrono>
#include <cerrno>
#include <cstring>
#include <iterator>
#include <string>

#if defined(__unix__) || defined(__APPLE__)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace devtools_app {

using namespace bamboo::devtools;

namespace {

#if defined(__unix__) || defined(__APPLE__)
bool write_all(int fd, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
#ifdef MSG_NOSIGNAL
        const ssize_t written = ::send(fd, data.data() + sent, data.size() - sent,
                                       MSG_NOSIGNAL);
#else
        const ssize_t written = ::send(fd, data.data() + sent, data.size() - sent, 0);
#endif
        if (written > 0) {
            sent += size_t(written);
            continue;
        }
        if (written < 0 && errno == EINTR) continue;
        return false;
    }
    return true;
}
#endif

} // namespace

Client::~Client() { stop(); }

void Client::connect(int port, std::string token) {
    if (m_running) return;
    m_running = true;
    m_thread = std::thread([this, port, token = std::move(token)] { run(port, token); });
}

void Client::stop() {
    m_running = false;
#if defined(__unix__) || defined(__APPLE__)
    const int fd = m_fd.exchange(-1);
    if (fd >= 0) {
        ::shutdown(fd, SHUT_RDWR);
    }
#endif
    if (m_thread.joinable()) m_thread.join();
}

void Client::send(std::string message) {
#if defined(__unix__) || defined(__APPLE__)
    std::lock_guard lock(m_send_mutex);
    const int fd = m_fd.load();
    if (fd < 0) return;
    write_all(fd, message);
#endif
}

bool Client::poll(protocol::DevSnapshot& snapshot, std::vector<protocol::DevLog>& logs) {
    std::lock_guard lock(m_mutex);
    bool changed = false;
    if (m_picking.load() != m_picking_seen) {
        m_picking_seen = m_picking.load();
        changed = true;
    }
    if (m_snapshot.valid && m_snapshot.seq != m_taken_seq) {
        snapshot = m_snapshot;
        m_taken_seq = m_snapshot.seq;
        m_overlay = m_snapshot.overlay;
        changed = true;
    }
    if (!m_logs.empty()) {
        logs.insert(logs.end(), std::make_move_iterator(m_logs.begin()),
                    std::make_move_iterator(m_logs.end()));
        m_logs.clear();
        changed = true;
    }
    // The console keeps a bounded history; a long session must not grow it.
    if (logs.size() > 600) logs.erase(logs.begin(), logs.begin() + long(logs.size() - 600));
    return changed;
}

void Client::run(int port, std::string token) {
#if defined(__unix__) || defined(__APPLE__)
    ::signal(SIGPIPE, SIG_IGN);
    int fd = -1;
    while (m_running && fd < 0) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(uint16_t(port));
        if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
            ::close(fd);
            fd = -1;
            // The app spawns us right after listening; a few retries cover the
            // window between process start and the listener accepting.
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    if (fd < 0) return;
    const std::string auth = "auth\ttoken=" + token + '\n';
    if (!write_all(fd, auth)) {
        ::close(fd);
        return;
    }
    m_fd = fd;
    m_connected = true;

    std::string buffer;
    buffer.reserve(1 << 16);
    protocol::DevSnapshot pending{};
    char chunk[8192];
    bool open = true;
    while (m_running && open) {
        const ssize_t received = ::recv(fd, chunk, sizeof(chunk), 0);
        if (received <= 0) break;
        buffer.append(chunk, size_t(received));

        size_t start = 0;
        while (true) {
            const size_t newline = buffer.find('\n', start);
            if (newline == std::string::npos) break;
            const std::string line = buffer.substr(start, newline - start);
            start = newline + 1;

            const protocol::Fields fields = protocol::parse(line);
            if (fields.type == "frame") {
                pending = {};
                pending.seq = uint64_t(fields.integer("seq"));
                pending.w = fields.number("w");
                pending.h = fields.number("h");
                pending.scale = fields.number("scale", 1.0f);
                pending.title = fields.text("title");
                pending.hover = fields.integer("hover", -1);
                pending.selected = fields.integer("sel", -1);
                pending.overlay = fields.integer("overlay", 0) != 0;
                pending.update = fields.text("update");
                pending.valid = true;
            } else if (fields.type == "node") {
                protocol::DevNode node;
                node.id = fields.integer("id");
                node.parent = fields.integer("parent");
                node.kind = fields.integer("kind");
                node.direction = fields.integer("dir");
                node.shape = fields.integer("shape");
                node.x = fields.number("x");
                node.y = fields.number("y");
                node.w = fields.number("w");
                node.h = fields.number("h");
                node.gap = fields.number("gap");
                node.pad = fields.number("pad");
                node.overflow = fields.integer("overflow", 0);
                node.overflow_px = fields.number("overflow_px");
                node.key = fields.text("key");
                node.text = fields.text("text");
                pending.nodes.push_back(std::move(node));
            } else if (fields.type == "end") {
                std::lock_guard lock(m_mutex);
                m_snapshot = std::move(pending);
                pending = {};
            } else if (fields.type == "log") {
                std::lock_guard lock(m_mutex);
                if (m_logs.size() >= 256) m_logs.erase(m_logs.begin());
                m_logs.push_back({fields.integer("level", 1), fields.text("text")});
            } else if (fields.type == "pick") {
                m_picking = fields.integer("mode", 0) != 0;
            } else if (fields.type == "overlay") {
                m_overlay = fields.integer("mode", 0) != 0;
            } else if (fields.type == "bye") {
                open = false;
                break;
            }
        }
        buffer.erase(0, start);
    }

    m_connected = false;
    {
        std::lock_guard send_lock(m_send_mutex);
        m_fd.store(-1);
        ::close(fd);
    }
#endif
}

Client& client() {
    static Client instance;
    return instance;
}

} // namespace devtools_app
