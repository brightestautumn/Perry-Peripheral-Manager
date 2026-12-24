use crate::color::ColorScheme;
use crate::tokens::{M3Elevation, M3Shape};
use egui::{Layout, Rect, Sense, Stroke, StrokeKind, Ui, vec2};

/// Official Material 3 Expressive Card variants.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum M3CardStyle {
    Filled,
    FilledLow,
    FilledHigh,
    Elevated,
    Outlined,
}

/// Renders a fixed-size M3 Expressive card (`24dp`–`28dp` rounded tonal container, zero border unless Outlined).
pub fn m3_card_rect<R>(
    ui: &mut Ui,
    rect: Rect,
    style: M3CardStyle,
    radius: f32,
    pad: f32,
    cs: &ColorScheme,
    content: impl FnOnce(&mut Ui) -> R,
) -> R {
    let cr = M3Shape::uniform(radius);
    let fill = match style {
        M3CardStyle::Filled => cs.surface_container,
        M3CardStyle::FilledLow => cs.surface_container_low,
        M3CardStyle::FilledHigh => cs.surface_container_high,
        M3CardStyle::Elevated => cs.surface_container_lowest,
        M3CardStyle::Outlined => cs.surface_container_low,
    };
    if style == M3CardStyle::Elevated {
        M3Elevation::Level2.paint(ui.painter(), rect, cr, cs);
    }
    ui.painter().rect_filled(rect, cr, fill);
    if style == M3CardStyle::Outlined {
        ui.painter().rect_stroke(
            rect,
            cr,
            Stroke::new(1.0, cs.outline_variant),
            StrokeKind::Inside,
        );
    }
    let inner = rect.shrink(pad);
    let mut child = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(inner)
            .layout(Layout::top_down(egui::Align::Min)),
    );
    child.set_clip_rect(ui.clip_rect().intersect(rect));
    content(&mut child)
}

/// Allocates width × height and draws an M3 Expressive card.
pub fn m3_card<R>(
    ui: &mut Ui,
    width: f32,
    height: f32,
    style: M3CardStyle,
    radius: f32,
    pad: f32,
    cs: &ColorScheme,
    content: impl FnOnce(&mut Ui) -> R,
) -> (Rect, R) {
    let (rect, _) = ui.allocate_exact_size(vec2(width, height), Sense::hover());
    let out = m3_card_rect(ui, rect, style, radius, pad, cs, content);
    (rect, out)
}

/// Natural Material 3 Expressive ambient hover/selection elevation shadow (GPU SDF blur, zero stepped bands).
pub fn paint_m3_tile_elevation(
    painter: &egui::Painter,
    rect: Rect,
    radius: f32,
    amount: f32,
    accent_tint: bool,
    cs: &ColorScheme,
) {
    let _ = accent_tint;
    let t = amount.clamp(0.0, 1.0);
    if t <= 0.01 {
        return;
    }
    let cr = M3Shape::uniform(radius);
    let drop_a = if cs.is_dark {
        (96.0 * t).round() as u8
    } else {
        (28.0 * t).round() as u8
    };
    painter.add(
        egui::Shadow {
            offset: [0, (4.0 * t).round() as i8],
            blur: (16.0 * t).round() as u8,
            spread: 0,
            color: egui::Color32::from_black_alpha(drop_a),
        }
        .as_shape(rect, cr),
    );
}

/// Paints a silky-smooth radial glow triangle-fan mesh (zero banding, zero blur cap).
pub fn paint_radial_glow(
    painter: &egui::Painter,
    center: egui::Pos2,
    radius: f32,
    color: egui::Color32,
    peak_alpha: f32,
) {
    let a = (peak_alpha.clamp(0.0, 1.0) * 255.0).round() as u8;
    if a == 0 || radius <= 1.0 {
        return;
    }
    const SEGMENTS: usize = 48;
    let inner = egui::Color32::from_rgba_unmultiplied(color.r(), color.g(), color.b(), a);
    let mid_a = (a as f32 * 0.34).round() as u8;
    let mid = egui::Color32::from_rgba_unmultiplied(color.r(), color.g(), color.b(), mid_a);
    let outer = egui::Color32::from_rgba_unmultiplied(color.r(), color.g(), color.b(), 0);

    let mut mesh = egui::Mesh::default();
    mesh.colored_vertex(center, inner);
    for i in 0..=SEGMENTS {
        let ang = (i as f32 / SEGMENTS as f32) * std::f32::consts::TAU;
        let dir = egui::vec2(ang.cos(), ang.sin());
        mesh.colored_vertex(center + dir * (radius * 0.52), mid);
        mesh.colored_vertex(center + dir * radius, outer);
    }
    for i in 0..SEGMENTS as u32 {
        let m0 = 1 + i * 2;
        let o0 = m0 + 1;
        let m1 = 1 + (i + 1) * 2;
        let o1 = m1 + 1;
        mesh.add_triangle(0, m0, m1);
        mesh.add_triangle(m0, o0, o1);
        mesh.add_triangle(m0, o1, m1);
    }
    painter.add(egui::Shape::mesh(mesh));
}

/// Paints Perry's lively ambient chromatic backdrop across the full viewport using only
/// Perry Teal (`primary`), Perry Orange (`secondary`), and whisper-soft Fedora (`tertiary`).
pub fn paint_ambient_backdrop(painter: &egui::Painter, rect: Rect, cs: &ColorScheme) {
    painter.rect_filled(rect, 0.0, cs.surface);
    let span = rect.width().max(rect.height());
    let p = painter.with_clip_rect(painter.clip_rect().intersect(rect));

    let (teal_a, orange_a) = if cs.is_amoled {
        (0.0, 0.0)
    } else if cs.is_dark {
        (0.045, 0.030)
    } else {
        (0.035, 0.025)
    };

    if teal_a > 0.0 {
        paint_radial_glow(
            &p,
            egui::pos2(rect.left() + rect.width() * 0.14, rect.top() + rect.height() * 0.06),
            span * 0.62,
            cs.primary,
            teal_a,
        );
    }
    if orange_a > 0.0 {
        paint_radial_glow(
            &p,
            egui::pos2(rect.right() - rect.width() * 0.10, rect.bottom() - rect.height() * 0.08),
            span * 0.56,
            cs.secondary,
            orange_a,
        );
    }
}
