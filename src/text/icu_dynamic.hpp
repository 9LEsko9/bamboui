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

// Runtime bindings for the small ICU subset used by text layout (line break
// iterator, bidi levels and Unicode character properties). On Linux ICU is
// loaded with dlopen only when complex-script/bidi/cell-width work actually
// needs it, so a basic UTF-8 UI does not map libicuuc at startup. Other
// platforms link ICU directly and these wrappers forward to it.

#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/ustring.h>

namespace bamboo::txt::icu {

// True when the runtime ICU library is available (loads it on first call on
// Linux). All wrappers below return safe defaults when it is missing.
bool load();

int32_t str_from_utf8(UChar* dest, int32_t dest_capacity, int32_t* dest_length,
                      const char* src, int32_t src_length, UErrorCode* status);

UBreakIterator* brk_open(UBreakIteratorType type, const char* locale,
                         const UChar* text, int32_t text_length, UErrorCode* status);
void brk_close(UBreakIterator* iterator);
void brk_set_text(UBreakIterator* iterator, const UChar* text, int32_t text_length,
                  UErrorCode* status);
int32_t brk_first(UBreakIterator* iterator);
int32_t brk_next(UBreakIterator* iterator);

UBiDi* bidi_open_sized(int32_t max_length, int32_t max_run_count, UErrorCode* status);
void bidi_close(UBiDi* bidi);
void bidi_set_para(UBiDi* bidi, const UChar* text, int32_t length, UBiDiLevel para_level,
                   UBiDiLevel* embedding_levels, UErrorCode* status);
const UBiDiLevel* bidi_get_levels(UBiDi* bidi, UErrorCode* status);

int8_t char_type(UChar32 cp);
int32_t int_property_value(UChar32 cp, UProperty property);
UBool has_binary_property(UChar32 cp, UProperty property);

} // namespace bamboo::txt::icu
