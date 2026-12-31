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

#include <bamboo/native/NativeSurface.hpp>

#include "native_internal.hpp"

#include <bamboo/canvas/Canvas2D.hpp>
#include <bamboo/core/log.hpp>
#include <bamboo/gpu/CommandEncoder.hpp>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/gpu/OffscreenTarget.hpp>
#include <bamboo/gpu/SharedTexture.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace bamboo::native {

namespace {

constexpr uint64_t kMaxPixelFrameBytes = 1024ull * 1024ull * 1024ull;

uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
}

uint64_t mix_float(uint64_t h, float f) {
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    return mix(h, bits);
}

bool fail_native(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

std::string error_from_buffer(const char* buffer, size_t capacity) {
    if (!buffer || capacity == 0) return {};
    size_t len = 0;
    while (len < capacity && buffer[len] != '\0') ++len;
    return std::string(buffer, len);
}

bool map_native_texture_kind(uint32_t value, gpu::SharedTextureKind& out) {
    switch (value) {
        case BAMBOO_NATIVE_TEXTURE_DMA_BUF: out = gpu::SharedTextureKind::DmaBuf; return true;
        case BAMBOO_NATIVE_TEXTURE_EGL_IMAGE: out = gpu::SharedTextureKind::EGLImage; return true;
        case BAMBOO_NATIVE_TEXTURE_DXGI_SHARED_HANDLE:
            out = gpu::SharedTextureKind::DXGISharedHandle;
            return true;
        case BAMBOO_NATIVE_TEXTURE_D3D11_TEXTURE2D:
            out = gpu::SharedTextureKind::D3D11Texture2D;
            return true;
        case BAMBOO_NATIVE_TEXTURE_IOSURFACE:
            out = gpu::SharedTextureKind::IOSurface;
            return true;
        default: return false;
    }
}

bool map_native_texture_format(uint32_t value, gpu::TextureFormat& out) {
    switch (value) {
        case BAMBOO_NATIVE_PIXEL_RGBA8_UNORM: out = gpu::TextureFormat::RGBA8Unorm; return true;
        case BAMBOO_NATIVE_PIXEL_BGRA8_UNORM: out = gpu::TextureFormat::BGRA8Unorm; return true;
        case BAMBOO_NATIVE_PIXEL_RGBA16_FLOAT: out = gpu::TextureFormat::RGBA16Float; return true;
        default: return false;
    }
}

bool map_native_fence_kind(uint32_t value, gpu::SharedFenceKind& out) {
    switch (value) {
        case BAMBOO_NATIVE_FENCE_NONE: out = gpu::SharedFenceKind::None; return true;
        case BAMBOO_NATIVE_FENCE_SYNC_FD: out = gpu::SharedFenceKind::SyncFD; return true;
        case BAMBOO_NATIVE_FENCE_DXGI_SHARED_HANDLE:
            out = gpu::SharedFenceKind::DXGISharedHandle;
            return true;
        case BAMBOO_NATIVE_FENCE_MTL_SHARED_EVENT:
            out = gpu::SharedFenceKind::MTLSharedEvent;
            return true;
        case BAMBOO_NATIVE_FENCE_EGL_SYNC: out = gpu::SharedFenceKind::EGLSync; return true;
        default: return false;
    }
}

bool convert_shared_texture(const bamboo_native_shared_texture_desc& src,
                            const ModuleMetadata& metadata,
                            gpu::SharedTextureDesc& out, std::string* error) {
    const size_t required =
        offsetof(bamboo_native_shared_texture_desc, fence) +
        sizeof(bamboo_native_shared_texture_desc::fence);
    if (src.struct_size == 0 || src.struct_size < required) {
        return fail_native(error, "native surface: shared texture desc struct_size is too small");
    }
    if (src.api_version != 0 && src.api_version != BAMBOO_NATIVE_ABI_VERSION) {
        return fail_native(error, "native surface: shared texture desc api_version mismatch");
    }
    gpu::SharedTextureKind kind{};
    if (!map_native_texture_kind(src.kind, kind)) {
        return fail_native(error, "native surface: unknown shared texture kind");
    }
    if (metadata.supported_texture_kinds != 0 &&
        (metadata.supported_texture_kinds & BAMBOO_NATIVE_TEXTURE_KIND_BIT(src.kind)) == 0) {
        return fail_native(error, "native surface: plugin frame uses an undeclared texture kind");
    }
    gpu::TextureFormat format{};
    if (!map_native_texture_format(src.pixel_format, format)) {
        return fail_native(error, "native surface: unknown shared texture pixel format");
    }
    out = gpu::SharedTextureDesc{};
    out.kind = kind;
    out.width = src.width;
    out.height = src.height;
    out.format = format;
    out.premultiplied = src.premultiplied != 0;
    out.drm_format = src.drm_format;
    out.drm_modifier = src.drm_modifier;
    out.plane_count = src.plane_count;
    if (src.plane_count > BAMBOO_NATIVE_MAX_DMABUF_PLANES) {
        return fail_native(error, "native surface: too many DMA-BUF planes");
    }
    for (uint32_t i = 0; i < src.plane_count; ++i) {
        const auto& plane = src.planes[i];
        if (plane.struct_size != 0 && plane.struct_size < sizeof(plane)) {
            return fail_native(error, "native surface: DMA-BUF plane struct_size too small");
        }
        out.planes[i].fd = plane.fd;
        out.planes[i].offset = plane.offset;
        out.planes[i].stride = plane.stride;
    }
    out.native_handle = src.native_handle;
    out.use_keyed_mutex = src.use_keyed_mutex != 0;
    const bamboo_native_shared_fence& f = src.fence;
    if (f.struct_size != 0 && f.struct_size < sizeof(f)) {
        return fail_native(error, "native surface: shared fence struct_size too small");
    }
    if (f.api_version != 0 && f.api_version != BAMBOO_NATIVE_ABI_VERSION) {
        return fail_native(error, "native surface: shared fence api_version mismatch");
    }
    gpu::SharedFenceKind fence_kind{};
    if (!map_native_fence_kind(f.kind, fence_kind)) {
        return fail_native(error, "native surface: unknown shared fence kind");
    }
    if (fence_kind != gpu::SharedFenceKind::None &&
        metadata.supported_fence_kinds != 0 &&
        (metadata.supported_fence_kinds & BAMBOO_NATIVE_FENCE_KIND_BIT(f.kind)) == 0) {
        return fail_native(error, "native surface: plugin frame uses an undeclared fence kind");
    }
    out.fence.kind = fence_kind;
    out.fence.fd = f.fd;
    out.fence.handle = f.handle;
    out.fence.value = f.value;
    return gpu::validate_shared_texture_desc(out, error);
}

} // namespace

struct NativeSurface::Impl {
    NativeModule module{};
    const bamboo_native_plugin_api* api = nullptr;
    ModuleMetadata metadata{};
    void* instance = nullptr;
    bamboo_native_host_api host_api{};
    NativeSurfaceOptions initial{};
    mutable NativeSurfaceMode desired_mode = NativeSurfaceMode::Pixels;
    mutable NativeSurfaceMode frame_mode = NativeSurfaceMode::Pixels;

    mutable std::mutex op_mutex{};
    mutable std::mutex callback_mutex{};
    std::function<void()> repaint_cb{};

    std::atomic<uint64_t> generation{1};
    std::atomic<uint64_t> frame_serial{0};
    std::atomic<uint32_t> width{320};
    std::atomic<uint32_t> height{180};
    std::atomic<float> scale{1.0f};
    std::atomic<float> paint_hz{0.0f};
    std::atomic<bool> paused{false};
    std::atomic<bool> visible{true};
    std::atomic<bool> focused{false};
    std::atomic<bool> failed_flag{false};

    mutable std::string error{};
    mutable bool premultiplied_flag = false;
    mutable uint64_t last_token = 0;
    mutable bool has_prepared = false;
    mutable uint64_t request_sequence = 0;
    mutable uint64_t pending_frame_id = 0;
    mutable bool frame_live = false;
    mutable std::vector<uint8_t> pixel_copy{};
    mutable NativePixelFrameView pixel_view{};
    mutable bool has_shared = false;
    mutable gpu::SharedTextureDesc shared_desc{};
    mutable std::shared_ptr<canvas::Canvas2D> canvas{};
    mutable std::shared_ptr<detail::GpuSession> gpu_session{};
    mutable uint64_t gpu_device_id = 0;

    ~Impl() {
        if (instance && api) {
            if (frame_live && api->release_frame) api->release_frame(instance, pending_frame_id);
            frame_live = false;
            api->destroy(instance);
            instance = nullptr;
        }
    }

    static void log_callback(void* host, uint32_t level, const char* message) {
        (void)host;
        const char* text = message ? message : "";
        switch (level) {
            case BAMBOO_NATIVE_LOG_ERROR: BAMBOO_ERROR("native plugin: %s", text); break;
            case BAMBOO_NATIVE_LOG_WARN: BAMBOO_WARN("native plugin: %s", text); break;
            case BAMBOO_NATIVE_LOG_INFO:
            case BAMBOO_NATIVE_LOG_DEBUG:
            default: BAMBOO_INFO("native plugin: %s", text); break;
        }
    }

    static void wake_callback(void* host) {
        auto* self = static_cast<Impl*>(host);
        if (!self) return;
        std::function<void()> callback;
        {
            std::lock_guard<std::mutex> lock(self->callback_mutex);
            callback = self->repaint_cb;
        }
        if (callback) callback();
    }

    static void invalidate_callback(void* host) {
        auto* self = static_cast<Impl*>(host);
        if (!self) return;
        self->generation.fetch_add(1);
        wake_callback(host);
    }

    void wake() const {
        // static callback expects non-const Impl*; safe because callback only
        // reads callback_mutex/repaint_cb.
        wake_callback(const_cast<Impl*>(this));
    }

    void invalidate_from_event() {
        generation.fetch_add(1);
        wake();
    }

    void mark_failed_locked(const std::string& message) {
        failed_flag.store(true);
        error = message;
        frame_serial.fetch_add(1);
        has_prepared = true;
    }

    void release_pending_locked() {
        if (frame_live && instance && api && api->release_frame) {
            api->release_frame(instance, pending_frame_id);
        }
        frame_live = false;
        pending_frame_id = 0;
    }

    void report_plugin_failure_locked(const char* stage, bamboo_native_result result,
                                      const char* error_buffer, size_t capacity) {
        std::string message = std::string("native surface: ") + stage + " failed";
        const std::string detail = error_from_buffer(error_buffer, capacity);
        if (!detail.empty()) {
            message += ": " + detail;
        } else {
            message += " (result " + std::to_string(int(result)) + ")";
        }
        mark_failed_locked(message);
    }

    void prepare(double now_seconds) {
        std::lock_guard<std::mutex> lock(op_mutex);
        if (!instance || !api || !api->paint) return;
        const uint32_t w = width.load();
        const uint32_t h = height.load();
        const float sc = scale.load();
        const float hz = paint_hz.load();
        const bool is_paused = paused.load();
        const bool is_visible = visible.load();
        const bool is_focused = focused.load();
        const uint32_t desired_flag = native_mode_flag(desired_mode);
        const double t = std::max(0.0, now_seconds);
        const uint64_t tick = (hz > 0.0f && !is_paused)
                                  ? uint64_t(std::floor(t * double(hz)))
                                  : 0;
        uint64_t token = 1469598103934665603ull;
        token = mix(token, generation.load());
        token = mix(token, desired_flag);
        token = mix(token, uint64_t(w) | (uint64_t(h) << 32));
        token = mix_float(token, sc);
        token = mix_float(token, hz);
        token = mix(token, uint64_t(is_paused) | (uint64_t(is_visible) << 1) |
                               (uint64_t(is_focused) << 2));
        token = mix(token, tick);
        if (has_prepared && token == last_token) return;

        release_pending_locked();

        bamboo_native_frame_request request{};
        request.struct_size = sizeof(request);
        request.api_version = BAMBOO_NATIVE_ABI_VERSION;
        request.width = w;
        request.height = h;
        const auto scaled_dim = [&](uint32_t logical) -> uint32_t {
            const float value = float(logical) * std::max(0.01f, sc);
            if (!std::isfinite(value) || value < 1.0f) return 1;
            return std::min<uint32_t>(BAMBOO_NATIVE_MAX_SURFACE_DIMENSION,
                                      uint32_t(std::lround(value)));
        };
        request.pixel_width = scaled_dim(w);
        request.pixel_height = scaled_dim(h);
        request.scale = sc;
        request.visible = is_visible ? 1u : 0u;
        request.focused = is_focused ? 1u : 0u;
        request.paused = is_paused ? 1u : 0u;
        request.requested_mode = desired_flag;
        request.invalidation_generation = generation.load();
        request.frame_sequence = ++request_sequence;
        request.time_seconds = now_seconds;

        bamboo_native_frame frame{};
        frame.struct_size = sizeof(frame);
        frame.api_version = BAMBOO_NATIVE_ABI_VERSION;
        frame.kind = BAMBOO_NATIVE_MODE_NONE;
        char errbuf[BAMBOO_NATIVE_ERROR_CAPACITY];
        errbuf[0] = '\0';
        const bamboo_native_result result =
            api->paint(instance, &request, &frame, errbuf, sizeof(errbuf));
        has_prepared = true;
        last_token = token;

        if (result != BAMBOO_NATIVE_OK) {
            if (frame.frame_id != 0 && api->release_frame)
                api->release_frame(instance, frame.frame_id);
            report_plugin_failure_locked("paint", result, errbuf, sizeof(errbuf));
            return;
        }
        if (frame.struct_size == 0 || frame.struct_size < sizeof(bamboo_native_frame)) {
            if (frame.frame_id != 0 && api->release_frame)
                api->release_frame(instance, frame.frame_id);
            mark_failed_locked("native surface: paint returned a frame with a small struct_size");
            return;
        }
        const uint32_t kind = frame.kind;
        auto fail_frame = [&](const std::string& message) {
            if (frame.frame_id != 0 && api->release_frame)
                api->release_frame(instance, frame.frame_id);
            mark_failed_locked(message);
        };
        if (kind == BAMBOO_NATIVE_MODE_NONE) {
            if (frame.frame_id != 0 && api->release_frame)
                api->release_frame(instance, frame.frame_id);
            return;
        }
        const uint32_t valid_kinds = BAMBOO_NATIVE_MODE_PIXELS |
                                     BAMBOO_NATIVE_MODE_SHARED_TEXTURE |
                                     BAMBOO_NATIVE_MODE_PRIMITIVES |
                                     BAMBOO_NATIVE_MODE_GPU_COMMANDS;
        if (kind == 0 || (kind & (kind - 1)) != 0 || (kind & ~valid_kinds) != 0) {
            fail_frame("native surface: paint returned an invalid frame kind");
            return;
        }
        if ((metadata.supported_modes & kind) == 0) {
            fail_frame("native surface: plugin returned a mode it did not declare");
            return;
        }

        switch (kind) {
            case BAMBOO_NATIVE_MODE_PIXELS: {
                if (frame.pixel_format != BAMBOO_NATIVE_PIXEL_RGBA8_UNORM &&
                    frame.pixel_format != BAMBOO_NATIVE_PIXEL_BGRA8_UNORM) {
                    fail_frame("native surface: PIXELS frame must be RGBA8 or BGRA8");
                    return;
                }
                if (frame.pixel_width == 0 || frame.pixel_height == 0 ||
                    frame.pixel_width > BAMBOO_NATIVE_MAX_SURFACE_DIMENSION ||
                    frame.pixel_height > BAMBOO_NATIVE_MAX_SURFACE_DIMENSION) {
                    fail_frame("native surface: PIXELS frame dimensions are invalid");
                    return;
                }
                if (!frame.pixels) {
                    fail_frame("native surface: PIXELS frame has no pixel pointer");
                    return;
                }
                const uint64_t min_row = uint64_t(frame.pixel_width) * 4u;
                if (uint64_t(frame.bytes_per_row) < min_row) {
                    fail_frame("native surface: PIXELS bytes_per_row is smaller than width*4");
                    return;
                }
                const uint64_t total = uint64_t(frame.bytes_per_row) * frame.pixel_height;
                if (total == 0 || total > kMaxPixelFrameBytes) {
                    fail_frame("native surface: PIXELS frame exceeds byte limit");
                    return;
                }
                // Keep a host-owned tight copy so releasing the plugin frame
                // after upload never invalidates retained-cache reuploads.
                const size_t tight_row = size_t(frame.pixel_width) * 4u;
                pixel_copy.resize(tight_row * size_t(frame.pixel_height));
                for (uint32_t y = 0; y < frame.pixel_height; ++y) {
                    std::memcpy(pixel_copy.data() + size_t(y) * tight_row,
                                frame.pixels + size_t(y) * frame.bytes_per_row, tight_row);
                }
                pixel_view.pixels = pixel_copy.data();
                pixel_view.width = frame.pixel_width;
                pixel_view.height = frame.pixel_height;
                pixel_view.bytes_per_row = uint32_t(tight_row);
                pixel_view.pixel_format = frame.pixel_format;
                pixel_view.premultiplied = frame.premultiplied != 0;
                premultiplied_flag = frame.premultiplied != 0;
                has_shared = false;
                frame_mode = NativeSurfaceMode::Pixels;
                break;
            }
            case BAMBOO_NATIVE_MODE_SHARED_TEXTURE: {
                gpu::SharedTextureDesc converted;
                std::string shared_error;
                if (!convert_shared_texture(frame.shared_texture, metadata, converted,
                                            &shared_error)) {
                    fail_frame(shared_error.empty()
                                   ? "native surface: invalid shared texture descriptor"
                                   : shared_error);
                    return;
                }
                shared_desc = converted;
                has_shared = true;
                pixel_view.pixels = nullptr;
                premultiplied_flag = converted.premultiplied;
                frame_mode = NativeSurfaceMode::SharedTexture;
                break;
            }
            case BAMBOO_NATIVE_MODE_PRIMITIVES: {
                if (!canvas) canvas = std::make_shared<canvas::Canvas2D>();
                std::string primitive_error;
                if (!detail::convert_primitives_to_canvas(frame.primitives,
                                                          frame.primitive_count, *canvas,
                                                          &primitive_error)) {
                    fail_frame(primitive_error.empty()
                                   ? "native surface: primitive conversion failed"
                                   : primitive_error);
                    return;
                }
                has_shared = false;
                pixel_view.pixels = nullptr;
                premultiplied_flag = true;
                frame_mode = NativeSurfaceMode::Primitives;
                break;
            }
            case BAMBOO_NATIVE_MODE_GPU_COMMANDS: {
                has_shared = false;
                pixel_view.pixels = nullptr;
                premultiplied_flag = frame.premultiplied != 0;
                frame_mode = NativeSurfaceMode::GpuCommands;
                break;
            }
            default:
                fail_frame("native surface: unsupported frame kind");
                return;
        }

        pending_frame_id = frame.frame_id;
        frame_live = api->release_frame != nullptr;
        frame_serial.fetch_add(1);
        failed_flag.store(false);
        error.clear();
    }

    void frame_complete() {
        std::lock_guard<std::mutex> lock(op_mutex);
        release_pending_locked();
    }

    bool render_gpu(const gpu::Device& device, gpu::CommandEncoder& encoder,
                    const gpu::OffscreenTarget& target, uint32_t target_width,
                    uint32_t target_height, double now_seconds, std::string* out_error) {
        std::lock_guard<std::mutex> lock(op_mutex);
        if (!instance || !api || !api->render_gpu) {
            fail_native(out_error, "native surface: plugin does not provide render_gpu");
            return false;
        }
        if (!device.valid()) {
            fail_native(out_error, "native surface: render_gpu has an invalid GPU device");
            return false;
        }
        if (!gpu_session || gpu_device_id != device.id()) {
            gpu_session = detail::create_gpu_session(device);
            gpu_device_id = device.id();
            if (!gpu_session) {
                fail_native(out_error, "native surface: cannot create GPU command session");
                return false;
            }
        }
        uint64_t encoder_handle = 0;
        uint64_t target_handle = 0;
        if (!detail::gpu_session_begin_frame(*gpu_session, encoder, target,
                                             encoder_handle, target_handle)) {
            fail_native(out_error, "native surface: cannot begin GPU frame");
            return false;
        }
        bamboo_native_gpu_frame frame{};
        frame.struct_size = sizeof(frame);
        frame.api_version = BAMBOO_NATIVE_ABI_VERSION;
        frame.frame_id = pending_frame_id;
        frame.device_generation = device.id();
        frame.target_width = target_width;
        frame.target_height = target_height;
        frame.target_format = BAMBOO_NATIVE_GPU_FORMAT_RGBA8_UNORM;
        frame.time_seconds = now_seconds;
        frame.invalidation_generation = generation.load();
        frame.host = gpu_session.get();
        frame.encoder = encoder_handle;
        frame.target = target_handle;
        char errbuf[BAMBOO_NATIVE_ERROR_CAPACITY];
        errbuf[0] = '\0';
        const bamboo_native_result result =
            api->render_gpu(instance, &frame, errbuf, sizeof(errbuf));
        detail::gpu_session_end_frame(*gpu_session);
        if (result != BAMBOO_NATIVE_OK) {
            std::string message = "native surface: render_gpu failed";
            const std::string detail = error_from_buffer(errbuf, sizeof(errbuf));
            if (!detail.empty()) message += ": " + detail;
            else if (!detail::gpu_session_error(*gpu_session).empty())
                message += ": " + detail::gpu_session_error(*gpu_session);
            else
                message += " (result " + std::to_string(int(result)) + ")";
            failed_flag.store(true);
            error = message;
            fail_native(out_error, message);
            return false;
        }
        return true;
    }
};

NativeSurface::NativeSurface(std::shared_ptr<Impl> impl) : m_impl(std::move(impl)) {}
NativeSurface::~NativeSurface() = default;

std::shared_ptr<NativeSurface> NativeSurface::create(std::shared_ptr<NativeModule> module,
                                                     const NativeSurfaceOptions& options,
                                                     std::string* error) {
    if (!module || !module->valid() || !module->plugin_api()) {
        fail_native(error, "native surface: module is not loaded/valid");
        return nullptr;
    }
    const ModuleMetadata metadata = module->metadata();
    const bamboo_native_plugin_api* api = module->plugin_api();
    if (!api) {
        fail_native(error, "native surface: module has no plugin API");
        return nullptr;
    }
    NativeSurfaceMode chosen = options.mode;
    if (chosen == NativeSurfaceMode::Auto) {
        const NativeSurfaceMode order[] = {
            NativeSurfaceMode::Pixels, NativeSurfaceMode::Primitives,
            NativeSurfaceMode::SharedTexture, NativeSurfaceMode::GpuCommands};
        bool found = false;
        for (NativeSurfaceMode candidate : order) {
            if (metadata.supports(candidate)) {
                chosen = candidate;
                found = true;
                break;
            }
        }
        if (!found) {
            fail_native(error, "native surface: plugin declares no supported modes");
            return nullptr;
        }
    } else if (!metadata.supports(chosen)) {
        fail_native(error, std::string("native surface: plugin does not support mode '") +
                               to_string(chosen) + "'");
        return nullptr;
    }
    uint32_t w = options.width ? options.width : 320;
    uint32_t h = options.height ? options.height : 180;
    if (w > BAMBOO_NATIVE_MAX_SURFACE_DIMENSION ||
        h > BAMBOO_NATIVE_MAX_SURFACE_DIMENSION) {
        fail_native(error, "native surface: dimensions exceed limit");
        return nullptr;
    }
    if (!std::isfinite(options.scale) || options.scale <= 0.0f) {
        fail_native(error, "native surface: scale must be finite and positive");
        return nullptr;
    }
    if (!std::isfinite(options.paint_hz) || options.paint_hz < 0.0f) {
        fail_native(error, "native surface: paint_hz must be finite and non-negative");
        return nullptr;
    }

    auto impl = std::make_shared<Impl>();
    // Keep an independent NativeModule copy (shared library handle) owned by
    // the surface so unload() on the caller's module cannot unmap the plugin
    // while this surface is alive.
    impl->module = *module;
    impl->api = impl->module.plugin_api();
    if (!impl->api) {
        fail_native(error, "native surface: module has no plugin API");
        return nullptr;
    }
    impl->metadata = metadata;
    impl->initial = options;
    impl->desired_mode = chosen;
    impl->frame_mode = chosen;
    impl->width.store(w);
    impl->height.store(h);
    impl->scale.store(options.scale);
    impl->paint_hz.store(options.paint_hz);
    impl->paused.store(options.paused);
    impl->visible.store(options.visible);
    impl->focused.store(options.focused);

    bamboo_native_host_api& host = impl->host_api;
    host = bamboo_native_host_api{};
    host.struct_size = sizeof(host);
    host.api_version = BAMBOO_NATIVE_ABI_VERSION;
    host.host = impl.get();
    host.log = &Impl::log_callback;
    host.wake = &Impl::wake_callback;
    host.invalidate = &Impl::invalidate_callback;
    host.gpu = detail::host_gpu_api_table();

    bamboo_native_surface_config config{};
    config.struct_size = sizeof(config);
    config.api_version = BAMBOO_NATIVE_ABI_VERSION;
    config.width = w;
    config.height = h;
    config.scale = options.scale;
    config.requested_mode = native_mode_flag(chosen);
    config.flags = options.premultiplied
                       ? uint32_t(BAMBOO_NATIVE_SURFACE_FLAG_PREMULTIPLIED)
                       : 0u;
    config.visible = options.visible ? 1u : 0u;
    config.focused = options.focused ? 1u : 0u;
    config.paused = options.paused ? 1u : 0u;
    config.paint_hz = double(options.paint_hz);
    config.options_json = options.options_json.empty() ? nullptr
                                                       : options.options_json.c_str();

    char errbuf[BAMBOO_NATIVE_ERROR_CAPACITY];
    errbuf[0] = '\0';
    void* instance = nullptr;
    const bamboo_native_result result =
        api->create(&host, &config, &instance, errbuf, sizeof(errbuf));
    if (result != BAMBOO_NATIVE_OK || !instance) {
        std::string message = "native surface: plugin create failed";
        const std::string detail = error_from_buffer(errbuf, sizeof(errbuf));
        if (!detail.empty()) message += ": " + detail;
        else message += " (result " + std::to_string(int(result)) + ")";
        fail_native(error, message);
        return nullptr;
    }
    impl->instance = instance;
    return std::shared_ptr<NativeSurface>(new NativeSurface(std::move(impl)));
}

uint64_t NativeSurface::content_signature(double now_seconds) const {
    if (!m_impl) return 0;
    uint64_t h = 1469598103934665603ull;
    h = mix(h, m_impl->frame_serial.load());
    h = mix(h, m_impl->generation.load());
    h = mix(h, uint64_t(native_mode_flag(m_impl->frame_mode)));
    h = mix(h, uint64_t(m_impl->width.load()) |
                   (uint64_t(m_impl->height.load()) << 32));
    const float hz = m_impl->paint_hz.load();
    const bool paused = m_impl->paused.load();
    if (hz > 0.0f && !paused) {
        h = mix(h, uint64_t(std::floor(std::max(0.0, now_seconds) * double(hz))));
    }
    return h;
}

float NativeSurface::paint_hz() const {
    return m_impl ? m_impl->paint_hz.load() : 0.0f;
}

bool NativeSurface::animated() const {
    return m_impl && m_impl->paint_hz.load() > 0.0f && !m_impl->paused.load();
}

void NativeSurface::prepare(double now_seconds) const {
    if (m_impl) m_impl->prepare(now_seconds);
}

void NativeSurface::frame_complete(double /*now_seconds*/) const {
    if (m_impl) m_impl->frame_complete();
}

bool NativeSurface::failed() const {
    return m_impl && m_impl->failed_flag.load();
}

const std::string& NativeSurface::error() const {
    static const std::string empty;
    return m_impl ? m_impl->error : empty;
}

void NativeSurface::resize(uint32_t width, uint32_t height) {
    if (!m_impl) return;
    width = std::clamp(width, 1u, BAMBOO_NATIVE_MAX_SURFACE_DIMENSION);
    height = std::clamp(height, 1u, BAMBOO_NATIVE_MAX_SURFACE_DIMENSION);
    if (m_impl->width.load() == width && m_impl->height.load() == height) return;
    m_impl->width.store(width);
    m_impl->height.store(height);
    if (m_impl->instance && m_impl->api && m_impl->api->resize) {
        const bamboo_native_result result = m_impl->api->resize(
            m_impl->instance, width, height, m_impl->scale.load());
        if (result != BAMBOO_NATIVE_OK) {
            std::lock_guard<std::mutex> lock(m_impl->op_mutex);
            m_impl->report_plugin_failure_locked("resize", result, nullptr, 0);
        }
    }
    m_impl->invalidate_from_event();
}

void NativeSurface::set_scale(float scale) {
    if (!m_impl || !std::isfinite(scale) || scale <= 0.0f) return;
    if (m_impl->scale.load() == scale) return;
    m_impl->scale.store(scale);
    if (m_impl->instance && m_impl->api && m_impl->api->resize) {
        const bamboo_native_result result = m_impl->api->resize(
            m_impl->instance, m_impl->width.load(), m_impl->height.load(), scale);
        if (result != BAMBOO_NATIVE_OK) {
            std::lock_guard<std::mutex> lock(m_impl->op_mutex);
            m_impl->report_plugin_failure_locked("resize", result, nullptr, 0);
        }
    }
    m_impl->invalidate_from_event();
}

void NativeSurface::set_focus(bool focused) {
    if (!m_impl) return;
    const bool changed = m_impl->focused.load() != focused;
    m_impl->focused.store(focused);
    if (m_impl->instance && m_impl->api && m_impl->api->focus_changed) {
        bamboo_native_focus_event event{};
        event.struct_size = sizeof(event);
        event.api_version = BAMBOO_NATIVE_ABI_VERSION;
        event.focused = focused ? 1u : 0u;
        const bamboo_native_result result =
            m_impl->api->focus_changed(m_impl->instance, &event);
        if (result != BAMBOO_NATIVE_OK) {
            std::lock_guard<std::mutex> lock(m_impl->op_mutex);
            m_impl->report_plugin_failure_locked("focus_changed", result, nullptr, 0);
        }
    }
    if (changed) m_impl->invalidate_from_event();
}

void NativeSurface::set_visible(bool visible) {
    if (!m_impl) return;
    const bool changed = m_impl->visible.load() != visible;
    m_impl->visible.store(visible);
    if (changed && m_impl->instance && m_impl->api && m_impl->api->set_visible) {
        const bamboo_native_result result =
            m_impl->api->set_visible(m_impl->instance, visible ? 1 : 0);
        if (result != BAMBOO_NATIVE_OK) {
            std::lock_guard<std::mutex> lock(m_impl->op_mutex);
            m_impl->report_plugin_failure_locked("set_visible", result, nullptr, 0);
        }
    }
    if (changed) m_impl->invalidate_from_event();
}

void NativeSurface::set_paused(bool paused) {
    if (!m_impl) return;
    const bool changed = m_impl->paused.load() != paused;
    m_impl->paused.store(paused);
    if (changed && m_impl->instance && m_impl->api && m_impl->api->set_paused) {
        const bamboo_native_result result =
            m_impl->api->set_paused(m_impl->instance, paused ? 1 : 0);
        if (result != BAMBOO_NATIVE_OK) {
            std::lock_guard<std::mutex> lock(m_impl->op_mutex);
            m_impl->report_plugin_failure_locked("set_paused", result, nullptr, 0);
        }
    }
    if (changed) m_impl->invalidate_from_event();
}

void NativeSurface::set_paint_hz(float hz) {
    if (!m_impl || !std::isfinite(hz) || hz < 0.0f) return;
    if (m_impl->paint_hz.load() == hz) return;
    m_impl->paint_hz.store(hz);
    m_impl->invalidate_from_event();
}

void NativeSurface::set_repaint_callback(std::function<void()> callback) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lock(m_impl->callback_mutex);
    m_impl->repaint_cb = std::move(callback);
}

void NativeSurface::request_invalidate() {
    if (m_impl) m_impl->invalidate_from_event();
}

uint64_t NativeSurface::invalidation_generation() const {
    return m_impl ? m_impl->generation.load() : 0;
}

NativeSurfaceMode NativeSurface::mode() const {
    return m_impl ? m_impl->desired_mode : NativeSurfaceMode::Auto;
}

NativeSurfaceMode NativeSurface::frame_mode() const {
    return m_impl ? m_impl->frame_mode : NativeSurfaceMode::Auto;
}

uint32_t NativeSurface::width() const { return m_impl ? m_impl->width.load() : 0; }
uint32_t NativeSurface::height() const { return m_impl ? m_impl->height.load() : 0; }
float NativeSurface::scale() const { return m_impl ? m_impl->scale.load() : 1.0f; }
bool NativeSurface::paused() const { return m_impl && m_impl->paused.load(); }
bool NativeSurface::visible() const { return m_impl && m_impl->visible.load(); }
bool NativeSurface::focused() const { return m_impl && m_impl->focused.load(); }

const ModuleMetadata& NativeSurface::metadata() const {
    static const ModuleMetadata empty{};
    return m_impl ? m_impl->metadata : empty;
}

std::shared_ptr<NativeModule> NativeSurface::module() const {
    return m_impl ? std::make_shared<NativeModule>(m_impl->module) : nullptr;
}

bool NativeSurface::fallback_to_pixels() const {
    if (!m_impl) return false;
    if (!m_impl->metadata.supports(NativeSurfaceMode::Pixels)) return false;
    if (m_impl->desired_mode == NativeSurfaceMode::Pixels) return true;
    m_impl->desired_mode = NativeSurfaceMode::Pixels;
    m_impl->invalidate_from_event();
    return true;
}

uint64_t NativeSurface::frame_serial() const {
    return m_impl ? m_impl->frame_serial.load() : 0;
}

bool NativeSurface::premultiplied() const {
    return m_impl && m_impl->premultiplied_flag;
}

const NativePixelFrameView& NativeSurface::pixel_frame() const {
    static const NativePixelFrameView empty{};
    return m_impl ? m_impl->pixel_view : empty;
}

bool NativeSurface::has_shared_texture() const {
    return m_impl && m_impl->has_shared;
}

const gpu::SharedTextureDesc& NativeSurface::shared_texture() const {
    static const gpu::SharedTextureDesc empty{};
    return m_impl ? m_impl->shared_desc : empty;
}

const canvas::Canvas2D* NativeSurface::primitives_canvas() const {
    if (!m_impl || !m_impl->canvas) return nullptr;
    return m_impl->frame_mode == NativeSurfaceMode::Primitives ? m_impl->canvas.get()
                                                               : nullptr;
}

bool NativeSurface::render_gpu(const gpu::Device& device, gpu::CommandEncoder& encoder,
                               const gpu::OffscreenTarget& target, uint32_t target_width,
                               uint32_t target_height, double now_seconds,
                               std::string* error) const {
    if (!m_impl) {
        fail_native(error, "native surface: not initialized");
        return false;
    }
    return m_impl->render_gpu(device, encoder, target, target_width, target_height,
                              now_seconds, error);
}

bool NativeSurface::pointer_move(float x, float y, uint32_t buttons, uint32_t mods) {
    if (!m_impl || !m_impl->api || !m_impl->api->pointer_move || !m_impl->instance) return false;
    bamboo_native_pointer_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.x = x;
    event.y = y;
    event.buttons = buttons;
    event.modifiers = mods;
    const bool ok = m_impl->api->pointer_move(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

bool NativeSurface::pointer_button(float x, float y, uint32_t button, uint32_t action,
                                   uint32_t mods) {
    if (!m_impl || !m_impl->api || !m_impl->api->pointer_button || !m_impl->instance) return false;
    bamboo_native_pointer_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.x = x;
    event.y = y;
    event.button = button;
    event.action = action;
    event.modifiers = mods;
    const bool ok =
        m_impl->api->pointer_button(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

bool NativeSurface::pointer_down(float x, float y, uint32_t button, uint32_t mods) {
    return pointer_button(x, y, button, 1, mods);
}

bool NativeSurface::pointer_up(float x, float y, uint32_t button, uint32_t mods) {
    return pointer_button(x, y, button, 0, mods);
}

bool NativeSurface::wheel(float dx, float dy, uint32_t mods) {
    if (!m_impl || !m_impl->api || !m_impl->api->wheel || !m_impl->instance) return false;
    bamboo_native_wheel_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.dx = dx;
    event.dy = dy;
    event.modifiers = mods;
    const bool ok = m_impl->api->wheel(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

bool NativeSurface::key(int key, int action, int mods) {
    if (!m_impl || !m_impl->api || !m_impl->api->key || !m_impl->instance) return false;
    bamboo_native_key_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.key = key;
    event.action = action;
    event.modifiers = mods;
    const bool ok = m_impl->api->key(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

bool NativeSurface::char_input(uint32_t codepoint) {
    if (!m_impl || !m_impl->api || !m_impl->api->char_input || !m_impl->instance) return false;
    bamboo_native_char_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.codepoint = codepoint;
    const bool ok = m_impl->api->char_input(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

bool NativeSurface::ime_commit(std::string_view text) {
    if (!m_impl || !m_impl->api || !m_impl->api->ime_commit || !m_impl->instance) return false;
    bamboo_native_ime_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.text = text.data();
    event.text_length = uint32_t(text.size());
    event.cursor = 0;
    const bool ok = m_impl->api->ime_commit(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

bool NativeSurface::ime_preedit(std::string_view text, uint32_t cursor) {
    if (!m_impl || !m_impl->api || !m_impl->api->ime_preedit || !m_impl->instance) return false;
    bamboo_native_ime_event event{};
    event.struct_size = sizeof(event);
    event.api_version = BAMBOO_NATIVE_ABI_VERSION;
    event.text = text.data();
    event.text_length = uint32_t(text.size());
    event.cursor = cursor;
    const bool ok = m_impl->api->ime_preedit(m_impl->instance, &event) == BAMBOO_NATIVE_OK;
    if (ok) m_impl->invalidate_from_event();
    return ok;
}

} // namespace bamboo::native
