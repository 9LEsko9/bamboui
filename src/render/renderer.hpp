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
#include <bamboo/core/frame.hpp>
#include <bamboo/ui/theme.hpp>
#include <dawn/webgpu_cpp.h>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/gpu/PipelineCache.hpp>
#include <bamboo/gpu/Resources.hpp>
#include <bamboo/gpu/InstancedShapes.hpp>
#include <bamboo/gpu/OffscreenTarget.hpp>
#include <bamboo/gpu/SharedTexture.hpp>
#include <bamboo/ui/custom_paint.hpp>
#include <deque>
#include <limits>
#include <memory_resource>
#include <string_view>
#include <unordered_set>
#include <unordered_map>
#include <vector>
#include <array>

#include "glyph_atlas.hpp"
#include "icon_atlas.hpp"
#include "image_cache.hpp"
#include "dynamic_tracker.hpp"
#include "text/text_internal.hpp"

namespace bamboo::scene3d { class SceneRenderer; }
namespace bamboo::canvas { class Canvas2D; }
namespace bamboo::effects { struct PostEffectManifest; }

namespace bamboo::render {

// Shared by the renderer core and the effect backends (src/render/effects).
wgpu::ShaderModule make_wgsl(wgpu::Device device, const char* code, const char* label);
wgpu::BufferUsage buffer_usage(wgpu::BufferUsage a, wgpu::BufferUsage b);

// Two instanced pipelines (rounded rects + glyphs), one pass, no per-frame
// allocations in steady state.
class ShaderSurfaceGpuPlan;
struct SurfaceRuntime;

class Renderer {
public:
    bool init(wgpu::Device device, wgpu::Queue queue, wgpu::TextureFormat format,
              wgpu::Instance instance = nullptr);
    // Explicit damage produced by retained updates (binding changes): skips the
    // per-node snapshot walk and repaints these logical rects through the
    // retained texture. The renderer still applies its own full-redraw
    // heuristic (coverage, effects, unchanged global context) and falls back to
    // the classic snapshot path when no hint is supplied.
    struct DamageHint {
        std::vector<Rect> rects{};
        bool full = false;
    };

    // allow_partial=false forces a full repaint and skips the damage snapshot;
    // paint-only frames use it when a full redraw is cheaper than walking the
    // whole tree (the same trade egui makes every frame).
    void render(const Frame& frame, const Theme& theme, const wgpu::TextureView& view,
                const wgpu::Texture& target_texture, float scale, double now_seconds,
                bool allow_partial = true, const DamageHint* hint = nullptr);

    struct SoftwareFrame {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> rgba; // RGBA8, opaque window background
        double paint_ms = 0.0;
        double raster_ms = 0.0;
    };

    // CPU-only first frame for the rect+text path (no GPU device needed). Used
    // to put real content on screen before the WebGPU device/pipelines finish.
    // Returns false when the frame uses images/icons/effects/gradients/etc.;
    // callers then keep the GPU-first path.
    bool render_software(const Frame& frame, const Theme& theme, float scale,
                         double now_seconds, SoftwareFrame& out);

    // Kicks off background decodes for every raster image in `frame`. Safe to
    // call before init(): only the GPU upload performed by render() needs it.
    void prefetch_images(const Frame& frame);

    // Releases fullscreen GPU targets and shrinks instance buffers to their
    // initial sizes (used when the window is hidden/iconified, so an idle
    // app does not hold tens of MB of textures). Everything recreates
    // lazily on the next rendered frame.
    void trim_memory();

    // Invokes ShutdownFn on every ExternalDawnSurface painted since the last
    // call (including surfaces later detached from the UI tree) before the
    // host destroys the shared WGPUDevice. Idempotent per surface until it
    // records again.
    void notify_external_dawn_shutdown();

    // Absolute monotonic deadline of the next animated-image frame. Infinity
    // when the last painted scene had no animation.
    [[nodiscard]] double next_animation_time() const { return m_next_animation_time; }

    // True when the last painted scene had an effect that reads the pointer
    // (a liquid glass with cursor_light): the host repaints on pointer motion
    // only then.
    [[nodiscard]] bool has_pointer_effects() const { return m_pointer_effects; }

private:
    struct RectInstance {
        float rect[4];
        float color[4];
        float border_color[4];
        float radius[4];
        // Rect kind: border width, superellipse, gradient flag, p1. Shadow
        // kind (shape.x == 4): geometry clip x, y, w, h (w/h <= 0 = whole quad).
        float params[4];
        // Shadow-only instances (shape.x == 4): blur, spread, spread_x,
        // spread_y, then dx, dy, intensity, opacity.
        float shadow[4];
        float shadow2[4];
        float shadow_color[4];
        float clip[4];
        // kind, half line width, angle (radians), polygon sides. Kind 0 keeps
        // the rounded-box path, so every existing rect is unchanged.
        float shape[4];
        // Linear background gradient: both stops premultiplied. params[1] holds
        // the axis angle in radians and params[2] is 1 while the ramp is on.
        float grad_from[4];
        float grad_to[4];
        // Cached axis directions: xy = fill gradient axis, zw = border
        // gradient axis. Avoids cos/sin per fragment for every gradient.
        float grad_axis[4];
        float xform[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quad0[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quad1[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quadw[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_box[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_a[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_b[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_c[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_p0[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_p1[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float cp_p2[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float grad_mid0[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float grad_mid1[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float grad_pos[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float grad_info[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    };

    struct GlyphInstance {
        float rect[4];
        float uv[4];
        float color[4];
        float clip[4];
        float params[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quad0[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quad1[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quadw[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    };

    struct ImageInstance {
        float rect[4];
        float uv[4];
        float tint[4];
        float clip[4];
        float radius[4];
        float quad0[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quad1[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float quadw[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float xform[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    };

    // One backdrop-blur barrier recorded during paint, in paint order. The
    // count fields are offsets into the owning group's instance arrays at the
    // moment the barrier was hit: everything before them is the backdrop.
    struct BlurOp {
        float rect[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // logical, clipped
        float node[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // logical node box
        float radius[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // logical corner radii (tl,tr,br,bl)
        // Ancestor clip (logical). Effects that paint past the node box (the
        // glass's drop shadow) stay inside it; a huge rect means no clip.
        float clip[4] = {-1.0e6f, -1.0e6f, 2.0e6f, 2.0e6f};
        // Colour of the nearest painted ancestor: the surface the node lies
        // on (the reference reads its host's parent CSS background).
        Color surface = colors::black;
        float sigma = 0.0f;
        float mask_top = 0.0f;
        float mask_bottom = 0.0f;
        EffectKind kind = EffectKind::Blur;
        LiquidGlass glass{};
        Grain grain{};
        // Seconds * grain.speed, already folded: the shader only adds it to
        // the noise coordinates.
        float grain_time = 0.0f;
        BorderBeam border_beam{};
        // Seconds, for the beam's rotation (shader multiplies by speed).
        float beam_time = 0.0f;
        Vibrancy vibrancy{};
        FilterList filter{};
        // Custom GPU surface payload (kind == CustomSurface). Geometry and
        // style are captured at paint time so the barrier composites in exact
        // paint order with opacity, 2D/3D transform, clip-path and radius.
        const CustomPaintSource* custom_source = nullptr;
        float custom_opacity = 1.0f;
        Mat4 custom_xform{};
        bool custom_has_xform = false;
        ClipPath custom_clip_path{};
        Rect custom_layout_rect{};
        Frame::Pointer custom_pointer{};
        double custom_time = 0.0;
        Color custom_theme[4]{};
        Color custom_error_color = colors::transparent;
        // Data-driven post effect barrier (kind == CustomPost).
        char post_effect_id[64]{};
        float post_params[32]{};
        size_t rects = 0, glyphs = 0, images = 0, rasters = 0, tris = 0, aa = 0;
        // Node that owns this barrier; lets backdrop caching key only on the
        // nodes painted before it that actually intersect its capture region.
        NodeId node_id = kInvalidNode;
    };

    // One z-ordered paint layer. Index 0 is the base tree; every distinct
    // non-zero index opens its own layer, so components pick the order.
    // Raster quads and their textures are separate arrays so the whole group
    // uploads with a single buffer write.
    struct Layer {
        int index = 0;
        std::vector<RectInstance> rects;
        std::vector<GlyphInstance> glyphs;
        std::vector<ImageInstance> images;
        std::vector<ImageInstance> rasters;
        std::vector<float> tris;
        bamboo::gpu::AaInstanceList aa;
        std::vector<const ImageCache::Frame*> raster_images;
        std::vector<BlurOp> blurs;
        // Paint order (see order_barrier): rasters drawn since the last split.
        Rect raster_area{};
        bool raster_pending = false;
    };

    // Shaped text for one node, kept between frames. A repaint (hover, caret,
    // scroll reflow) reuses it instead of breaking lines and placing glyphs
    // again; a rebuild bumps the frame generation and invalidates the entry.
    struct TextCacheEntry {
        uint32_t generation = 0xFFFFFFFFu;
        float width = -1.0f;
        uint32_t font = 0xFFFFFFFFu; // resolved face the layout was shaped with
        std::string text{};
        txt::Layout layout{};
    };

    int layer_slot(int index);
    // anim_dx/anim_dy carry the paint-only offset of the ancestors: an
    // animation moves a subtree without moving its layout.
    void paint(const Frame& frame, NodeId id, float opacity, float scale,
               double now_seconds, const Theme& theme, int layer, int inherited,
               const Rect& clip, bool has_clip, float anim_dx = 0.0f,
               float anim_dy = 0.0f, const Mat4* parent_xform = nullptr);
    void ensure_buffers(size_t rect_count, size_t glyph_count, size_t image_count,
                        size_t tri_vertex_count = 0, size_t aa_instance_count = 0);
    // Returns the shaped layout for this node, shaping it only when the frame,
    // the available width or the text actually changed.
    const txt::Layout& cached_text(const Frame& frame, NodeId id, uint32_t font,
                                   const txt::TextProps& props, std::string_view text,
                                   float inner_w);
    // The icon atlas (RGBA, the biggest of the two) is created on the first
    // icon instead of at startup: apps without icons never pay for it.
    bool ensure_icon_atlas();

    // Backdrop effects. The scene target lets a blur read what was painted
    // before it; blur scratch textures are pooled per size and reused across
    // frames, and the per-op uniforms live in one growable buffer.
    bool ensure_scene(uint32_t width, uint32_t height);
    struct BlurTarget {
        // a is the backdrop copy at full resolution; b/c the blur chain at the
        // downsampled resolution Chromium calls backdrop_filter_quality.
        wgpu::Texture a, b, c;
        wgpu::TextureView a_view, b_view, c_view;
        // Compute box-blur ping-pong pair (RGBA8Unorm, storage + sampled).
        wgpu::Texture d, e;
        wgpu::TextureView d_view, e_view, d_storage, e_storage;
        uint32_t w = 0, h = 0;
        uint32_t down = 1;
        // Dual-filter pyramid levels (half, quarter, ... of the region),
        // created lazily to match the pooled size; pyr_w/pyr_h say for which.
        struct PyrLevel {
            wgpu::Texture tex;
            wgpu::TextureView view;
            uint32_t w = 0, h = 0;
        };
        PyrLevel pyr_down[6];
        PyrLevel pyr_up[6];
        uint32_t pyr_w = 0, pyr_h = 0;
        bool in_use = false;
    };
    BlurTarget& acquire_blur_target(uint32_t w, uint32_t h, uint32_t down);
    uint32_t effect_param_slot();

    // Backdrop effect backends (src/render/effects): one execute_*_op per
    // EffectKind, dispatched generically at encode time by execute_effect_op.
    void init_blur_pipelines(const wgpu::Device& device, wgpu::TextureFormat format);
    void ensure_effect_pipelines();
    // Image, triangle and instanced-AA pipelines are compiled on first use:
    // a plain rect+text UI never pays for their shader/pipeline compilation.
    bool ensure_image_pipeline();
    bool ensure_tri_pipeline();
    bool ensure_aa_pipeline();
    bool m_use_spirv = false;
    bool m_effect_pipelines_ready = false;
    void execute_effect_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                           const wgpu::BindGroup& globals_bg, float scale);
    void execute_blur_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                         const wgpu::BindGroup& globals_bg, float scale);
    void init_filter_pipelines(const wgpu::Device& device, wgpu::TextureFormat format);
    void execute_filter_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                           const wgpu::BindGroup& globals_bg, float scale);
    // Shared backdrop service (src/render/effects/backdrop): copies a device-px
    // region of the scene into a mipmapped texture so any effect can read it
    // at any blur level with textureSampleLevel (WebGL's textureLod). Effects
    // ask for the deepest level they read; only those levels are built.
    struct BackdropCopy {
        wgpu::TextureView view; // every mip level
        wgpu::Sampler sampler;  // linear, linear between levels
        float size = 0.0f;      // texture side in device px
        uint32_t x = 0, y = 0;  // region origin in the scene (device px)
        uint32_t w = 0, h = 0;  // region size; it sits at the texture origin
        uint32_t levels = 0;    // levels built for this capture
    };
    void init_backdrop(const wgpu::Device& device, wgpu::TextureFormat format);
    bool capture_backdrop(wgpu::CommandEncoder& encoder, uint32_t x, uint32_t y, uint32_t w,
                          uint32_t h, float max_lod, BackdropCopy& out);
    void init_liquid_glass_pipelines(const wgpu::Device& device,
                                     wgpu::TextureFormat format);
    void execute_liquid_glass_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                                 const wgpu::BindGroup& globals_bg, float scale);
    void execute_grain_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                          const wgpu::BindGroup& globals_bg, float scale);
    void execute_border_beam_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                                const wgpu::BindGroup& globals_bg, float scale);
    void execute_custom_surface_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                                   const wgpu::BindGroup& globals_bg, float scale);
    void remember_external_dawn_source(
        const std::shared_ptr<const CustomPaintSource>& source);
    void execute_custom_post_op(const BlurOp& op, wgpu::CommandEncoder& encoder,
                                const wgpu::BindGroup& globals_bg, float scale);
    void ensure_post_effect_layout();
    void ensure_custom_surface_pipelines();
    void begin_custom_surface_frame();
    void end_custom_surface_frame();



    void pyr_pass(wgpu::CommandEncoder& encoder, const wgpu::RenderPipeline& pipe,
                  const wgpu::TextureView& src_v, const wgpu::TextureView& fine_v,
                  const wgpu::TextureView& dst_v, float weight, float off_u, float off_v,
                  float scale_u, float scale_v, float texel_u, float texel_v);
    void ensure_pyr_levels(BlurTarget& target, uint32_t sw, uint32_t sh);

    wgpu::Instance m_instance;
    wgpu::Device m_device;
    wgpu::Queue m_queue;
    wgpu::TextureFormat m_format = wgpu::TextureFormat::BGRA8Unorm;

    wgpu::ShaderModule m_rect_shader;
    wgpu::ShaderModule m_text_shader;
    wgpu::ShaderModule m_image_shader;
    wgpu::ShaderModule m_image_fs_shader;
    wgpu::BindGroupLayout m_rect_layout;
    wgpu::BindGroupLayout m_text_layout;
    wgpu::BindGroupLayout m_image_layout;
    wgpu::PipelineLayout m_rect_pipeline_layout;
    wgpu::PipelineLayout m_text_pipeline_layout;
    wgpu::PipelineLayout m_image_pipeline_layout;
    wgpu::RenderPipeline m_rect_pipeline;
    // Same shader, blend disabled: a plain opaque rectangle writes its own
    // colour, so the blend unit is not needed for it.
    wgpu::RenderPipeline m_rect_opaque_pipeline;
    wgpu::RenderPipeline m_text_pipeline;
    wgpu::RenderPipeline m_image_pipeline;

    wgpu::ShaderModule m_tri_shader;
    wgpu::ShaderModule m_tri_fs_shader;
    wgpu::BindGroupLayout m_tri_layout;
    wgpu::PipelineLayout m_tri_pipeline_layout;
    wgpu::RenderPipeline m_tri_pipeline;
    wgpu::Buffer m_tri_buffer;
    uint64_t m_tri_capacity = 0;
    std::vector<float> m_tris; // flat: x,y, r,g,b,a per vertex

    wgpu::Buffer m_uniform;
    wgpu::Buffer m_rect_buffer;
    wgpu::Buffer m_glyph_buffer;
    wgpu::Buffer m_text_gradient_buffer;
    uint64_t m_text_gradient_capacity = 0;
    std::vector<float> m_text_gradients;
    // Extended gradient stops for text: each stop is 8 floats (premultiplied
    // RGBA + position + padding). Indexed from TextGradient.info.zw.
    wgpu::Buffer m_text_gradient_stop_buffer;
    uint64_t m_text_gradient_stop_capacity = 0;
    std::vector<float> m_text_gradient_stops;
    wgpu::Buffer m_image_buffer;
    uint64_t m_rect_capacity = 0;
    uint64_t m_glyph_capacity = 0;
    uint64_t m_image_capacity = 0;
    // Persistent bind groups for the four base pipelines. Rebuilding these
    // every frame was pure Dawn validation/refcount overhead; they only need
    // to be recreated when a backing buffer grows or an atlas is released.
    wgpu::BindGroup m_rect_bind_group;
    wgpu::BindGroup m_text_bind_group;
    wgpu::BindGroup m_image_bind_group;
    wgpu::BindGroup m_tri_bind_group;
    // Instanced analytic-AA shapes (Canvas2D circles/lines/arcs/polygons).
    wgpu::ShaderModule m_aa_shader;
    wgpu::BindGroupLayout m_aa_layout;
    wgpu::PipelineLayout m_aa_pipeline_layout;
    wgpu::RenderPipeline m_aa_pipeline;
    wgpu::Buffer m_aa_buffer;
    uint64_t m_aa_capacity = 0;
    wgpu::BindGroup m_aa_bind_group;
    uint64_t m_aa_bg_capacity = 0;
    bamboo::gpu::AaInstanceList m_aa_instances;
    uint64_t m_rect_bg_capacity = 0;
    uint64_t m_text_bg_capacity = 0;
    uint64_t m_image_bg_capacity = 0;
    bool m_image_bg_ready = false;
    void invalidate_frame_bind_groups();

    GlyphAtlas m_atlas;
    IconAtlas m_icon_atlas;
    ImageCache m_image_cache;
    bool m_icon_atlas_ready = false;
    double m_next_animation_time = std::numeric_limits<double>::infinity();

    std::vector<RectInstance> m_rects;
    std::vector<GlyphInstance> m_glyphs;
    std::vector<ImageInstance> m_images;
    std::vector<ImageInstance> m_rasters;
    std::vector<const ImageCache::Frame*> m_raster_images;
    // Blur barriers of the base layer (the other layers keep them in Layer).
    std::vector<BlurOp> m_base_blurs;
    // A deque keeps references stable while nested subtrees open new layers.
    std::deque<Layer> m_layers;
    std::vector<TextCacheEntry> m_text_cache;

    // Effects resources.
    wgpu::ShaderModule m_effects_shader;
    wgpu::ShaderModule m_grain_shader;
    wgpu::ShaderModule m_beam_shader;
    wgpu::BindGroupLayout m_beam_layout;
    wgpu::PipelineLayout m_beam_pipeline_layout;
    wgpu::BindGroupLayout m_blur_layout;
    wgpu::BindGroupLayout m_composite_layout;
    wgpu::ShaderModule m_vibrancy_shader;
    wgpu::BindGroupLayout m_vibrancy_layout;
    wgpu::PipelineLayout m_vibrancy_pipeline_layout;
    wgpu::RenderPipeline m_vibrancy_pipeline;
    wgpu::ShaderModule m_glass_shader;
    wgpu::BindGroupLayout m_glass_layout;
    wgpu::PipelineLayout m_glass_pipeline_layout;
    wgpu::RenderPipeline m_glass_pipeline;
    bool m_glass_ready = false;
    // Backdrop service (mipmapped copy shared by every effect that reads it).
    // Two lazily created sizes: 1024 for the common small glass regions (smaller
    // footprint and tighter row stride in the texture cache) and 2048 for
    // very large lenses.
    struct BackdropTarget {
        uint32_t size = 0;
        wgpu::Texture tex;
        wgpu::TextureView view;
        std::vector<wgpu::TextureView> level_views;
        std::vector<wgpu::BindGroup> mip_bind_groups;
        uint32_t levels = 0;
    };
    BackdropTarget m_backdrop_targets[2];
    void ensure_backdrop_target(uint32_t side);
    wgpu::Sampler m_backdrop_sampler;
    wgpu::ShaderModule m_mip_shader;
    wgpu::BindGroupLayout m_mip_layout;
    wgpu::PipelineLayout m_mip_pipeline_layout;
    wgpu::RenderPipeline m_mip_pipeline;
    bool m_backdrop_ready = false;
    bool m_allow_undefined_load = false;
    // Paint-walk state: the colour of the nearest painted ancestor, and the
    // pointer as the frame reports it.
    Color m_paint_surface = colors::black;
    Rect m_base_raster_area{};
    bool m_base_raster_pending = false;
    Frame::Pointer m_pointer{};
    bool m_pointer_effects = false;
    wgpu::PipelineLayout m_blur_pipeline_layout;
    wgpu::PipelineLayout m_composite_pipeline_layout;
    wgpu::RenderPipeline m_blur_pipeline;
    wgpu::RenderPipeline m_composite_pipeline;
    wgpu::RenderPipeline m_grain_pipeline;
    wgpu::ShaderModule m_filter_shader;
    wgpu::BindGroupLayout m_filter_layout;
    wgpu::PipelineLayout m_filter_pipeline_layout;
    wgpu::RenderPipeline m_filter_pipeline;
    wgpu::RenderPipeline m_beam_pipeline;
    wgpu::RenderPipeline m_blit_pipeline;
    // Dual-filter pyramid backdrop blur (src/render/effects/blur/pyramid.wgsl).
    wgpu::ShaderModule m_pyr_shader;
    wgpu::BindGroupLayout m_pyr_layout;
    wgpu::PipelineLayout m_pyr_pipeline_layout;
    wgpu::RenderPipeline m_pyr_down_pipeline;
    wgpu::RenderPipeline m_pyr_up_pipeline;

    wgpu::Sampler m_effect_sampler;
    // Experimental compute box blur (BAMBOO_BLUR_BOX_GPU), Skia's CPU path.
    wgpu::ShaderModule m_box_shader;
    wgpu::BindGroupLayout m_box_layout;
    wgpu::PipelineLayout m_box_pipeline_layout;
    wgpu::ComputePipeline m_box_h_pipeline;
    wgpu::ComputePipeline m_box_v_pipeline;
    wgpu::Buffer m_effect_params;
    uint64_t m_effect_params_capacity = 0;
    uint32_t m_effect_param_slots = 0;
    // ── Public GPU layer + custom GPU surfaces ───────────────────────────
    std::shared_ptr<bamboo::gpu::Device> m_gpu;
    std::shared_ptr<bamboo::gpu::PipelineCache> m_gpu_pipelines;
    bool m_custom_surface_ready = false;
    bamboo::gpu::ShaderModule m_surface_composite_shader;
    bamboo::gpu::BindGroupLayout m_surface_composite_layout;
    bamboo::gpu::Pipeline m_surface_composite_pipeline;
    bamboo::gpu::Sampler m_surface_sampler;
    bamboo::gpu::Texture m_surface_white_texture;
    bamboo::gpu::TextureView m_surface_white_view;
    bamboo::gpu::BindGroupLayout m_shader_surface_layout;
    bamboo::gpu::Buffer m_surface_instances;
    uint64_t m_surface_instance_capacity = 0;
    uint64_t m_surface_instance_generation = 1;
    uint32_t m_surface_instance_slots = 0;
    uint32_t m_surface_frame = 0;
    struct CustomSurfaceTarget {
        uint32_t width = 0;
        uint32_t height = 0;
        bamboo::gpu::Texture texture;
        bamboo::gpu::TextureView view;
        wgpu::Texture raw_texture;
        wgpu::TextureView raw_view;
        wgpu::BindGroup composite_bg;
        uint64_t composite_bg_generation = 0;
        // Shader surface resources: state-pass plan + deterministic runtime.
        std::shared_ptr<ShaderSurfaceGpuPlan> surface_plan;
        std::shared_ptr<SurfaceRuntime> surface_runtime;
        uint64_t surface_instance_id = 0;
        bool failed = false;
        bool logged_error = false;
        uint32_t last_used_frame = 0;
        // Scene3D offscreen target (RGBA8Unorm + Depth32Float) and cached view.
        bamboo::gpu::OffscreenTarget scene_target;
        bamboo::gpu::TextureView scene_color_view;
        wgpu::TextureView scene_raw_view;
        // NativeSurface: pixel/shared texture cache serial and GPU_COMMANDS
        // offscreen target (host-owned, RGBA8Unorm, reused while size matches).
        bamboo::gpu::OffscreenTarget native_target;
        wgpu::TextureView native_raw_view;
        std::shared_ptr<bamboo::gpu::SharedTexture> native_shared;
        uint64_t native_serial = 0;
        uint64_t native_shared_serial = 0;
        uint32_t native_texture_format = 0;
        // ExternalDawnSurface: cached signature, invalidation generation,
        // device generation, and fixed-grid animation deadline.
        uint64_t external_sig = 0;
        uint64_t external_gen = 0;
        uint64_t external_device_generation = 0;
        double external_next_time = 0.0;
        bool external_has_rendered = false;
    };
    std::unordered_map<std::string, CustomSurfaceTarget> m_custom_targets;
    // Weak references to every ExternalDawnSurface painted at least once, so
    // shutdown can notify detached surfaces too without extending lifetime.
    std::unordered_map<const CustomPaintSource*,
                       std::weak_ptr<const CustomPaintSource>>
        m_external_dawn_sources;
    // Shared textures accessed by NativeSurface during this frame; end_access()
    // runs after the frame's command buffer is submitted.
    std::vector<std::shared_ptr<bamboo::gpu::SharedTexture>> m_pending_native_shared_textures;
    std::shared_ptr<bamboo::scene3d::SceneRenderer> m_scene_renderer;

    // Data-driven post effect chain resources.
    struct PostEffectGpu {
        std::vector<bamboo::gpu::Pipeline> pipelines{};
        std::vector<std::string> vertex_entries{};
        std::vector<std::string> fragment_entries{};
        bool failed = false;
        bool logged = false;
    };
    bool m_post_layout_ready = false;
    bamboo::gpu::BindGroupLayout m_post_layout;
    std::unordered_map<std::string, PostEffectGpu> m_post_gpus;
    wgpu::Texture m_post_source;
    wgpu::Texture m_post_a;
    wgpu::Texture m_post_b;
    wgpu::TextureView m_post_source_view;
    wgpu::TextureView m_post_a_view;
    wgpu::TextureView m_post_b_view;
    uint32_t m_post_source_w = 0;
    uint32_t m_post_source_h = 0;
    uint32_t m_post_scratch_w = 0;
    uint32_t m_post_scratch_h = 0;

    void paint_canvas_batches(const bamboo::canvas::Canvas2D& canvas, const Rect& box,
                              const Rect& layout_rect, const Style& paint_style, float opacity,
                              bool any_xform, const Mat4& node_xform, const Rect& clip,
                              bool has_clip, float scale, double now_seconds,
                              std::vector<RectInstance>& rects,
                              std::vector<GlyphInstance>& glyphs,
                              std::vector<ImageInstance>& images,
                              std::vector<ImageInstance>& rasters,
                              std::vector<const ImageCache::Frame*>& raster_images,
                              std::vector<float>& tris,
                              bamboo::gpu::AaInstanceList& aa);

    // Target the current frame draws into. Backdrop effects render to the
    // scene texture; capture-free post effects such as BorderBeam can draw
    // straight to the swapchain/retained target without forcing a scene
    // texture and a fullscreen blit.
    wgpu::TextureView m_effect_target;
    // Backdrop copy source for the current frame: the swapchain drawable or
    // retained texture being rendered, not a separate full-frame scene target.
    wgpu::Texture m_capture_source;
    wgpu::TextureView m_capture_view;
    uint32_t m_capture_w = 0;
    uint32_t m_capture_h = 0;
    uint32_t m_target_w = 0;
    uint32_t m_target_h = 0;
    wgpu::Texture m_scene;
    wgpu::TextureView m_scene_view;
    uint32_t m_scene_w = 0;
    uint32_t m_scene_h = 0;
    std::vector<BlurTarget> m_blur_targets;
    // Filtered backdrop kept across frames, one slot per barrier. When the
    // backdrop fingerprint and the barrier parameters are unchanged the copy
    // and both blur passes are skipped and only the composite runs.
    struct BlurCacheSlot {
        uint64_t key = 0;
        wgpu::Texture texture;
        wgpu::TextureView view;
        uint32_t w = 0;
        uint32_t h = 0;
    };
    std::vector<BlurCacheSlot> m_blur_cache;
    uint32_t m_blur_op_index = 0;
    uint64_t m_frame_key = 0;
    // Partial-frame damage (path-retained scene): the last presented frame
    // is kept in m_retained; only rects whose node signatures changed
    // (keyed by structural path, not recycled index) are repainted.
    struct PrevEntry {
        Rect rect{};
        // Bounds of this node and its subtree including visual overflow
        // (shadow blur/dispersion, border-beam glow). Partial damage must
        // repaint and clear the full painted area, not only the layout box.
        Rect sub_rect{};
        uint64_t hash = 0;
        // Generation in which this prev entry was matched by the current
        // frame's walk; unmatched entries are deletions (no second find).
        uint32_t stamp = 0;
        // Fold of this node's hash with every descendant's sub_hash: equal
        // sub_hash at the same path means the whole painted subtree is
        // unchanged, so paint() can skip it when it misses all damage.
        uint64_t sub_hash = 0;
        NodeId node_id = 0;
        // Preorder (paint-order) sequence number from the snapshot walk.
        uint32_t dfs_index = 0;
        // Raw (pre-animation) position + scroll offsets, for recovering the
        // translation-invariant paint hash (hash ^ pos_key(...)).
        float raw_x = 0.0f;
        float raw_y = 0.0f;
        float scroll_x = 0.0f;
        float scroll_y = 0.0f;
        // Clip in effect for this node's children (mirrors paint()).
        Rect child_clip{};
        bool has_child_clip = false;
        // Set during the comparison loop: this entry's counterpart in the
        // previous snapshot (nullptr when new). Reused by the
        // scroll-translation verification instead of re-finding by path.
        const PrevEntry* prev_match = nullptr;
    };
    // Keys are views into m_prev_arena chunks (sealed once full, so the
    // buffers behind the views never move while a snapshot references them).
    // Both maps share a pool resource so clear/refill reuses node blocks
    // instead of calling malloc/free per node every frame.
    using SnapshotMap = std::pmr::unordered_map<std::string_view, PrevEntry>;
    std::pmr::unsynchronized_pool_resource m_snapshot_pool;
    SnapshotMap m_prev_snapshot{&m_snapshot_pool};
    std::deque<std::string> m_prev_arena;
    // Reused working snapshot/arena buffers (swapped with prev each frame) so
    // steady-state scroll frames do not allocate a path map/arena per frame.
    SnapshotMap m_work_snapshot{&m_snapshot_pool};
    // Current snapshot entries in paint order (and indexed by node id), used
    // to build precise per-effect backdrop fingerprints during encoding.
    std::vector<const PrevEntry*> m_current_entries_dfs;
    std::vector<const PrevEntry*> m_current_entry_by_node;
    bool m_snapshot_active = false;
    std::deque<std::string> m_work_arena;
    std::string m_snapshot_scratch;
    uint64_t m_prev_global_hash = 0;
    uint64_t m_retained_global_hash = 0;
    uint32_t m_snapshot_gen = 1;
    bool m_prev_had_blur = false;
    wgpu::Texture m_retained;
    wgpu::TextureView m_retained_view;
    uint32_t m_retained_w = 0;
    uint32_t m_retained_h = 0;
    bool m_retained_valid = false;
    std::vector<Rect> m_damage;
    Rect m_damage_union{};
    bool m_partial = false;
    // Visible dynamic textures tracked by key/generation/size (dynamic_tracker).
    std::vector<VisibleDynamicTexture> m_prev_visible_dynamic;
    std::vector<VisibleDynamicTexture> m_next_visible_dynamic;
    bool m_damage_full = false;
    bool m_damage_cleared = false;
    // Unchanged subtrees that can be skipped when they miss the damage
    // rects: node id -> subtree visual bounds (with shadow overflow).
    // Stamped flat vectors avoid per-node hash node allocation every frame.
    std::vector<Rect> m_skip_bounds;
    std::vector<uint32_t> m_skip_gen;
    uint32_t m_skip_valid_gen = 0;
    // Scroll-translation reuse for the current frame (see render()): copy
    // the retained region shifted via the scene texture, repaint strips.
    bool m_translate_active = false;
    uint32_t m_translate_src_x = 0, m_translate_src_y = 0;
    uint32_t m_translate_dst_x = 0, m_translate_dst_y = 0;
    uint32_t m_translate_w = 0, m_translate_h = 0;
};

} // namespace bamboo::render
