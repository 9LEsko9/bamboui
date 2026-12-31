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

#include "server.hpp"

#include <bamboo/core/log.hpp>

#include <chrono>
#include <cstring>

#if defined(__unix__) || defined(__APPLE__)

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#endif

namespace bamboo::devtools::detail {

namespace {

#if defined(__unix__) || defined(__APPLE__)

bool write_all(int fd, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t written =
#ifdef MSG_NOSIGNAL
            ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
#else
            ::send(fd, data.data() + sent, data.size() - sent, 0);
#endif
        if (written <= 0) return false;
        sent += size_t(written);
    }
    return true;
}

bool authenticate(int fd, const std::string& token, std::string& incoming,
                  const std::atomic<bool>& running) {
    const std::string expected = "auth\ttoken=" + token;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (running) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        pollfd readable{fd, POLLIN | POLLHUP | POLLERR, 0};
        const int ready = ::poll(&readable, 1, 100);
        if (ready < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (ready == 0) continue;
        if (readable.revents & (POLLERR | POLLNVAL)) return false;
        char chunk[1024];
        const ssize_t got = ::recv(fd, chunk, sizeof(chunk), MSG_DONTWAIT);
        if (got <= 0) return false;
        incoming.append(chunk, size_t(got));
        if (incoming.size() > 4096) return false;
        const size_t newline = incoming.find('\n');
        if (newline == std::string::npos) continue;
        if (incoming.compare(0, newline, expected) != 0) return false;
        incoming.erase(0, newline + 1);
        return true;
    }
    return false;
}

#endif

} // namespace

Server::~Server() { stop(); }

bool Server::start() {
#if defined(__unix__) || defined(__APPLE__)
    if (m_running) return true;
    const int listen = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen < 0) return false;

    int reuse = 1;
    ::setsockopt(listen, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    // Loopback only: the inspector hands over the app's whole tree, which is
    // not something to expose to the network.
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0; // ephemeral: no fixed port to collide with
    if (::bind(listen, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        ::close(listen);
        return false;
    }
    if (::listen(listen, 4) != 0) {
        ::close(listen);
        return false;
    }

    socklen_t length = sizeof(address);
    if (::getsockname(listen, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        ::close(listen);
        return false;
    }
    m_listen.store(listen);
    m_port = ntohs(address.sin_port);
    m_running = true;
    m_thread = std::thread([this] { run(); });
    return true;
#else
    BAMBOO_WARN("devtools: loopback transport is not implemented on this platform");
    return false;
#endif
}

void Server::stop() {
#if defined(__unix__) || defined(__APPLE__)
    if (!m_running) return;
    m_running = false;
    {
        std::lock_guard lock(m_mutex);
        if (m_client >= 0) {
            ::shutdown(m_client, SHUT_RDWR);
        }
    }
    const int listen = m_listen.exchange(-1);
    if (listen >= 0) {
        ::shutdown(listen, SHUT_RDWR);
        ::close(listen);
    }
    m_cv.notify_all();
    if (m_thread.joinable()) m_thread.join();
#endif
}

void Server::send(std::string message) {
    if (!m_running) return;
    {
        std::lock_guard lock(m_mutex);
        // Bound the queue: a devtools window that is not reading must not grow
        // the app's memory without limit.
        if (m_lines.size() >= 512) m_lines.pop_front();
        m_lines.push_back(std::move(message));
    }
    m_cv.notify_one();
}

bool Server::window_closed() { return m_window_closed.exchange(false); }

bool Server::take(std::string& line) {
    std::lock_guard lock(m_mutex);
    if (m_inbox.empty()) return false;
    line = std::move(m_inbox.front());
    m_inbox.pop_front();
    return true;
}

void Server::publish(std::string frame) {
    if (!m_running) return;
    {
        std::lock_guard lock(m_mutex);
        m_frame = std::move(frame);
        m_frame_dirty = true;
    }
    m_cv.notify_one();
}

void Server::run() {
#if defined(__unix__) || defined(__APPLE__)
    while (m_running) {
        const int listen = m_listen.load();
        if (listen < 0) break;
        const int client = ::accept(listen, nullptr, nullptr);
        if (client < 0) {
            if (!m_running) break;
            continue;
        }
        std::string incoming;
        if (!authenticate(client, m_token, incoming, m_running)) {
            ::close(client);
            continue;
        }
        {
            std::lock_guard lock(m_mutex);
            m_client = client;
            m_frame_dirty = false; // an authenticated window wants the next frame
            m_lines.clear();
            m_inbox.clear();
        }

        auto accept_lines = [&] {
            size_t start = 0;
            while (true) {
                const size_t newline = incoming.find('\n', start);
                if (newline == std::string::npos) break;
                std::lock_guard lock(m_mutex);
                if (m_inbox.size() >= 64) m_inbox.pop_front();
                m_inbox.push_back(incoming.substr(start, newline - start));
                start = newline + 1;
            }
            incoming.erase(0, start);
            // A peer that never sends a newline must not grow the app's memory.
            if (incoming.size() > 4096) incoming.clear();
        };
        accept_lines();

        while (m_running) {
            std::deque<std::string> outgoing;
            {
                std::unique_lock lock(m_mutex);
                // Short enough that a command from the window (arm the picker,
                // select an element) lands within a frame or two.
                m_cv.wait_for(lock, std::chrono::milliseconds(25), [this] {
                    return !m_running || m_frame_dirty || !m_lines.empty();
                });
                if (!m_running) break;
                if (m_frame_dirty) {
                    outgoing.push_back(std::move(m_frame));
                    m_frame.clear();
                    m_frame_dirty = false;
                }
                while (!m_lines.empty()) {
                    outgoing.push_back(std::move(m_lines.front()));
                    m_lines.pop_front();
                }
            }
            bool ok = true;
            for (const std::string& message : outgoing) {
                if (!write_all(client, message)) {
                    ok = false;
                    break;
                }
            }
            if (!ok) break;

            // Commands the window sent back arrive on the same socket. A peer
            // that dies with data in flight resets the connection: poll then
            // reports POLLHUP|POLLERR without POLLIN, and only a recv surfaces
            // it. Gating on POLLIN alone left the picker armed (eating every
            // click) forever after the inspector window went away.
            pollfd readable{client, POLLIN | POLLHUP | POLLERR, 0};
            if (::poll(&readable, 1, 0) <= 0 ||
                (readable.revents & (POLLIN | POLLHUP | POLLERR)) == 0) {
                continue;
            }
            char chunk[1024];
            const ssize_t got = ::recv(client, chunk, sizeof(chunk), MSG_DONTWAIT);
            if (got <= 0) break;
            incoming.append(chunk, size_t(got));
            accept_lines();
        }

        ::close(client);
        {
            std::lock_guard lock(m_mutex);
            m_client = -1;
        }
        // A client that connected and left is the window closing itself. A stop
        // in progress is the host's own doing, not something to report back.
        if (m_running) m_window_closed = true;
    }
#endif
}

} // namespace bamboo::devtools::detail
