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

#include "repl.hpp"

#include <bamboo/core/hot_module.hpp>
#include <bamboo/core/log.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sys/mman.h>
#include <unistd.h>
#endif

#if defined(BAMBOO_HOT_REPL)
#include <clang/AST/ASTContext.h>
#include <clang/AST/Decl.h>
#include <clang/AST/GlobalDecl.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Interpreter/Interpreter.h>
#include <llvm/ExecutionEngine/Orc/ExecutionUtils.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/TargetSelect.h>
#endif

namespace bamboo::hot {
namespace {

double ms_between(std::chrono::steady_clock::time_point from,
                  std::chrono::steady_clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

double now_ms() {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool read_file(const std::string& path, std::string* text) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream out;
    out << in.rdbuf();
    *text = out.str();
    return true;
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

size_t skip_space(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && is_space(text[i])) ++i;
    return i;
}

// ── Splitting a translation unit into what a compiler can take one at a time ─
//
// A C++ compiler does not compile lines: it compiles declarations. This
// scanner finds the top-level ones — a preprocessor line, a statement that ends
// at depth zero, a block that closes at depth zero — so each function becomes
// its own unit of work. Inside a namespace it descends, which is what keeps
// function granularity for an app that wraps its view in `namespace app { }`.

std::vector<std::pair<size_t, size_t>> top_level_items(const std::string& text) {
    std::vector<std::pair<size_t, size_t>> items;
    const size_t n = text.size();
    size_t i = 0;
    size_t start = std::string::npos;
    int depth = 0;
    bool line_start = true;

    while (i < n) {
        const char c = text[i];
        if (start == std::string::npos && !is_space(c)) start = i;

        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            while (i < n && text[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1 < n && text[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(text[i] == '*' && text[i + 1] == '/')) ++i;
            i = (i + 1 < n) ? i + 2 : n;
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            ++i;
            while (i < n && text[i] != quote) {
                if (text[i] == '\\') ++i;
                ++i;
            }
            ++i;
            line_start = false;
            continue;
        }
        // An include or a macro is valid on its own and is edited on its own.
        if (c == '#' && depth == 0 && line_start) {
            const size_t begin = (start == std::string::npos) ? i : start;
            while (i < n && text[i] != '\n') {
                if (text[i] == '\\' && i + 1 < n) i += 2;
                else ++i;
            }
            items.emplace_back(begin, i);
            start = std::string::npos;
            line_start = true;
            continue;
        }

        if (c == '{') {
            ++depth;
            line_start = false;
        } else if (c == '}') {
            --depth;
            if (depth <= 0) {
                depth = 0;
                // A class/struct/enum/union definition is one declaration:
                // its terminating semicolon belongs to the same chunk. Cut
                // right after the brace, the compiler sees
                // "struct X { ... }" and rejects it ("expected ';' after
                // struct"). The next statement's ';' stays untouched because
                // only spacing on the same line is skipped.
                size_t end = i + 1;
                size_t look = end;
                while (look < n && (text[look] == ' ' || text[look] == '\t' ||
                                    text[look] == '\r')) {
                    ++look;
                }
                if (look < n && text[look] == ';') end = look + 1;
                items.emplace_back(start == std::string::npos ? i : start, end);
                i = end - 1;
                start = std::string::npos;
            }
            line_start = false;
        } else if (c == ';' && depth == 0) {
            items.emplace_back(start == std::string::npos ? i : start, i + 1);
            start = std::string::npos;
            line_start = false;
        } else if (c == '\n') {
            line_start = true;
        } else if (!is_space(c)) {
            line_start = false;
        }
        ++i;
    }
    if (start != std::string::npos && start < n) items.emplace_back(start, n);
    return items;
}

// `namespace a::b { ... }` → the range of its body. Aliases are not a body.
bool namespace_body(const std::string& chunk, size_t* body_begin, size_t* body_end) {
    const size_t first = skip_space(chunk);
    static constexpr std::string_view kNamespace = "namespace";
    if (chunk.compare(first, kNamespace.size(), kNamespace) != 0) return false;
    const size_t brace = chunk.find('{', first);
    if (brace == std::string::npos) return false;
    const size_t equals = chunk.find('=', first);
    if (equals != std::string::npos && equals < brace) return false;
    const size_t close = chunk.rfind('}');
    if (close == std::string::npos || close <= brace) return false;
    *body_begin = brace + 1;
    *body_end = close;
    return true;
}

void split_into(const std::string& text, int depth, std::vector<std::string>* out) {
    for (const auto& [begin, end] : top_level_items(text)) {
        std::string chunk = text.substr(begin, end - begin);
        size_t body_begin = 0;
        size_t body_end = 0;
        if (depth < 2 && namespace_body(chunk, &body_begin, &body_end)) {
            std::vector<std::string> inner;
            split_into(chunk.substr(body_begin, body_end - body_begin), depth + 1, &inner);
            if (!inner.empty()) {
                const std::string head = chunk.substr(0, body_begin);
                for (std::string& piece : inner) {
                    out->push_back(head + piece + "\n}");
                }
                continue;
            }
        }
        out->push_back(std::move(chunk));
    }
}

std::vector<std::string> split_chunks(const std::string& text) {
    std::vector<std::string> chunks;
    split_into(text, 0, &chunks);
    if (chunks.empty() && !text.empty()) chunks.push_back(text);
    return chunks;
}

// The composition root is the file that defines the app's view function. It
// uses every other file, so it has to be linked last.
bool defines_entry(const std::string& text, const std::string& entry) {
    if (entry.empty()) return false;
    size_t at = text.find(entry);
    while (at != std::string::npos) {
        size_t after = at + entry.size();
        while (after < text.size() && is_space(text[after])) ++after;
        if (after < text.size() && text[after] == '(') return true;
        at = text.find(entry, at + 1);
    }
    return false;
}

// The host already owns `main`, and the app's copy calls the view, which would
// be a reference to something that cannot exist yet. It is never called from a
// session, so it is not compiled into one.
// Where the code starts, comments and blank lines skipped: a declaration is
// usually introduced by a comment, and that comment says nothing about what it
// declares.
size_t skip_decoration(const std::string& text) {
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && is_space(text[i])) ++i;
        if (i + 1 >= text.size()) break;
        if (text[i] == '/' && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (text[i] == '/' && text[i + 1] == '*') {
            i += 2;
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/')) ++i;
            i = (i + 1 < text.size()) ? i + 2 : text.size();
            continue;
        }
        break;
    }
    return i;
}

bool defines_main(const std::string& chunk) {
    const size_t first = skip_decoration(chunk);
    const size_t length = std::min<size_t>(96, chunk.size() - first);
    const std::string head = chunk.substr(first, length);
    size_t at = head.find("main");
    while (at != std::string::npos) {
        const bool boundary = at == 0 || !(std::isalnum(static_cast<unsigned char>(head[at - 1])) ||
                                           head[at - 1] == '_');
        size_t after = at + 4;
        while (after < head.size() && is_space(head[after])) ++after;
        if (boundary && after < head.size() && head[after] == '(') return true;
        at = head.find("main", at + 1);
    }
    return false;
}

bool is_preprocessor(const std::string& chunk) {
    const size_t first = skip_space(chunk);
    return first < chunk.size() && chunk[first] == '#';
}

// A closing brace or a stray semicolon: the splitter hands these over when a
// block ends, and no declaration depends on them.
bool is_trivia(const std::string& chunk) {
    for (size_t i = skip_decoration(chunk); i < chunk.size(); ++i) {
        const char c = chunk[i];
        if (is_space(c) || c == '{' || c == '}' || c == ';') continue;
        return false;
    }
    return true;
}

// Replaces a whole identifier and leaves string literals alone: a card whose
// caption happens to read like its function name must keep its text.
std::string rename_identifier(const std::string& text, const std::string& from,
                              const std::string& to) {
    std::string out;
    out.reserve(text.size() + to.size());
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '"' || c == '\'') {
            const char quote = c;
            out += c;
            ++i;
            while (i < text.size()) {
                out += text[i];
                if (text[i] == '\\' && i + 1 < text.size()) {
                    out += text[i + 1];
                    i += 2;
                    continue;
                }
                if (text[i] == quote) {
                    ++i;
                    break;
                }
                ++i;
            }
            continue;
        }
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalpha(u) || c == '_') {
            const size_t start = i;
            while (i < text.size()) {
                const unsigned char next = static_cast<unsigned char>(text[i]);
                if (!std::isalnum(next) && text[i] != '_') break;
                ++i;
            }
            const std::string_view word(text.data() + start, i - start);
            if (word == from) out += to;
            else out.append(word);
            continue;
        }
        out += c;
        ++i;
    }
    return out;
}

// ── Pointing live code at newly compiled code ───────────────────────────────
//
// The already-emitted callers call the entry of the function that existed when
// they were compiled, and they are not going to be compiled again just because
// a body changed. So the entry is what moves: a jump to the newest body, which
// is one store for the whole running app and needs no re-parse of anything.
bool write_jump(void* entry, void* target) {
#if defined(__x86_64__) && defined(__linux__)
    const uintptr_t from = reinterpret_cast<uintptr_t>(entry);
    const uintptr_t to = reinterpret_cast<uintptr_t>(target);
    const int64_t delta = static_cast<int64_t>(to) - static_cast<int64_t>(from + 5);
    if (delta < INT32_MIN || delta > INT32_MAX) return false;

    const long page = ::sysconf(_SC_PAGESIZE);
    if (page <= 0) return false;
    void* base = reinterpret_cast<void*>(from & ~static_cast<uintptr_t>(page - 1));
    const size_t span = static_cast<size_t>((from + 5) - reinterpret_cast<uintptr_t>(base));
    if (::mprotect(base, span, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return false;

    unsigned char code[5];
    code[0] = 0xE9; // jmp rel32
    const int32_t relative = static_cast<int32_t>(delta);
    std::memcpy(code + 1, &relative, sizeof relative);
    std::memcpy(entry, code, sizeof code);
    __builtin___clear_cache(reinterpret_cast<char*>(entry),
                            reinterpret_cast<char*>(entry) + sizeof code);
    if (::mprotect(base, span, PROT_READ | PROT_EXEC) == 0) return true;
    // Fail closed if executable protection cannot be restored.
    if (::mprotect(base, span, PROT_NONE) != 0) std::abort();
    return false;
#else
    (void)entry;
    (void)target;
    return false;
#endif
}

} // namespace

struct ReplEngine::Impl {
    // One top-level declaration, plus what it defines when it defines a
    // function: the name to look up and the entry the rest of the app calls.
    struct Chunk {
        std::string text;
        std::string identifier; // unqualified name, e.g. "slider_card"
        std::string signature;  // its type, to refuse a reload that moves the ABI
        void* entry = nullptr;  // where the live callers go
        bool ignored = false;   // the host's own `main`: kept for alignment only
    };
    struct File {
        std::string path;
        std::string text;
        std::vector<Chunk> chunks;
    };

    Config config;
    std::vector<File> files;
    int chunks = 0;
    // Set when an input failed: the session keeps a half-open transaction and a
    // broken namespace lookup, so it has to be started again.
    bool poisoned = false;
    int generation = 0;

#if defined(BAMBOO_HOT_REPL)
    std::unique_ptr<clang::Interpreter> interp;

    struct Stats {
        double parse_ms = 0.0;
        double codegen_ms = 0.0;
    };

    bool parse(const std::string& text, Stats* stats, std::string* error) {
        const auto t0 = std::chrono::steady_clock::now();
        auto unit = interp->Parse(text);
        const auto t1 = std::chrono::steady_clock::now();
        if (stats) stats->parse_ms += ms_between(t0, t1);
        if (!unit) {
            if (error) *error = llvm::toString(unit.takeError());
            // `Undo` would drop the transaction, but it also breaks name lookup
            // inside a namespace that was reopened, so the session is marked
            // for a fresh start instead.
            poisoned = true;
            return false;
        }
        auto executed = interp->Execute(*unit);
        const auto t2 = std::chrono::steady_clock::now();
        if (stats) stats->codegen_ms += ms_between(t1, t2);
        if (executed) {
            if (error) *error = llvm::toString(std::move(executed));
            poisoned = true;
            return false;
        }
        return true;
    }

    // What this input just defined.
    struct Defined {
        std::string identifier;
        std::string signature;
        void* address = nullptr;
    };

    // The declarations of the input that was just parsed. `PartialTranslationUnit`
    // holds exactly those, which is what makes the mapping exact instead of
    // guessing names out of the text.
    std::vector<clang::FunctionDecl*> declarations(clang::DeclContext* context) const {
        std::vector<clang::FunctionDecl*> found;
        for (clang::Decl* decl : context->decls()) {
            if (auto* function = clang::dyn_cast<clang::FunctionDecl>(decl)) {
                if (function->isThisDeclarationADefinition() && function->getIdentifier()) {
                    found.push_back(function);
                }
                continue;
            }
            // A namespaced function lives one level (or two) down.
            if (auto* space = clang::dyn_cast<clang::NamespaceDecl>(decl)) {
                for (clang::FunctionDecl* nested : declarations(space)) found.push_back(nested);
            }
        }
        return found;
    }

    // Addresses only exist once the input was executed: codegen is what makes a
    // symbol resolvable, so this runs after `Execute`, never before it.
    std::vector<Defined> resolve(const std::vector<clang::FunctionDecl*>& functions) const {
        std::vector<Defined> found;
        for (clang::FunctionDecl* function : functions) {
            auto address = interp->getSymbolAddress(clang::GlobalDecl(function));
            if (!address) {
                const std::string message = llvm::toString(address.takeError());
                BAMBOO_INFO("hot: sin dirección para %s · %s",
                            function->getNameAsString().c_str(), message.c_str());
                continue;
            }
            found.push_back(Defined{function->getNameAsString(),
                                    function->getType().getAsString(),
                                    reinterpret_cast<void*>(static_cast<std::uintptr_t>(
                                        address->getValue()))});
        }
        return found;
    }

    static clang::FunctionDecl* find_definition(clang::DeclContext* context,
                                                const std::string& name) {
        for (clang::Decl* decl : context->decls()) {
            if (auto* function = clang::dyn_cast<clang::FunctionDecl>(decl)) {
                if (function->isThisDeclarationADefinition() &&
                    (function->getQualifiedNameAsString() == name ||
                     function->getNameAsString() == name)) {
                    return function;
                }
                continue;
            }
            if (auto* space = clang::dyn_cast<clang::NamespaceDecl>(decl)) {
                if (auto* found = find_definition(space, name)) return found;
            }
        }
        return nullptr;
    }

    // The entry points the host calls by pointer. Everything else resolves
    // inside the session, so nothing else has to be published.
    void publish() {
        clang::ASTContext& ast = interp->getASTContext();
        const std::string entries[] = {config.entry, "bamboo_app_window", "bamboo_app_theme"};
        for (const std::string& name : entries) {
            if (name.empty()) continue;
            clang::FunctionDecl* function = find_definition(ast.getTranslationUnitDecl(), name);
            if (!function) continue;
            auto address = interp->getSymbolAddress(clang::GlobalDecl(function));
            if (!address) {
                llvm::consumeError(address.takeError());
                continue;
            }
            publish_live(name.c_str(), reinterpret_cast<void*>(
                                           static_cast<std::uintptr_t>(address->getValue())));
        }
    }
#endif
};

ReplEngine::ReplEngine() : m_impl(std::make_unique<Impl>()) {}

ReplEngine::~ReplEngine() = default;

bool ReplEngine::available() {
#if defined(BAMBOO_HOT_REPL)
    return true;
#else
    return false;
#endif
}

bool ReplEngine::open(const Config& config, std::string* error) {
#if !defined(BAMBOO_HOT_REPL)
    if (error) *error = "this build has no in-process compiler";
    return false;
#else
    Impl& impl = *m_impl;
    impl.config = config;

    // The session must see the app the way the module did: same standard, same
    // include path, same defines. Unoptimized, because a reload is judged by
    // how fast an edit shows up, not by how fast the view runs.
    std::vector<std::string> owned = {
        "-std=c++" + std::to_string(config.cxx_standard),
        "-O0",
        "-fPIC",
        "-Wno-everything",
    };
    for (const std::string& dir : config.include_dirs) {
        if (!dir.empty()) owned.push_back("-I" + dir);
    }
    for (const std::string& define : config.defines) {
        if (!define.empty()) owned.push_back("-D" + define);
    }
    std::vector<const char*> args;
    args.reserve(owned.size());
    for (const std::string& arg : owned) args.push_back(arg.c_str());

    // clang-repl does this for itself; a library has to ask.
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();
    llvm::InitializeNativeTargetAsmParser();

    clang::IncrementalCompilerBuilder builder;
    builder.SetCompilerArgs(args);
    auto instance = builder.CreateCpp();
    if (!instance) {
        if (error) *error = llvm::toString(instance.takeError());
        return false;
    }
    auto interpreter = clang::Interpreter::create(std::move(*instance));
    if (!interpreter) {
        if (error) *error = llvm::toString(interpreter.takeError());
        return false;
    }
    impl.interp = std::move(*interpreter);

    // The code compiled here calls into the core, and the core is a shared
    // library that is already mapped. Without this the JIT resolves nothing,
    // every function fails to materialize and no address exists to redirect.
    auto engine = impl.interp->getExecutionEngine();
    if (!engine) {
        if (error) *error = llvm::toString(engine.takeError());
        return false;
    }
    auto generator = llvm::orc::DynamicLibrarySearchGenerator::GetForCurrentProcess(
        engine->getDataLayout().getGlobalPrefix());
    if (!generator) {
        if (error) *error = llvm::toString(generator.takeError());
        return false;
    }
    std::unique_ptr<llvm::orc::DefinitionGenerator> definition(std::move(*generator));
    engine->getMainJITDylib().addGenerator(std::move(definition));

    // The app's own module is linked in as well. A session only emits the
    // declarations of each input, so the inline and template code the headers
    // describe (Element methods, std::string) has no definition anywhere else;
    // the module was compiled from the same sources and does have them.
    if (!config.module_path.empty()) {
        if (auto loaded = impl.interp->LoadDynamicLibrary(config.module_path.c_str())) {
            const std::string message = llvm::toString(std::move(loaded));
            BAMBOO_INFO("hot: la sesión no pudo enlazar el módulo (%s)", message.c_str());
        }
    }
    return true;
#endif
}

int ReplEngine::chunks() const { return m_impl->chunks; }

ReloadResult ReplEngine::load() {
    ReloadResult result;
#if !defined(BAMBOO_HOT_REPL)
    result.ok = false;
    result.error = "this build has no in-process compiler";
    return result;
#else
    Impl& impl = *m_impl;
    if (!impl.interp) {
        result.ok = false;
        result.error = "the in-process session is not open";
        return result;
    }

    // The framework headers are the fixed cost of every translation unit, and
    // during a session they never change. Parsing them here is what removes
    // that cost from every save.
    std::string headers;
    if (impl.config.headers.empty()) {
        headers = "#include <bamboo/bamboo.hpp>\n";
    } else {
        for (const std::string& header : impl.config.headers) {
            headers += "#include <" + header + ">\n";
        }
    }

    Impl::Stats stats;
    std::string error;
    const auto started = now_ms();
    if (!impl.parse(headers, &stats, &error)) {
        result.ok = false;
        result.parse_ms = stats.parse_ms;
        result.error = "framework headers: " + error;
        return result;
    }
    const double headers_ms = now_ms() - started;

    // A definition must exist before the code that calls it is linked, and the
    // composition root calls everything: it goes last.
    std::vector<std::string> order = impl.config.sources;
    const auto root = std::find_if(order.begin(), order.end(), [&](const std::string& path) {
        std::string text;
        return read_file(path, &text) && defines_entry(text, impl.config.entry);
    });
    if (root != order.end()) std::rotate(root, root + 1, order.end());

    for (const std::string& path : order) {
        Impl::File file;
        file.path = path;
        if (!read_file(path, &file.text)) {
            result.ok = false;
            result.error = "cannot read " + path;
            return result;
        }
        for (std::string text : split_chunks(file.text)) {
            Impl::Chunk chunk;
            chunk.text = text;
            if (defines_main(text)) {
                chunk.ignored = true;
                file.chunks.push_back(std::move(chunk));
                continue;
            }

            // The entry points are the only app functions the module itself
            // calls, so defining them again in the session would collide with
            // it. They are compiled under a name of their own and published
            // under the name the app uses, which is also what a reload patches.
            std::vector<std::pair<std::string, std::string>> named;
            std::vector<std::string> entries = {impl.config.entry, "bamboo_app_window",
                                                "bamboo_app_theme"};
            for (const std::string& entry : entries) {
                if (entry.empty()) continue;
                std::string identifier = entry;
                const size_t scope = identifier.rfind("::");
                if (scope != std::string::npos) identifier = identifier.substr(scope + 2);
                if (!defines_entry(text, identifier)) continue;
                const std::string unique = "bamboo_hot_entry_" +
                                           std::to_string(++impl.generation) + "_" +
                                           identifier;
                text = rename_identifier(text, identifier, unique);
                named.emplace_back(unique, entry);
            }

            const auto parse_start = std::chrono::steady_clock::now();
            auto unit = impl.interp->Parse(text);
            stats.parse_ms += ms_between(parse_start, std::chrono::steady_clock::now());
            if (!unit) {
                result.ok = false;
                result.error = path + ": " + llvm::toString(unit.takeError());
                return result;
            }
            const std::vector<clang::FunctionDecl*> declared = impl.declarations(unit->TUPart);
            const auto parse_end = std::chrono::steady_clock::now();
            auto executed = impl.interp->Execute(*unit);
            stats.codegen_ms += ms_between(parse_end, std::chrono::steady_clock::now());
            if (executed) {
                result.ok = false;
                result.error = path + ": " + llvm::toString(std::move(executed));
                return result;
            }
            const std::vector<Impl::Defined> found = impl.resolve(declared);
            if (!found.empty()) {
                chunk.identifier = found.front().identifier;
                chunk.signature = found.front().signature;
                chunk.entry = found.front().address;
            }
            for (const auto& [unique, original] : named) {
                clang::FunctionDecl* function = Impl::find_definition(
                    impl.interp->getASTContext().getTranslationUnitDecl(), unique);
                if (!function) continue;
                auto address = impl.interp->getSymbolAddress(clang::GlobalDecl(function));
                if (!address) {
                    BAMBOO_INFO("hot: el entry %s no tiene dirección · %s", unique.c_str(),
                                llvm::toString(address.takeError()).c_str());
                    continue;
                }
                void* entry = reinterpret_cast<void*>(
                    static_cast<std::uintptr_t>(address->getValue()));
                publish_live(original.c_str(), entry);
                chunk.identifier = original;
                chunk.signature = function->getType().getAsString();
                chunk.entry = entry;
            }
            file.chunks.push_back(std::move(chunk));
        }
        impl.chunks += int(file.chunks.size());
        impl.files.push_back(std::move(file));
        ++result.files;
    }

    result.chunks = impl.chunks;
    result.parse_ms = stats.parse_ms;
    result.codegen_ms = stats.codegen_ms;
    BAMBOO_INFO("hot: sesión en proceso · %d trozo(s) en %d archivo(s) · headers %.0f ms · "
                "parseo %.0f ms · código %.0f ms",
                result.chunks, result.files, headers_ms, result.parse_ms, result.codegen_ms);
    return result;
#endif
}

ReloadResult ReplEngine::reload() {
    ReloadResult result;
#if !defined(BAMBOO_HOT_REPL)
    result.ok = false;
    result.error = "this build has no in-process compiler";
    return result;
#else
    if (!m_impl->interp) {
        result.ok = false;
        result.error = "the in-process session is not open";
        return result;
    }

    if (m_impl->poisoned) {
        // The previous save did not compile, and the session cannot be talked
        // out of that state. Reading the sources back into a new one is the
        // only clean way forward, and it only happens after a failed save.
        const Config config = m_impl->config;
        const int chunks = m_impl->chunks;
        clear_live();
        m_retired.push_back(std::move(m_impl));
        m_impl = std::make_unique<Impl>();
        if (!open(config, &result.error)) {
            result.ok = false;
            return result;
        }
        const ReloadResult again = load();
        if (!again.ok) {
            result.ok = false;
            result.error = again.error;
            return result;
        }
        result.error.clear();
        m_impl->chunks = chunks;
    }

    Impl& impl = *m_impl;
    Impl::Stats stats;
    for (size_t file_index = 0; file_index < impl.files.size(); ++file_index) {
        Impl::File& file = impl.files[file_index];
        std::string text;
        if (!read_file(file.path, &text)) continue;
        if (text == file.text) continue; // untouched: not even split

        const std::vector<std::string> chunks = split_chunks(text);
        size_t first = 0;
        while (first < chunks.size() && first < file.chunks.size() &&
               chunks[first] == file.chunks[first].text) {
            ++first;
        }

        for (size_t i = first; i < chunks.size(); ++i) {
            const bool is_new = i >= file.chunks.size();
            const Impl::Chunk previous = is_new ? Impl::Chunk{} : file.chunks[i];
            std::string error;

            if (previous.ignored) {
                file.chunks[i].text = chunks[i];
                continue;
            }
            if (is_new && defines_main(chunks[i])) {
                Impl::Chunk ignored;
                ignored.text = chunks[i];
                ignored.ignored = true;
                file.chunks.push_back(std::move(ignored));
                continue;
            }

            if (!previous.identifier.empty()) {
                // Re-emit the new body under a name of its own, then point the
                // entry the rest of the app already calls at it. Nothing else
                // is parsed and no other declaration is touched.
                const std::string unique = "bamboo_hot_" +
                                           std::to_string(++impl.generation) + "_" +
                                           previous.identifier;
                const std::string renamed =
                    rename_identifier(chunks[i], previous.identifier, unique);
                const auto parse_start = std::chrono::steady_clock::now();
                auto unit = impl.interp->Parse(renamed);
                stats.parse_ms += ms_between(parse_start, std::chrono::steady_clock::now());
                if (!unit) {
                    error = llvm::toString(unit.takeError());
                    impl.poisoned = true;
                } else {
                    const std::vector<clang::FunctionDecl*> declared =
                        impl.declarations(unit->TUPart);
                    const auto parse_end = std::chrono::steady_clock::now();
                    auto executed = impl.interp->Execute(*unit);
                    stats.codegen_ms += ms_between(parse_end, std::chrono::steady_clock::now());
                    const std::vector<Impl::Defined> found = impl.resolve(declared);
                    if (executed) {
                        error = llvm::toString(std::move(executed));
                        impl.poisoned = true;
                    } else if (found.empty()) {
                        error = "the declaration does not define a function any more";
                    } else if (found.front().signature != previous.signature) {
                        error = "the signature changed (" + found.front().signature +
                                " instead of " + previous.signature +
                                "); restart the app to apply it";
                    } else if (!write_jump(previous.entry, found.front().address)) {
                        clear_live();
                        error = "cannot redirect the live function on this platform";
                    }
                }
                if (!error.empty()) {
                    result.ok = false;
                    result.parse_ms = stats.parse_ms;
                    result.codegen_ms = stats.codegen_ms;
                    result.error = file.path + ": " + error;
                    return result;
                }
                file.chunks[i].text = chunks[i];
                ++result.chunks;
                continue;
            }

            if (is_new) {
                // A function that did not exist: it is compiled under its own
                // name because no live caller can be pointing anywhere yet.
                const auto parse_start = std::chrono::steady_clock::now();
                auto unit = impl.interp->Parse(chunks[i]);
                stats.parse_ms += ms_between(parse_start, std::chrono::steady_clock::now());
                if (!unit) {
                    result.ok = false;
                    result.error = file.path + ": " + llvm::toString(unit.takeError());
                    return result;
                }
                const std::vector<clang::FunctionDecl*> declared = impl.declarations(unit->TUPart);
                const auto parse_end = std::chrono::steady_clock::now();
                auto executed = impl.interp->Execute(*unit);
                stats.codegen_ms += ms_between(parse_end, std::chrono::steady_clock::now());
                if (executed) {
                    result.ok = false;
                    result.error = file.path + ": " + llvm::toString(std::move(executed));
                    return result;
                }
                const std::vector<Impl::Defined> found = impl.resolve(declared);
                Impl::Chunk chunk;
                chunk.text = chunks[i];
                if (!found.empty()) {
                    chunk.identifier = found.front().identifier;
                    chunk.signature = found.front().signature;
                    chunk.entry = found.front().address;
                }
                file.chunks.push_back(std::move(chunk));
                ++impl.chunks;
                ++result.chunks;
                continue;
            }

            if (is_preprocessor(chunks[i]) || is_trivia(chunks[i])) {
                // An include, a macro or a closing brace: re-reading it changes
                // no code, so nothing is redirected.
                if (!impl.parse(chunks[i], &stats, &error)) {
                    result.ok = false;
                    result.error = file.path + ": " + error;
                    return result;
                }
                file.chunks[i].text = chunks[i];
                continue;
            }

            // A type, a constant or a template: its callers were compiled
            // against the old one, and moving that is not a pointer store.
            result.ok = false;
            result.error = file.path +
                           ": this declaration is not a function, so changing it needs a "
                           "restart";
            return result;
        }
        file.text = text;
        file.chunks.resize(chunks.size());
        ++result.files;
    }

    if (result.files == 0) {
        result.ok = true;
        return result;
    }

    impl.publish();
    result.ok = true;
    result.parse_ms = stats.parse_ms;
    result.codegen_ms = stats.codegen_ms;
    return result;
#endif
}

} // namespace bamboo::hot
