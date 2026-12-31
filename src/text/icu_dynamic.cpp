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

#include "icu_dynamic.hpp"

#if defined(BAMBOO_ICU_DYNAMIC) && defined(__linux__)
#include <dlfcn.h>
#include <mutex>

namespace bamboo::txt::icu {

namespace {

// ICU headers already define u_/ubrk_/ubidi_ names as macros mapping to the
// version-suffixed entry points (e.g. ubrk_open -> ubrk_open_74).
#define BAMBOO_ICU_STR2(x) #x
#define BAMBOO_ICU_STR(x) BAMBOO_ICU_STR2(x)
#define BAMBOO_ICU_SYM(name) BAMBOO_ICU_STR(name)

struct Api {
    UChar* (*str_from_utf8)(UChar*, int32_t, int32_t*, const char*, int32_t, UErrorCode*) = nullptr;
    UBreakIterator* (*brk_open)(UBreakIteratorType, const char*, const UChar*, int32_t, UErrorCode*) = nullptr;
    void (*brk_close)(UBreakIterator*) = nullptr;
    void (*brk_set_text)(UBreakIterator*, const UChar*, int32_t, UErrorCode*) = nullptr;
    int32_t (*brk_first)(UBreakIterator*) = nullptr;
    int32_t (*brk_next)(UBreakIterator*) = nullptr;
    UBiDi* (*bidi_open_sized)(int32_t, int32_t, UErrorCode*) = nullptr;
    void (*bidi_close)(UBiDi*) = nullptr;
    void (*bidi_set_para)(UBiDi*, const UChar*, int32_t, UBiDiLevel, UBiDiLevel*, UErrorCode*) = nullptr;
    const UBiDiLevel* (*bidi_get_levels)(UBiDi*, UErrorCode*) = nullptr;
    int8_t (*char_type)(UChar32) = nullptr;
    int32_t (*int_property_value)(UChar32, UProperty) = nullptr;
    UBool (*has_binary_property)(UChar32, UProperty) = nullptr;
    void* handle = nullptr;
    bool loaded = false;
};

void* open_icu() {
    void* h = dlopen("libicuuc.so", RTLD_NOW | RTLD_LOCAL);
    if (h) return h;
    for (int version = 90; version >= 50; --version) {
        char name[48];
        std::snprintf(name, sizeof(name), "libicuuc.so.%d", version);
        h = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (h) return h;
    }
    return nullptr;
}

Api& api() {
    static Api out = [] {
        Api a;
        a.handle = open_icu();
        if (!a.handle) return a;
        auto sym = [&](const char* name) -> void* { return dlsym(a.handle, name); };
        a.str_from_utf8 = reinterpret_cast<decltype(a.str_from_utf8)>(sym(BAMBOO_ICU_SYM(u_strFromUTF8)));
        a.brk_open = reinterpret_cast<decltype(a.brk_open)>(sym(BAMBOO_ICU_SYM(ubrk_open)));
        a.brk_close = reinterpret_cast<decltype(a.brk_close)>(sym(BAMBOO_ICU_SYM(ubrk_close)));
        a.brk_set_text = reinterpret_cast<decltype(a.brk_set_text)>(sym(BAMBOO_ICU_SYM(ubrk_setText)));
        a.brk_first = reinterpret_cast<decltype(a.brk_first)>(sym(BAMBOO_ICU_SYM(ubrk_first)));
        a.brk_next = reinterpret_cast<decltype(a.brk_next)>(sym(BAMBOO_ICU_SYM(ubrk_next)));
        a.bidi_open_sized = reinterpret_cast<decltype(a.bidi_open_sized)>(sym(BAMBOO_ICU_SYM(ubidi_openSized)));
        a.bidi_close = reinterpret_cast<decltype(a.bidi_close)>(sym(BAMBOO_ICU_SYM(ubidi_close)));
        a.bidi_set_para = reinterpret_cast<decltype(a.bidi_set_para)>(sym(BAMBOO_ICU_SYM(ubidi_setPara)));
        a.bidi_get_levels = reinterpret_cast<decltype(a.bidi_get_levels)>(sym(BAMBOO_ICU_SYM(ubidi_getLevels)));
        a.char_type = reinterpret_cast<decltype(a.char_type)>(sym(BAMBOO_ICU_SYM(u_charType)));
        a.int_property_value = reinterpret_cast<decltype(a.int_property_value)>(sym(BAMBOO_ICU_SYM(u_getIntPropertyValue)));
        a.has_binary_property = reinterpret_cast<decltype(a.has_binary_property)>(sym(BAMBOO_ICU_SYM(u_hasBinaryProperty)));
        a.loaded = a.str_from_utf8 && a.brk_open && a.brk_close && a.brk_set_text &&
                   a.brk_first && a.brk_next && a.bidi_open_sized && a.bidi_close &&
                   a.bidi_set_para && a.bidi_get_levels && a.char_type &&
                   a.int_property_value && a.has_binary_property;
        if (!a.loaded) {
            dlclose(a.handle);
            a.handle = nullptr;
        }
        return a;
    }();
    return out;
}

} // namespace

bool load() { return api().loaded; }

UChar* str_from_utf8(UChar* dest, int32_t dest_capacity, int32_t* dest_length,
                     const char* src, int32_t src_length, UErrorCode* status) {
    Api& a = api();
    if (!a.loaded) {
        if (status) *status = U_MEMORY_ALLOCATION_ERROR;
        if (dest_length) *dest_length = 0;
        return nullptr;
    }
    return a.str_from_utf8(dest, dest_capacity, dest_length, src, src_length, status);
}

UBreakIterator* brk_open(UBreakIteratorType type, const char* locale,
                         const UChar* text, int32_t text_length, UErrorCode* status) {
    Api& a = api();
    if (!a.loaded) return nullptr;
    return a.brk_open(type, locale, text, text_length, status);
}
void brk_close(UBreakIterator* iterator) {
    Api& a = api();
    if (a.loaded && a.brk_close && iterator) a.brk_close(iterator);
}
void brk_set_text(UBreakIterator* iterator, const UChar* text, int32_t text_length, UErrorCode* status) {
    Api& a = api();
    if (a.loaded) a.brk_set_text(iterator, text, text_length, status);
}
int32_t brk_first(UBreakIterator* iterator) {
    Api& a = api();
    return a.loaded ? a.brk_first(iterator) : UBRK_DONE;
}
int32_t brk_next(UBreakIterator* iterator) {
    Api& a = api();
    return a.loaded ? a.brk_next(iterator) : UBRK_DONE;
}

UBiDi* bidi_open_sized(int32_t max_length, int32_t max_run_count, UErrorCode* status) {
    Api& a = api();
    if (!a.loaded) return nullptr;
    return a.bidi_open_sized(max_length, max_run_count, status);
}
void bidi_close(UBiDi* bidi) {
    Api& a = api();
    if (a.loaded && a.bidi_close && bidi) a.bidi_close(bidi);
}
void bidi_set_para(UBiDi* bidi, const UChar* text, int32_t length, UBiDiLevel para_level,
                   UBiDiLevel* embedding_levels, UErrorCode* status) {
    Api& a = api();
    if (a.loaded) a.bidi_set_para(bidi, text, length, para_level, embedding_levels, status);
}
const UBiDiLevel* bidi_get_levels(UBiDi* bidi, UErrorCode* status) {
    Api& a = api();
    return a.loaded ? a.bidi_get_levels(bidi, status) : nullptr;
}

int8_t char_type(UChar32 cp) {
    Api& a = api();
    if (!a.loaded) {
        if (cp < 0x20 || cp == 0x7F) return U_CONTROL_CHAR;
        return U_OTHER_LETTER;
    }
    return a.char_type(cp);
}
int32_t int_property_value(UChar32 cp, UProperty property) {
    Api& a = api();
    if (!a.loaded) {
        if (property == UCHAR_EAST_ASIAN_WIDTH)
            return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) ||
                           (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
                           (cp >= 0xFF00 && cp <= 0xFF60)
                       ? U_EA_WIDE
                       : U_EA_NARROW;
        return 0;
    }
    return a.int_property_value(cp, property);
}
UBool has_binary_property(UChar32 cp, UProperty property) {
    Api& a = api();
    if (!a.loaded) {
        if (property == UCHAR_EMOJI_PRESENTATION)
            return cp >= 0x1F000 && cp <= 0x1FAFF ? 1 : 0;
        return 0;
    }
    return a.has_binary_property(cp, property);
}

} // namespace bamboo::txt::icu

#else

namespace bamboo::txt::icu {

bool load() { return true; }

UChar* str_from_utf8(UChar* dest, int32_t dest_capacity, int32_t* dest_length,
                     const char* src, int32_t src_length, UErrorCode* status) {
    return ::u_strFromUTF8(dest, dest_capacity, dest_length, src, src_length, status);
}
UBreakIterator* brk_open(UBreakIteratorType type, const char* locale,
                         const UChar* text, int32_t text_length, UErrorCode* status) {
    return ::ubrk_open(type, locale, text, text_length, status);
}
void brk_close(UBreakIterator* iterator) { ::ubrk_close(iterator); }
void brk_set_text(UBreakIterator* iterator, const UChar* text, int32_t text_length, UErrorCode* status) {
    ::ubrk_setText(iterator, text, text_length, status);
}
int32_t brk_first(UBreakIterator* iterator) { return ::ubrk_first(iterator); }
int32_t brk_next(UBreakIterator* iterator) { return ::ubrk_next(iterator); }
UBiDi* bidi_open_sized(int32_t max_length, int32_t max_run_count, UErrorCode* status) {
    return ::ubidi_openSized(max_length, max_run_count, status);
}
void bidi_close(UBiDi* bidi) { ::ubidi_close(bidi); }
void bidi_set_para(UBiDi* bidi, const UChar* text, int32_t length, UBiDiLevel para_level,
                   UBiDiLevel* embedding_levels, UErrorCode* status) {
    ::ubidi_setPara(bidi, text, length, para_level, embedding_levels, status);
}
const UBiDiLevel* bidi_get_levels(UBiDi* bidi, UErrorCode* status) {
    return ::ubidi_getLevels(bidi, status);
}
int8_t char_type(UChar32 cp) { return ::u_charType(cp); }
int32_t int_property_value(UChar32 cp, UProperty property) {
    return ::u_getIntPropertyValue(cp, property);
}
UBool has_binary_property(UChar32 cp, UProperty property) {
    return ::u_hasBinaryProperty(cp, property);
}

} // namespace bamboo::txt::icu

#endif
