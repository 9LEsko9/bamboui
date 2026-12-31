//! Deterministic random dashboard benchmark scene for egui/eframe.
//!
//! Mirrors `BamboUI/examples/random_bench` and GPUI's
//! `crates/gpui/examples/random_bench.rs`: same seed, same 25 cards, same
//! palette, same 32-bar live footer and same window size. Set `BENCH_ANIM=0`
//! for an idle/static run (no periodic repaint) or `BENCH_ANIM=1` (default)
//! for the 60 Hz animated run.

use std::io::Write as _;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::time::{Duration, Instant};

use eframe::egui::{
    self, Align2, Color32, CornerRadius, FontId, Painter, Pos2, Rect, Stroke, StrokeKind, pos2,
    vec2,
};

const CARDS: usize = 25;
const BARS: usize = 32;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

const BG: Color32 = color(0x0B1018);
const SURFACE: Color32 = color(0x111A24);
const SURFACE_ALT: Color32 = color(0x1C2836);
const BORDER: Color32 = color(0x1E2C3B);
const FG: Color32 = color(0xE8F1FA);
const MUTED: Color32 = color(0x8FA3B8);
const TITLE: Color32 = color(0xF1F5F9);
const SUBTITLE: Color32 = color(0x7C8CA0);
const PILL_BG: Color32 = color(0x121B26);
const PILL_BORDER: Color32 = color(0x243446);
const PILL_FG: Color32 = color(0x9FB3C8);
const FOOTER_FG: Color32 = color(0xD7E3EF);

const fn color(hex: u32) -> Color32 {
    Color32::from_rgb((hex >> 16) as u8, (hex >> 8) as u8, hex as u8)
}

#[derive(Clone, Copy)]
struct CardData {
    value: u32,
    progress: u32,
    accent: usize,
    #[allow(dead_code)]
    code: u32,
}

fn next_rand(state: &mut u32) -> u32 {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    *state
}

fn generate_cards() -> [CardData; CARDS] {
    let mut state: u32 = 0x5EED_1234;
    std::array::from_fn(|_| CardData {
        value: next_rand(&mut state) % 1000,
        progress: next_rand(&mut state) % 101,
        accent: (next_rand(&mut state) % 8) as usize,
        code: next_rand(&mut state) % 9000 + 1000,
    })
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Weight {
    Regular,
    Medium,
    SemiBold,
    Bold,
}

/// egui's default fonts have no weight axis (`FontId` only has size + family),
/// so medium/semibold/bold are approximated by a small second pass.
fn draw_text(
    painter: &Painter,
    pos: Pos2,
    align: Align2,
    text: &str,
    size: f32,
    color: Color32,
    weight: Weight,
) -> Rect {
    let font_id = FontId::proportional(size);
    let galley = painter.layout_no_wrap(text.to_owned(), font_id, color);
    let rect = align.anchor_size(pos, galley.size());
    painter.galley(rect.min, galley.clone(), color);
    let faux_bold_offset = match weight {
        Weight::Regular => 0.0,
        Weight::Medium => 0.3,
        Weight::SemiBold => 0.5,
        Weight::Bold => 0.8,
    };
    if faux_bold_offset > 0.0 {
        painter.galley(rect.min + vec2(faux_bold_offset, 0.0), galley, color);
    }
    rect
}

fn measure_text(painter: &Painter, text: &str, size: f32) -> egui::Vec2 {
    painter
        .layout_no_wrap(text.to_owned(), FontId::proportional(size), Color32::WHITE)
        .size()
}

fn draw_card(painter: &Painter, rect: Rect, index: usize, data: CardData) {
    let accent = color(PALETTE[data.accent % PALETTE.len()]);
    painter.rect(
        rect,
        CornerRadius::same(12),
        SURFACE,
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );

    let inner = rect.shrink(12.0);

    let title = format!("Item {:02}", index + 1);
    let title_font = FontId::proportional(11.0);
    let title_h = painter
        .layout_no_wrap(title.clone(), title_font, MUTED)
        .size()
        .y;
    draw_text(
        painter,
        inner.left_top(),
        Align2::LEFT_TOP,
        &title,
        11.0,
        MUTED,
        Weight::Medium,
    );
    // 8x8 accent dot, right-aligned and vertically centered in the top row.
    let dot_center = pos2(
        inner.right() - 4.0,
        inner.top() + (title_h - 8.0) / 2.0 + 4.0,
    );
    painter.circle_filled(dot_center, 4.0, accent);

    let value = format!("{:03}", data.value);
    let value_h = painter
        .layout_no_wrap(value.clone(), FontId::proportional(24.0), FG)
        .size()
        .y;
    let progress_label = format!("{:03}%", data.progress);
    let progress_label_size = measure_text(painter, &progress_label, 10.0);
    let bottom_h = progress_label_size.y.max(5.0);

    // flex_col + justify_between: top row pinned to top, bottom row pinned to
    // bottom, value and free space shared evenly between them.
    let free = (inner.height() - title_h - value_h - bottom_h).max(0.0);
    let value_y = inner.top() + title_h + free / 2.0;
    draw_text(
        painter,
        pos2(inner.left(), value_y),
        Align2::LEFT_TOP,
        &value,
        24.0,
        FG,
        Weight::Bold,
    );

    let bottom_top = inner.bottom() - bottom_h;
    let row_center_y = bottom_top + bottom_h / 2.0;
    let track_h = 5.0;
    let track_y = row_center_y - track_h / 2.0;
    let track_w = (inner.width() - progress_label_size.x - 8.0).max(0.0);
    let track_rect = Rect::from_min_size(pos2(inner.left(), track_y), vec2(track_w, track_h));
    painter.rect_filled(track_rect, CornerRadius::same(3), SURFACE_ALT);

    let fill_w = track_w * (data.progress as f32 / 100.0);
    if fill_w > 0.0 {
        let fill_rect = Rect::from_min_size(pos2(inner.left(), track_y), vec2(fill_w, track_h));
        let clipped = painter.with_clip_rect(track_rect);
        clipped.rect_filled(fill_rect, CornerRadius::same(3), accent);
    }

    draw_text(
        painter,
        pos2(inner.right(), row_center_y),
        Align2::RIGHT_CENTER,
        &progress_label,
        10.0,
        MUTED,
        Weight::Regular,
    );
}

fn draw_scene(painter: &Painter, screen: Rect, cards: &[CardData; CARDS], frame: u64) {
    painter.rect_filled(screen, CornerRadius::same(0), BG);

    let content_x = screen.left() + 24.0;
    let content_y = screen.top() + 24.0;
    let content_w = (screen.width() - 48.0).max(0.0);

    // Header: height 46, items center, justify between.
    let header_y = content_y;
    let title = "Random UI Benchmark";
    let subtitle = "seed 0x5EED1234 · 25 cards · 32 bars";
    let title_size = measure_text(painter, title, 24.0);
    let subtitle_size = measure_text(painter, subtitle, 11.0);
    let title_col_h = title_size.y + 2.0 + subtitle_size.y;
    let title_col_y = header_y + (46.0 - title_col_h) / 2.0;
    draw_text(
        painter,
        pos2(content_x, title_col_y),
        Align2::LEFT_TOP,
        title,
        24.0,
        TITLE,
        Weight::Bold,
    );
    draw_text(
        painter,
        pos2(content_x, title_col_y + title_size.y + 2.0),
        Align2::LEFT_TOP,
        subtitle,
        11.0,
        SUBTITLE,
        Weight::Regular,
    );

    let frame_text = format!("FRAME {frame:04}");
    let frame_size = measure_text(painter, &frame_text, 12.0);
    let pill_w = frame_size.x + 24.0;
    let pill_h = 30.0;
    let pill_rect = Rect::from_min_size(
        pos2(content_x + content_w - pill_w, header_y + (46.0 - pill_h) / 2.0),
        vec2(pill_w, pill_h),
    );
    painter.rect(
        pill_rect,
        CornerRadius::same(9),
        PILL_BG,
        Stroke::new(1.0, PILL_BORDER),
        StrokeKind::Inside,
    );
    draw_text(
        painter,
        pill_rect.center(),
        Align2::CENTER_CENTER,
        &frame_text,
        12.0,
        PILL_FG,
        Weight::SemiBold,
    );

    // Grid: 5x5 cards, height 100, gap 12.
    let grid_y = header_y + 46.0 + 14.0;
    let gap = 12.0;
    let card_h = 100.0;
    let card_w = ((content_w - 4.0 * gap) / 5.0).max(0.0);
    for row in 0..5 {
        for col in 0..5 {
            let index = row * 5 + col;
            let card_rect = Rect::from_min_size(
                pos2(
                    content_x + col as f32 * (card_w + gap),
                    grid_y + row as f32 * (card_h + gap),
                ),
                vec2(card_w, card_h),
            );
            draw_card(painter, card_rect, index, cards[index]);
        }
    }

    // Footer: height 78, padding 14, radius 14.
    let footer_y = grid_y + 5.0 * card_h + 4.0 * gap + 14.0;
    let footer_rect = Rect::from_min_size(pos2(content_x, footer_y), vec2(content_w, 78.0));
    painter.rect(
        footer_rect,
        CornerRadius::same(14),
        SURFACE,
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );
    let inner = footer_rect.shrink(14.0);

    let live_title = "LIVE SIGNAL";
    let live_frame = format!("frame {frame:04}");
    let live_title_size = measure_text(painter, live_title, 9.5);
    let live_frame_size = measure_text(painter, &live_frame, 11.0);
    let live_h = live_title_size.y + 2.0 + live_frame_size.y;
    let live_y = inner.top() + (inner.height() - live_h) / 2.0;
    draw_text(
        painter,
        pos2(inner.left(), live_y),
        Align2::LEFT_TOP,
        live_title,
        9.5,
        MUTED,
        Weight::SemiBold,
    );
    draw_text(
        painter,
        pos2(inner.left(), live_y + live_title_size.y + 2.0),
        Align2::LEFT_TOP,
        &live_frame,
        11.0,
        FOOTER_FG,
        Weight::Regular,
    );

    // Right: 32 flex bars, gap 3, height 46, items end.
    let bars_x = inner.left() + 118.0 + 14.0;
    let bars_w = (inner.width() - 118.0 - 14.0).max(0.0);
    let bars_h = 46.0;
    let bars_y = inner.top() + (inner.height() - bars_h) / 2.0;
    let bar_gap = 3.0;
    let bar_w = ((bars_w - (BARS as f32 - 1.0) * bar_gap) / BARS as f32).max(0.0);
    for i in 0..BARS {
        let h = 8.0 + ((i * 17 + frame as usize * 7) % 37) as f32;
        let bar_rect = Rect::from_min_size(
            pos2(
                bars_x + i as f32 * (bar_w + bar_gap),
                bars_y + bars_h - h,
            ),
            vec2(bar_w, h),
        );
        painter.rect_filled(
            bar_rect,
            CornerRadius::same(3),
            color(PALETTE[i % PALETTE.len()]),
        );
    }
}

struct RandomBench {
    cards: [CardData; CARDS],
    ticks: Arc<AtomicU64>,
    stop: Arc<AtomicBool>,
    animate: bool,
    timer_started: bool,
    started: Instant,
    printed_first_render: bool,
    printed_backend: bool,
}

impl RandomBench {
    fn new(started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM")
            .map(|v| v != "0")
            .unwrap_or(true);
        Self {
            cards: generate_cards(),
            ticks: Arc::new(AtomicU64::new(0)),
            stop: Arc::new(AtomicBool::new(false)),
            animate,
            timer_started: false,
            started,
            printed_first_render: false,
            printed_backend: false,
        }
    }

    fn start_timer(&mut self, ctx: egui::Context) {
        if !self.animate || self.timer_started {
            return;
        }
        self.timer_started = true;
        let ticks = Arc::clone(&self.ticks);
        let stop = Arc::clone(&self.stop);
        std::thread::spawn(move || {
            while !stop.load(Ordering::Relaxed) {
                std::thread::sleep(Duration::from_micros(16_667));
                if stop.load(Ordering::Relaxed) {
                    break;
                }
                ticks.fetch_add(1, Ordering::Relaxed);
                ctx.request_repaint();
            }
        });
    }
}

impl eframe::App for RandomBench {
    fn ui(&mut self, ui: &mut egui::Ui, frame: &mut eframe::Frame) {
        if !self.printed_first_render {
            self.printed_first_render = true;
            println!("FIRST_RENDER_US {}", self.started.elapsed().as_micros());
            let _ = std::io::stdout().flush();
        }
        if !self.printed_backend {
            self.printed_backend = true;
            if let Some(render_state) = frame.wgpu_render_state() {
                eprintln!("BENCH_BACKEND {:?}", render_state.adapter.get_info());
            }
        }

        self.start_timer(ui.ctx().clone());

        let frame_idx = self.ticks.load(Ordering::Relaxed);
        let screen = ui.max_rect();
        draw_scene(ui.painter(), screen, &self.cards, frame_idx);
    }

    fn clear_color(&self, _visuals: &egui::Visuals) -> [f32; 4] {
        BG.to_normalized_gamma_f32()
    }

    fn on_exit(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
    }
}

fn main() -> eframe::Result {
    let started = Instant::now();
    let mut wgpu_options = eframe::WgpuConfiguration::default();
    if let eframe::egui_wgpu::WgpuSetup::CreateNew(ref mut setup) = wgpu_options.wgpu_setup {
        // Use the same Vulkan path as BamboUI. Ivy Bridge's Mesa hasvk reports
        // conformanceVersion 0.0.0.0, so wgpu hides it unless this flag is set;
        // without it wgpu silently falls back to OpenGL or llvmpipe.
        setup.instance_descriptor.backends = eframe::wgpu::Backends::VULKAN;
        setup.instance_descriptor.flags |=
            eframe::wgpu::InstanceFlags::ALLOW_UNDERLYING_NONCOMPLIANT_ADAPTER;
    }
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("egui Random Benchmark")
            .with_inner_size([1080.0, 760.0]),
        centered: true,
        wgpu_options,
        ..Default::default()
    };
    eframe::run_native(
        "egui Random Benchmark",
        options,
        Box::new(move |cc| {
            // Fixed 1:1 point-to-pixel scale for the benchmark scene.
            cc.egui_ctx.set_zoom_factor(1.0);
            Ok(Box::new(RandomBench::new(started)))
        }),
    )
}
