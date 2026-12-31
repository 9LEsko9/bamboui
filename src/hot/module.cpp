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

#include "module.hpp"

#include <bamboo/core/hot.hpp>
#include <bamboo/core/log.hpp>

#include <cstring>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace bamboo::hot {
namespace {

template <typename Fn>
Fn resolve(void* handle, const char* symbol) {
#if defined(_WIN32)
    return reinterpret_cast<Fn>(GetProcAddress(reinterpret_cast<HMODULE>(handle), symbol));
#else
    return reinterpret_cast<Fn>(dlsym(handle, symbol));
#endif
}

const char* last_load_error() {
#if defined(_WIN32)
    static thread_local std::string message;
    char* text = nullptr;
    const DWORD written = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, GetLastError(), 0, reinterpret_cast<char*>(&text), 0, nullptr);
    if (written && text) {
        message.assign(text);
        LocalFree(text);
        while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' ')) message.pop_back();
        return message.c_str();
    }
    return "unknown error";
#else
    const char* detail = dlerror();
    return detail ? detail : "unknown error";
#endif
}

} // namespace

std::unique_ptr<Module> Module::load(const std::string& file, std::string* error) {
    const auto fail = [error, &file](std::string message) -> std::unique_ptr<Module> {
        if (error) *error = std::move(message);
        BAMBOO_ERROR("hot: %s (%s)", error ? error->c_str() : "load failed", file.c_str());
        return nullptr;
    };

    // RTLD_LOCAL keeps a generation's symbols private; RTLD_NOW surfaces a
    // missing dependency here instead of during the first frame.
#if defined(_WIN32)
    void* handle = reinterpret_cast<void*>(LoadLibraryA(file.c_str()));
    const char* api_name = "LoadLibraryA";
#else
    void* handle = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    const char* api_name = "dlopen";
#endif
    if (!handle) {
        return fail(std::string(api_name) + ": " + last_load_error());
    }

    std::unique_ptr<Module> module(new Module());
    module->m_handle = handle;
    module->m_file = file;

    const auto abi = resolve<AbiFn>(handle, kSymbolAbi);
    const auto frame = resolve<FrameFn>(handle, kSymbolFrame);
    module->m_install = resolve<InstallFn>(handle, kSymbolInstall);
    module->m_build = resolve<BuildFn>(handle, kSymbolBuild);
    // Optional: the app describing the window and the theme it wants.
    module->m_window = resolve<WindowFn>(handle, kSymbolWindow);
    module->m_theme = resolve<ThemeFn>(handle, kSymbolTheme);

    if (!abi || !frame || !module->m_install || !module->m_build) {
        return fail("module does not implement the hot contract");
    }

    // The module and the host must agree on every public type they exchange.
    // Recompiling the core while the window runs changes this string, and the
    // right answer then is "restart", not a crash inside a vtable.
    const char* module_abi = abi();
    if (!module_abi) return fail("module ABI symbol returned null");
    if (std::strcmp(module_abi, abi_hash()) != 0) {
        return fail(std::string("ABI mismatch: module ") + module_abi + ", host " + abi_hash());
    }

    if (frame() != static_cast<const void*>(&detail::frame())) {
        return fail("module linked a second copy of the core");
    }

    return module;
}

Module::~Module() {
    if (m_handle) {
#if defined(_WIN32)
        FreeLibrary(reinterpret_cast<HMODULE>(m_handle));
#else
        dlclose(m_handle);
#endif
    }
    m_handle = nullptr;
    m_build = nullptr;
    m_install = nullptr;
    m_window = nullptr;
    m_theme = nullptr;
}

} // namespace bamboo::hot
