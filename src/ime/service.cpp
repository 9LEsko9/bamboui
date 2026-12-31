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

#include <bamboo/ime/ImeService.hpp>

#include <bamboo/core/log.hpp>
#include <bamboo/ime/FakeImeBackend.hpp>
#include <bamboo/ime/IbusImeBackend.hpp>
#include <bamboo/ime/ImeBackend.hpp>
#include <bamboo/ime/ImeKeyMap.hpp>

#include <algorithm>
#include <utility>

namespace bamboo::ime {

namespace {

// GLFW key codes used by the composition rules (kept numeric so the header
// and service stay free of a GLFW include).
constexpr int kKeyEscape = 256;
constexpr int kKeyEnter = 257;
constexpr int kKeyTab = 258;
constexpr int kKeyBackspace = 259;
constexpr int kKeyInsert = 260;
constexpr int kKeyDelete = 261;
constexpr int kKeyRight = 262;
constexpr int kKeyLeft = 263;
constexpr int kKeyDown = 264;
constexpr int kKeyUp = 265;
constexpr int kKeyPageUp = 266;
constexpr int kKeyPageDown = 267;
constexpr int kKeyHome = 268;
constexpr int kKeyEnd = 269;
constexpr int kKeyKpEnter = 335;

bool is_composition_control_key(int key) {
    switch (key) {
        case kKeyEnter:
        case kKeyKpEnter:
        case kKeyTab:
        case kKeyBackspace:
        case kKeyInsert:
        case kKeyDelete:
        case kKeyLeft:
        case kKeyRight:
        case kKeyUp:
        case kKeyDown:
        case kKeyPageUp:
        case kKeyPageDown:
        case kKeyHome:
        case kKeyEnd:
            return true;
        default:
            return false;
    }
}

} // namespace

ImeService::ImeService(ImeConfig config) : m_config(std::move(config)) {
    m_preedit.visible = false;
}

ImeService::~ImeService() { stop(); }

void ImeService::configure(const ImeConfig& config) {
    if (started()) stop();
    m_config = config;
}

bool ImeService::start(const ImeHostContext& host, std::string* error) {
    if (started()) stop();
    m_host = host;
    m_scratch.clear();
    std::string local_error;

    auto install = [&](std::unique_ptr<ImeBackend> backend) -> bool {
        if (!backend) return false;
        std::string start_error;
        if (!backend->start(m_config, m_host, &start_error)) {
            if (local_error.empty()) local_error = start_error;
            BAMBOO_WARN("ime: backend '%s' failed to start: %s",
                        std::string(backend->name()).c_str(), start_error.c_str());
            return false;
        }
        m_backend = std::move(backend);
        m_backend->set_wake_callback([this] {
            if (m_wake) m_wake();
        });
        m_backend_active_seen = false;
        m_backend_failure_reported = false;
        return true;
    };

    if (!m_config.enabled) {
        auto none = make_none_backend();
        if (!install(std::move(none))) {
            if (error) *error = local_error;
            return false;
        }
        if (error) error->clear();
        sync_active_backend();
        return true;
    }

    std::string resolve_error;
    bool fallback = false;
    std::unique_ptr<ImeBackend> backend =
        ImeBackendRegistry::resolve(m_config, &resolve_error, &fallback);
    if (!backend) {
        if (error) *error = resolve_error.empty() ? "no IME backend available" : resolve_error;
        return false;
    }
    const std::string requested_name(m_config.backend);
    if (install(std::move(backend))) {
        if (error) *error = fallback ? resolve_error : std::string{};
        sync_active_backend();
        return true;
    }
    // Start failed (e.g. IBus bus address unreachable): fall back to auto
    // selection excluding the backend that just failed, ending at "none".
    if (requested_name != "auto" && requested_name != "none") {
        BAMBOO_WARN("ime: '%s' unavailable at start; falling back", requested_name.c_str());
        ImeConfig auto_config = m_config;
        auto_config.backend = "auto";
        auto_config.auto_order.erase(
            std::remove(auto_config.auto_order.begin(), auto_config.auto_order.end(),
                        requested_name),
            auto_config.auto_order.end());
        if (auto_config.auto_order.empty()) auto_config.auto_order.push_back("none");
        std::string auto_error;
        std::unique_ptr<ImeBackend> fallback_backend =
            ImeBackendRegistry::resolve(auto_config, &auto_error, nullptr);
        if (install(std::move(fallback_backend))) {
            if (error) {
                *error = "backend '" + requested_name + "' failed to start: " +
                         local_error + "; using fallback '" +
                         std::string(m_backend->name()) + "'";
            }
            sync_active_backend();
            return true;
        }
    }
    // Last resort: no-op backend so the app keeps working with normal typing.
    auto none = make_none_backend();
    const bool none_ok = install(std::move(none));
    if (error) {
        *error = "backend '" + requested_name + "' failed to start: " + local_error +
                 (none_ok ? "; using no-op backend" : "; no-op backend failed too");
    }
    sync_active_backend();
    return none_ok;
}

void ImeService::stop() {
    if (m_backend) {
        if (m_backend->started() && m_config.enabled) {
            m_backend->focus_out();
        }
        clear_preedit(true);
        m_client_id.clear();
        m_client = ImeClientCallbacks{};
        m_candidates = ImeCandidateList{};
        m_backend->stop();
        m_backend.reset();
    }
    m_backend_active_seen = false;
    m_backend_failure_reported = false;
}

bool ImeService::started() const { return m_backend && m_backend->started(); }

void ImeService::sync_active_backend() {
    if (!m_backend || !m_backend->started()) return;
    const ImeBackendState state = m_backend->state();
    const bool active = state == ImeBackendState::Active;
    if (active && !m_backend_active_seen) {
        m_backend_active_seen = true;
        if (m_config.enabled && !m_client_id.empty()) {
            m_backend->focus_in();
            m_backend->set_cursor_rect(m_cursor_rect);
            if (!m_surrounding.text.empty())
                m_backend->set_surrounding_text(m_surrounding);
        }
    } else if (!active) {
        m_backend_active_seen = false;
    }
    if (state == ImeBackendState::Failed && !m_backend_failure_reported) {
        m_backend_failure_reported = true;
        BAMBOO_WARN("ime: backend '%s' failed asynchronously; keyboard input keeps working without composition",
                    std::string(m_backend->name()).c_str());
    }
}

std::string_view ImeService::backend_name() const {
    return m_backend ? m_backend->name() : std::string_view{};
}

FakeImeBackend* ImeService::fake_backend() {
    if (!m_backend || m_backend->name() != "fake") return nullptr;
    return static_cast<FakeImeBackend*>(m_backend.get());
}

IbusImeBackend* ImeService::ibus_backend() {
    if (!m_backend || m_backend->name() != "ibus") return nullptr;
    return static_cast<IbusImeBackend*>(m_backend.get());
}

ImeBackendState ImeService::backend_state() const {
    return m_backend ? m_backend->state() : ImeBackendState::Stopped;
}

ImeCapabilities ImeService::capabilities() const {
    return m_backend ? m_backend->capabilities() : ImeCapabilities{};
}

void ImeService::focus_client(std::string client_id, ImeClientCallbacks callbacks) {
    if (client_id.empty()) {
        blur_client();
        return;
    }
    if (client_id == m_client_id) {
        m_client = std::move(callbacks);
        return;
    }
    if (!m_client_id.empty()) {
        // Switching fields: reset the engine and clear the old preedit first.
        if (m_backend && m_backend->started() && m_config.enabled) {
            m_backend->reset();
            m_backend->focus_out();
        }
        clear_preedit(true);
        m_candidates = ImeCandidateList{};
        if (m_on_candidates) m_on_candidates(m_candidates);
    }
    m_client_id = std::move(client_id);
    m_client = std::move(callbacks);
    if (!m_backend || !m_backend->started() || !m_config.enabled) return;
    m_backend->focus_in();
    m_backend->set_cursor_rect(m_cursor_rect);
    if (!m_surrounding.text.empty()) m_backend->set_surrounding_text(m_surrounding);
}

void ImeService::blur_client() {
    if (m_client_id.empty()) return;
    if (m_backend && m_backend->started() && m_config.enabled) {
        if (has_preedit() || !m_preedit.text.empty()) m_backend->reset();
        m_backend->focus_out();
    }
    clear_preedit(true);
    m_candidates = ImeCandidateList{};
    if (m_on_candidates) m_on_candidates(m_candidates);
    m_client_id.clear();
    m_client = ImeClientCallbacks{};
}

void ImeService::set_cursor_rect(const ImeRect& rect) {
    m_cursor_rect = rect;
    if (m_backend && m_backend->started() && m_config.enabled) {
        m_backend->set_cursor_rect(rect);
    }
}

void ImeService::set_candidate_rect(const ImeRect& rect) { m_candidate_rect = rect; }

void ImeService::set_surrounding_text(const ImeSurroundingText& text) {
    m_surrounding = text;
    if (m_backend && m_backend->started() && m_config.enabled) {
        m_backend->set_surrounding_text(text);
    }
}

void ImeService::clear_preedit(bool notify) {
    const bool had = !m_preedit.text.empty();
    m_preedit = ImePreedit{};
    m_preedit.visible = false;
    if (!notify || !had) return;
    if (m_client.on_preedit_clear) m_client.on_preedit_clear();
    if (m_on_preedit) m_on_preedit(ImePreedit{});
}

bool ImeService::composing() const { return has_preedit(); }

bool ImeService::cancel_composition() {
    if (!has_preedit()) return false;
    if (m_backend && m_backend->started() && m_config.enabled) m_backend->reset();
    clear_preedit(true);
    if (m_client.on_reset) m_client.on_reset();
    ImeEvent event = ImeEvent::reset_event();
    if (m_on_event) m_on_event(event);
    return true;
}

void ImeService::reset() {
    if (m_backend && m_backend->started() && m_config.enabled) m_backend->reset();
    clear_preedit(true);
    m_candidates = ImeCandidateList{};
    if (m_on_candidates) m_on_candidates(m_candidates);
    if (m_client.on_reset) m_client.on_reset();
    ImeEvent event = ImeEvent::reset_event();
    if (m_on_event) m_on_event(event);
}

ImeKeyResult ImeService::process_key_event(const ImeKeyEvent& input) {
    ImeKeyResult result{};
    if (!m_config.enabled || !m_backend || !m_backend->started() || m_client_id.empty()) {
        return result;
    }
    if (input.action != 1 && input.action != 3) return result;
    if (input.is_char) return result;

    ImeKeyEvent event = input;
    if (event.keyval == 0) event.keyval = keyval_from_key(event.key, event.mods);
    const bool composing_now = has_preedit();

    if (composing_now && event.key == kKeyEscape) {
        cancel_composition();
        result.handled = true;
        result.suppress_text = true;
        return result;
    }

    const bool handled = m_backend->process_key_event(event);
    if (handled) {
        result.handled = true;
        result.suppress_text = true;
        return result;
    }

    if (composing_now) {
        const bool command = (event.mods & (kModControl | kModSuper)) != 0;
        if (!command && is_composition_control_key(event.key)) {
            // Navigation/edit keys the engine did not consume cancel the
            // composition and pass through so the editor applies them.
            cancel_composition();
            return result;
        }
        // Never insert raw characters or fire shortcuts while composing.
        result.handled = true;
        result.suppress_text = true;
        return result;
    }
    (void)keyval_is_printable;
    return result;
}

void ImeService::dispatch_commit(std::string_view text) {
    if (text.empty()) return;
    if (m_client.on_commit) m_client.on_commit(text);
    if (m_on_commit) m_on_commit(text);
}

void ImeService::dispatch_event(const ImeEvent& event) {
    switch (event.type) {
        case ImeEventType::PreeditUpdate: {
            if (event.preedit.text.empty() || !event.preedit.visible) {
                clear_preedit(true);
            } else {
                m_preedit = event.preedit;
                m_preedit.cursor = std::min(m_preedit.cursor, uint32_t(m_preedit.text.size()));
                if (m_preedit.has_selection) {
                    m_preedit.selection_start = std::min(
                        m_preedit.selection_start, uint32_t(m_preedit.text.size()));
                    m_preedit.selection_end = std::min(
                        m_preedit.selection_end, uint32_t(m_preedit.text.size()));
                }
                m_preedit.visible = true;
                if (m_client.on_preedit) m_client.on_preedit(m_preedit);
                if (m_on_preedit) m_on_preedit(m_preedit);
            }
            break;
        }
        case ImeEventType::PreeditClear:
            clear_preedit(true);
            break;
        case ImeEventType::Commit: {
            const bool had_preedit = !m_preedit.text.empty();
            if (had_preedit) clear_preedit(true);
            dispatch_commit(event.text);
            break;
        }
        case ImeEventType::DeleteSurroundingText:
            if (m_client.on_delete_surrounding) {
                m_client.on_delete_surrounding(event.offset, event.n_chars);
            }
            break;
        case ImeEventType::ForwardKey:
            if (m_client.on_forward_key) {
                m_client.on_forward_key(event.keyval, event.keycode, event.state);
            }
            break;
        case ImeEventType::Reset:
            clear_preedit(true);
            if (m_client.on_reset) m_client.on_reset();
            break;
        case ImeEventType::CapabilitiesChanged:
            break;
        case ImeEventType::CandidatesUpdate: {
            m_candidates = event.candidates;
            if (m_candidates.candidates.empty() || !m_candidates.visible) {
                m_candidates.visible = false;
                if (m_candidates.candidates.empty()) m_candidates.cursor = 0;
            } else if (m_candidates.cursor >= m_candidates.candidates.size()) {
                m_candidates.cursor = uint32_t(m_candidates.candidates.size() - 1);
            }
            if (m_on_candidates) m_on_candidates(m_candidates);
            break;
        }
        case ImeEventType::CandidatesClear:
            m_candidates = ImeCandidateList{};
            if (m_on_candidates) m_on_candidates(m_candidates);
            break;
        case ImeEventType::Enable:
        case ImeEventType::Disable:
        case ImeEventType::FocusIn:
        case ImeEventType::FocusOut:
        case ImeEventType::StateChanged:
            break;
    }
    if (m_on_event) m_on_event(event);
}

bool ImeService::poll() {
    if (!m_backend) return false;
    sync_active_backend();
    m_scratch.clear();
    m_backend->poll(m_scratch);
    if (m_scratch.empty()) return false;
    bool any = false;
    for (const ImeEvent& event : m_scratch) {
        dispatch_event(event);
        any = true;
    }
    m_scratch.clear();
    return any;
}

void ImeService::set_wake_callback(std::function<void()> callback) {
    m_wake = std::move(callback);
    if (m_backend) {
        m_backend->set_wake_callback([this] {
            if (m_wake) m_wake();
        });
    }
}

} // namespace bamboo::ime
