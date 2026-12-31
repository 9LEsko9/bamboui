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

#include "image_cache.hpp"

#include <bamboo/core/bench.hpp>
#include <bamboo/core/log.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#if defined(BAMBOO_HAVE_WEBP)
#include <webp/decode.h>
#endif

#if defined(BAMBOO_HAVE_TIFF)
#include <tiffio.h>
#endif

namespace bamboo::render {

struct FrameData {
    std::vector<uint8_t> rgba;
    uint32_t duration_ms = 0;
};

struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    std::vector<FrameData> frames;
};

namespace {

constexpr std::streamoff kMaxImageFileBytes = 16ll * 1024ll * 1024ll;
constexpr uint64_t kMaxDecodedPixels = 64ull * 1024ull * 1024ull;

bool read_file(std::string_view path, std::vector<uint8_t>& out) {
    std::ifstream file(std::string(path), std::ios::binary);
    if (!file) return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0 || size > kMaxImageFileBytes) return false;
    file.seekg(0, std::ios::beg);
    out.resize(std::size_t(size));
    file.read(reinterpret_cast<char*>(out.data()), size);
    return bool(file);
}

bool gif_within_budget(const std::vector<uint8_t>& bytes) {
    if (bytes.size() < 13 ||
        std::memcmp(bytes.data(), "GIF", 3) != 0) return false;
    const uint32_t width = uint32_t(bytes[6]) | (uint32_t(bytes[7]) << 8);
    const uint32_t height = uint32_t(bytes[8]) | (uint32_t(bytes[9]) << 8);
    const uint64_t pixels = uint64_t(width) * uint64_t(height);
    if (pixels == 0 || pixels > kMaxDecodedPixels) return false;
    size_t at = 13;
    const auto skip_subblocks = [&]() {
        while (at < bytes.size()) {
            const size_t size = bytes[at++];
            if (size == 0) return true;
            if (size > bytes.size() - at) return false;
            at += size;
        }
        return false;
    };
    const auto skip_table = [&](uint8_t packed) {
        if ((packed & 0x80u) == 0) return true;
        const size_t entries = size_t(2u) << (packed & 0x07u);
        const size_t bytes_needed = entries * 3u;
        if (bytes_needed > bytes.size() - at) return false;
        at += bytes_needed;
        return true;
    };
    if (!skip_table(bytes[10])) return false;

    uint64_t frames = 0;
    while (at < bytes.size()) {
        const uint8_t block = bytes[at++];
        if (block == 0x3b) return frames != 0 && frames <= kMaxDecodedPixels / pixels;
        if (block == 0x2c) {
            if (bytes.size() - at < 9) return false;
            const uint8_t packed = bytes[at + 8];
            at += 9;
            if (!skip_table(packed) || at >= bytes.size()) return false;
            ++frames;
            if (frames > kMaxDecodedPixels / pixels) return false;
            ++at; // LZW minimum code size
            if (!skip_subblocks()) return false;
            continue;
        }
        if (block != 0x21 || at >= bytes.size()) return false;
        const uint8_t label = bytes[at++];
        if (label == 0x01) {
            if (at >= bytes.size()) return false;
            const size_t plain_text_size = bytes[at++];
            if (plain_text_size > bytes.size() - at) return false;
            at += plain_text_size;
        }
        if (!skip_subblocks()) return false;
    }
    return false;
}

bool decode_stb(std::string_view path, ImageData& out) {
    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load(std::string(path).c_str(), &width, &height, &channels, 4);
    if (!pixels || width <= 0 || height <= 0) {
        if (pixels) stbi_image_free(pixels);
        return false;
    }
    out.width = width;
    out.height = height;
    out.rgba.assign(pixels, pixels + std::size_t(width) * std::size_t(height) * 4u);
    stbi_image_free(pixels);
    return true;
}

// stb returns every composited GIF frame as one vertical strip. Delays are in
// milliseconds; a zero delay is the common "as fast as possible" marker and
// is clamped to a visible duration.
bool decode_gif(std::string_view path, ImageData& out) {
    std::vector<uint8_t> bytes;
    if (!read_file(path, bytes)) return false;
    if (!gif_within_budget(bytes)) return false;

    int* delays = nullptr;
    int width = 0, height = 0, frame_count = 0, channels = 0;
    stbi_uc* pixels = stbi_load_gif_from_memory(
        bytes.data(), int(bytes.size()), &delays, &width, &height, &frame_count, &channels, 4);
    if (!pixels || frame_count <= 0 || width <= 0 || height <= 0) {
        if (pixels) stbi_image_free(pixels);
        if (delays) stbi_image_free(delays);
        return false;
    }

    const size_t stride = std::size_t(width) * std::size_t(height) * 4u;
    out.width = width;
    out.height = height;
    out.frames.resize(size_t(frame_count));
    for (int i = 0; i < frame_count; ++i) {
        const stbi_uc* slice = pixels + stride * size_t(i);
        out.frames[size_t(i)].rgba.assign(slice, slice + stride);
        const int delay = delays ? delays[i] : 0;
        out.frames[size_t(i)].duration_ms = uint32_t(std::max(10, delay));
    }

    stbi_image_free(pixels);
    if (delays) stbi_image_free(delays);
    return true;
}

#if defined(BAMBOO_HAVE_WEBP)
bool decode_webp(std::string_view path, ImageData& out) {
    std::vector<uint8_t> bytes;
    if (!read_file(path, bytes)) return false;
    int width = 0, height = 0;
    if (!WebPGetInfo(bytes.data(), bytes.size(), &width, &height) || width <= 0 || height <= 0) {
        return false;
    }
    uint8_t* pixels = WebPDecodeRGBA(bytes.data(), bytes.size(), &width, &height);
    if (!pixels) return false;
    out.width = width;
    out.height = height;
    out.rgba.assign(pixels, pixels + std::size_t(width) * std::size_t(height) * 4u);
    WebPFree(pixels);
    return true;
}
#endif

#if defined(BAMBOO_HAVE_TIFF)
bool decode_tiff(std::string_view path, ImageData& out) {
    TIFF* tiff = TIFFOpen(std::string(path).c_str(), "r");
    if (!tiff) return false;

    uint32_t width = 0, height = 0;
    if (!TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &width) ||
        !TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &height) || width == 0 || height == 0) {
        TIFFClose(tiff);
        return false;
    }

    std::vector<uint32_t> raster(std::size_t(width) * std::size_t(height));
    const bool ok = TIFFReadRGBAImageOriented(tiff, width, height, raster.data(),
                                              ORIENTATION_TOPLEFT, 0) != 0;
    TIFFClose(tiff);
    if (!ok) return false;

    out.width = int(width);
    out.height = int(height);
    out.rgba.resize(std::size_t(width) * std::size_t(height) * 4u);
    for (std::size_t i = 0; i < raster.size(); ++i) {
        const uint32_t pixel = raster[i];
        out.rgba[i * 4 + 0] = uint8_t(TIFFGetR(pixel));
        out.rgba[i * 4 + 1] = uint8_t(TIFFGetG(pixel));
        out.rgba[i * 4 + 2] = uint8_t(TIFFGetB(pixel));
        out.rgba[i * 4 + 3] = uint8_t(TIFFGetA(pixel));
    }
    return true;
}
#endif

bool decode_image(std::string_view path, ImageData& out) {
    // Probe dimensions before any decoder can allocate the full RGBA image.
    const ImageInfo info = image_info(path);
    if (info.width <= 0 || info.height <= 0 ||
        uint64_t(info.width) * uint64_t(info.height) > kMaxDecodedPixels) {
        return false;
    }

    // Animated GIFs need the multi-frame entry point; plain stbi_load would
    // silently keep only the first frame.
    if ((path.ends_with(".gif") || path.ends_with(".GIF")) && decode_gif(path, out)) {
        return true;
    }
    if (decode_stb(path, out)) return true;
#if defined(BAMBOO_HAVE_WEBP)
    if (decode_webp(path, out)) return true;
#endif
#if defined(BAMBOO_HAVE_TIFF)
    if (decode_tiff(path, out)) return true;
#endif
    return false;
}

// Keep very large photos inside the WebGPU texture limit. The image is still
// displayed at whatever logical size the component asks for.
void limit_dimensions(ImageData& image, int max_size) {
    if (max_size <= 0 || (image.width <= max_size && image.height <= max_size)) return;
    const float scale =
        std::min(float(max_size) / float(image.width), float(max_size) / float(image.height));
    const int nw = std::max(1, int(std::lround(float(image.width) * scale)));
    const int nh = std::max(1, int(std::lround(float(image.height) * scale)));
    if (nw == image.width && nh == image.height) return;

    const auto resize_frame = [&](std::vector<uint8_t>& rgba) {
        if (rgba.size() < std::size_t(image.width) * std::size_t(image.height) * 4u) return;
        std::vector<uint8_t> resized(std::size_t(nw) * std::size_t(nh) * 4u);
        for (int y = 0; y < nh; ++y) {
            const float sy = (float(y) + 0.5f) * float(image.height) / float(nh) - 0.5f;
            const int y0 = std::clamp(int(std::floor(sy)), 0, image.height - 1);
            const int y1 = std::min(y0 + 1, image.height - 1);
            const float fy = std::clamp(sy - float(y0), 0.0f, 1.0f);
            for (int x = 0; x < nw; ++x) {
                const float sx = (float(x) + 0.5f) * float(image.width) / float(nw) - 0.5f;
                const int x0 = std::clamp(int(std::floor(sx)), 0, image.width - 1);
                const int x1 = std::min(x0 + 1, image.width - 1);
                const float fx = std::clamp(sx - float(x0), 0.0f, 1.0f);
                for (int c = 0; c < 4; ++c) {
                    const auto at = [&](int px, int py) {
                        return float(rgba[(std::size_t(py) * image.width + px) * 4 + c]);
                    };
                    const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
                    const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
                    resized[(std::size_t(y) * nw + x) * 4 + c] =
                        uint8_t(std::clamp(top + (bottom - top) * fy, 0.0f, 255.0f));
                }
            }
        }
        rgba = std::move(resized);
    };

    if (!image.rgba.empty()) resize_frame(image.rgba);
    for (FrameData& frame : image.frames) resize_frame(frame.rgba);
    image.width = nw;
    image.height = nh;
}

uint32_t align_up(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

} // namespace

ImageInfo image_info(std::string_view path) {
    if (path.empty()) return {};
    int width = 0, height = 0, channels = 0;
    if (stbi_info(std::string(path).c_str(), &width, &height, &channels) &&
        width > 0 && height > 0) {
        return {width, height};
    }
#if defined(BAMBOO_HAVE_WEBP)
    if (path.ends_with(".webp") || path.ends_with(".WEBP")) {
        std::vector<uint8_t> bytes;
        if (read_file(path, bytes) &&
            WebPGetInfo(bytes.data(), bytes.size(), &width, &height) &&
            width > 0 && height > 0) {
            return {width, height};
        }
    }
#endif
#if defined(BAMBOO_HAVE_TIFF)
    if (path.ends_with(".tif") || path.ends_with(".tiff") || path.ends_with(".TIF") ||
        path.ends_with(".TIFF")) {
        TIFF* tiff = TIFFOpen(std::string(path).c_str(), "r");
        if (tiff) {
            uint32_t w = 0, h = 0;
            TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &w);
            TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &h);
            TIFFClose(tiff);
            if (w > 0 && h > 0) return {int(w), int(h)};
        }
    }
#endif
    return {};
}

bool ImageCache::init(wgpu::Device device, wgpu::Queue queue, int max_texture_size) {
    m_device = device;
    m_queue = queue;
    m_max_texture_size = std::max(64, max_texture_size);

    wgpu::SamplerDescriptor sampler_desc{};
    sampler_desc.label = "BamboUI image sampler";
    sampler_desc.addressModeU = wgpu::AddressMode::ClampToEdge;
    sampler_desc.addressModeV = wgpu::AddressMode::ClampToEdge;
    sampler_desc.addressModeW = wgpu::AddressMode::ClampToEdge;
    sampler_desc.magFilter = wgpu::FilterMode::Linear;
    sampler_desc.minFilter = wgpu::FilterMode::Linear;
    sampler_desc.mipmapFilter = wgpu::MipmapFilterMode::Nearest;
    m_sampler = m_device.CreateSampler(&sampler_desc);
    return bool(m_sampler);
}

void ImageCache::prefetch(std::string_view path) {
    // Decoding does not need the device. Starting before init() lets image
    // work overlap Dawn device and pipeline creation.
    if (path.empty()) return;
    const std::string key(path);
    if (m_cache.find(key) != m_cache.end() || m_failed.find(key) != m_failed.end() ||
        m_pending.find(key) != m_pending.end()) {
        return;
    }

    const int max_size = m_max_texture_size;
    m_pending.emplace(key, std::async(std::launch::async, [key, max_size] {
        auto image = std::make_shared<ImageData>();
        if (!decode_image(key, *image)) return std::shared_ptr<ImageData>{};
        limit_dimensions(*image, max_size);
        return image;
    }));
}


const ImageCache::Entry* ImageCache::ensure_dynamic(std::string_view key_view, const uint8_t* rgba,
                                                    int width, int height, uint64_t generation) {
    if (!m_device || !rgba || width <= 0 || height <= 0) return nullptr;
    const std::string key(key_view);

    // Fast path: same size and same generation means the texture already
    // holds this exact frame. No staging copy, no upload.
    if (auto it = m_cache.find(key); it != m_cache.end()) {
        Entry& entry = it->second;
        if (entry.width == width && entry.height == height && !entry.frames.empty() &&
            entry.dynamic_generation == generation) {
            entry.last_use = ++m_use_counter;
            return &entry;
        }
    }

    const uint32_t w = uint32_t(width);
    const uint32_t h = uint32_t(height);
    const size_t row_bytes = align_up(size_t(w) * 4u, 256);
    std::vector<uint8_t> staging(row_bytes * size_t(h), 0);
    for (uint32_t y = 0; y < h; ++y) {
        std::memcpy(staging.data() + size_t(y) * row_bytes, rgba + size_t(y) * size_t(w) * 4u,
                    size_t(w) * 4u);
    }
    const auto write_texture = [&](wgpu::Texture texture) {
        wgpu::TexelCopyTextureInfo dst{};
        dst.texture = texture;
        dst.mipLevel = 0;
        dst.origin = {0, 0, 0};
        dst.aspect = wgpu::TextureAspect::All;
        wgpu::TexelCopyBufferLayout layout{};
        layout.rowsPerImage = h;
        layout.bytesPerRow = uint32_t(row_bytes);
        wgpu::Extent3D extent{w, h, 1};
        const auto begin = std::chrono::steady_clock::now();
        m_queue.WriteTexture(&dst, staging.data(), staging.size(), &layout, &extent);
        bench::counters().upload_ms +=
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        bench::counters().gpu_bytes_uploaded += staging.size();
    };
    const auto create_texture = [&]() {
        wgpu::TextureDescriptor desc{};
        desc.label = "BamboUI dynamic image";
        desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
        desc.dimension = wgpu::TextureDimension::e2D;
        desc.size = {w, h, 1};
        desc.format = wgpu::TextureFormat::RGBA8Unorm;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;
        wgpu::Texture texture = m_device.CreateTexture(&desc);
        if (!texture) return wgpu::Texture{};
        ++bench::counters().gpu_textures;
        return texture;
    };

    if (auto it = m_cache.find(key); it != m_cache.end()) {
        Entry& entry = it->second;
        if (entry.width != width || entry.height != height || entry.frames.empty()) {
            wgpu::Texture texture = create_texture();
            if (!texture) return nullptr;
            Frame frame;
            frame.texture = texture;
            frame.view = texture.CreateView();
            entry.frames.clear();
            entry.frames.push_back(std::move(frame));
            entry.width = width;
            entry.height = height;
            m_total_bytes -= entry.bytes;
            entry.bytes = uint64_t(w) * uint64_t(h) * 4u;
            m_total_bytes += entry.bytes;
        }
        write_texture(entry.frames[0].texture);
        entry.dynamic_generation = generation;
        entry.last_use = ++m_use_counter;
        return &entry;
    }

    wgpu::Texture texture = create_texture();
    if (!texture) return nullptr;
    Entry entry;
    entry.path = key;
    entry.width = width;
    entry.height = height;
    Frame frame;
    frame.texture = texture;
    frame.view = texture.CreateView();
    entry.frames.push_back(std::move(frame));
    entry.bytes = uint64_t(w) * uint64_t(h) * 4u;
    entry.dynamic_generation = generation;
    entry.last_use = ++m_use_counter;
    auto [it, inserted] = m_cache.emplace(key, std::move(entry));
    if (!inserted) return nullptr;
    m_total_bytes += it->second.bytes;
    write_texture(it->second.frames[0].texture);
    return &it->second;
}
const ImageCache::Entry* ImageCache::ensure(std::string_view path) {
    if (!m_device || path.empty()) return nullptr;
    const std::string key(path);
    if (const auto cached = m_cache.find(key); cached != m_cache.end()) {
        cached->second.last_use = ++m_use_counter;
        return &cached->second;
    }
    if (m_failed.find(key) != m_failed.end()) return nullptr;

    ImageData image;
    if (const auto pending = m_pending.find(key); pending != m_pending.end()) {
        std::shared_ptr<ImageData> decoded = pending->second.get();
        m_pending.erase(pending);
        if (!decoded) {
            BAMBOO_WARN("Image: cannot decode '%s'", key.c_str());
            m_failed[key] = true;
            return nullptr;
        }
        image = std::move(*decoded);
    } else {
        if (!decode_image(path, image)) {
            BAMBOO_WARN("Image: cannot decode '%s'", key.c_str());
            m_failed[key] = true;
            return nullptr;
        }
        limit_dimensions(image, m_max_texture_size);
    }

    Entry entry;
    entry.path = key;
    entry.width = image.width;
    entry.height = image.height;

    const auto upload_frame = [&](const std::vector<uint8_t>& rgba,
                                  uint32_t duration_ms) -> bool {
        if (rgba.size() < std::size_t(image.width) * std::size_t(image.height) * 4u) {
            return false;
        }

        wgpu::TextureDescriptor desc{};
        desc.label = "BamboUI raster image";
        desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
        desc.dimension = wgpu::TextureDimension::e2D;
        desc.size = {uint32_t(image.width), uint32_t(image.height), 1};
        desc.format = wgpu::TextureFormat::RGBA8Unorm;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;

        Frame frame;
        frame.texture = m_device.CreateTexture(&desc);
        if (!frame.texture) return false;
        ++bench::counters().gpu_textures;
        frame.view = frame.texture.CreateView();
        frame.duration_ms = duration_ms;

        const uint32_t row_bytes = align_up(uint32_t(image.width) * 4u, 256);
        std::vector<uint8_t> staging(std::size_t(row_bytes) * std::size_t(image.height), 0);
        for (int row = 0; row < image.height; ++row) {
            std::memcpy(staging.data() + std::size_t(row) * row_bytes,
                        rgba.data() + std::size_t(row) * std::size_t(image.width) * 4u,
                        std::size_t(image.width) * 4u);
        }

        wgpu::TexelCopyTextureInfo dst{};
        dst.texture = frame.texture;
        dst.mipLevel = 0;
        dst.origin = {0, 0, 0};
        dst.aspect = wgpu::TextureAspect::All;

        wgpu::TexelCopyBufferLayout layout{};
        layout.offset = 0;
        layout.bytesPerRow = row_bytes;
        layout.rowsPerImage = uint32_t(image.height);

        wgpu::Extent3D extent{uint32_t(image.width), uint32_t(image.height), 1};
        const auto upload_begin = std::chrono::steady_clock::now();
        m_queue.WriteTexture(&dst, staging.data(), staging.size(), &layout, &extent);
        bench::counters().upload_ms +=
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - upload_begin)
                .count();
        bench::counters().gpu_bytes_uploaded += staging.size();
        entry.frames.push_back(std::move(frame));
        return true;
    };

    if (image.frames.empty()) {
        if (!upload_frame(image.rgba, 0)) {
            m_failed[key] = true;
            return nullptr;
        }
    } else {
        for (const FrameData& frame : image.frames) {
            if (!upload_frame(frame.rgba, frame.duration_ms)) {
                m_failed[key] = true;
                return nullptr;
            }
        }
    }

    entry.bytes = uint64_t(entry.frames.size()) * uint64_t(std::max(0, entry.width)) *
                    uint64_t(std::max(0, entry.height)) * 4u;
    entry.last_use = ++m_use_counter;
    auto [it, inserted] = m_cache.emplace(key, std::move(entry));
    if (inserted) m_total_bytes += it->second.bytes;
    return inserted ? &it->second : nullptr;
}

void ImageCache::collect_garbage(uint64_t budget_bytes) {
    while (m_total_bytes > budget_bytes && !m_cache.empty()) {
        auto lru = m_cache.begin();
        for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
            if (it->second.last_use < lru->second.last_use) lru = it;
        }
        m_total_bytes -= lru->second.bytes;
        m_cache.erase(lru);
    }
}

ImageCache::AnimationClock& ImageCache::clock_for(const Entry& entry, double now_seconds) {
    AnimationClock& clock = m_clocks[entry.path];
    if (!clock.started) {
        clock.started = true;
        clock.index = 0;
        const double duration = double(entry.frames.empty() ? 0 : entry.frames[0].duration_ms) / 1000.0;
        clock.next_time = now_seconds + std::max(0.01, duration);
    }
    return clock;
}

const ImageCache::Frame* ImageCache::frame(const Entry& entry, double now_seconds) {
    if (entry.frames.empty()) return nullptr;
    if (!entry.animated()) return &entry.frames.front();

    AnimationClock& clock = clock_for(entry, now_seconds);
    double total = 0.0;
    for (const Frame& frame : entry.frames) {
        total += double(std::max<uint32_t>(10, frame.duration_ms)) / 1000.0;
    }

    // After a long pause (minimize, debugger, sleep) skip complete loops
    // instead of walking one short frame at a time.
    if (total > 0.0 && now_seconds - clock.next_time >= total) {
        const double loops = std::floor((now_seconds - clock.next_time) / total);
        clock.next_time += loops * total;
    }

    while (now_seconds >= clock.next_time) {
        clock.index = (clock.index + 1) % entry.frames.size();
        clock.next_time += double(std::max<uint32_t>(10, entry.frames[clock.index].duration_ms)) / 1000.0;
    }
    return &entry.frames[clock.index];
}

double ImageCache::next_frame_time(const Entry& entry, double now_seconds) {
    if (!entry.animated()) return std::numeric_limits<double>::infinity();
    (void)frame(entry, now_seconds);
    return clock_for(entry, now_seconds).next_time;
}

} // namespace bamboo::render
