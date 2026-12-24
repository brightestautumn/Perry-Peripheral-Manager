use crate::color::{ColorScheme, lerp_color};
use crate::components::card::paint_m3_tile_elevation;
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Elevation, M3Shape, M3Type};
use egui::{
    Align2, Color32, ColorImage, CursorIcon, FontId, Pos2, Rect, Sense, Shape, Stroke,
    TextureHandle, TextureOptions, Ui, pos2, vec2,
};
use perry_sdk::{ControlBindingState, ControlInputSpec, DeviceCategory, LightingEffectSpec};
use resvg::tiny_skia::{Pixmap, Transform};
use resvg::usvg;
use std::collections::HashMap;
use std::path::Path;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CanvasMode {
    ThumbnailOnly,
    ControlsOverlay,
}

#[derive(Clone)]
pub struct CachedArtwork {
    pub view_box: Rect,
    /// Normalized `(0..1)` bounding box of visible opaque pixels for tight thumbnail framing.
    pub content_uv: Rect,
    pub base_tex: Option<TextureHandle>,
}

impl CachedArtwork {
    pub fn content_aspect(&self) -> f32 {
        let cw = (self.view_box.width() * self.content_uv.width()).max(1.0);
        let ch = (self.view_box.height() * self.content_uv.height()).max(1.0);
        cw / ch
    }

    fn from_path(ctx: &egui::Context, path: &str) -> Option<Self> {
        let p = Path::new(path);
        if !p.exists() {
            return None;
        }
        let ext = p
            .extension()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();
        if ext == "svg" {
            let bytes = std::fs::read(p).ok()?;
            let opts = usvg::Options::default();
            let resolvers = usvg::Resolvers::default();
            let tree = usvg::Tree::from_data(&bytes, &opts, &resolvers).ok()?;
            let sz = tree.size();
            let vw = sz.width().max(1.0);
            let vh = sz.height().max(1.0);
            let scale = (640.0 / vw.max(vh)).clamp(0.5, 3.0);
            let pw = (vw * scale).ceil().max(16.0) as u32;
            let ph = (vh * scale).ceil().max(16.0) as u32;
            let mut pixmap = Pixmap::new(pw, ph)?;
            resvg::render(&tree, Transform::from_scale(scale, scale), &mut pixmap.as_mut());
            let mut min_x = pw;
            let mut min_y = ph;
            let mut max_x = 0u32;
            let mut max_y = 0u32;
            let pixels: Vec<Color32> = pixmap
                .pixels()
                .iter()
                .enumerate()
                .map(|(idx, px)| {
                    if px.alpha() > 16 {
                        let x = (idx as u32) % pw;
                        let y = (idx as u32) / pw;
                        min_x = min_x.min(x);
                        min_y = min_y.min(y);
                        max_x = max_x.max(x);
                        max_y = max_y.max(y);
                    }
                    Color32::from_rgba_premultiplied(px.red(), px.green(), px.blue(), px.alpha())
                })
                .collect();
            let content_uv = if max_x > min_x && max_y > min_y {
                Rect::from_min_max(
                    pos2(min_x as f32 / pw as f32, min_y as f32 / ph as f32),
                    pos2((max_x + 1) as f32 / pw as f32, (max_y + 1) as f32 / ph as f32),
                )
            } else {
                Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0))
            };
            let ci = ColorImage::new([pw as usize, ph as usize], pixels);
            let base_tex = ctx.load_texture(format!("svg:{path}"), ci, TextureOptions::LINEAR);
            Some(Self {
                view_box: Rect::from_min_size(pos2(0.0, 0.0), vec2(vw, vh)),
                content_uv,
                base_tex: Some(base_tex),
            })
        } else {
            let mut decoded = image::open(p).ok()?;
            // Downscale oversized artwork on load to keep GPU & heap memory lean.
            if decoded.width().max(decoded.height()) > 640 {
                decoded = decoded.resize(640, 640, image::imageops::FilterType::Triangle);
            }
            let img = decoded.to_rgba8();
            let (w, h) = img.dimensions();
            let raw = img.as_raw();
            let mut min_x = w;
            let mut min_y = h;
            let mut max_x = 0u32;
            let mut max_y = 0u32;
            for y in 0..h {
                for x in 0..w {
                    let a = raw[((y * w + x) * 4 + 3) as usize];
                    if a > 16 {
                        min_x = min_x.min(x);
                        min_y = min_y.min(y);
                        max_x = max_x.max(x);
                        max_y = max_y.max(y);
                    }
                }
            }
            let content_uv = if max_x > min_x && max_y > min_y {
                Rect::from_min_max(
                    pos2(min_x as f32 / w.max(1) as f32, min_y as f32 / h.max(1) as f32),
                    pos2((max_x + 1) as f32 / w.max(1) as f32, (max_y + 1) as f32 / h.max(1) as f32),
                )
            } else {
                Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0))
            };
            let ci = ColorImage::from_rgba_unmultiplied([w as usize, h as usize], raw);
            let tex = ctx.load_texture(format!("img:{path}"), ci, TextureOptions::LINEAR);
            Some(Self {
                view_box: Rect::from_min_size(pos2(0.0, 0.0), vec2(w.max(1) as f32, h.max(1) as f32)),
                content_uv,
                base_tex: Some(tex),
            })
        }
    }
}

#[derive(Default)]
pub struct ArtworkCache {
    entries: HashMap<String, Option<CachedArtwork>>,
}

impl ArtworkCache {
    pub fn get_or_load(&mut self, ctx: &egui::Context, path: &str) -> Option<&mut CachedArtwork> {
        if path.is_empty() {
            return None;
        }
        if !self.entries.contains_key(path) {
            let art = CachedArtwork::from_path(ctx, path);
            self.entries.insert(path.to_string(), art);
        }
        self.entries.get_mut(path)?.as_mut()
    }

    pub fn artwork_aspect(&mut self, ctx: &egui::Context, path: &str) -> Option<f32> {
        self.get_or_load(ctx, path).map(|a| a.content_aspect())
    }
}

pub struct CanvasParams<'a> {
    pub mode: CanvasMode,
    pub category: DeviceCategory,
    pub artwork_path: &'a str,
    pub inputs: &'a [ControlInputSpec],
    pub bindings: &'a [ControlBindingState],
    pub anchor_overrides: &'a HashMap<String, (f64, f64)>,
    pub selected_control: &'a str,
    pub hovered_control: &'a mut Option<String>,
    pub pick_anchors: bool,
}

pub struct CanvasOutput {
    pub clicked_control: Option<String>,
    pub clicked_anchor_rect: Option<Rect>,
    pub placed_anchor: Option<(String, f64, f64)>,
}

/// Renders either a non-interactive tightly-cropped thumbnail or the interactive M3 Expressive
/// Controls canvas with pill callouts anchored to true image coordinates.
pub fn show_device_canvas(
    ui: &mut Ui,
    cache: &mut ArtworkCache,
    size: egui::Vec2,
    params: CanvasParams<'_>,
    cs: &ColorScheme,
) -> CanvasOutput {
    let sense = match params.mode {
        CanvasMode::ThumbnailOnly => Sense::empty(),
        CanvasMode::ControlsOverlay => Sense::click() - Sense::FOCUSABLE,
    };
    let (stage, resp) = ui.allocate_exact_size(size, sense);
    let mut out = CanvasOutput {
        clicked_control: None,
        clicked_anchor_rect: None,
        placed_anchor: None,
    };

    let art_opt = cache.get_or_load(ui.ctx(), params.artwork_path);

    if params.mode == CanvasMode::ThumbnailOnly {
        if let Some(art) = art_opt {
            if let Some(tex) = &art.base_tex {
                let aspect = art.content_aspect().clamp(0.25, 4.0);
                let avail = stage.shrink(2.0);
                let mut draw_w = avail.width();
                let mut draw_h = draw_w / aspect;
                if draw_h > avail.height() {
                    draw_h = avail.height();
                    draw_w = draw_h * aspect;
                }
                let draw_rect = Rect::from_center_size(stage.center(), vec2(draw_w, draw_h));
                ui.painter()
                    .image(tex.id(), draw_rect, art.content_uv, Color32::WHITE);
                return out;
            }
        }
        let icon = match params.category {
            DeviceCategory::Mouse => IconKind::Mouse,
            DeviceCategory::Keyboard => IconKind::Keyboard,
            DeviceCategory::Gamepad => IconKind::Controller,
            DeviceCategory::Headset => IconKind::Headset,
            _ => IconKind::Devices,
        };
        paint_icon(
            ui.painter(),
            stage.center(),
            stage.width().min(stage.height()) * 0.42,
            icon,
            cs.on_surface_variant,
        );
        return out;
    }

    // ControlsOverlay: reserve wide side lanes for M3 Expressive pill callouts.
    let pill_w = ((stage.width() - 280.0) * 0.30).clamp(150.0, 212.0);
    let side_pad = pill_w + 46.0;
    let img_bounds = Rect::from_min_max(
        pos2(stage.left() + side_pad, stage.top() + 18.0),
        pos2(stage.right() - side_pad, stage.bottom() - 18.0),
    );
    let (img_rect, visible_uv) = if let Some(art) = art_opt {
        let vw = art.view_box.width().max(1.0);
        let vh = art.view_box.height().max(1.0);
        let aspect = vw / vh;
        let mut dw = img_bounds.width().max(80.0);
        let mut dh = dw / aspect;
        if dh > img_bounds.height().max(80.0) {
            dh = img_bounds.height().max(80.0);
            dw = dh * aspect;
        }
        let dr = Rect::from_center_size(img_bounds.center(), vec2(dw, dh));
        if let Some(tex) = &art.base_tex {
            ui.painter()
                .image(tex.id(), dr, Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)), Color32::WHITE);
        }
        (dr, art.content_uv)
    } else {
        let dr = Rect::from_center_size(img_bounds.center(), vec2(180.0, 260.0));
        paint_icon(ui.painter(), dr.center(), 92.0, IconKind::Mouse, cs.on_surface_variant);
        (dr, Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)))
    };
    let visible_left = img_rect.left() + img_rect.width() * visible_uv.left();
    let visible_right = img_rect.left() + img_rect.width() * visible_uv.right();

    // Anchor calibration tap mode.
    if params.pick_anchors && resp.clicked() && !params.selected_control.is_empty() {
        if let Some(p) = resp.interact_pointer_pos() {
            if img_rect.contains(p) {
                let ax = ((p.x - img_rect.left()) / img_rect.width().max(1.0)).clamp(0.02, 0.98) as f64;
                let ay = ((p.y - img_rect.top()) / img_rect.height().max(1.0)).clamp(0.02, 0.98) as f64;
                out.placed_anchor = Some((params.selected_control.to_string(), ax, ay));
            }
        }
    }

    // Partition inputs into left & right callout columns cleanly.
    let mut left_items: Vec<(Pos2, &ControlInputSpec)> = Vec::new();
    let mut right_items: Vec<(Pos2, &ControlInputSpec)> = Vec::new();
    for inp in params.inputs {
        let (ax, ay) = params
            .anchor_overrides
            .get(&inp.id)
            .copied()
            .unwrap_or((inp.anchor_x, inp.anchor_y));
        let anchor_pt = pos2(
            img_rect.left() + img_rect.width() * ax as f32,
            img_rect.top() + img_rect.height() * ay as f32,
        );
        let go_left = ax <= 0.5;
        if go_left {
            left_items.push((anchor_pt, inp));
        } else {
            right_items.push((anchor_pt, inp));
        }
    }
    left_items.sort_by(|a, b| a.0.y.total_cmp(&b.0.y));
    right_items.sort_by(|a, b| a.0.y.total_cmp(&b.0.y));

    let enabled_motion = motion_enabled(ui.ctx());
    let mut new_hover: Option<String> = None;

    let mut draw_side = |items: &[(Pos2, &ControlInputSpec)], is_left: bool| {
        if items.is_empty() {
            return;
        }
        let pill_h = 46.0;
        let min_gap = 14.0;
        let top_limit = stage.top() + 26.0;
        let bot_limit = stage.bottom() - 26.0;
        let span = (bot_limit - top_limit - pill_h).max(1.0);
        let mut ys: Vec<f32> = if items.len() == 1 {
            vec![items[0].0.y.clamp(top_limit + pill_h * 0.5, bot_limit - pill_h * 0.5)]
        } else {
            items
                .iter()
                .enumerate()
                .map(|(i, (pt, _))| {
                    let even = top_limit + pill_h * 0.5 + span * (i as f32 / (items.len() - 1) as f32);
                    (pt.y * 0.45 + even * 0.55).clamp(top_limit + pill_h * 0.5, bot_limit - pill_h * 0.5)
                })
                .collect()
        };
        for i in 1..ys.len() {
            let need = ys[i - 1] + pill_h + min_gap;
            if ys[i] < need {
                ys[i] = need;
            }
        }
        if let Some(&last) = ys.last() {
            let over = last - (bot_limit - pill_h * 0.5);
            if over > 0.0 {
                for y in &mut ys {
                    *y -= over;
                }
            }
        }

        // Keep callouts pulled closer to the visible illustration with a clean breathing gap.
        let gap_from_art = (stage.width() * 0.055).clamp(44.0, 66.0);
        let px = if is_left {
            (visible_left - gap_from_art - pill_w).max(stage.left() + 18.0)
        } else {
            (visible_right + gap_from_art).min(stage.right() - 18.0 - pill_w)
        };

        for ((anchor, inp), cy) in items.iter().zip(ys.into_iter()) {
            let pr = Rect::from_min_size(pos2(px, cy - pill_h * 0.5), vec2(pill_w, pill_h));
            let hit = ui.interact(pr, ui.scope_id().with(("ctrl_pill", &inp.id)), Sense::click());
            crate::kb_nav::set_preferred_page_first_focus(ui.ctx(), hit.id);
            crate::kb_nav::record_page_focus_candidate(ui.ctx(), hit.id);
            let selected = params.selected_control == inp.id;
            crate::kb_nav::paint_kb_focus_and_scroll(ui, &hit, pr, M3Shape::uniform(12.0), false, cs);
            if hit.hovered() {
                new_hover = Some(inp.id.clone());
                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
            }
            let sel_t = spring_bool(
                ui.ctx(),
                hit.id.with("ps"),
                selected,
                SpringSpec::FAST_SPATIAL,
                enabled_motion,
            )
            .clamp(0.0, 1.0);
            let hov_t = spring_bool(
                ui.ctx(),
                hit.id.with("ph"),
                hit.hovered() && !selected,
                SpringSpec::FAST_EFFECTS,
                enabled_motion,
            )
            .clamp(0.0, 1.0);

            // Leader line from callout pill edge to true image anchor point.
            let line_start = pos2(if is_left { pr.right() } else { pr.left() }, pr.center().y);
            let elbow_x = if is_left {
                (pr.right() + 14.0).min(anchor.x)
            } else {
                (pr.left() - 14.0).max(anchor.x)
            };
            let line_col = if selected {
                cs.primary
            } else {
                lerp_color(cs.outline_variant, cs.primary, hov_t)
            };
            ui.painter().add(Shape::line(
                vec![line_start, pos2(elbow_x, line_start.y), *anchor],
                Stroke::new(if selected { 2.0 } else { 1.3 }, line_col),
            ));

            // Anchor pin dot directly on device hardware button.
            ui.painter().circle_filled(
                *anchor,
                if selected { 6.5 } else { 4.5 + hov_t * 1.5 },
                if selected { cs.primary } else { cs.surface_container_lowest },
            );
            ui.painter().circle_stroke(
                *anchor,
                if selected { 6.5 } else { 4.5 + hov_t * 1.5 },
                Stroke::new(2.0, if selected { cs.on_primary } else { cs.primary }),
            );

            // M3 Expressive callout pill.
            let cr = M3Shape::uniform(
                M3Shape::LARGE_INCREASED + (M3Shape::LARGE - M3Shape::LARGE_INCREASED) * sel_t,
            );
            let bg = if selected {
                cs.primary_container
            } else {
                lerp_color(cs.surface_container_high, cs.surface_container_highest, hov_t)
            };
            if selected {
                M3Elevation::Level2.paint(ui.painter(), pr, cr, cs);
            }
            ui.painter().rect_filled(pr, cr, bg);

            let title_col = if selected {
                cs.on_primary_container
            } else {
                cs.on_surface
            };
            let sub_col = if selected {
                ColorScheme::with_alpha(cs.on_primary_container, 0.78)
            } else {
                cs.on_surface_variant
            };
            let binding_lbl = params
                .bindings
                .iter()
                .find(|b| b.control_id == inp.id)
                .map(|b| b.label.as_str())
                .unwrap_or("Unassigned");

            let clip = pr.shrink2(vec2(12.0, 4.0));
            let tg = ui.painter().layout_no_wrap(
                inp.label.clone(),
                FontId::new(12.5, egui::FontFamily::Name(crate::tokens::FONT_BOLD.into())),
                title_col,
            );
            let bg_gal = ui.painter().layout_no_wrap(
                binding_lbl.to_owned(),
                FontId::new(11.5, egui::FontFamily::Name(crate::tokens::FONT_REGULAR.into())),
                sub_col,
            );
            let total_h = tg.size().y + 1.0 + bg_gal.size().y;
            let ty = pr.center().y - total_h * 0.5;
            let p = ui.painter().with_clip_rect(ui.clip_rect().intersect(clip));
            p.galley(pos2(pr.left() + 14.0, ty), tg, title_col);
            p.galley(pos2(pr.left() + 14.0, ty + 16.0), bg_gal, sub_col);

            if hit.clicked() {
                out.clicked_control = Some(inp.id.clone());
                out.clicked_anchor_rect = Some(pr);
            }
        }
    };

    draw_side(&left_items, true);
    draw_side(&right_items, false);
    *params.hovered_control = new_hover;
    out
}

pub fn resolve_effect_colors(
    pattern: &str,
    primary: Color32,
    palette: &[Color32],
    level_norm: f32,
    phase_sec: f32,
    flash_boost: f32,
) -> (Color32, Color32, f32) {
    if pattern == "off" || level_norm <= 0.01 {
        return (Color32::BLACK, Color32::BLACK, 0.0);
    }
    let lvl = level_norm.clamp(0.15, 1.0);
    let hue_col = |h: f32| {
        let [r, g, b] = crate::components::color_wheel::hsv_to_rgb(h.rem_euclid(1.0), 0.78, lvl);
        Color32::from_rgb(r, g, b)
    };
    let pal_at = |idx: usize| -> Color32 {
        if palette.is_empty() {
            primary
        } else {
            palette[idx % palette.len()]
        }
    };
    match pattern {
        "neon" | "wave" => (hue_col(phase_sec * 0.22), hue_col(phase_sec * 0.22 + 0.35), 0.85 * lvl),
        "flow" => (hue_col(phase_sec * 0.14), hue_col(phase_sec * 0.14 + 0.22), 0.8 * lvl),
        "breathing" | "dpi_breath" | "cycle_breath" => {
            let p = ((phase_sec * 1.4).sin() * 0.5 + 0.5).clamp(0.2, 1.0);
            let c1 = if pattern == "cycle_breath" { pal_at((phase_sec * 0.5) as usize) } else { primary };
            (c1, lerp_color(c1, Color32::WHITE, 0.25), p * lvl)
        }
        "flicker" => {
            let p = (((phase_sec * 7.5).sin() * 0.5 + 0.5) + flash_boost).clamp(0.15, 1.0);
            (primary, pal_at(1), p * lvl)
        }
        _ => (primary, pal_at(1), (0.85 + flash_boost * 0.15).clamp(0.0, 1.0) * lvl),
    }
}

/// M3 Expressive RGB Effect preview card (`20dp`–`24dp` rounded selectable tonal tile).
pub fn m3_effect_preview_card(
    ui: &mut Ui,
    rect: Rect,
    effect: &LightingEffectSpec,
    selected: bool,
    primary_color: Color32,
    palette: &[Color32],
    elapsed: f32,
    animate: bool,
    cs: &ColorScheme,
    ty: &M3Type,
) -> egui::Response {
    let resp = ui.interact(rect, ui.scope_id().with(("fx", &effect.id)), Sense::click());
    crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    let motion = motion_enabled(ui.ctx());
    let sel_t = spring_bool(ui.ctx(), resp.id.with("s"), selected, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
    let hov_t = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() && !selected, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);

    let r = M3Shape::LARGE_INCREASED + 4.0 * sel_t;
    let cr = M3Shape::uniform(r);
    paint_m3_tile_elevation(ui.painter(), rect, r, hov_t * 0.45, false, cs);

    let bg = lerp_color(
        lerp_color(cs.surface_container, cs.surface_container_high, hov_t),
        cs.surface_container_highest,
        sel_t * 0.75,
    );
    ui.painter().rect_filled(rect, cr, bg);
    if sel_t > 0.05 {
        ui.painter().rect_stroke(
            rect,
            cr,
            Stroke::new(2.0, ColorScheme::with_alpha(cs.primary, sel_t)),
            egui::StrokeKind::Inside,
        );
    }

    // Preview window well.
    let well = Rect::from_min_max(
        pos2(rect.left() + 10.0, rect.top() + 10.0),
        pos2(rect.right() - 10.0, rect.bottom() - 34.0),
    );
    ui.painter().rect_filled(well, M3Shape::uniform(M3Shape::LARGE), cs.surface_container_lowest);

    let phase = if animate { elapsed } else { 0.35 };
    let (c1, c2, _) = resolve_effect_colors(&effect.preview_pattern, primary_color, palette, 0.92, phase, 0.0);
    let wc = well.center();
    let p = ui.painter().with_clip_rect(ui.clip_rect().intersect(well));
            let pal_at = |i: usize| -> Color32 {
                if palette.is_empty() {
                    [cs.primary, cs.secondary, cs.tertiary, cs.success][i % 4]
                } else {
                    palette[i % palette.len()]
                }
            };
    let key = match effect.id.as_str() {
        "single_static" | "single_breathing" | "dpi_static" | "dpi_breathing"
        | "flowing_water" | "cycle_breathing" | "mono_water" | "comet"
        | "neon" | "ambilight" | "flicker" | "star_trek" | "ripple"
        | "enraptured" | "reactive" | "off" => effect.id.as_str(),
        _ => effect.preview_pattern.as_str(),
    };
    match key {
        "flowing_water" | "flow" => {
            let n = 18;
            let sw = well.width() / n as f32;
            for i in 0..n {
                let t = i as f32 / n as f32;
                let [r, g, b] = crate::components::color_wheel::hsv_to_rgb((t + phase * 0.16).rem_euclid(1.0), 0.72, 0.92);
                p.rect_filled(Rect::from_min_size(pos2(well.left() + i as f32 * sw, well.top()), vec2(sw + 0.8, well.height())), 0.0, Color32::from_rgb(r, g, b));
            }
        }
        "neon" => {
            let n = 14;
            let sw = well.width() / n as f32;
            for i in 0..n {
                let t = i as f32 / n as f32;
                let [r, g, b] = crate::components::color_wheel::hsv_to_rgb((0.46 + t * 0.44 + phase * 0.2).rem_euclid(1.0), 0.68, 0.96);
                p.rect_filled(Rect::from_min_size(pos2(well.left() + i as f32 * sw, well.top()), vec2(sw + 0.8, well.height())), 0.0, Color32::from_rgb(r, g, b));
            }
        }
        "mono_water" => {
            let n = 16;
            let sw = well.width() / n as f32;
            for i in 0..n {
                let t = i as f32 / n as f32;
                let v = ((t * 4.5 + phase * 1.4).sin() * 0.5 + 0.5).clamp(0.12, 1.0);
                p.rect_filled(Rect::from_min_size(pos2(well.left() + i as f32 * sw, well.top()), vec2(sw + 0.8, well.height())), 0.0, lerp_color(cs.surface_container_highest, c1, v));
            }
        }
        "single_breathing" | "breathing" | "dpi_breathing" | "dpi_breath" => {
            let col = if key.starts_with("dpi") { cs.primary } else { c1 };
            let hi = if key.starts_with("dpi") { lerp_color(cs.primary, Color32::WHITE, 0.35) } else { c2 };
            for (i, h) in [18.0, 32.0, 46.0, 32.0, 18.0].iter().enumerate() {
                let bx = wc.x + (i as f32 - 2.0) * 11.0;
                let br = Rect::from_center_size(pos2(bx, wc.y), vec2(5.5, *h * (0.7 + 0.25 * (phase * 1.8).sin().abs())));
                p.rect_filled(br, 3.0, if i == 2 { hi } else { col });
            }
        }
        "cycle_breathing" | "cycle_breath" => {
            for i in 0..4 {
                p.circle_filled(pos2(wc.x + (i as f32 - 1.5) * 20.0, wc.y), 7.5, pal_at(i));
            }
        }
        "comet" => {
            for i in 0..10 {
                let t = i as f32 / 9.0;
                let cx = well.left() + 20.0 + t * (well.width() - 42.0);
                p.circle_filled(pos2(cx, wc.y), 2.2 + t * 5.2, lerp_color(cs.surface_container_highest, cs.primary, t));
            }
        }
        "ambilight" => {
            p.circle_filled(pos2(wc.x - 24.0, wc.y - 4.0), 22.0, ColorScheme::with_alpha(cs.primary, 0.55));
            p.circle_filled(pos2(wc.x, wc.y + 4.0), 20.0, ColorScheme::with_alpha(cs.tertiary, 0.50));
            p.circle_filled(pos2(wc.x + 24.0, wc.y + 2.0), 22.0, ColorScheme::with_alpha(cs.secondary, 0.55));
        }
        "flicker" => {
            for &(dx, dy, r, ci) in &[(-28.0, -10.0, 5.5, 0), (-6.0, -14.0, 4.5, 1), (18.0, -8.0, 6.0, 2), (-16.0, 12.0, 4.0, 3), (12.0, 14.0, 5.0, 0), (32.0, 6.0, 3.8, 1)] {
                let col = pal_at(ci);
                p.circle_filled(pos2(wc.x + dx, wc.y + dy), r + 3.5, ColorScheme::with_alpha(col, 0.25));
                p.circle_filled(pos2(wc.x + dx, wc.y + dy), r, col);
            }
        }
        "star_trek" => {
            let track = Rect::from_center_size(wc, vec2(well.width() - 36.0, 4.0));
            p.rect_filled(track, 2.0, cs.surface_container_highest);
            let sx = wc.x + (phase * 1.1).sin() * (well.width() * 0.24);
            p.rect_filled(Rect::from_center_size(pos2(sx, wc.y), vec2(26.0, 9.0)), 4.5, cs.primary);
        }
        "ripple" => {
            for (rad, alpha) in [(34.0, 0.2), (22.0, 0.42), (10.0, 0.85)] {
                p.circle_stroke(wc, rad, Stroke::new(2.2, ColorScheme::with_alpha(cs.primary, alpha)));
            }
        }
        "enraptured" => {
            let n = 7;
            for i in 0..n {
                let t = i as f32 / (n - 1) as f32;
                let y = wc.y + ((t * 6.0 + phase * 1.5).sin() * 14.0);
                let x = well.left() + 18.0 + t * (well.width() - 36.0);
                p.circle_filled(pos2(x, y), 4.5, pal_at(i));
            }
        }
        "reactive" => {
            p.circle_stroke(wc, 22.0, Stroke::new(2.0, ColorScheme::with_alpha(cs.tertiary, 0.55)));
            p.circle_stroke(wc, 12.0, Stroke::new(2.2, cs.primary));
            p.circle_filled(wc, 5.0, cs.on_surface);
        }
        "off" => {
            p.circle_stroke(wc, 14.0, Stroke::new(2.0, cs.outline));
            p.line_segment([pos2(wc.x, wc.y - 18.0), pos2(wc.x, wc.y - 4.0)], Stroke::new(2.2, cs.outline));
        }
        "dpi_static" => {
            for (rad, alpha) in [(30.0, 0.22), (20.0, 0.45), (10.0, 0.94)] {
                p.circle_filled(wc, rad, ColorScheme::with_alpha(cs.primary, alpha));
            }
        }
        _ => {
            for (rad, alpha) in [(30.0, 0.22), (20.0, 0.45), (10.0, 0.94)] {
                p.circle_filled(wc, rad, ColorScheme::with_alpha(c1, alpha));
            }
        }
    }

    // Bottom label + active check circle.
    let fg = cs.on_surface;
    ui.painter().text(
        pos2(rect.left() + 14.0, rect.bottom() - 17.0),
        Align2::LEFT_CENTER,
        &effect.name,
        ty.label_large(),
        fg,
    );
    if selected {
        let dot = pos2(rect.right() - 20.0, rect.bottom() - 17.0);
        ui.painter().circle_filled(dot, 9.0, cs.primary);
        paint_icon(ui.painter(), dot, 10.5, IconKind::Check, cs.on_primary);
    }

    crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, cr, false, cs);
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    resp
}
