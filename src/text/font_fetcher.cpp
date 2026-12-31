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

#include "text_internal.hpp"

#include <bamboo/core/log.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#if defined(BAMBOO_HAVE_OPENSSL)
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif
#if defined(BAMBOO_OPENSSL_DYNAMIC)
#include <dlfcn.h>
#endif

namespace bamboo::txt {

namespace {

#if defined(BAMBOO_HAVE_OPENSSL)
// OpenSSL is only needed when a Google Font stylesheet is actually fetched.
// On Linux it is loaded with dlopen on first network fetch, so applications
// that use cached/bundled fonts never map libssl/libcrypto at startup.
struct OpenSslApi {
    decltype(&::TLS_client_method) tls_client_method = nullptr;
    decltype(&::SSL_CTX_new) SSL_CTX_new = nullptr;
    decltype(&::SSL_CTX_free) SSL_CTX_free = nullptr;
    decltype(&::SSL_CTX_set_verify) SSL_CTX_set_verify = nullptr;
    decltype(&::SSL_CTX_set_default_verify_paths) SSL_CTX_set_default_verify_paths = nullptr;
    decltype(&::SSL_new) SSL_new = nullptr;
    decltype(&::SSL_free) SSL_free = nullptr;
    decltype(&::SSL_ctrl) SSL_ctrl = nullptr;
    decltype(&::SSL_get0_param) SSL_get0_param = nullptr;
    decltype(&::SSL_set_connect_state) SSL_set_connect_state = nullptr;
    decltype(&::X509_VERIFY_PARAM_set1_host) X509_VERIFY_PARAM_set1_host = nullptr;
    decltype(&::BIO_new) BIO_new = nullptr;
    decltype(&::BIO_f_ssl) BIO_f_ssl = nullptr;
    decltype(&::BIO_new_connect) BIO_new_connect = nullptr;
    decltype(&::BIO_push) BIO_push = nullptr;
    decltype(&::BIO_ctrl) BIO_ctrl = nullptr;
    decltype(&::BIO_write) BIO_write = nullptr;
    decltype(&::BIO_read) BIO_read = nullptr;
    decltype(&::BIO_free) BIO_free = nullptr;
    bool loaded = false;
};

OpenSslApi& openssl_api() {
    static OpenSslApi api = [] {
        OpenSslApi out;
#if defined(BAMBOO_OPENSSL_DYNAMIC)
        void* ssl = dlopen("libssl.so.3", RTLD_NOW | RTLD_LOCAL);
        if (!ssl) ssl = dlopen("libssl.so.1.1", RTLD_NOW | RTLD_LOCAL);
        if (!ssl) ssl = dlopen("libssl.so", RTLD_NOW | RTLD_LOCAL);
        void* crypto = dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL);
        if (!crypto) crypto = dlopen("libcrypto.so.1.1", RTLD_NOW | RTLD_LOCAL);
        if (!crypto) crypto = dlopen("libcrypto.so", RTLD_NOW | RTLD_LOCAL);
        if (!ssl || !crypto) {
            if (ssl) dlclose(ssl);
            if (crypto) dlclose(crypto);
            return out;
        }
        auto sym = [&](void* handle, const char* name) -> void* {
            return dlsym(handle, name);
        };
        auto sym2 = [&](const char* name) -> void* {
            void* p = sym(ssl, name);
            return p ? p : sym(crypto, name);
        };
        out.tls_client_method = reinterpret_cast<decltype(out.tls_client_method)>(sym(ssl, "TLS_client_method"));
        out.SSL_CTX_new = reinterpret_cast<decltype(out.SSL_CTX_new)>(sym(ssl, "SSL_CTX_new"));
        out.SSL_CTX_free = reinterpret_cast<decltype(out.SSL_CTX_free)>(sym(ssl, "SSL_CTX_free"));
        out.SSL_CTX_set_verify = reinterpret_cast<decltype(out.SSL_CTX_set_verify)>(sym(ssl, "SSL_CTX_set_verify"));
        out.SSL_CTX_set_default_verify_paths =
            reinterpret_cast<decltype(out.SSL_CTX_set_default_verify_paths)>(
                sym(ssl, "SSL_CTX_set_default_verify_paths"));
        out.SSL_new = reinterpret_cast<decltype(out.SSL_new)>(sym(ssl, "SSL_new"));
        out.SSL_free = reinterpret_cast<decltype(out.SSL_free)>(sym(ssl, "SSL_free"));
        out.SSL_ctrl = reinterpret_cast<decltype(out.SSL_ctrl)>(sym(ssl, "SSL_ctrl"));
        out.SSL_get0_param = reinterpret_cast<decltype(out.SSL_get0_param)>(sym(ssl, "SSL_get0_param"));
        out.SSL_set_connect_state =
            reinterpret_cast<decltype(out.SSL_set_connect_state)>(sym(ssl, "SSL_set_connect_state"));
        out.X509_VERIFY_PARAM_set1_host =
            reinterpret_cast<decltype(out.X509_VERIFY_PARAM_set1_host)>(
                sym2("X509_VERIFY_PARAM_set1_host"));
        out.BIO_new = reinterpret_cast<decltype(out.BIO_new)>(sym2("BIO_new"));
        out.BIO_f_ssl = reinterpret_cast<decltype(out.BIO_f_ssl)>(sym2("BIO_f_ssl"));
        out.BIO_new_connect = reinterpret_cast<decltype(out.BIO_new_connect)>(sym2("BIO_new_connect"));
        out.BIO_push = reinterpret_cast<decltype(out.BIO_push)>(sym2("BIO_push"));
        out.BIO_ctrl = reinterpret_cast<decltype(out.BIO_ctrl)>(sym2("BIO_ctrl"));
        out.BIO_write = reinterpret_cast<decltype(out.BIO_write)>(sym2("BIO_write"));
        out.BIO_read = reinterpret_cast<decltype(out.BIO_read)>(sym2("BIO_read"));
        out.BIO_free = reinterpret_cast<decltype(out.BIO_free)>(sym2("BIO_free"));
        out.loaded = out.tls_client_method && out.SSL_CTX_new && out.SSL_CTX_free &&
                     out.SSL_CTX_set_verify && out.SSL_CTX_set_default_verify_paths &&
                     out.SSL_new && out.SSL_free && out.SSL_ctrl && out.SSL_get0_param &&
                     out.SSL_set_connect_state && out.X509_VERIFY_PARAM_set1_host &&
                     out.BIO_new && out.BIO_f_ssl && out.BIO_new_connect && out.BIO_push &&
                     out.BIO_ctrl && out.BIO_write && out.BIO_read && out.BIO_free;
#else
        out.tls_client_method = &TLS_client_method;
        out.SSL_CTX_new = &SSL_CTX_new;
        out.SSL_CTX_free = &SSL_CTX_free;
        out.SSL_CTX_set_verify = &SSL_CTX_set_verify;
        out.SSL_CTX_set_default_verify_paths = &SSL_CTX_set_default_verify_paths;
        out.SSL_new = &SSL_new;
        out.SSL_free = &SSL_free;
        out.SSL_ctrl = &SSL_ctrl;
        out.SSL_get0_param = &SSL_get0_param;
        out.SSL_set_connect_state = &SSL_set_connect_state;
        out.X509_VERIFY_PARAM_set1_host = &X509_VERIFY_PARAM_set1_host;
        out.BIO_new = &BIO_new;
        out.BIO_f_ssl = &BIO_f_ssl;
        out.BIO_new_connect = &BIO_new_connect;
        out.BIO_push = &BIO_push;
        out.BIO_ctrl = &BIO_ctrl;
        out.BIO_write = &BIO_write;
        out.BIO_read = &BIO_read;
        out.BIO_free = &BIO_free;
        out.loaded = true;
#endif
        return out;
    }();
    return api;
}
#endif

// An ancient UA makes Google Fonts serve plain TTF (FreeType cannot read
// woff2). This is the classic css2 compatibility behavior servers key on.
constexpr const char* kFontUserAgent =
    "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/534.30";

std::string trim(std::string_view s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

std::string strip_quotes(std::string s) {
    s = trim(s);
    if (s.size() >= 2 &&
        ((s.front() == '\'' && s.back() == '\'') || (s.front() == '"' && s.back() == '"'))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

uint64_t fnv1a(std::string_view text) {
    uint64_t hash = 0xcbf29ce484222325ull;
    for (char c : text) {
        hash ^= uint8_t(c);
        hash *= 0x100000001b3ull;
    }
    return hash;
}

std::string cache_dir() {
    std::filesystem::path base;
    if (const char* xdg = std::getenv("XDG_CACHE_HOME")) {
        base = xdg;
    } else if (const char* home = std::getenv("HOME")) {
        base = std::filesystem::path(home) / ".cache";
    } else {
        base = ".cache";
    }
    return (base / "bamboo" / "fonts").string();
}

struct UrlParts {
    std::string host;
    std::string port = "443";
    std::string path = "/";
};

bool parse_https_url(const std::string& url, UrlParts& out) {
    if (url.rfind("https://", 0) != 0) return false;
    const std::string rest = url.substr(8);
    const size_t slash = rest.find('/');
    const std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    out.path = slash == std::string::npos ? "/" : rest.substr(slash);
    const size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        out.host = authority.substr(0, colon);
        out.port = authority.substr(colon + 1);
    } else {
        out.host = authority;
    }
    return !out.host.empty();
}

bool fetch_https_once(const std::string& url, std::string& out, std::string& redirect_to) {
#if defined(BAMBOO_HAVE_OPENSSL)
    OpenSslApi& api = openssl_api();
    if (!api.loaded) {
        BAMBOO_WARN("font fetch: OpenSSL runtime libraries are not available");
        return false;
    }
    UrlParts parts;
    if (!parse_https_url(url, parts)) {
        BAMBOO_WARN("font fetch: unsupported URL '%s'", url.c_str());
        return false;
    }
    out.clear();
    redirect_to.clear();

    SSL_CTX* ctx = api.SSL_CTX_new(api.tls_client_method());
    if (!ctx) return false;
    api.SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
    api.SSL_CTX_set_default_verify_paths(ctx);

    SSL* ssl = api.SSL_new(ctx);
    BIO* bio = nullptr;
    bool ok = false;
    if (ssl) {
        api.SSL_ctrl(ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME,
                     TLSEXT_NAMETYPE_host_name,
                     const_cast<char*>(parts.host.c_str()));
        if (X509_VERIFY_PARAM* param = api.SSL_get0_param(ssl)) {
            api.X509_VERIFY_PARAM_set1_host(param, parts.host.c_str(), 0);
        }
        api.SSL_set_connect_state(ssl);
        BIO* sbio = api.BIO_new(api.BIO_f_ssl());
        if (sbio) api.BIO_ctrl(sbio, BIO_C_SET_SSL, BIO_CLOSE, ssl);
        BIO* conn = api.BIO_new_connect((parts.host + ":" + parts.port).c_str());
        bio = api.BIO_push(sbio, conn);
        if (bio) api.BIO_ctrl(bio, BIO_C_SET_NBIO, 0, nullptr);
    }
    if (bio && api.BIO_ctrl(bio, BIO_C_DO_STATE_MACHINE, 0, nullptr) == 1) {
        const std::string request = "GET " + parts.path + " HTTP/1.1\r\nHost: " +
                                    parts.host + "\r\nUser-Agent: " + kFontUserAgent +
                                    "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        if (api.BIO_write(bio, request.data(), int(request.size())) ==
            int(request.size())) {
            std::string raw;
            char buffer[16384];
            while (true) {
                const int n = api.BIO_read(bio, buffer, sizeof(buffer));
                if (n <= 0) break;
                raw.append(buffer, size_t(n));
            }
            const size_t head_end = raw.find("\r\n\r\n");
            if (head_end != std::string::npos) {
                const std::string head = raw.substr(0, head_end);
                if (head.rfind("HTTP/", 0) == 0) {
                    const size_t status_at = head.find(' ');
                    const int status =
                        status_at == std::string::npos
                            ? 0
                            : std::atoi(head.c_str() + status_at + 1);
                    std::string body = raw.substr(head_end + 4);
                    std::string lower_head = head;
                    std::transform(lower_head.begin(), lower_head.end(), lower_head.begin(),
                                   [](unsigned char c) { return char(std::tolower(c)); });
                    if (status == 301 || status == 302 || status == 303 ||
                        status == 307 || status == 308) {
                        const size_t loc = lower_head.find("\nlocation:");
                        if (loc != std::string::npos) {
                            const size_t begin = loc + 10;
                            const size_t end = lower_head.find('\n', begin);
                            redirect_to = trim(head.substr(begin, end - begin));
                        }
                    } else if (status >= 200 && status < 300) {
                        if (lower_head.find("transfer-encoding: chunked") !=
                            std::string::npos) {
                            std::string decoded;
                            size_t at = 0;
                            while (at < body.size()) {
                                const size_t line_end = body.find("\r\n", at);
                                if (line_end == std::string::npos) break;
                                const long chunk_size =
                                    std::strtol(body.c_str() + at, nullptr, 16);
                                if (chunk_size <= 0) break;
                                const size_t begin = line_end + 2;
                                decoded.append(body, begin, size_t(chunk_size));
                                at = begin + size_t(chunk_size) + 2;
                            }
                            out = std::move(decoded);
                        } else {
                            out = std::move(body);
                        }
                        ok = true;
                    }
                }
            }
        }
    }
    if (bio) api.BIO_free(bio); // BIO_CLOSE releases the SSL* too
    else if (ssl) api.SSL_free(ssl);
    api.SSL_CTX_free(ctx);
    return ok;
#else
    (void)url;
    (void)out;
    (void)redirect_to;
    return false;
#endif
}

bool fetch_https(const std::string& url, std::string& out) {
    std::string current = url;
    for (int hop = 0; hop < 6; ++hop) {
        std::string redirect;
        if (fetch_https_once(current, out, redirect)) return true;
        if (redirect.empty()) return false;
        if (redirect.rfind("https://", 0) != 0) {
            UrlParts parts;
            if (!parse_https_url(current, parts)) return false;
            if (!redirect.empty() && redirect[0] == '/') {
                redirect = "https://" + parts.host + redirect;
            } else {
                return false;
            }
        }
        current = redirect;
    }
    return false;
}

std::string field_value(const std::string& block, const std::string& field) {
    const size_t at = block.find(field + ":");
    if (at == std::string::npos) return "";
    const size_t begin = at + field.size() + 1;
    const size_t end = block.find(';', begin);
    return trim(block.substr(begin, (end == std::string::npos ? block.size() : end) - begin));
}

} // namespace

namespace {

std::mutex& font_cache_mutex() {
    static std::mutex mutex;
    return mutex;
}

} // namespace

bool resolve_google_font_files(std::string_view css_url_view, bool allow_network,
                               std::vector<std::string>& out_paths) {
    out_paths.clear();
    if (css_url_view.empty()) return false;
    const std::string css_url(css_url_view);
    std::lock_guard<std::mutex> lock(font_cache_mutex());
    const std::string dir = cache_dir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    // Cache the CSS response too: otherwise every launch re-downloads the
    // stylesheet before it can even locate the already-cached .ttf faces.
    char css_name[40];
    std::snprintf(css_name, sizeof(css_name), "%016llx.css",
                  static_cast<unsigned long long>(fnv1a(css_url)));
    const std::string css_path = dir + "/" + css_name;
    std::string css;
    {
        std::ifstream in(css_path, std::ios::binary);
        if (in) css.assign(std::istreambuf_iterator<char>(in), {});
    }
    if (css.empty()) {
        if (!allow_network) return false;
        if (!fetch_https(css_url, css) || css.empty()) {
            BAMBOO_WARN("font fetch: could not download %s", css_url.c_str());
            return false;
        }
        const std::string tmp = css_path + ".tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (out) {
            out.write(css.data(), std::streamsize(css.size()));
            out.close();
            std::filesystem::rename(tmp, css_path, ec);
        }
    }

    bool missing = false;
    size_t at = 0;
    while (true) {
        const size_t block_at = css.find("@font-face", at);
        if (block_at == std::string::npos) break;
        const size_t open = css.find('{', block_at);
        const size_t close = open == std::string::npos ? std::string::npos
                                                       : css.find('}', open);
        if (open == std::string::npos || close == std::string::npos) break;
        const std::string block = css.substr(open, close - open);
        at = close + 1;

        const std::string src = field_value(block, "src");
        const size_t url_at = src.find("url(");
        if (url_at == std::string::npos) continue;
        const size_t url_begin = url_at + 4;
        const size_t url_end = src.find(')', url_begin);
        if (url_end == std::string::npos) continue;
        const std::string font_url =
            strip_quotes(trim(src.substr(url_begin, url_end - url_begin)));
        if (font_url.find(".ttf") == std::string::npos) {
            continue; // woff2 etc.: FreeType cannot consume them
        }

        char name_buf[32];
        std::snprintf(name_buf, sizeof(name_buf), "%016llx.ttf",
                      static_cast<unsigned long long>(fnv1a(font_url)));
        const std::string path = dir + "/" + name_buf;
        if (!std::filesystem::exists(path, ec)) {
            if (!allow_network) {
                missing = true;
                continue;
            }
            std::string bytes;
            if (!fetch_https(font_url, bytes) || bytes.empty()) {
                BAMBOO_WARN("font fetch: could not download %s", font_url.c_str());
                missing = true;
                continue;
            }
            const std::string tmp = path + ".tmp";
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) {
                missing = true;
                continue;
            }
            out.write(bytes.data(), std::streamsize(bytes.size()));
            out.close();
            std::filesystem::rename(tmp, path, ec);
            if (!std::filesystem::exists(path, ec)) {
                missing = true;
                continue;
            }
        }
        out_paths.push_back(path);
    }
    return !missing && !out_paths.empty();
}

bool load_google_fonts(std::string_view css_url) {
    std::vector<std::string> paths;
    if (!resolve_google_font_files(css_url, true, paths)) return false;
    bool loaded_any = false;
    for (const std::string& path : paths) {
        if (load_font_file(path)) loaded_any = true;
    }
    return loaded_any;
}

} // namespace bamboo::txt
