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

#include "glyph_atlas.hpp"

#if defined(BAMBOO_EMBEDDED_RESOURCES)
#include "../core/embedded_blob.hpp"
#endif

#include "bamboo_baked_glyphs.hpp"

#include <bamboo/core/bench.hpp>
#include <bamboo/core/log.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>

// Embedded by the build (bamboo_atlas_blob.o): the atlas ships inside
// libbamboo.so instead of on a path next to the build tree.
extern "C" {
extern const unsigned char bamboo_atlas_start[];
extern const unsigned char bamboo_atlas_end[];
}

namespace bamboo::render {

namespace {
constexpr int kPadding = 1;
uint32_t align_up(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}
} // namespace

bool GlyphAtlas::init(wgpu::Device device, wgpu::Queue queue, int size) {
    m_device = device;
    m_queue = queue;
    m_size = size;
    m_x = kPadding;
    m_y = kPadding;
    m_row_h = 0;

    wgpu::TextureDescriptor desc{};
    desc.label = "BamboUI glyph atlas";
    desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
    desc.dimension = wgpu::TextureDimension::e2D;
    desc.size = {uint32_t(size), uint32_t(size), 1};
    desc.format = wgpu::TextureFormat::RGBA8Unorm;
    desc.mipLevelCount = 1;
    desc.sampleCount = 1;

    m_texture = device.CreateTexture(&desc);
    if (!m_texture) return false;
    ++bench::counters().gpu_textures;
    m_view = m_texture.CreateView();

    wgpu::SamplerDescriptor sampler_desc{};
    sampler_desc.label = "BamboUI glyph sampler";
    sampler_desc.addressModeU = wgpu::AddressMode::ClampToEdge;
    sampler_desc.addressModeV = wgpu::AddressMode::ClampToEdge;
    sampler_desc.addressModeW = wgpu::AddressMode::ClampToEdge;
    sampler_desc.magFilter = wgpu::FilterMode::Linear;
    sampler_desc.minFilter = wgpu::FilterMode::Linear;
    sampler_desc.mipmapFilter = wgpu::MipmapFilterMode::Nearest;
    m_sampler = device.CreateSampler(&sampler_desc);

    if (!m_mirror.assign(size_t(m_size) * size_t(m_size) * 4u)) return false;
    m_dirty = false;
    m_cache.reserve(1024);

    // Load the atlas baked at build time. Entries are cached with font 0 and
    // aliased to the real default font on first lookup; the font id is
    // assigned at runtime and must not be read from this worker thread.
    bool loaded = false;
#if defined(BAMBOO_EMBEDDED_RESOURCES)
    const detail::EmbeddedBlob atlas_blob = detail::embedded_blob(detail::kEmbeddedBlobAtlas);
    const std::size_t embedded_size = atlas_blob.size;
    if (m_size == kBakedAtlasSize && embedded_size == m_mirror.size()) {
        std::memcpy(m_mirror.data(), atlas_blob.data, embedded_size);
        loaded = true;
    } else if (m_size == kBakedAtlasSize) {
#else
    const std::size_t embedded_size = std::size_t(bamboo_atlas_end - bamboo_atlas_start);
    if (m_size == kBakedAtlasSize && embedded_size == m_mirror.size()) {
        std::memcpy(m_mirror.data(), bamboo_atlas_start, embedded_size);
        loaded = true;
    } else if (m_size == kBakedAtlasSize) {
#endif
        // Fallback for builds that do not embed the blob.
        std::ifstream baked(kBakedAtlasPath, std::ios::binary);
        if (baked) {
            baked.read(reinterpret_cast<char*>(m_mirror.data()), m_mirror.size());
            loaded = baked.gcount() == std::streamsize(m_mirror.size());
        }
    }
    if (loaded) {
        m_x = kBakedPackX;
        m_y = kBakedPackY;
        m_row_h = kBakedPackRowH;
        for (const BakedGlyph& g : kBakedGlyphs) {
            m_cache[Key{kBaseFontKey, g.glyph, g.size_q,
                        txt::weight_quantized(g.weight > 0 ? float(g.weight) : 400.0f),
                        g.italic, 0}] =
                Entry{g.u0, g.v0, g.u1, g.v1, g.w, g.h, g.bx, g.by};
        }
        // The baked glyphs were packed across the whole texture, not just up to
        // the cursor. Mark everything dirty so the first flush uploads all of
        // them; marking only the cursor rect leaves later glyphs blank.
        m_dirty_x0 = 0; m_dirty_y0 = 0;
        m_dirty_x1 = m_size; m_dirty_y1 = m_size;
        m_dirty = true;
    }
    return bool(m_sampler);
}

bool GlyphAtlas::init_cpu(int size) {
    m_device = wgpu::Device();
    m_queue = wgpu::Queue();
    m_texture = wgpu::Texture();
    m_view = wgpu::TextureView();
    m_sampler = wgpu::Sampler();
    m_size = size;
    m_x = kPadding;
    m_y = kPadding;
    m_row_h = 0;
    m_cache.clear();
    m_pending_clear = false;
    m_dirty = false;
    if (!m_mirror.assign(size_t(m_size) * size_t(m_size) * 4u)) return false;
    m_cache.reserve(1024);
    return true;
}

bool GlyphAtlas::sample_linear(float u, float v, float out[4]) const {
    if (m_size <= 0 || m_mirror.empty()) return false;
    const uint8_t* data = m_mirror.data();
    if (!data) return false;
    const float tx = std::clamp(u * float(m_size) - 0.5f, 0.0f, float(m_size - 1));
    const float ty = std::clamp(v * float(m_size) - 0.5f, 0.0f, float(m_size - 1));
    const int x0 = int(std::floor(tx));
    const int y0 = int(std::floor(ty));
    const int x1 = std::min(x0 + 1, m_size - 1);
    const int y1 = std::min(y0 + 1, m_size - 1);
    const float fx = tx - float(x0);
    const float fy = ty - float(y0);
    const auto at = [&](int x, int y, int c) -> float {
        return float(data[(size_t(y) * size_t(m_size) + size_t(x)) * 4u + size_t(c)]) / 255.0f;
    };
    for (int c = 0; c < 4; ++c) {
        const float top = at(x0, y0, c) + (at(x1, y0, c) - at(x0, y0, c)) * fx;
        const float bottom = at(x0, y1, c) + (at(x1, y1, c) - at(x0, y1, c)) * fx;
        out[c] = top + (bottom - top) * fy;
    }
    return true;
}

bool GlyphAtlas::allocate(int w, int h, int& out_x, int& out_y) {
    if (w + kPadding * 2 > m_size || h + kPadding * 2 > m_size) return false;

    if (m_x + w + kPadding > m_size) {
        m_x = kPadding;
        m_y += m_row_h + kPadding;
        m_row_h = 0;
    }
    if (m_y + h + kPadding > m_size) return false;

    out_x = m_x;
    out_y = m_y;
    m_x += w + kPadding;
    m_row_h = std::max(m_row_h, h);
    return true;
}

bool GlyphAtlas::store(Entry& entry, int width, int height, const uint8_t* pixels,
                       std::size_t row_stride) {
    if (width <= 0 || height <= 0 || !pixels) return false;

    int x = 0, y = 0;
    if (!allocate(width, height, x, y)) {
        BAMBOO_WARN("Glyph atlas full (%d x %d)", m_size, m_size);
        return false;
    }

    // Write into the CPU mirror; flush() will upload the dirty rectangle once
    // per frame instead of once per glyph.
    const size_t atlas_stride = size_t(m_size) * 4u;
    const size_t row_pixels = size_t(width) * 4u;
    for (int row = 0; row < height; ++row) {
        uint8_t* dst = m_mirror.data() + size_t(y + row) * atlas_stride + size_t(x) * 4u;
        std::memcpy(dst, pixels + size_t(row) * row_stride, row_pixels);
    }
    if (!m_dirty) {
        m_dirty_x0 = x; m_dirty_y0 = y; m_dirty_x1 = x + width; m_dirty_y1 = y + height;
        m_dirty = true;
    } else {
        m_dirty_x0 = std::min(m_dirty_x0, x);
        m_dirty_y0 = std::min(m_dirty_y0, y);
        m_dirty_x1 = std::max(m_dirty_x1, x + width);
        m_dirty_y1 = std::max(m_dirty_y1, y + height);
    }

    const float inv = 1.0f / float(m_size);
    entry.u0 = float(x) * inv;
    entry.v0 = float(y) * inv;
    entry.u1 = float(x + width) * inv;
    entry.v1 = float(y + height) * inv;
    return true;
}

const GlyphAtlas::Entry* GlyphAtlas::ensure(txt::FontId font, uint32_t glyph, float px,
                                            float scale, float weight, bool italic,
                                            float subpixel_x) {
    if (m_size == 0) {
        if (!init(m_device, m_queue, 2048)) return nullptr;
    }
    if (scale <= 0.0f) scale = 1.0f;

    // 4 horizontal subpixel variants, matching GPUI's SUBPIXEL_VARIANTS_X.
    constexpr int kBins = 4;
    const uint32_t size_q = uint32_t(std::lround(px * scale * 4.0f));
    const uint8_t subpixel =
        uint8_t(std::clamp<int>(int(std::lround(subpixel_x * float(kBins))), 0, kBins - 1));
    const uint16_t weight_q = txt::weight_quantized(weight);
    const Key key{font, glyph, size_q, weight_q, uint8_t(italic ? 1 : 0), subpixel};

    auto it = m_cache.find(key);
    if (it != m_cache.end()) return &it->second;
    // The baked atlas and the embedded face share glyph ids; any other face
    // (a custom default font, for example) has its own numbering, so reusing
    // a baked bitmap there would paint the wrong character.
    // The baked atlas only holds whole-pixel variants (subpixel 0).
    if (font == txt::embedded_font() && subpixel == 0) {
        auto baked = m_cache.find(
            Key{kBaseFontKey, key.glyph, key.size_q, key.weight_q, key.italic, 0});
        if (baked != m_cache.end()) {
            ++bench::counters().baked_glyph_hits;
            auto inserted = m_cache.emplace(key, baked->second);
            return &inserted.first->second;
        }
    }

    txt::GlyphBitmap bitmap;
    const float raster_px = px * scale;
    if (!txt::rasterize(font, glyph, raster_px, bitmap, txt::weight_dequantized(weight_q),
                       italic, float(subpixel) / float(kBins))) {
        return nullptr;
    }

    Entry entry;
    entry.color = bitmap.color;
    const float strike = bitmap.scale_factor > 0.0f ? bitmap.scale_factor : 1.0f;
    entry.bx = float(bitmap.bearing_x) / scale / strike;
    entry.by = float(bitmap.bearing_y) / scale / strike;
    entry.w = float(bitmap.width) / scale / strike;
    entry.h = float(bitmap.height) / scale / strike;

    if (bitmap.width == 0 || bitmap.height == 0) {
        // Whitespace: cache the metrics, no pixels.
        auto [inserted, _] = m_cache.emplace(key, entry);
        return &inserted->second;
    }

    const int row_stride = bitmap.width * 4;
    if (!store(entry, bitmap.width, bitmap.height, bitmap.pixels.data(), row_stride)) {
        // Atlas full: never clear/repack mid-frame. Instances already
        // emitted this frame reference atlas texels by UV, and clearing
        // would silently repaint them with unrelated glyphs. Defer the
        // clear to begin_frame() and return a blank entry for this frame
        // (w/h = 0, skipped by the painter).
        if (!m_pending_clear) {
            m_pending_clear = true;
            BAMBOO_WARN("Glyph atlas full (%d x %d); clear deferred to next frame", m_size,
                        m_size);
        }
        return &m_blank;
    }

    auto [inserted, _] = m_cache.emplace(key, entry);
    return &inserted->second;
}


void GlyphAtlas::release() {
    m_cache.clear();
    m_texture = wgpu::Texture();
    m_view = wgpu::TextureView();
    m_sampler = wgpu::Sampler();
    m_mirror.reset();
    m_dirty = false;
    m_pending_clear = false;
    m_size = 0;
    m_x = kPadding;
    m_y = kPadding;
    m_row_h = 0;
}

void GlyphAtlas::begin_frame() {
    if (!m_pending_clear) return;
    m_pending_clear = false;
    m_cache.clear();
    m_x = kPadding;
    m_y = kPadding;
    m_row_h = 0;
    m_mirror.rezero();
    m_dirty = true;
    m_dirty_x0 = 0;
    m_dirty_y0 = 0;
    m_dirty_x1 = m_size;
    m_dirty_y1 = m_size;
}

void GlyphAtlas::flush() {
    if (!m_dirty || !m_texture) return;
    const int w = m_dirty_x1 - m_dirty_x0;
    const int h = m_dirty_y1 - m_dirty_y0;
    if (w <= 0 || h <= 0) { m_dirty = false; return; }

    const uint32_t row_bytes = align_up(uint32_t(w) * 4u, 256);
    const size_t row_pixels = size_t(w) * 4u;
    const size_t atlas_stride = size_t(m_size) * 4u;
    m_staging.resize(size_t(row_bytes) * size_t(h));
    for (int row = 0; row < h; ++row) {
        const uint8_t* src = m_mirror.data() + size_t(m_dirty_y0 + row) * atlas_stride +
                             size_t(m_dirty_x0) * 4u;
        uint8_t* dst = m_staging.data() + size_t(row) * row_bytes;
        std::memcpy(dst, src, row_pixels);
        if (row_bytes > uint32_t(row_pixels)) {
            std::memset(dst + row_pixels, 0, row_bytes - row_pixels);
        }
    }

    wgpu::TexelCopyTextureInfo dst{};
    dst.texture = m_texture;
    dst.origin = {uint32_t(m_dirty_x0), uint32_t(m_dirty_y0), 0};
    wgpu::TexelCopyBufferLayout layout{};
    layout.bytesPerRow = row_bytes;
    layout.rowsPerImage = uint32_t(h);
    wgpu::Extent3D extent{uint32_t(w), uint32_t(h), 1};

    const auto upload_begin = std::chrono::steady_clock::now();
    m_queue.WriteTexture(&dst, m_staging.data(), m_staging.size(), &layout, &extent);
    bench::counters().upload_ms +=
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - upload_begin)
            .count();
    bench::counters().gpu_bytes_uploaded += m_staging.size();
    m_dirty = false;
}

} // namespace bamboo::render
