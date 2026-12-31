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

#include <bamboo/ime/ImeBackend.hpp>
#include <bamboo/ime/ImeText.hpp>

#if defined(_WIN32)
#include <windows.h>
#include <imm.h>
#include <cstring>
#include <string>
#include <vector>

namespace bamboo::ime {

// Windows IMM32 backend. GLFW does not expose a WM_IME_* hook: this backend
// prepares the window's IME context, composition/candidate windows and cursor
// location, while the application's window procedure remains responsible for
// translating WM_IME_STARTCOMPOSITION / WM_IME_COMPOSITION /
// WM_IME_ENDCOMPOSITION into ImeEvents (see docs/en/guides/input-ime.md). The
// service-side contract (focus, cursor rect, commit, delete surrounding) is
// identical to the Linux backends.
class WindowsImeBackend final : public ImeBackend {
public:
    ~WindowsImeBackend() override { stop(); }
    [[nodiscard]] std::string_view name() const override { return "windows"; }
    [[nodiscard]] bool available() const override { return true; }

    bool start(const ImeConfig&, const ImeHostContext& host, std::string* error) override {
        stop();
        m_hwnd = static_cast<HWND>(host.win32_hwnd);
        if (!m_hwnd) {
            if (error) *error = "IMM32 requires a Win32 HWND (host.win32_hwnd)";
            return false;
        }
        ImmAssociateContextEx(m_hwnd, nullptr, IACE_DEFAULT);
        m_himc = ImmGetContext(m_hwnd);
        if (!m_himc) {
            if (error) *error = "IMM32 could not acquire the window input context";
            m_hwnd = nullptr;
            m_himc = nullptr;
            m_started = false;
            m_state = ImeBackendState::Stopped;
            return false;
        }
        m_started = true;
        m_state = ImeBackendState::Active;
        m_caps.preedit = true;
        m_caps.commit = true;
        m_caps.cursor_rect = true;
        m_caps.focus = true;
        m_caps.delete_surrounding = true;
        return true;
    }
    void stop() override {
        if (m_himc && m_hwnd) ImmReleaseContext(m_hwnd, m_himc);
        m_himc = nullptr;
        m_hwnd = nullptr;
        m_started = false;
        m_state = ImeBackendState::Stopped;
    }
    [[nodiscard]] bool started() const override { return m_started; }
    [[nodiscard]] ImeBackendState state() const override { return m_state; }
    [[nodiscard]] ImeCapabilities capabilities() const override { return m_caps; }
    void focus_in() override {}
    void focus_out() override {
        if (m_himc) ImmNotifyIME(m_himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    }
    void reset() override {
        if (m_himc) ImmNotifyIME(m_himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    }
    bool process_key_event(const ImeKeyEvent&) override {
        // Keys must reach the window procedure so TranslateMessage/DefWindowProc
        // can generate WM_IME_* messages; consuming here would bypass IMM32.
        return false;
    }
    void set_cursor_rect(const ImeRect& rect) override {
        if (!m_himc) return;
        COMPOSITIONFORM cf{};
        cf.dwStyle = CFS_POINT;
        cf.ptCurrentPos.x = int(rect.x);
        cf.ptCurrentPos.y = int(rect.y);
        ImmSetCompositionWindow(m_himc, &cf);
        CANDIDATEFORM cand{};
        cand.dwIndex = 0;
        cand.dwStyle = CFS_EXCLUDE;
        cand.ptCurrentPos.x = int(rect.x);
        cand.ptCurrentPos.y = int(rect.y);
        cand.rcArea = RECT{int(rect.x), int(rect.y), int(rect.x + rect.w),
                           int(rect.y + rect.h)};
        ImmSetCandidateWindow(m_himc, &cand);
    }
    void set_surrounding_text(const ImeSurroundingText& text) override {
        // IMM32 exposes surrounding text through ImmSetCompositionString with
        // SCS_SETSTR for the composition string; full document context needs
        // TSF (ITfContext). Kept as a documented gap for the IMM32 path.
        (void)text;
    }
    void set_capabilities(const ImeCapabilities& capabilities) override {
        m_caps = capabilities;
    }
    void poll(std::vector<ImeEvent>& out) override {
        out.insert(out.end(), std::make_move_iterator(m_events.begin()),
                   std::make_move_iterator(m_events.end()));
        m_events.clear();
    }
    // Host helper: feed a WM_IME_* result into the queue. Applications with a
    // custom WndProc translate composition results and call this.
    void push_commit(std::string text) { m_events.push_back(ImeEvent::commit(std::move(text))); }
    void push_preedit(std::string text, uint32_t cursor) {
        ImePreedit p;
        p.text = std::move(text);
        p.cursor = cursor;
        m_events.push_back(ImeEvent::preedit_update(std::move(p)));
    }

private:
    HWND m_hwnd = nullptr;
    HIMC m_himc = nullptr;
    bool m_started = false;
    ImeBackendState m_state = ImeBackendState::Stopped;
    ImeCapabilities m_caps{};
    std::vector<ImeEvent> m_events{};
};

std::unique_ptr<ImeBackend> make_windows_backend() {
    return std::make_unique<WindowsImeBackend>();
}

} // namespace bamboo::ime
#else
// Non-Windows translation unit keeps the factory symbol available if this
// file is ever listed unconditionally.
namespace bamboo::ime {
std::unique_ptr<ImeBackend> make_windows_backend() { return nullptr; }
} // namespace bamboo::ime
#endif
