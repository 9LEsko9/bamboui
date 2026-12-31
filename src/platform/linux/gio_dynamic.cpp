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

#if defined(__linux__) && (defined(BAMBOO_HAVE_GIO) || defined(BAMBOO_HAVE_IBUS))
#include "gio_dynamic.hpp"

#include <dlfcn.h>

#include <vector>

#if defined(__GNUC__) || defined(__clang__)
// Keep the shim symbols out of the dynamic symbol table: otherwise dlopen()ing
// libgio can bind libgio's own internal references to these wrappers while the
// wrapper static is still initializing (recursive_init_error).
#pragma GCC visibility push(hidden)
#endif

// These headers define function-like macros for a couple of the wrappers.
#undef g_free
#undef g_object_ref

namespace {

void* gio_handle() {
    static void* handle = [] {
        void* h = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!h) h = dlopen("libgio-2.0.so", RTLD_NOW | RTLD_LOCAL);
        return h;
    }();
    return handle;
}

template <typename Fn>
Fn resolve(const char* name) {
    void* h = gio_handle();
    if (!h) return nullptr;
    return reinterpret_cast<Fn>(dlsym(h, name));
}

} // namespace

namespace bamboo::platform::linux_gio {
bool load() { return gio_handle() != nullptr; }
} // namespace bamboo::platform::linux_gio

extern "C" {

gboolean g_variant_is_of_type(GVariant* value, const GVariantType* type) {
    static auto fn = resolve<decltype(&g_variant_is_of_type)>("g_variant_is_of_type");
    return fn ? fn(value, type) : FALSE;
}
gboolean g_variant_is_container(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_is_container)>("g_variant_is_container");
    return fn ? fn(value) : FALSE;
}
GVariant* g_variant_lookup_value(GVariant* dictionary, const gchar* key,
                                 const GVariantType* expected_type) {
    static auto fn = resolve<decltype(&g_variant_lookup_value)>("g_variant_lookup_value");
    return fn ? fn(dictionary, key, expected_type) : nullptr;
}
gsize g_variant_n_children(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_n_children)>("g_variant_n_children");
    return fn ? fn(value) : 0;
}
GVariant* g_variant_get_child_value(GVariant* value, gsize index_) {
    static auto fn = resolve<decltype(&g_variant_get_child_value)>("g_variant_get_child_value");
    return fn ? fn(value, index_) : nullptr;
}
GVariant* g_variant_get_variant(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_get_variant)>("g_variant_get_variant");
    return fn ? fn(value) : nullptr;
}
const gchar* g_variant_get_string(GVariant* value, gsize* length) {
    static auto fn = resolve<decltype(&g_variant_get_string)>("g_variant_get_string");
    return fn ? fn(value, length) : nullptr;
}
gboolean g_variant_get_boolean(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_get_boolean)>("g_variant_get_boolean");
    return fn ? fn(value) : FALSE;
}
guint32 g_variant_get_uint32(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_get_uint32)>("g_variant_get_uint32");
    return fn ? fn(value) : 0;
}
gint32 g_variant_get_int32(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_get_int32)>("g_variant_get_int32");
    return fn ? fn(value) : 0;
}
GVariant* g_variant_ref(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_ref)>("g_variant_ref");
    return fn ? fn(value) : nullptr;
}
GVariant* g_variant_ref_sink(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_ref_sink)>("g_variant_ref_sink");
    return fn ? fn(value) : nullptr;
}
void g_variant_unref(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_unref)>("g_variant_unref");
    if (fn) fn(value);
}
gchar* g_variant_print(GVariant* value, gboolean type_annotate) {
    static auto fn = resolve<decltype(&g_variant_print)>("g_variant_print");
    return fn ? fn(value, type_annotate) : nullptr;
}
const GVariantType* g_variant_type_checked_(const gchar* type_string) {
    static auto fn = resolve<decltype(&g_variant_type_checked_)>("g_variant_type_checked_");
    return fn ? fn(type_string) : nullptr;
}
void g_variant_builder_init(GVariantBuilder* builder, const GVariantType* type) {
    static auto fn = resolve<decltype(&g_variant_builder_init)>("g_variant_builder_init");
    if (fn) fn(builder, type);
}
void g_variant_builder_add_value(GVariantBuilder* builder, GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_builder_add_value)>("g_variant_builder_add_value");
    if (fn) fn(builder, value);
}
GVariant* g_variant_builder_end(GVariantBuilder* builder) {
    static auto fn = resolve<decltype(&g_variant_builder_end)>("g_variant_builder_end");
    return fn ? fn(builder) : nullptr;
}
GVariant* g_variant_new_string(const gchar* string) {
    static auto fn = resolve<decltype(&g_variant_new_string)>("g_variant_new_string");
    return fn ? fn(string) : nullptr;
}
GVariant* g_variant_new_boolean(gboolean value) {
    static auto fn = resolve<decltype(&g_variant_new_boolean)>("g_variant_new_boolean");
    return fn ? fn(value) : nullptr;
}
GVariant* g_variant_new_uint32(guint32 value) {
    static auto fn = resolve<decltype(&g_variant_new_uint32)>("g_variant_new_uint32");
    return fn ? fn(value) : nullptr;
}
GVariant* g_variant_new_int32(gint32 value) {
    static auto fn = resolve<decltype(&g_variant_new_int32)>("g_variant_new_int32");
    return fn ? fn(value) : nullptr;
}
GVariant* g_variant_new_variant(GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_new_variant)>("g_variant_new_variant");
    return fn ? fn(value) : nullptr;
}
GVariant* g_variant_new_tuple(GVariant* const* children, gsize n_children) {
    static auto fn = resolve<decltype(&g_variant_new_tuple)>("g_variant_new_tuple");
    return fn ? fn(children, n_children) : nullptr;
}
GVariant* g_variant_new_dict_entry(GVariant* key, GVariant* value) {
    static auto fn = resolve<decltype(&g_variant_new_dict_entry)>("g_variant_new_dict_entry");
    return fn ? fn(key, value) : nullptr;
}
GMainContext* g_main_context_new(void) {
    static auto fn = resolve<decltype(&g_main_context_new)>("g_main_context_new");
    return fn ? fn() : nullptr;
}
void g_main_context_push_thread_default(GMainContext* context) {
    static auto fn = resolve<decltype(&g_main_context_push_thread_default)>("g_main_context_push_thread_default");
    if (fn) fn(context);
}
void g_main_context_pop_thread_default(GMainContext* context) {
    static auto fn = resolve<decltype(&g_main_context_pop_thread_default)>("g_main_context_pop_thread_default");
    if (fn) fn(context);
}
void g_main_context_unref(GMainContext* context) {
    static auto fn = resolve<decltype(&g_main_context_unref)>("g_main_context_unref");
    if (fn) fn(context);
}
void g_main_context_invoke(GMainContext* context, GSourceFunc function, gpointer data) {
    static auto fn = resolve<decltype(&g_main_context_invoke)>("g_main_context_invoke");
    if (fn) fn(context, function, data);
}
GMainLoop* g_main_loop_new(GMainContext* context, gboolean is_running) {
    static auto fn = resolve<decltype(&g_main_loop_new)>("g_main_loop_new");
    return fn ? fn(context, is_running) : nullptr;
}
void g_main_loop_run(GMainLoop* loop) {
    static auto fn = resolve<decltype(&g_main_loop_run)>("g_main_loop_run");
    if (fn) fn(loop);
}
void g_main_loop_quit(GMainLoop* loop) {
    static auto fn = resolve<decltype(&g_main_loop_quit)>("g_main_loop_quit");
    if (fn) fn(loop);
}
void g_main_loop_unref(GMainLoop* loop) {
    static auto fn = resolve<decltype(&g_main_loop_unref)>("g_main_loop_unref");
    if (fn) fn(loop);
}
GSource* g_timeout_source_new_seconds(guint interval) {
    static auto fn = resolve<decltype(&g_timeout_source_new_seconds)>("g_timeout_source_new_seconds");
    return fn ? fn(interval) : nullptr;
}
void g_source_set_callback(GSource* source, GSourceFunc func, gpointer data,
                           GDestroyNotify notify) {
    static auto fn = resolve<decltype(&g_source_set_callback)>("g_source_set_callback");
    if (fn) fn(source, func, data, notify);
}
guint g_source_attach(GSource* source, GMainContext* context) {
    static auto fn = resolve<decltype(&g_source_attach)>("g_source_attach");
    return fn ? fn(source, context) : 0;
}
void g_source_destroy(GSource* source) {
    static auto fn = resolve<decltype(&g_source_destroy)>("g_source_destroy");
    if (fn) fn(source);
}
void g_source_unref(GSource* source) {
    static auto fn = resolve<decltype(&g_source_unref)>("g_source_unref");
    if (fn) fn(source);
}
gboolean g_source_remove(guint tag) {
    static auto fn = resolve<decltype(&g_source_remove)>("g_source_remove");
    return fn ? fn(tag) : FALSE;
}
guint g_timeout_add(guint interval, GSourceFunc function, gpointer data) {
    static auto fn = resolve<decltype(&g_timeout_add)>("g_timeout_add");
    return fn ? fn(interval, function, data) : 0;
}
gpointer g_object_ref(gpointer object) {
    static auto fn = resolve<decltype(&g_object_ref)>("g_object_ref");
    return fn ? fn(object) : object;
}
void g_object_unref(gpointer object) {
    static auto fn = resolve<decltype(&g_object_unref)>("g_object_unref");
    if (fn) fn(object);
}
void g_error_free(GError* error) {
    static auto fn = resolve<decltype(&g_error_free)>("g_error_free");
    if (fn) fn(error);
}
gint g_strcmp0(const char* str1, const char* str2) {
    static auto fn = resolve<decltype(&g_strcmp0)>("g_strcmp0");
    return fn ? fn(str1, str2) : 0;
}
void g_free(gpointer mem) {
    static auto fn = resolve<decltype(&g_free)>("g_free");
    if (fn) fn(mem);
}
GCancellable* g_cancellable_new(void) {
    static auto fn = resolve<decltype(&g_cancellable_new)>("g_cancellable_new");
    return fn ? fn() : nullptr;
}
void g_cancellable_cancel(GCancellable* cancellable) {
    static auto fn = resolve<decltype(&g_cancellable_cancel)>("g_cancellable_cancel");
    if (fn) fn(cancellable);
}
GDBusConnection* g_bus_get_sync(GBusType type, GCancellable* cancellable, GError** error) {
    static auto fn = resolve<decltype(&g_bus_get_sync)>("g_bus_get_sync");
    return fn ? fn(type, cancellable, error) : nullptr;
}
gchar* g_dbus_address_get_for_bus_sync(GBusType type, GCancellable* cancellable, GError** error) {
    static auto fn = resolve<decltype(&g_dbus_address_get_for_bus_sync)>("g_dbus_address_get_for_bus_sync");
    return fn ? fn(type, cancellable, error) : nullptr;
}
void g_dbus_connection_new_for_address(const gchar* address, GDBusConnectionFlags flags,
                                       GDBusAuthObserver* observer, GCancellable* cancellable,
                                       GAsyncReadyCallback callback, gpointer user_data) {
    static auto fn = resolve<decltype(&g_dbus_connection_new_for_address)>("g_dbus_connection_new_for_address");
    if (fn) fn(address, flags, observer, cancellable, callback, user_data);
}
GDBusConnection* g_dbus_connection_new_for_address_finish(GAsyncResult* result, GError** error) {
    static auto fn = resolve<decltype(&g_dbus_connection_new_for_address_finish)>("g_dbus_connection_new_for_address_finish");
    return fn ? fn(result, error) : nullptr;
}
GVariant* g_dbus_connection_call_sync(GDBusConnection* connection, const gchar* bus_name,
                                      const gchar* object_path, const gchar* interface_name,
                                      const gchar* method_name, GVariant* parameters,
                                      const GVariantType* reply_type, GDBusCallFlags flags,
                                      gint timeout_msec, GCancellable* cancellable,
                                      GError** error) {
    static auto fn = resolve<decltype(&g_dbus_connection_call_sync)>("g_dbus_connection_call_sync");
    return fn ? fn(connection, bus_name, object_path, interface_name, method_name,
                   parameters, reply_type, flags, timeout_msec, cancellable, error)
              : nullptr;
}
const gchar* g_dbus_connection_get_unique_name(GDBusConnection* connection) {
    static auto fn = resolve<decltype(&g_dbus_connection_get_unique_name)>("g_dbus_connection_get_unique_name");
    return fn ? fn(connection) : nullptr;
}
guint g_dbus_connection_signal_subscribe(GDBusConnection* connection, const gchar* sender,
                                         const gchar* interface_name, const gchar* member,
                                         const gchar* object_path, const gchar* arg0,
                                         GDBusSignalFlags flags, GDBusSignalCallback callback,
                                         gpointer user_data, GDestroyNotify user_data_free_func) {
    static auto fn = resolve<decltype(&g_dbus_connection_signal_subscribe)>("g_dbus_connection_signal_subscribe");
    return fn ? fn(connection, sender, interface_name, member, object_path, arg0, flags,
                   callback, user_data, user_data_free_func)
              : 0;
}
void g_dbus_connection_signal_unsubscribe(GDBusConnection* connection, guint subscription_id) {
    static auto fn = resolve<decltype(&g_dbus_connection_signal_unsubscribe)>("g_dbus_connection_signal_unsubscribe");
    if (fn) fn(connection, subscription_id);
}
gchar* g_filename_from_uri(const gchar* uri, gchar** hostname, GError** error) {
    static auto fn = resolve<decltype(&g_filename_from_uri)>("g_filename_from_uri");
    return fn ? fn(uri, hostname, error) : nullptr;
}

} // extern "C"

namespace bamboo::platform::linux_gio {

namespace {
GVariant* make_tuple(std::initializer_list<GVariant*> children) {
    std::vector<GVariant*> refs;
    refs.reserve(children.size());
    for (GVariant* child : children) refs.push_back(g_variant_ref_sink(child));
    GVariant* tuple = g_variant_new_tuple(refs.data(), refs.size());
    for (GVariant* ref : refs) g_variant_unref(ref);
    return tuple;
}
} // namespace

GVariant* new_tuple_1_string(const char* value) {
    return make_tuple({g_variant_new_string(value)});
}
GVariant* new_tuple_1_u32(guint32 value) {
    return make_tuple({g_variant_new_uint32(value)});
}
GVariant* new_tuple_3_u32(guint32 a, guint32 b, guint32 c) {
    return make_tuple({g_variant_new_uint32(a), g_variant_new_uint32(b),
                       g_variant_new_uint32(c)});
}
GVariant* new_tuple_4_i32(gint32 a, gint32 b, gint32 c, gint32 d) {
    return make_tuple({g_variant_new_int32(a), g_variant_new_int32(b),
                       g_variant_new_int32(c), g_variant_new_int32(d)});
}
GVariant* new_tuple_vuu(GVariant* value_variant, guint32 a, guint32 b) {
    return make_tuple({g_variant_new_variant(value_variant), g_variant_new_uint32(a),
                       g_variant_new_uint32(b)});
}
GVariant* new_ibus_text_tuple(const char* text, GVariant* attrlist) {
    GVariantBuilder attrs;
    g_variant_builder_init(&attrs, G_VARIANT_TYPE("a{sv}"));
    GVariant* empty_attrs = g_variant_builder_end(&attrs);
    return make_tuple({g_variant_new_string("IBusText"), empty_attrs,
                       g_variant_new_string(text), g_variant_new_variant(attrlist)});
}
void builder_add_string(GVariantBuilder* builder, const char* value) {
    g_variant_builder_add_value(builder, g_variant_new_string(value));
}
void builder_add_dict_string_variant(GVariantBuilder* builder, const char* key,
                                     GVariant* value) {
    GVariant* entry = g_variant_new_dict_entry(
        g_variant_new_string(key), g_variant_new_variant(value));
    g_variant_builder_add_value(builder, entry);
}
bool get_tuple_object_path(GVariant* tuple, std::string& out) {
    GVariant* child = g_variant_get_child_value(tuple, 0);
    if (!child) return false;
    const gchar* text = g_variant_get_string(child, nullptr);
    const bool ok = text != nullptr;
    if (ok) out = text;
    g_variant_unref(child);
    return ok;
}
bool get_tuple_boolean(GVariant* tuple, bool& out) {
    GVariant* child = g_variant_get_child_value(tuple, 0);
    if (!child) return false;
    out = g_variant_get_boolean(child) != FALSE;
    g_variant_unref(child);
    return true;
}
bool get_response_u32_dict(GVariant* tuple, guint32& response, GVariant*& results) {
    results = nullptr;
    GVariant* first = g_variant_get_child_value(tuple, 0);
    if (!first) return false;
    response = g_variant_get_uint32(first);
    g_variant_unref(first);
    results = g_variant_get_child_value(tuple, 1);
    return results != nullptr;
}

} // namespace bamboo::platform::linux_gio

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#else
#if defined(__linux__)
namespace bamboo::platform::linux_gio {
bool load() { return false; }
} // namespace bamboo::platform::linux_gio
#endif
#endif
