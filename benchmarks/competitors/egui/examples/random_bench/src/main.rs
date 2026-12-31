//! Deterministic random dashboard benchmark scene for egui/eframe — v6 optimized.
//!
//! Mirrors `BamboUI/examples/random_bench` and GPUI's `random_bench`: same
//! seed, 25 static cards, palette, 32-bar live footer and window size. Static
//! scene text galleys (header, footer label and all 25 card texts) and card
//! geometry are cached; per tick only the two frame texts and 32 bars are
//! drawn. Set `BENCH_ANIM=0` for an idle/static run (no periodic repaint) or
//! `BENCH_ANIM=1` (default) for the 60 Hz animated run.

use std::io::Write as _;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::time::{Duration, Instant};

use eframe::egui::{
    self, Align2, Color32, CornerRadius, FontId, Galley, Painter, Pos2, Rect, Stroke, StrokeKind,
    pos2, vec2,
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

struct CardGalleys {
    title: Arc<Galley>,
    value: Arc<Galley>,
    progress: Arc<Galley>,
}

struct SceneCache {
    screen: Rect,
    title: Arc<Galley>,
    subtitle: Arc<Galley>,
    live_title: Arc<Galley>,
    cards: Vec<CardGalleys>,
    title_h: f32,
    subtitle_h: f32,
    live_title_h: f32,
    live_frame_h: f32,
    card_title_h: f32,
    card_value_h: f32,
    card_progress_h: f32,
    progress_w: Vec<f32>,
    card_rects: Vec<Rect>,
    footer_rect: Rect,
    footer_inner: Rect,
}

impl SceneCache {
    fn build(ctx: &egui::Context, screen: Rect, cards: &[CardData; CARDS]) -> Self {
        let lay = |text: String, size: f32, color: Color32| -> Arc<Galley> {
            ctx.fonts_mut(|f| f.layout_no_wrap(text, FontId::proportional(size), color))
        };
        let title = lay("Random UI Benchmark".to_owned(), 24.0, TITLE);
        let subtitle = lay(
            "seed 0x5EED1234 · 25 cards · 32 bars".to_owned(),
            11.0,
            SUBTITLE,
        );
        let live_title = lay("LIVE SIGNAL".to_owned(), 9.5, MUTED);
        let live_frame_probe = lay("frame 0000".to_owned(), 11.0, FOOTER_FG);
        let title_h = title.size().y;
        let subtitle_h = subtitle.size().y;
        let live_title_h = live_title.size().y;
        let live_frame_h = live_frame_probe.size().y;

        let mut card_galleys = Vec::with_capacity(CARDS);
        let mut progress_w = Vec::with_capacity(CARDS);
        for (index, data) in cards.iter().enumerate() {
            let title = lay(format!("Item {:02}", index + 1), 11.0, MUTED);
            let value = lay(format!("{:03}", data.value), 24.0, FG);
            let progress = lay(format!("{:03}%", data.progress), 10.0, MUTED);
            progress_w.push(progress.size().x);
            card_galleys.push(CardGalleys {
                title,
                value,
                progress,
            });
        }
        let card_title_h = card_galleys
            .first()
            .map_or(0.0, |g| g.title.size().y);
        let card_value_h = card_galleys
            .first()
            .map_or(0.0, |g| g.value.size().y);
        let card_progress_h = card_galleys
            .first()
            .map_or(0.0, |g| g.progress.size().y);

        let content_x = screen.left() + 24.0;
        let content_y = screen.top() + 24.0;
        let content_w = (screen.width() - 48.0).max(0.0);
        let grid_y = content_y + 46.0 + 14.0;
        let gap = 12.0;
        let card_h = 100.0;
        let card_w = ((content_w - 4.0 * gap) / 5.0).max(0.0);
        let mut card_rects = Vec::with_capacity(CARDS);
        for row in 0..5 {
            for col in 0..5 {
                card_rects.push(Rect::from_min_size(
                    pos2(
                        content_x + col as f32 * (card_w + gap),
                        grid_y + row as f32 * (card_h + gap),
                    ),
                    vec2(card_w, card_h),
                ));
            }
        }
        let footer_y = grid_y + 5.0 * card_h + 4.0 * gap + 14.0;
        let footer_rect = Rect::from_min_size(pos2(content_x, footer_y), vec2(content_w, 78.0));
        let footer_inner = footer_rect.shrink(14.0);

        Self {
            screen,
            title,
            subtitle,
            live_title,
            cards: card_galleys,
            title_h,
            subtitle_h,
            live_title_h,
            live_frame_h,
            card_title_h,
            card_value_h,
            card_progress_h,
            progress_w,
            card_rects,
            footer_rect,
            footer_inner,
        }
    }
}

fn draw_galley(
    painter: &Painter,
    pos: Pos2,
    align: Align2,
    galley: &Arc<Galley>,
    color: Color32,
    weight: Weight,
) -> Rect {
    let rect = align.anchor_size(pos, galley.size());
    painter.galley(rect.min, galley.clone(), color);
    let faux_bold_offset = match weight {
        Weight::Regular => 0.0,
        Weight::Medium => 0.3,
        Weight::SemiBold => 0.5,
        Weight::Bold => 0.8,
    };
    if faux_bold_offset > 0.0 {
        painter.galley(rect.min + vec2(faux_bold_offset, 0.0), galley.clone(), color);
    }
    rect
}

fn draw_card(
    painter: &Painter,
    rect: Rect,
    index: usize,
    data: CardData,
    cache: &SceneCache,
) {
    let accent = color(PALETTE[data.accent % PALETTE.len()]);
    painter.rect(
        rect,
        CornerRadius::same(12),
        SURFACE,
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );

    let inner = rect.shrink(12.0);
    let galleys = &cache.cards[index];

    draw_galley(
        painter,
        inner.left_top(),
        Align2::LEFT_TOP,
        &galleys.title,
        MUTED,
        Weight::Medium,
    );
    // 8x8 accent dot, right-aligned and vertically centered in the top row.
    let dot_center = pos2(
        inner.right() - 4.0,
        inner.top() + (cache.card_title_h - 8.0) / 2.0 + 4.0,
    );
    painter.circle_filled(dot_center, 4.0, accent);

    let bottom_h = cache.card_progress_h.max(5.0);
    let free = (inner.height() - cache.card_title_h - cache.card_value_h - bottom_h).max(0.0);
    let value_y = inner.top() + cache.card_title_h + free / 2.0;
    draw_galley(
        painter,
        pos2(inner.left(), value_y),
        Align2::LEFT_TOP,
        &galleys.value,
        FG,
        Weight::Bold,
    );

    let bottom_top = inner.bottom() - bottom_h;
    let row_center_y = bottom_top + bottom_h / 2.0;
    let track_h = 5.0;
    let track_y = row_center_y - track_h / 2.0;
    let track_w = (inner.width() - cache.progress_w[index] - 8.0).max(0.0);
    let track_rect = Rect::from_min_size(pos2(inner.left(), track_y), vec2(track_w, track_h));
    painter.rect_filled(track_rect, CornerRadius::same(3), SURFACE_ALT);

    let fill_w = track_w * (data.progress as f32 / 100.0);
    if fill_w > 0.0 {
        let fill_rect = Rect::from_min_size(pos2(inner.left(), track_y), vec2(fill_w, track_h));
        let clipped = painter.with_clip_rect(track_rect);
        clipped.rect_filled(fill_rect, CornerRadius::same(3), accent);
    }

    draw_galley(
        painter,
        pos2(inner.right(), row_center_y),
        Align2::RIGHT_CENTER,
        &galleys.progress,
        MUTED,
        Weight::Regular,
    );
}

fn draw_scene(
    painter: &Painter,
    screen: Rect,
    cards: &[CardData; CARDS],
    cache: &SceneCache,
    frame: u64,
    frame_galley: &Arc<Galley>,
    live_frame_galley: &Arc<Galley>,
) {
    painter.rect_filled(screen, CornerRadius::same(0), BG);

    let content_x = screen.left() + 24.0;
    let content_y = screen.top() + 24.0;
    let content_w = (screen.width() - 48.0).max(0.0);

    // Header: height 46, items center, justify between.
    let header_y = content_y;
    let title_col_h = cache.title_h + 2.0 + cache.subtitle_h;
    let title_col_y = header_y + (46.0 - title_col_h) / 2.0;
    draw_galley(
        painter,
        pos2(content_x, title_col_y),
        Align2::LEFT_TOP,
        &cache.title,
        TITLE,
        Weight::Bold,
    );
    draw_galley(
        painter,
        pos2(content_x, title_col_y + cache.title_h + 2.0),
        Align2::LEFT_TOP,
        &cache.subtitle,
        SUBTITLE,
        Weight::Regular,
    );

    let frame_size = frame_galley.size();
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
    draw_galley(
        painter,
        pill_rect.center(),
        Align2::CENTER_CENTER,
        frame_galley,
        PILL_FG,
        Weight::SemiBold,
    );

    for (index, rect) in cache.card_rects.iter().enumerate() {
        draw_card(painter, *rect, index, cards[index], cache);
    }

    let footer_rect = cache.footer_rect;
    painter.rect(
        footer_rect,
        CornerRadius::same(14),
        SURFACE,
        Stroke::new(1.0, BORDER),
        StrokeKind::Inside,
    );
    let inner = cache.footer_inner;

    let live_h = cache.live_title_h + 2.0 + cache.live_frame_h;
    let live_y = inner.top() + (inner.height() - live_h) / 2.0;
    draw_galley(
        painter,
        pos2(inner.left(), live_y),
        Align2::LEFT_TOP,
        &cache.live_title,
        MUTED,
        Weight::SemiBold,
    );
    draw_galley(
        painter,
        pos2(inner.left(), live_y + cache.live_title_h + 2.0),
        Align2::LEFT_TOP,
        live_frame_galley,
        FOOTER_FG,
        Weight::Regular,
    );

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
    cache: Option<SceneCache>,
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
            cache: None,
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
        let rebuild = self
            .cache
            .as_ref()
            .is_none_or(|cache| cache.screen != screen);
        if rebuild {
            self.cache = Some(SceneCache::build(ui.ctx(), screen, &self.cards));
        }
        let frame_text = format!("FRAME {frame_idx:04}");
        let live_text = format!("frame {frame_idx:04}");
        let frame_galley = ui.ctx().fonts_mut(|fonts| {
            fonts.layout_no_wrap(frame_text, FontId::proportional(12.0), PILL_FG)
        });
        let live_frame_galley = ui.ctx().fonts_mut(|fonts| {
            fonts.layout_no_wrap(live_text, FontId::proportional(11.0), FOOTER_FG)
        });
        let cache = self.cache.as_ref().expect("scene cache");
        draw_scene(
            ui.painter(),
            screen,
            &self.cards,
            cache,
            frame_idx,
            &frame_galley,
            &live_frame_galley,
        );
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
