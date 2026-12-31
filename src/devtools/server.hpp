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

#pragma once
// Loopback listener for one devtools window.
//
// The app binds an ephemeral port, hands it to the devtools process on its
// command line, and this worker thread writes to whichever client connected.
// The UI thread only ever hands over finished strings: the newest snapshot
// (older ones are dropped, an inspector never needs history) and queued log
// lines.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace bamboo::devtools::detail {

class Server {
public:
    explicit Server(std::string token) : m_token(std::move(token)) {}
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    bool start();
    void stop();

    [[nodiscard]] int port() const { return m_port; }
    [[nodiscard]] bool running() const { return m_running; }

    // Queues one complete message (already newline terminated).
    void send(std::string message);
    // Replaces the snapshot the client has not read yet.
    void publish(std::string frame);
    // Pops one command the window sent back (picker, selection).
    bool take(std::string& line);

    // True once after the window's socket went away on its own (the user
    // closed the inspector). Consumed by the caller so it acts only once.
    bool window_closed();

private:
    void run();

    std::string m_token;
    std::atomic<int> m_listen{-1};
    int m_port = 0;
    int m_client = -1;
    std::atomic<bool> m_running{false};
    // Set by the worker when a connected window disconnects; read by the UI
    // thread, which owns the inspector's picking and selection state.
    std::atomic<bool> m_window_closed{false};
    std::thread m_thread;

    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::string m_frame{};
    bool m_frame_dirty = false;
    std::deque<std::string> m_lines{};
    std::deque<std::string> m_inbox{};
};

} // namespace bamboo::devtools::detail
