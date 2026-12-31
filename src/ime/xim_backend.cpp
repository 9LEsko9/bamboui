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

#include <bamboo/ime/XimImeBackend.hpp>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(__linux__)
#include <dlfcn.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif

namespace bamboo::ime {

// XIM is event-driven. GLFW owns X11's event queue and only hands out already
// translated key/char callbacks, so XFilterEvent cannot be inserted before
// GLFW without forking/patching GLFW. This backend prepares the IM/IC and
// exposes filter_x11_event()/lookup_utf8() for hosts that do own the event
// pump, and stays out of "auto" unless BAMBOO_IME_XIM_FORCE is set.

struct XimImeBackend::Impl {
#if defined(__linux__)
    void* lib = nullptr;
    using OpenIMFn = void* (*)(void*, void*, const char*, const char*);
    using CloseIMFn = void (*)(void*);
    using CreateICFn = void* (*)(void*, ...);
    using DestroyICFn = void (*)(void*);
    using SetICFocusFn = void (*)(void*);
    using UnsetICFocusFn = void (*)(void*);
    using FilterEventFn = int (*)(void*, void*);
    using Utf8LookupFn = int (*)(void*, void*, char*, int, void*, int*);

    OpenIMFn open_im = nullptr;
    CloseIMFn close_im = nullptr;
    CreateICFn create_ic = nullptr;
    DestroyICFn destroy_ic = nullptr;
    SetICFocusFn set_ic_focus = nullptr;
    UnsetICFocusFn unset_ic_focus = nullptr;
    FilterEventFn filter_event = nullptr;
    Utf8LookupFn utf8_lookup = nullptr;

    void* display = nullptr;
    unsigned long window = 0;
    void* im = nullptr;
    void* ic = nullptr;
    ImeKeyEvent last_key{};
    bool has_rect = false;
    ImeRect last_rect{};

    // Opening the IM/IC talks to the XIM server and can block on a slow or
    // absent IM server, so start() only prepares the library and the first
    // focus/first use opens it.
    bool ensure_open() {
        if (ic) return true;
        if (!display || !open_im || !create_ic) return false;
        if (!im) {
            im = open_im(display, nullptr, nullptr, nullptr);
            if (!im) return false;
        }
        const unsigned long style = XIMPreeditNothing | XIMStatusNothing;
        ic = create_ic(im, XNInputStyle, style, XNClientWindow, window,
                       XNFocusWindow, window, static_cast<void*>(nullptr));
        if (!ic) {
            if (close_im && im) close_im(im);
            im = nullptr;
            return false;
        }
        return true;
    }
#endif
    bool started = false;
    ImeBackendState state = ImeBackendState::Stopped;
    ImeCapabilities caps{};
    std::vector<ImeEvent> events{};
};

XimImeBackend::XimImeBackend() : m_impl(std::make_unique<Impl>()) {}
XimImeBackend::~XimImeBackend() { stop(); }

bool XimImeBackend::available() const {
#if defined(__linux__)
    if (!std::getenv("DISPLAY")) return false;
    if (!std::getenv("BAMBOO_IME_XIM_FORCE")) return false;
    return true;
#else
    return false;
#endif
}

bool XimImeBackend::start(const ImeConfig& config, const ImeHostContext& host,
                          std::string* error) {
    (void)config;
#if defined(__linux__)
    if (!host.x11_display) {
        if (error) *error = "XIM requires an X11 display handle";
        return false;
    }
    Impl& impl = *m_impl;
    auto load = [&](const char* name) { return dlsym(impl.lib, name); };
    if (!impl.lib) {
        impl.lib = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
        if (!impl.lib) impl.lib = dlopen("libX11.so", RTLD_NOW | RTLD_LOCAL);
    }
    if (!impl.lib) {
        if (error) *error = "XIM: libX11 not found";
        return false;
    }
    impl.open_im = reinterpret_cast<Impl::OpenIMFn>(load("XOpenIM"));
    impl.close_im = reinterpret_cast<Impl::CloseIMFn>(load("XCloseIM"));
    impl.create_ic = reinterpret_cast<Impl::CreateICFn>(load("XCreateIC"));
    impl.destroy_ic = reinterpret_cast<Impl::DestroyICFn>(load("XDestroyIC"));
    impl.set_ic_focus = reinterpret_cast<Impl::SetICFocusFn>(load("XSetICFocus"));
    impl.unset_ic_focus = reinterpret_cast<Impl::UnsetICFocusFn>(load("XUnsetICFocus"));
    impl.filter_event = reinterpret_cast<Impl::FilterEventFn>(load("XFilterEvent"));
    impl.utf8_lookup = reinterpret_cast<Impl::Utf8LookupFn>(load("Xutf8LookupString"));
    if (!impl.open_im || !impl.create_ic || !impl.destroy_ic) {
        if (error) *error = "XIM: Xlib XIM symbols unavailable";
        return false;
    }
    impl.display = host.x11_display;
    impl.window = static_cast<unsigned long>(host.x11_window);
    impl.im = nullptr;
    impl.ic = nullptr;
    impl.has_rect = false;
    impl.started = true;
    impl.state = ImeBackendState::Active;
    impl.caps = ImeCapabilities{};
    impl.caps.preedit = true;
    impl.caps.commit = true;
    impl.caps.focus = true;
    impl.caps.cursor_rect = true;
    return true;
#else
    (void)host;
    if (error) *error = "XIM is only available on X11/Linux";
    return false;
#endif
}

void XimImeBackend::stop() {
#if defined(__linux__)
    Impl& impl = *m_impl;
    if (impl.destroy_ic && impl.ic) impl.destroy_ic(impl.ic);
    if (impl.close_im && impl.im) impl.close_im(impl.im);
    impl.ic = nullptr;
    impl.im = nullptr;
    impl.display = nullptr;
    impl.window = 0;
    impl.has_rect = false;
    impl.events.clear();
#endif
    m_impl->started = false;
    m_impl->state = ImeBackendState::Stopped;
}

bool XimImeBackend::started() const { return m_impl->started; }
ImeBackendState XimImeBackend::state() const { return m_impl->state; }
ImeCapabilities XimImeBackend::capabilities() const { return m_impl->caps; }

void XimImeBackend::focus_in() {
#if defined(__linux__)
    Impl& impl = *m_impl;
    if (!impl.started) return;
    if (!impl.ensure_open()) {
        impl.state = ImeBackendState::Failed;
        return;
    }
    if (impl.set_ic_focus && impl.ic) impl.set_ic_focus(impl.ic);
#endif
}

void XimImeBackend::focus_out() {
#if defined(__linux__)
    if (m_impl->unset_ic_focus && m_impl->ic) m_impl->unset_ic_focus(m_impl->ic);
#endif
}

void XimImeBackend::reset() {
    // XIM has no D-Bus reset method; committed/preedit state is tied to the
    // XIC. Kept as a no-op so the contract is complete.
}

bool XimImeBackend::process_key_event(const ImeKeyEvent& event) {
#if defined(__linux__)
    m_impl->last_key = event;
#else
    (void)event;
#endif
    // Key translation requires an XKeyEvent fed to XFilterEvent/Xutf8LookupString
    // by the owner of the X11 event stream; without that hook we cannot consume.
    return false;
}

void XimImeBackend::set_cursor_rect(const ImeRect& rect) {
#if defined(__linux__)
    m_impl->last_rect = rect;
    m_impl->has_rect = true;
#else
    (void)rect;
#endif
}
void XimImeBackend::set_surrounding_text(const ImeSurroundingText& text) {
    (void)text;
}
void XimImeBackend::set_capabilities(const ImeCapabilities& capabilities) {
    m_impl->caps = capabilities;
}

void XimImeBackend::poll(std::vector<ImeEvent>& out) {
    out.insert(out.end(), std::make_move_iterator(m_impl->events.begin()),
               std::make_move_iterator(m_impl->events.end()));
    m_impl->events.clear();
}

bool XimImeBackend::filter_x11_event(void* x11_event) {
#if defined(__linux__)
    if (!m_impl->started || !x11_event) return false;
    if (!m_impl->ic && !m_impl->ensure_open()) return false;
    if (!m_impl->filter_event || !m_impl->ic) return false;
    return m_impl->filter_event(x11_event, nullptr) != 0;
#else
    (void)x11_event;
    return false;
#endif
}

bool XimImeBackend::lookup_utf8(void* x11_event, std::string& out) {
#if defined(__linux__)
    if (!m_impl->started || !x11_event) return false;
    if (!m_impl->ic && !m_impl->ensure_open()) return false;
    if (!m_impl->utf8_lookup || !m_impl->ic) return false;
    char buffer[128];
    void* keysym = nullptr;
    int status = 0;
    const int len = m_impl->utf8_lookup(m_impl->ic, x11_event, buffer,
                                        int(sizeof(buffer)), &keysym, &status);
    if (len <= 0) return false;
    out.assign(buffer, size_t(len));
    m_impl->events.push_back(ImeEvent::commit(out));
    return true;
#else
    (void)x11_event;
    (void)out;
    return false;
#endif
}

} // namespace bamboo::ime
