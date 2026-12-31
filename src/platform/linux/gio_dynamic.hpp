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

// Lazy runtime bindings for the GIO/GLib subset used by the optional IBus and
// XDG portal backends. On Linux libgio is dlopen'ed only when one of those
// features is actually used, so basic apps never map glib/gobject/gio (nor
// their transitive libmount/selinux/pcre2 dependencies) at process start.
// The wrappers are linked into libbamboo.so but hidden from its exports.

#if defined(__linux__) && (defined(BAMBOO_HAVE_GIO) || defined(BAMBOO_HAVE_IBUS))
#include <gio/gio.h>

#include <optional>
#include <string>

namespace bamboo::platform::linux_gio {

// Loads libgio-2.0.so.0 (and its glib dependencies) on first use. Returns
// false when the runtime library is not installed.
bool load();

// Small non-variadic helpers replacing the GVariant format-string calls used
// by the IBus and portal backends.
GVariant* new_tuple_1_string(const char* value);
GVariant* new_tuple_1_u32(guint32 value);
GVariant* new_tuple_3_u32(guint32 a, guint32 b, guint32 c);
GVariant* new_tuple_4_i32(gint32 a, gint32 b, gint32 c, gint32 d);
GVariant* new_tuple_vuu(GVariant* value_variant, guint32 a, guint32 b);
GVariant* new_ibus_text_tuple(const char* text, GVariant* attrlist);
void builder_add_string(GVariantBuilder* builder, const char* value);
void builder_add_dict_string_variant(GVariantBuilder* builder, const char* key,
                                     GVariant* value);
bool get_tuple_object_path(GVariant* tuple, std::string& out);
bool get_tuple_boolean(GVariant* tuple, bool& out);
bool get_response_u32_dict(GVariant* tuple, guint32& response, GVariant*& results);

} // namespace bamboo::platform::linux_gio

#endif
