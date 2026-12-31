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

#include <bamboo/ime/ImeBackend.hpp>
#include <bamboo/ime/ImeConfig.hpp>
#include <bamboo/ime/ImeTypes.hpp>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace bamboo::ime {

class FakeImeBackend;
class IbusImeBackend;

// Callbacks the service routes to the focused text target (editable host field
// or focusable component surface). All run on the UI thread from poll().
struct ImeClientCallbacks {
    std::function<void(const ImePreedit&)> on_preedit{};
    std::function<void()> on_preedit_clear{};
    std::function<void(std::string_view)> on_commit{};
    // offset_chars follows IBus: negative = before the caret.
    std::function<bool(int offset_chars, int n_chars)> on_delete_surrounding{};
    std::function<void(uint32_t keyval, uint32_t keycode, uint32_t state)> on_forward_key{};
    std::function<void()> on_reset{};
};

// Composition state machine and focus router. Owns one ImeBackend selected
// through ImeBackendRegistry, tracks the active client, preedit, candidates and
// app callbacks, and enforces the keyboard rules during composition.
class ImeService {
public:
    explicit ImeService(ImeConfig config = ImeConfig::defaults());
    ~ImeService();

    ImeService(const ImeService&) = delete;
    ImeService& operator=(const ImeService&) = delete;

    void configure(const ImeConfig& config);
    [[nodiscard]] const ImeConfig& config() const { return m_config; }

    // Starts the best backend for the config (with fallback to auto/none).
    // `error` receives diagnostics/warnings; false only when even "none" fails.
    bool start(const ImeHostContext& host = {}, std::string* error = nullptr);
    void stop();
    [[nodiscard]] bool started() const;

    [[nodiscard]] ImeBackend* backend() { return m_backend.get(); }
    [[nodiscard]] const ImeBackend* backend() const { return m_backend.get(); }
    // Typed accessors without RTTI across shared-library boundaries.
    [[nodiscard]] FakeImeBackend* fake_backend();
    [[nodiscard]] IbusImeBackend* ibus_backend();
    [[nodiscard]] std::string_view backend_name() const;
    [[nodiscard]] ImeBackendState backend_state() const;
    [[nodiscard]] ImeCapabilities capabilities() const;
    [[nodiscard]] bool enabled() const { return m_config.enabled; }

    // ── Focus / clients ───────────────────────────────────────────────────────
    void focus_client(std::string client_id, ImeClientCallbacks callbacks = {});
    void blur_client();
    [[nodiscard]] bool has_client() const { return !m_client_id.empty(); }
    [[nodiscard]] std::string_view active_client() const { return m_client_id; }

    // ── Context updates from the host ─────────────────────────────────────────
    void set_cursor_rect(const ImeRect& rect);
    void set_candidate_rect(const ImeRect& rect);
    void set_surrounding_text(const ImeSurroundingText& text);
    [[nodiscard]] const ImeRect& cursor_rect() const { return m_cursor_rect; }
    [[nodiscard]] const ImeRect& candidate_rect() const { return m_candidate_rect; }
    [[nodiscard]] const ImeSurroundingText& surrounding_text() const {
        return m_surrounding;
    }

    // ── Keyboard and composition ──────────────────────────────────────────────
    // Routes a key to the IME when enabled and a client is focused. Enforces
    // composition rules: Escape cancels and is consumed; printable keys are
    // never inserted raw while composing; navigation/edit keys the backend
    // does not consume cancel composition and return unhandled so the editor
    // handles them.
    ImeKeyResult process_key_event(const ImeKeyEvent& event);
    bool cancel_composition();
    void reset();

    // Drains backend events and dispatches them. Returns true when any event
    // was processed (callers request repaint/wake on true).
    bool poll();
    // Dispatches one event immediately (custom backends/tests).
    void dispatch_event(const ImeEvent& event);

    // ── State queries ─────────────────────────────────────────────────────────
    [[nodiscard]] bool composing() const;
    [[nodiscard]] bool has_preedit() const { return !m_preedit.text.empty() && m_preedit.visible; }
    [[nodiscard]] const ImePreedit& preedit() const { return m_preedit; }
    [[nodiscard]] const ImeCandidateList& candidates() const { return m_candidates; }
    [[nodiscard]] bool candidate_list_visible() const {
        return m_candidates.visible && !m_candidates.candidates.empty();
    }
    [[nodiscard]] const ImePreedit* preedit_for(std::string_view client_id) const {
        return (!m_client_id.empty() && m_client_id == client_id && has_preedit())
                   ? &m_preedit
                   : nullptr;
    }

    // ── App callbacks ─────────────────────────────────────────────────────────
    void set_on_event(std::function<void(const ImeEvent&)> callback) {
        m_on_event = std::move(callback);
    }
    void set_on_commit(std::function<void(std::string_view)> callback) {
        m_on_commit = std::move(callback);
    }
    void set_on_preedit(std::function<void(const ImePreedit&)> callback) {
        m_on_preedit = std::move(callback);
    }
    void set_on_candidates(std::function<void(const ImeCandidateList&)> callback) {
        m_on_candidates = std::move(callback);
    }
    // Host wake-up (e.g. glfwPostEmptyEvent) when the backend queues an event.
    void set_wake_callback(std::function<void()> callback);

private:
    void clear_preedit(bool notify);
    void dispatch_commit(std::string_view text);
    // Replays focus/cursor/surrounding state when an asynchronous backend
    // (IBus) transitions to Active after start() returned.
    void sync_active_backend();

    ImeConfig m_config{};
    std::unique_ptr<ImeBackend> m_backend{};
    ImeHostContext m_host{};
    std::string m_client_id{};
    ImeClientCallbacks m_client{};
    ImePreedit m_preedit{};
    ImeCandidateList m_candidates{};
    ImeRect m_cursor_rect{};
    ImeRect m_candidate_rect{};
    ImeSurroundingText m_surrounding{};
    std::function<void(const ImeEvent&)> m_on_event{};
    std::function<void(std::string_view)> m_on_commit{};
    std::function<void(const ImePreedit&)> m_on_preedit{};
    std::function<void(const ImeCandidateList&)> m_on_candidates{};
    std::function<void()> m_wake{};
    std::vector<ImeEvent> m_scratch{};
    bool m_backend_active_seen = false;
    bool m_backend_failure_reported = false;
};

} // namespace bamboo::ime
