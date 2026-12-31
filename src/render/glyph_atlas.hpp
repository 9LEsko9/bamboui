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
#include <dawn/webgpu_cpp.h>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>
#if defined(__linux__)
#include <sys/mman.h>
#endif

#include "../text/text_internal.hpp"
#include "mirror_buffer.hpp"

namespace bamboo::render {

// RGBA8 glyph atlas with a shelf packer. Glyphs are rasterized on demand at
// device resolution and cached; the texture is only written when a new glyph
// appears. LCD (subpixel) glyphs store per-channel coverage in R/G/B; grayscale
// glyphs replicate coverage across R/G/B (A is unused).
class GlyphAtlas {
public:
    struct Entry {
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
        float w = 0.0f, h = 0.0f;   // logical px
        float bx = 0.0f, by = 0.0f; // logical px (bearing)
        bool color = false;       // premultiplied color glyph (emoji)
    };

    bool init(wgpu::Device device, wgpu::Queue queue, int size = 2048);
    // CPU-only atlas for the first-frame software rasterizer: no GPU texture or
    // sampler, and no 16 MB baked-atlas copy (glyphs rasterize on demand into
    // the lazy pages actually used by the frame).
    bool init_cpu(int size = 2048);

    // `subpixel_x` is the fractional pen offset inside the device pixel (0..1).
    // Glyphs are cached per quantized subpixel variant so each one is
    // rasterized crisp at its real position (GPUI: 4 variants on X).
    // `weight` is a precise CSS numeric weight (1..1000, e.g. 425, 550);
    // quantized to 1/4 units in the cache key.
    const Entry* ensure(txt::FontId font, uint32_t glyph, float px, float scale,
                       float weight = 400.0f, bool italic = false,
                       float subpixel_x = 0.0f);

    // Uploads every glyph written since the last flush in one WriteTexture.
    void flush();
    // Bilinear RGBA sample from the CPU mirror (normalized UV, linear filter).
    bool sample_linear(float u, float v, float out[4]) const;

    // Runs before paint each frame: applies a deferred atlas clear queued
    // when the atlas filled mid-frame. Clearing during paint would corrupt
    // UVs already emitted into this frame's instance buffers.
    // Drops the texture, mirror and cache (memory trim on hide/iconify).
    // ensure() recreates everything lazily on next use.
    void release();

    void begin_frame();


    [[nodiscard]] wgpu::TextureView view() const { return m_view; }
    [[nodiscard]] wgpu::Sampler sampler() const { return m_sampler; }

private:
    // Baked entries were rasterized with the embedded face, not with whatever
    // font happens to be default at runtime, so they live under a sentinel id
    // and are only reused when the requested font *is* the embedded one.
    static constexpr txt::FontId kBaseFontKey = 0xFFFFFFF0u;

    struct Key {
        uint32_t font;
        uint32_t glyph;
        uint32_t size_q;
        uint16_t weight_q; // CSS weight quantized to 1/4 units
        uint8_t italic;
        uint8_t subpixel; // quantized horizontal subpixel variant (0..3)

        bool operator==(const Key& other) const {
            return font == other.font && glyph == other.glyph && size_q == other.size_q &&
                   weight_q == other.weight_q && italic == other.italic &&
                   subpixel == other.subpixel;
        }
    };

    struct KeyHash {
        size_t operator()(const Key& k) const {
            uint64_t h = uint64_t(k.font) * 0x9E3779B185EBCA87ull;
            h ^= uint64_t(k.glyph) * 0xC2B2AE3D27D4EB4Full;
            h ^= uint64_t(k.size_q) * 0x165667B19E3779F9ull;
            h ^= uint64_t(k.weight_q) * 0x27D4EB2F165667C5ull;
            h ^= uint64_t(k.italic) * 0x9E3779B97F4A7C15ull;
            h ^= uint64_t(k.subpixel) * 0x165667B19E3779F9ull;
            return size_t(h ^ (h >> 32));
        }
    };

    bool m_pending_clear = false;
    Entry m_blank;

    bool allocate(int w, int h, int& out_x, int& out_y);
    bool store(Entry& entry, int width, int height, const uint8_t* pixels,
               std::size_t row_stride);

    wgpu::Device m_device;
    wgpu::Queue m_queue;
    wgpu::Texture m_texture;
    wgpu::TextureView m_view;
    wgpu::Sampler m_sampler;

    int m_size = 0;
    int m_x = 1;
    int m_y = 1;
    int m_row_h = 0;
    // CPU mirror of the atlas. New glyphs are written here during paint, then
    // the dirty rectangle is uploaded once per frame instead of once per glyph.
    MirrorBuffer m_mirror;
    int m_dirty_x0 = 0, m_dirty_y0 = 0, m_dirty_x1 = 0, m_dirty_y1 = 0;
    bool m_dirty = false;
    std::vector<uint8_t> m_staging;
    std::unordered_map<Key, Entry, KeyHash> m_cache;
};

} // namespace bamboo::render
