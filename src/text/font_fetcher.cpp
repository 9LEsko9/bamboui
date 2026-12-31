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
#include <atomic>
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
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#if defined(BAMBOO_HAVE_OPENSSL)
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif

namespace bamboo::txt {

namespace {

// An ancient UA makes Google Fonts serve plain TTF (FreeType cannot read
// woff2). This is the classic css2 compatibility behavior servers key on.
constexpr const char* kFontUserAgent =
    "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/534.30";

constexpr size_t kMaxResponseBytes = 16 * 1024 * 1024;
constexpr size_t kMaxHeaderBytes = 64 * 1024;
constexpr size_t kMaxBodyBytes = 8 * 1024 * 1024;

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

bool parse_size(std::string_view text, int base, size_t& out) {
    if (text.empty()) return false;
    size_t value = 0;
    for (const char c : text) {
        unsigned digit = 0;
        if (c >= '0' && c <= '9') {
            digit = unsigned(c - '0');
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = unsigned(c - 'a') + 10;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = unsigned(c - 'A') + 10;
        } else {
            return false;
        }
        if (digit >= unsigned(base) || value > (SIZE_MAX - digit) / size_t(base)) {
            return false;
        }
        value = value * size_t(base) + digit;
    }
    out = value;
    return true;
}

struct HttpResponseHeaders {
    int status = 0;
    bool chunked = false;
    bool has_content_length = false;
    size_t content_length = 0;
    bool has_location = false;
    std::string location;
};

bool parse_response_headers(std::string_view head, HttpResponseHeaders& out) {
    const size_t first_end = head.find("\r\n");
    const std::string_view status_line =
        first_end == std::string_view::npos ? head : head.substr(0, first_end);
    if (status_line.rfind("HTTP/", 0) != 0) return false;
    const size_t status_at = status_line.find(' ');
    if (status_at == std::string_view::npos || status_at + 4 > status_line.size()) {
        return false;
    }
    size_t status = 0;
    if (!parse_size(status_line.substr(status_at + 1, 3), 10, status) || status < 100 ||
        status > 599 ||
        (status_at + 4 < status_line.size() && status_line[status_at + 4] != ' ')) {
        return false;
    }
    out.status = int(status);

    size_t at = first_end == std::string_view::npos ? head.size() : first_end + 2;
    while (at < head.size()) {
        const size_t line_end = head.find("\r\n", at);
        const size_t end = line_end == std::string_view::npos ? head.size() : line_end;
        const size_t colon = head.find(':', at);
        if (colon == std::string_view::npos || colon >= end || colon == at) return false;
        std::string name = trim(head.substr(at, colon - at));
        if (name.empty()) return false;
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        const std::string value = trim(head.substr(colon + 1, end - colon - 1));
        if (name == "transfer-encoding") {
            if (out.chunked || value.empty()) return false;
            std::string lower = value;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
            if (lower != "chunked") return false;
            out.chunked = true;
        } else if (name == "content-length") {
            if (out.has_content_length || !parse_size(value, 10, out.content_length)) {
                return false;
            }
            out.has_content_length = true;
        } else if (name == "location") {
            if (out.has_location) return false;
            out.location = value;
            out.has_location = true;
        }
        if (line_end == std::string_view::npos) break;
        at = line_end + 2;
    }
    return true;
}

bool decode_chunked(std::string_view body, std::string& out) {
    out.clear();
    size_t at = 0;
    while (at < body.size()) {
        const size_t line_end = body.find("\r\n", at);
        if (line_end == std::string_view::npos) return false;
        std::string_view size_text = body.substr(at, line_end - at);
        const size_t extension = size_text.find(';');
        if (extension != std::string_view::npos) size_text = size_text.substr(0, extension);
        const std::string trimmed_size = trim(size_text);
        size_t chunk_size = 0;
        if (!parse_size(trimmed_size, 16, chunk_size)) return false;
        at = line_end + 2;
        if (chunk_size == 0) {
            while (true) {
                const size_t trailer_end = body.find("\r\n", at);
                if (trailer_end == std::string_view::npos) return false;
                if (trailer_end == at) return at + 2 == body.size();
                const size_t colon = body.find(':', at);
                if (colon == std::string_view::npos || colon >= trailer_end || colon == at) {
                    return false;
                }
                at = trailer_end + 2;
            }
        }
        if (chunk_size > kMaxBodyBytes - out.size() || chunk_size > body.size() - at) {
            return false;
        }
        out.append(body.data() + at, chunk_size);
        at += chunk_size;
        if (body.size() - at < 2 || body.compare(at, 2, "\r\n") != 0) return false;
        at += 2;
    }
    return false;
}

std::string cache_temp_path(const std::string& target) {
    static std::atomic<uint64_t> counter{0};
#if defined(_WIN32)
    const auto pid = static_cast<unsigned long long>(::_getpid());
#else
    const auto pid = static_cast<unsigned long long>(::getpid());
#endif
    return target + ".tmp." + std::to_string(pid) + "." +
           std::to_string(++counter);
}

bool write_cache_atomically(const std::string& target, const std::string& bytes) {
    const std::string tmp = cache_temp_path(target);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(bytes.data(), std::streamsize(bytes.size()));
        out.flush();
        if (!out) {
            std::error_code ignored;
            std::filesystem::remove(tmp, ignored);
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (!ec) return true;
    std::error_code ignored;
    std::filesystem::remove(tmp, ignored);
    return false;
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
    UrlParts parts;
    if (!parse_https_url(url, parts)) {
        BAMBOO_WARN("font fetch: unsupported URL '%s'", url.c_str());
        return false;
    }
    out.clear();
    redirect_to.clear();

    SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) return false;
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
    SSL_CTX_set_default_verify_paths(ctx);

    SSL* ssl = SSL_new(ctx);
    BIO* bio = nullptr;
    bool ok = false;
    if (ssl) {
        SSL_set_tlsext_host_name(ssl, parts.host.c_str());
        if (X509_VERIFY_PARAM* param = SSL_get0_param(ssl)) {
            X509_VERIFY_PARAM_set1_host(param, parts.host.c_str(), 0);
        }
        SSL_set_connect_state(ssl);
        BIO* sbio = BIO_new(BIO_f_ssl());
        BIO_set_ssl(sbio, ssl, BIO_CLOSE);
        BIO* conn = BIO_new_connect((parts.host + ":" + parts.port).c_str());
        bio = BIO_push(sbio, conn);
        BIO_set_nbio(bio, 0);
    }
    if (bio && BIO_do_connect(bio) == 1) {
        const std::string request = "GET " + parts.path + " HTTP/1.1\r\nHost: " +
                                    parts.host + "\r\nUser-Agent: " + kFontUserAgent +
                                    "\r\nAccept: */*\r\nConnection: close\r\n\r\n";
        if (BIO_write(bio, request.data(), int(request.size())) ==
            int(request.size())) {
            std::string raw;
            char buffer[16384];
            while (true) {
                const int n = BIO_read(bio, buffer, sizeof(buffer));
                if (n <= 0) break;
                if (raw.size() > kMaxResponseBytes - size_t(n)) {
                    raw.clear();
                    break;
                }
                raw.append(buffer, size_t(n));
                const size_t partial_head_end = raw.find("\r\n\r\n");
                if ((partial_head_end == std::string::npos &&
                     raw.size() > kMaxHeaderBytes) ||
                    (partial_head_end != std::string::npos &&
                     partial_head_end > kMaxHeaderBytes)) {
                    raw.clear();
                    break;
                }
            }
            const size_t head_end = raw.find("\r\n\r\n");
            if (head_end != std::string::npos && head_end <= kMaxHeaderBytes) {
                const std::string_view head(raw.data(), head_end);
                HttpResponseHeaders headers;
                if (parse_response_headers(head, headers) &&
                    !(headers.chunked && headers.has_content_length)) {
                    const std::string_view body(raw.data() + head_end + 4,
                                                raw.size() - head_end - 4);
                    if (body.size() <= kMaxBodyBytes) {
                        std::string payload;
                        bool valid_body = true;
                        if (headers.chunked) {
                            valid_body = decode_chunked(body, payload);
                        } else {
                            valid_body = !headers.has_content_length ||
                                         headers.content_length == body.size();
                            if (valid_body) payload.assign(body);
                        }
                        if (valid_body) {
                            if (headers.status == 301 || headers.status == 302 ||
                                headers.status == 303 || headers.status == 307 ||
                                headers.status == 308) {
                                redirect_to = headers.location;
                            } else if (headers.status >= 200 && headers.status < 300) {
                                out = std::move(payload);
                                ok = true;
                            }
                        }
                    }
                }
            }
        }
    }
    if (bio) BIO_free(bio); // BIO_CLOSE releases the SSL* too
    SSL_CTX_free(ctx);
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
        if (!write_cache_atomically(css_path, css)) {
            BAMBOO_WARN("font fetch: could not cache %s", css_url.c_str());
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
            if (!write_cache_atomically(path, bytes)) {
                missing = true;
                continue;
            }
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
