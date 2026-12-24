use crate::color::ColorScheme;
use crate::tokens::M3Shape;
use egui::{Color32, ColorImage, CursorIcon, Rect, Response, Sense, Stroke, TextureHandle, TextureOptions, Ui, pos2, vec2};

#[derive(Default)]
pub struct ColorWheelCache {
    tex: Option<TextureHandle>,
    cached_size: usize,
}

impl ColorWheelCache {
    fn ensure_tex(&mut self, ctx: &egui::Context, diam: usize) -> &TextureHandle {
        if self.tex.is_none() || self.cached_size != diam {
            self.tex = Some(build_wheel_texture(ctx, diam));
            self.cached_size = diam;
        }
        self.tex.as_ref().expect("color wheel texture initialized above")
    }
}

fn build_wheel_texture(ctx: &egui::Context, diam: usize) -> TextureHandle {
    let mut pixels = Vec::with_capacity(diam * diam);
    let center = (diam as f32 - 1.0) * 0.5;
    let radius = center.max(1.0);
    for y in 0..diam {
        for x in 0..diam {
            let dx = x as f32 - center;
            let dy = y as f32 - center;
            let dist = (dx * dx + dy * dy).sqrt();
            if dist <= radius {
                let sat = (dist / radius).clamp(0.0, 1.0);
                let ang = dy.atan2(dx);
                let hue = (ang / (2.0 * std::f32::consts::PI)).rem_euclid(1.0);
                let [r, g, b] = hsv_to_rgb(hue, sat, 1.0);
                let aa = ((radius - dist).clamp(0.0, 1.0) * 255.0) as u8;
                pixels.push(Color32::from_rgba_unmultiplied(r, g, b, aa));
            } else {
                pixels.push(Color32::TRANSPARENT);
            }
        }
    }
    let img = ColorImage::new([diam, diam], pixels);
    ctx.load_texture("m3_color_wheel", img, TextureOptions::LINEAR)
}

pub fn show_color_wheel(
    ui: &mut Ui,
    cache: &mut ColorWheelCache,
    diameter: f32,
    color: &mut Color32,
    cs: &ColorScheme,
) -> bool {
    let diam = diameter.clamp(96.0, 260.0);
    let (rect, resp) = ui.allocate_exact_size(vec2(diam, diam), Sense::click_and_drag() - Sense::FOCUSABLE);
    let tex_id = cache.ensure_tex(ui.ctx(), 256).id();
    ui.painter().image(
        tex_id,
        rect,
        Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
        Color32::WHITE,
    );

    let radius = diam * 0.5;
    let mut changed = false;
    if resp.clicked() || resp.dragged() {
        if let Some(p) = resp.interact_pointer_pos() {
            let dv = p - rect.center();
            let dist = dv.length().min(radius);
            let sat = (dist / radius).clamp(0.0, 1.0);
            let hue = (dv.y.atan2(dv.x) / (2.0 * std::f32::consts::PI)).rem_euclid(1.0);
            let [r, g, b] = hsv_to_rgb(hue, sat, 1.0);
            *color = Color32::from_rgb(r, g, b);
            changed = true;
        }
    }

    let (hue, sat, _) = rgb_to_hsv(color.r(), color.g(), color.b());
    let ang = hue * 2.0 * std::f32::consts::PI;
    let handle = rect.center() + vec2(ang.cos(), ang.sin()) * (sat * radius);
    ui.painter().circle_filled(handle, 9.5, *color);
    ui.painter().circle_stroke(handle, 9.5, Stroke::new(2.5, cs.surface_container_lowest));
    crate::kb_nav::paint_kb_focus_circle_and_scroll(ui, &resp, rect, cs);
    resp.widget_info(|| {
        egui::WidgetInfo::labeled(
            egui::Role::ColorWell,
            ui.is_enabled(),
            format!("Lighting color {}", format_hex_color(*color)),
        )
    });
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::Crosshair);
    }
    changed
}

pub fn show_palette_slot_chip(
    ui: &mut Ui,
    size: f32,
    color: Color32,
    selected: bool,
    cs: &ColorScheme,
) -> Response {
    let (rect, resp) = ui.allocate_exact_size(vec2(size, size), Sense::click());
    crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    let r = if selected { M3Shape::LARGE } else { M3Shape::MEDIUM };
    ui.painter().rect_filled(rect, M3Shape::uniform(r), color);
    if selected {
        ui.painter().rect_stroke(
            rect.expand(2.5),
            M3Shape::uniform(r + 2.5),
            Stroke::new(2.0, cs.primary),
            egui::StrokeKind::Outside,
        );
    }
    crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, M3Shape::uniform(r), false, cs);
    resp.widget_info(|| {
        egui::WidgetInfo::selected(
            egui::Role::RadioButton,
            ui.is_enabled(),
            selected,
            format!("Palette color {}", format_hex_color(color)),
        )
    });
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    resp
}

pub fn parse_hex_color(s: &str) -> Option<Color32> {
    let h = s.trim().trim_start_matches('#');
    if h.len() != 6 || !h.is_ascii() {
        return None;
    }
    let r = u8::from_str_radix(&h[0..2], 16).ok()?;
    let g = u8::from_str_radix(&h[2..4], 16).ok()?;
    let b = u8::from_str_radix(&h[4..6], 16).ok()?;
    Some(Color32::from_rgb(r, g, b))
}

pub fn format_hex_color(c: Color32) -> String {
    format!("#{:02X}{:02X}{:02X}", c.r(), c.g(), c.b())
}

pub fn hsv_to_rgb(h: f32, s: f32, v: f32) -> [u8; 3] {
    let h6 = h.rem_euclid(1.0) * 6.0;
    let f = h6.fract();
    let p = v * (1.0 - s);
    let q = v * (1.0 - f * s);
    let t = v * (1.0 - (1.0 - f) * s);
    let (r, g, b) = match h6 as i32 % 6 {
        0 => (v, t, p),
        1 => (q, v, p),
        2 => (p, v, t),
        3 => (p, q, v),
        4 => (t, p, v),
        _ => (v, p, q),
    };
    [
        (r * 255.0).round() as u8,
        (g * 255.0).round() as u8,
        (b * 255.0).round() as u8,
    ]
}

pub fn rgb_to_hsv(r: u8, g: u8, b: u8) -> (f32, f32, f32) {
    let rf = r as f32 / 255.0;
    let gf = g as f32 / 255.0;
    let bf = b as f32 / 255.0;
    let max = rf.max(gf).max(bf);
    let min = rf.min(gf).min(bf);
    let d = max - min;
    let h = if d <= f32::EPSILON {
        0.0
    } else if (max - rf).abs() < f32::EPSILON {
        ((gf - bf) / d).rem_euclid(6.0) / 6.0
    } else if (max - gf).abs() < f32::EPSILON {
        ((bf - rf) / d + 2.0) / 6.0
    } else {
        ((rf - gf) / d + 4.0) / 6.0
    };
    let s = if max <= f32::EPSILON { 0.0 } else { d / max };
    (h, s, max)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parse_hex_accepts_optional_hash_and_rejects_bad_input() {
        assert_eq!(parse_hex_color("ff0000"), Some(Color32::from_rgb(255, 0, 0)));
        assert_eq!(parse_hex_color("#00FFFF"), Some(Color32::from_rgb(0, 255, 255)));
        assert_eq!(parse_hex_color("  ff00ff "), Some(Color32::from_rgb(255, 0, 255)));
        assert_eq!(parse_hex_color("#12345"), None);
        assert_eq!(parse_hex_color("zzzzzz"), None);
        assert_eq!(parse_hex_color("éééééé"), None);
    }

    #[test]
    fn default_rgb_palette_matches_exact_six_colors() {
        let cs = crate::PerryTheme::resolve(
            crate::ColorPalette::Perry,
            crate::AppTheme::Dark,
            true,
            false,
            false,
        )
        .colors;
        let hexes: Vec<String> = cs.default_rgb_swatches().into_iter().map(format_hex_color).collect();
        assert_eq!(
            hexes,
            vec!["#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF"]
        );
    }
}
