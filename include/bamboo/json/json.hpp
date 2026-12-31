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
// Minimal JSON reader shared by the manifest parser and the animation clips.
// Objects, arrays, strings, numbers, booleans and null are all a manifest or a
// clip can contain, so a recursive-descent parser with no dependency is enough.

#include <cerrno>
#include <cstdlib>
#include <cmath>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bamboo::json {

// Minimal JSON reader. Manifests are small, so a recursive-descent parser with
// no dependency is enough; the core only needs objects, arrays, strings,
// numbers, booleans and null.
struct Value {
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Value> array;
    std::map<std::string, Value, std::less<>> object;

    [[nodiscard]] const Value* get(std::string_view key) const {
        if (kind != Kind::Object) return nullptr;
        const auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
};

class Parser {
public:
    explicit Parser(std::string_view text) : m_text(text) {}

    std::optional<Value> parse(std::string* error) {
        skip_ws();
        Value root;
        if (!parse_value(root)) return failure(error);
        skip_ws();
        if (m_pos != m_text.size()) {
            fail("trailing characters");
            return failure(error);
        }
        return root;
    }

private:
    struct DepthGuard {
        explicit DepthGuard(int& depth) : m_depth(depth) { ++m_depth; }
        ~DepthGuard() { --m_depth; }
        int& m_depth;
    };

    std::optional<Value> failure(std::string* error) {
        if (error) *error = m_error.empty() ? "invalid JSON" : m_error;
        return std::nullopt;
    }

    bool fail(std::string_view message) {
        if (m_error.empty()) {
            m_error = std::string(message) + " at offset " + std::to_string(m_pos);
        }
        return false;
    }

    void skip_ws() {
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
            ++m_pos;
        }
    }

    bool parse_value(Value& out) {
        if (m_pos >= m_text.size()) return fail("unexpected end of input");
        const char c = m_text[m_pos];
        switch (c) {
        case '{': return parse_object(out);
        case '[': return parse_array(out);
        case '"':
            out.kind = Value::Kind::String;
            return parse_string(out.string);
        case 't':
            if (!literal("true")) return false;
            out.kind = Value::Kind::Bool;
            out.boolean = true;
            return true;
        case 'f':
            if (!literal("false")) return false;
            out.kind = Value::Kind::Bool;
            out.boolean = false;
            return true;
        case 'n':
            if (!literal("null")) return false;
            out.kind = Value::Kind::Null;
            return true;
        default: return parse_number(out);
        }
    }

    bool parse_object(Value& out) {
        if (m_depth >= 32) return fail("nesting too deep");
        DepthGuard guard(m_depth);
        ++m_pos; // {
        out = Value{};
        out.kind = Value::Kind::Object;

        skip_ws();
        if (m_pos < m_text.size() && m_text[m_pos] == '}') {
            ++m_pos;
            return true;
        }

        while (true) {
            skip_ws();
            if (m_pos >= m_text.size() || m_text[m_pos] != '"') return fail("expected object key");
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') return fail("expected ':'");
            ++m_pos;
            skip_ws();

            Value value;
            if (!parse_value(value)) return false;
            out.object[std::move(key)] = std::move(value);

            skip_ws();
            if (m_pos >= m_text.size()) return fail("unterminated object");
            if (m_text[m_pos] == ',') {
                ++m_pos;
                continue;
            }
            if (m_text[m_pos] == '}') {
                ++m_pos;
                return true;
            }
            return fail("expected ',' or '}'");
        }
    }

    bool parse_array(Value& out) {
        if (m_depth >= 32) return fail("nesting too deep");
        DepthGuard guard(m_depth);
        ++m_pos; // [
        out = Value{};
        out.kind = Value::Kind::Array;

        skip_ws();
        if (m_pos < m_text.size() && m_text[m_pos] == ']') {
            ++m_pos;
            return true;
        }

        while (true) {
            skip_ws();
            Value value;
            if (!parse_value(value)) return false;
            out.array.push_back(std::move(value));

            skip_ws();
            if (m_pos >= m_text.size()) return fail("unterminated array");
            if (m_text[m_pos] == ',') {
                ++m_pos;
                continue;
            }
            if (m_text[m_pos] == ']') {
                ++m_pos;
                return true;
            }
            return fail("expected ',' or ']'");
        }
    }

    bool parse_string(std::string& out) {
        ++m_pos; // opening quote
        out.clear();
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos++];
            if (c == '"') return true;

            if (c != '\\') {
                if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
                out += c;
                continue;
            }

            if (m_pos >= m_text.size()) return fail("unterminated escape");
            const char escape = m_text[m_pos++];
            switch (escape) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned codepoint = 0;
                if (!parse_hex4(codepoint)) return false;
                if (codepoint >= 0xDC00 && codepoint <= 0xDFFF)
                    return fail("unpaired surrogate");
                if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                    if (m_pos + 6 > m_text.size() || m_text[m_pos] != '\\' ||
                        m_text[m_pos + 1] != 'u') {
                        return fail("unpaired surrogate");
                    }
                    m_pos += 2;
                    unsigned low = 0;
                    if (!parse_hex4(low)) return false;
                    if (low < 0xDC00 || low > 0xDFFF) return fail("unpaired surrogate");
                    codepoint = 0x10000u + ((codepoint - 0xD800u) << 10) + (low - 0xDC00u);
                }
                append_utf8(out, codepoint);
                break;
            }
            default: return fail("invalid escape");
            }
        }
        return fail("unterminated string");
    }

    bool parse_hex4(unsigned& out) {
        if (m_pos + 4 > m_text.size()) return fail("invalid \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_pos++];
            out <<= 4;
            if (c >= '0' && c <= '9') {
                out += unsigned(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                out += unsigned(c - 'a') + 10u;
            } else if (c >= 'A' && c <= 'F') {
                out += unsigned(c - 'A') + 10u;
            } else {
                return fail("invalid \\u escape");
            }
        }
        return true;
    }

    static void append_utf8(std::string& out, unsigned codepoint) {
        if (codepoint <= 0x7F) {
            out += char(codepoint);
        } else if (codepoint <= 0x7FF) {
            out += char(0xC0 | (codepoint >> 6));
            out += char(0x80 | (codepoint & 0x3F));
        } else if (codepoint <= 0xFFFF) {
            out += char(0xE0 | (codepoint >> 12));
            out += char(0x80 | ((codepoint >> 6) & 0x3F));
            out += char(0x80 | (codepoint & 0x3F));
        } else {
            out += char(0xF0 | (codepoint >> 18));
            out += char(0x80 | ((codepoint >> 12) & 0x3F));
            out += char(0x80 | ((codepoint >> 6) & 0x3F));
            out += char(0x80 | (codepoint & 0x3F));
        }
    }

    bool parse_number(Value& out) {
        const size_t start = m_pos;
        if (m_pos < m_text.size() && m_text[m_pos] == '-') ++m_pos;
        const size_t digits_start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
        if (m_pos == digits_start) return fail("expected value");
        if (m_pos > digits_start + 1 && m_text[digits_start] == '0')
            return fail("leading zero in number");
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            ++m_pos;
            const size_t fraction_start = m_pos;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
            if (m_pos == fraction_start) return fail("expected fraction digits");
        }
        if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
            const size_t exponent_start = m_pos;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
            if (m_pos == exponent_start) return fail("expected exponent digits");
        }

        const std::string token(m_text.substr(start, m_pos - start));
        char* end = nullptr;
        errno = 0;
        const double value = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || errno == ERANGE) return fail("invalid number");
        out.kind = Value::Kind::Number;
        out.number = value;
        return true;
    }

    bool literal(std::string_view word) {
        if (m_text.substr(m_pos, word.size()) != word) return fail("invalid literal");
        m_pos += word.size();
        return true;
    }

    std::string_view m_text;
    size_t m_pos = 0;
    int m_depth = 0;
    std::string m_error;
};

// Parses one complete document. `error` receives a human-readable reason.
inline std::optional<Value> parse(std::string_view text, std::string* error = nullptr) {
    return Parser(text).parse(error);
}

// ── Writer ────────────────────────────────────────────────────────────────
// The parser above is read-only; LSP/JSON-RPC and settings need to serialize
// the same Value tree back to a valid JSON document.

inline void append_json_string(std::string& out, std::string_view text) {
    out.push_back('"');
    for (const unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    static const char* hex = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0xF]);
                    out.push_back(hex[c & 0xF]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

inline void append_json(std::string& out, const Value& value) {
    switch (value.kind) {
        case Value::Kind::Null: out += "null"; break;
        case Value::Kind::Bool: out += value.boolean ? "true" : "false"; break;
        case Value::Kind::Number: {
            if (!std::isfinite(value.number)) {
                out += "0";
                break;
            }
            std::ostringstream number;
            number << std::setprecision(17) << value.number;
            out += number.str();
            break;
        }
        case Value::Kind::String: append_json_string(out, value.string); break;
        case Value::Kind::Array:
            out.push_back('[');
            for (size_t i = 0; i < value.array.size(); ++i) {
                if (i > 0) out.push_back(',');
                append_json(out, value.array[i]);
            }
            out.push_back(']');
            break;
        case Value::Kind::Object:
            out.push_back('{');
            {
                size_t i = 0;
                for (const auto& [key, item] : value.object) {
                    if (i++ > 0) out.push_back(',');
                    append_json_string(out, key);
                    out.push_back(':');
                    append_json(out, item);
                }
            }
            out.push_back('}');
            break;
    }
}

inline std::string stringify(const Value& value) {
    std::string out;
    append_json(out, value);
    return out;
}

} // namespace bamboo::json
