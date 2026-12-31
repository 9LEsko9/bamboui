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

#include "PtySession.hpp"

#if defined(_WIN32)

// ConPTY backend (Windows 10 1809+). The ConPTY entry points are resolved
// from kernel32 at runtime so the DLL builds against older SDKs and degrades
// cleanly on systems without a pseudo console.

#include "PtySession.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <string>
#include <utility>
#include <vector>

namespace bamboo::terminal {

namespace {

using HpCon = void*;
using CreatePseudoConsoleFn = HRESULT(WINAPI*)(COORD, HANDLE, HANDLE, DWORD, HpCon*);
using ResizePseudoConsoleFn = HRESULT(WINAPI*)(HpCon, COORD);
using ClosePseudoConsoleFn = void(WINAPI*)(HpCon);

struct ConPtyApi {
    CreatePseudoConsoleFn create = nullptr;
    ResizePseudoConsoleFn resize = nullptr;
    ClosePseudoConsoleFn close = nullptr;
    bool ok = false;
};

ConPtyApi load_conpty() {
    ConPtyApi api;
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    if (!kernel) return api;
    api.create = reinterpret_cast<CreatePseudoConsoleFn>(
        GetProcAddress(kernel, "CreatePseudoConsole"));
    api.resize = reinterpret_cast<ResizePseudoConsoleFn>(
        GetProcAddress(kernel, "ResizePseudoConsole"));
    api.close = reinterpret_cast<ClosePseudoConsoleFn>(
        GetProcAddress(kernel, "ClosePseudoConsole"));
    api.ok = api.create && api.resize && api.close;
    return api;
}

const ConPtyApi& conpty() {
    static const ConPtyApi api = load_conpty();
    return api;
}

std::wstring utf8_to_wide(std::string_view text) {
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                          static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) return {};
    std::wstring out(static_cast<size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), count);
    return out;
}

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return value;
}

bool same_ci(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (towlower(a[i]) != towlower(b[i])) return false;
    }
    return true;
}

bool less_ci(const std::wstring& a, const std::wstring& b) {
    const size_t common = std::min(a.size(), b.size());
    for (size_t i = 0; i < common; ++i) {
        const wchar_t ca = static_cast<wchar_t>(towlower(a[i]));
        const wchar_t cb = static_cast<wchar_t>(towlower(b[i]));
        if (ca != cb) return ca < cb;
    }
    return a.size() < b.size();
}

bool ends_with(const std::wstring& value, const wchar_t* suffix) {
    const size_t n = std::wcslen(suffix);
    return value.size() >= n &&
           value.compare(value.size() - n, n, suffix) == 0;
}

std::wstring quote_if_needed(const std::wstring& path) {
    if (path.find_first_of(L" \t") == std::wstring::npos) return path;
    return L"\"" + path + L"\"";
}

std::wstring pick_shell(const std::string& requested) {
    if (!requested.empty()) return utf8_to_wide(requested);
    wchar_t comspec[MAX_PATH]{};
    const DWORD count = GetEnvironmentVariableW(L"COMSPEC", comspec, MAX_PATH);
    if (count > 0 && count < MAX_PATH) return std::wstring(comspec, count);
    return L"cmd.exe";
}

// CreateProcessW wants a sorted, double-null-terminated Unicode block. Reuse
// the parent environment (PATH, HOME, ...) and override only what the caller
// asked for plus the terminal hints Windows ports of Unix tools read.
std::wstring build_environment(
    const std::vector<std::pair<std::string, std::string>>& extra) {
    std::vector<std::pair<std::wstring, std::wstring>> vars;
    if (LPWCH block = GetEnvironmentStringsW()) {
        for (LPWCH entry = block; *entry;) {
            const size_t len = std::wcslen(entry);
            std::wstring text(entry, len);
            const size_t eq = text.find(L'=');
            // Drop the hidden "=C:=..." drive entries: they are cwd aliases,
            // not real variables, and CreateProcess receives the cwd anyway.
            if (eq != std::wstring::npos && eq > 0) {
                vars.emplace_back(text.substr(0, eq), text.substr(eq + 1));
            }
            entry += len + 1;
        }
        FreeEnvironmentStringsW(block);
    }

    auto set = [&vars](std::wstring key, std::wstring value) {
        for (auto& var : vars) {
            if (same_ci(var.first, key)) {
                var.second = std::move(value);
                return;
            }
        }
        vars.emplace_back(std::move(key), std::move(value));
    };
    set(L"TERM", L"xterm-256color");
    set(L"COLORTERM", L"truecolor");
    for (const auto& [key, value] : extra) {
        if (!key.empty()) set(utf8_to_wide(key), utf8_to_wide(value));
    }

    std::sort(vars.begin(), vars.end(), [](const auto& a, const auto& b) {
        return less_ci(a.first, b.first);
    });
    std::wstring block;
    for (const auto& [key, value] : vars) {
        block += key;
        block += L'=';
        block += value;
        block += L'\0';
    }
    block += L'\0';
    return block;
}

std::wstring build_command_line(const std::wstring& shell,
                                const std::wstring& command) {
    const std::wstring exe = quote_if_needed(shell);
    if (command.empty()) return exe;
    const std::wstring leaf = lower(shell);
    if (ends_with(leaf, L"cmd.exe") || ends_with(leaf, L"cmd")) {
        return exe + L" /c \"" + command + L"\"";
    }
    if (ends_with(leaf, L"powershell.exe") || ends_with(leaf, L"pwsh.exe") ||
        ends_with(leaf, L"pwsh")) {
        return exe + L" -NoLogo -Command \"" + command + L"\"";
    }
    return exe + L" -c \"" + command + L"\"";
}

void close_handle(void*& handle) {
    if (handle) {
        CloseHandle(static_cast<HANDLE>(handle));
        handle = nullptr;
    }
}

} // namespace

PtySession::~PtySession() { close(); }

bool PtySession::spawn(const std::string& shell, const std::string& cwd, int cols,
                       int rows, const std::string& command,
                       const std::vector<std::pair<std::string, std::string>>& env) {
    close();
    const ConPtyApi& api = conpty();
    if (!api.ok) return false;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    // ConPTY is attached through PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE; the raw
    // pipe ends must not leak into the child or cmd.exe inherits the parent's
    // console handles / keeps the pipes alive after exit.
    sa.bInheritHandle = FALSE;
    HANDLE in_read = nullptr;
    HANDLE in_write = nullptr;
    HANDLE out_read = nullptr;
    HANDLE out_write = nullptr;
    if (!CreatePipe(&in_read, &in_write, &sa, 0) ||
        !CreatePipe(&out_read, &out_write, &sa, 0)) {
        close_handle(in_read);
        close_handle(in_write);
        close_handle(out_read);
        close_handle(out_write);
        return false;
    }

    const COORD size{static_cast<SHORT>(std::clamp(cols > 0 ? cols : 80, 1, 32767)),
                     static_cast<SHORT>(std::clamp(rows > 0 ? rows : 24, 1, 32767))};
    HpCon pseudo_console = nullptr;
    if (FAILED(api.create(size, in_read, out_write, 0, &pseudo_console))) {
        close_handle(in_read);
        close_handle(in_write);
        close_handle(out_read);
        close_handle(out_write);
        return false;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    // When the host itself has redirected stdio (tests, IDEs, launchers),
    // Windows would otherwise copy those handles into the child and its output
    // would bypass ConPTY straight to the parent stdout. Null std handles keep
    // the child attached only to the pseudoconsole.
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = nullptr;
    startup.StartupInfo.hStdOutput = nullptr;
    startup.StartupInfo.hStdError = nullptr;
    SIZE_T attribute_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_size);
    auto* attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
        HeapAlloc(GetProcessHeap(), 0, attribute_size));
    const bool initialized =
        attributes &&
        InitializeProcThreadAttributeList(attributes, 1, 0, &attribute_size);
    const bool attributes_ok =
        initialized &&
        UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                  pseudo_console, sizeof(pseudo_console), nullptr,
                                  nullptr);
    if (!attributes_ok) {
        if (initialized) DeleteProcThreadAttributeList(attributes);
        if (attributes) HeapFree(GetProcessHeap(), 0, attributes);
        api.close(pseudo_console);
        close_handle(in_read);
        close_handle(out_write);
        close_handle(in_write);
        close_handle(out_read);
        return false;
    }
    startup.lpAttributeList = attributes;

    const std::wstring shell_path = pick_shell(shell);
    std::wstring command_line =
        build_command_line(shell_path, utf8_to_wide(command));
    const std::wstring working_dir = utf8_to_wide(cwd);
    std::wstring environment = build_environment(env);

    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(
        nullptr, command_line.data(), nullptr, nullptr, FALSE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
        environment.empty() ? nullptr : environment.data(),
        working_dir.empty() ? nullptr : working_dir.c_str(),
        &startup.StartupInfo, &process);
    DeleteProcThreadAttributeList(attributes);
    HeapFree(GetProcessHeap(), 0, attributes);
    // The pseudo console kept its references during CreateProcess; release
    // our copies of the ends only it needs.
    close_handle(in_read);
    close_handle(out_write);
    if (!started) {
        api.close(pseudo_console);
        close_handle(in_write);
        close_handle(out_read);
        return false;
    }
    CloseHandle(process.hThread);

    pseudo_console_ = pseudo_console;
    process_ = process.hProcess;
    input_ = in_write;
    output_ = out_read;
    child_ = static_cast<long long>(process.dwProcessId);
    exited_ = false;
    status_ = 0;
    return true;
}

bool PtySession::read_available(std::string& out) {
    HANDLE output = static_cast<HANDLE>(output_);
    if (!output) return false;
    flush_writes();

    char buffer[65536];
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(output, nullptr, 0, nullptr, &available, nullptr)) {
            // The child may have exited: bytes already written can remain
            // buffered in the pipe even though PeekNamedPipe reports the pipe
            // closed. Try one last ReadFile before reporting closed.
            DWORD read = 0;
            if (!ReadFile(output, buffer, sizeof(buffer), &read, nullptr) || read == 0) {
                return false;
            }
            out.append(buffer, read);
            continue;
        }
        if (available == 0) return true;
        const DWORD take = std::min<DWORD>(available, sizeof(buffer));
        DWORD read = 0;
        if (!ReadFile(output, buffer, take, &read, nullptr) || read == 0) {
            return false;
        }
        out.append(buffer, read);
    }
}

void PtySession::write(std::string_view data) {
    if (!input_ || data.empty()) return;
    pending_write_.append(data);
    flush_writes();
}

void PtySession::flush_writes() {
    HANDLE input = static_cast<HANDLE>(input_);
    if (!input) {
        pending_write_.clear();
        return;
    }
    size_t offset = 0;
    while (offset < pending_write_.size()) {
        const DWORD chunk = static_cast<DWORD>(
            std::min<size_t>(pending_write_.size() - offset, 4096));
        DWORD written = 0;
        if (!WriteFile(input, pending_write_.data() + offset, chunk, &written,
                       nullptr) ||
            written == 0) {
            break;
        }
        offset += written;
    }
    pending_write_.erase(0, offset);
}

void PtySession::resize(int cols, int rows) {
    HpCon pseudo_console = static_cast<HpCon>(pseudo_console_);
    if (!pseudo_console || !conpty().resize) return;
    const COORD size{static_cast<SHORT>(std::clamp(cols > 0 ? cols : 1, 1, 32767)),
                     static_cast<SHORT>(std::clamp(rows > 0 ? rows : 1, 1, 32767))};
    conpty().resize(pseudo_console, size);
}

bool PtySession::poll_exit(int& status) {
    HANDLE process = static_cast<HANDLE>(process_);
    if (!process || exited_) {
        status = status_;
        return exited_;
    }
    if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) return false;
    DWORD code = 0;
    exited_ = true;
    status_ = GetExitCodeProcess(process, &code) ? static_cast<int>(code) : -1;
    status = status_;
    return true;
}

void PtySession::close() {
    pending_write_.clear();
    if (pseudo_console_) {
        HpCon pseudo_console = static_cast<HpCon>(pseudo_console_);
        if (conpty().close) conpty().close(pseudo_console);
        pseudo_console_ = nullptr;
    }
    close_handle(input_);
    close_handle(output_);
    if (process_) {
        HANDLE process = static_cast<HANDLE>(process_);
        if (WaitForSingleObject(process, 100) == WAIT_TIMEOUT) {
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 1000);
        }
        CloseHandle(process);
        process_ = nullptr;
    }
    child_ = -1;
    exited_ = false;
    status_ = 0;
}

} // namespace bamboo::terminal

#else


#include "PtySession.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>


namespace bamboo::terminal {

namespace {

void set_non_blocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int normalized_status(int raw) {
    if (WIFEXITED(raw)) return WEXITSTATUS(raw);
    if (WIFSIGNALED(raw)) return 128 + WTERMSIG(raw);
    return raw;
}

} // namespace

PtySession::~PtySession() { close(); }

bool PtySession::spawn(const std::string& shell, const std::string& cwd, int cols, int rows,
                       const std::string& command,
                       const std::vector<std::pair<std::string, std::string>>& env) {
    close();

    master_ = posix_openpt(O_RDWR | O_NOCTTY);
    if (master_ < 0) return false;
    // Never leak the master into the child: with it inherited, the shell keeps
    // the PTY alive (and survives the editor) after the app exits.
    fcntl(master_, F_SETFD, fcntl(master_, F_GETFD, 0) | FD_CLOEXEC);
    if (grantpt(master_) != 0 || unlockpt(master_) != 0) {
        close();
        return false;
    }
    const char* slave_name = ptsname(master_);
    if (!slave_name) {
        close();
        return false;
    }
    const std::string slave_path(slave_name);

    struct winsize ws {};
    ws.ws_col = static_cast<unsigned short>(cols > 0 ? cols : 80);
    ws.ws_row = static_cast<unsigned short>(rows > 0 ? rows : 24);

    const pid_t child_pid = fork();
    child_ = static_cast<long long>(child_pid);
    if (child_pid < 0) {
        close();
        return false;
    }
    if (child_pid == 0) {
        if (master_ >= 0) ::close(master_);
        // The host may have been started with SIGINT/SIGHUP ignored (a
        // background job in a shell). exec() preserves ignored dispositions,
        // so the shell would ignore Ctrl+C forever. Reset them here.
        for (const int sig : {SIGINT, SIGQUIT, SIGHUP, SIGPIPE, SIGTERM}) {
            signal(sig, SIG_DFL);
        }
        sigset_t empty_mask;
        sigemptyset(&empty_mask);
        sigprocmask(SIG_SETMASK, &empty_mask, nullptr);

        setsid();
        const int slave = ::open(slave_path.c_str(), O_RDWR);
        if (slave < 0) _exit(127);
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        if (slave > STDERR_FILENO) ::close(slave);
        ioctl(STDIN_FILENO, TIOCSWINSZ, &ws);

        const char* work_dir = cwd.empty() ? std::getenv("HOME") : cwd.c_str();
        if (work_dir && work_dir[0]) chdir(work_dir);

        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        for (const auto& [key, value] : env) {
            if (!key.empty()) setenv(key.c_str(), value.c_str(), 1);
        }

        const char* env_shell = std::getenv("SHELL");
        const std::string shell_path =
            !shell.empty() ? shell : (env_shell && env_shell[0] ? env_shell : "/bin/bash");
        const size_t slash = shell_path.find_last_of('/');
        const std::string argv0 =
            slash == std::string::npos ? shell_path : shell_path.substr(slash + 1);

        const std::string command_bytes = command;
        if (!command_bytes.empty()) {
            execl(shell_path.c_str(), argv0.c_str(), "-c", command_bytes.c_str(),
                  static_cast<char*>(nullptr));
        } else {
            execl(shell_path.c_str(), argv0.c_str(), static_cast<char*>(nullptr));
        }
        _exit(127);
    }

    ioctl(master_, TIOCSWINSZ, &ws);
    set_non_blocking(master_);
    signal(SIGPIPE, SIG_IGN);
    exited_ = false;
    status_ = 0;
    return true;
}

bool PtySession::read_available(std::string& out) {
    if (master_ < 0) return false;
    flush_writes();
    char buffer[65536];
    for (;;) {
        const ssize_t n = ::read(master_, buffer, sizeof(buffer));
        if (n > 0) {
            out.append(buffer, static_cast<size_t>(n));
            continue;
        }
        if (n == 0) return false;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return true;
        return false;
    }
}

void PtySession::write(std::string_view data) {
    if (master_ < 0 || data.empty()) return;
    pending_write_.append(data);
    flush_writes();
}

void PtySession::flush_writes() {
    if (master_ < 0) {
        pending_write_.clear();
        return;
    }
    size_t offset = 0;
    while (offset < pending_write_.size()) {
        const ssize_t n = ::write(master_, pending_write_.data() + offset,
                                  pending_write_.size() - offset);
        if (n > 0) {
            offset += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        break; // EAGAIN: keep the rest for the next pump tick.
    }
    pending_write_.erase(0, offset);
}

void PtySession::resize(int cols, int rows) {
    if (master_ < 0) return;
    struct winsize ws {};
    ws.ws_col = static_cast<unsigned short>(cols > 0 ? cols : 1);
    ws.ws_row = static_cast<unsigned short>(rows > 0 ? rows : 1);
    ioctl(master_, TIOCSWINSZ, &ws);
}

bool PtySession::poll_exit(int& status) {
    if (child_ <= 0 || exited_) {
        status = status_;
        return exited_;
    }
    int child_status = 0;
    const pid_t result = waitpid(static_cast<pid_t>(child_), &child_status, WNOHANG);
    if (static_cast<long long>(result) == child_) {
        exited_ = true;
        status_ = normalized_status(child_status);
        status = status_;
        return true;
    }
    return false;
}

void PtySession::close() {
    if (master_ >= 0) {
        ::close(master_);
        master_ = -1;
    }
    if (child_ > 0) {
        int status = 0;
        const pid_t pid = static_cast<pid_t>(child_);
        pid_t initial = 0;
        do {
            initial = waitpid(pid, &status, WNOHANG);
        } while (initial < 0 && errno == EINTR);
        if (initial != pid && !(initial < 0 && errno == ECHILD)) {
            // The child is a session leader: signal its process group first so
            // the whole job dies, then reap it.
            if (::kill(-pid, SIGHUP) != 0) {
                ::kill(pid, SIGHUP);
            }
            bool reaped = false;
            for (int attempt = 0; attempt < 50; ++attempt) {
                const pid_t result = waitpid(pid, &status, WNOHANG);
                if (result == pid || (result < 0 && errno == ECHILD)) {
                    reaped = true;
                    break;
                }
                if (result < 0 && errno != EINTR) break;
                usleep(10000);
            }
            if (!reaped) {
                ::kill(pid, SIGKILL);
                for (;;) {
                    const pid_t result = waitpid(pid, &status, 0);
                    if (result == pid || (result < 0 && errno == ECHILD)) break;
                    if (result < 0 && errno == EINTR) continue;
                    if (result < 0) continue;
                }
            }
        }
        child_ = -1;
    }
    exited_ = false;
    status_ = 0;
    pending_write_.clear();
}

} // namespace bamboo::terminal
#endif
