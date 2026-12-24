use crate::color::ColorScheme;
use crate::tokens::{M3Elevation, M3Shape};
use egui::{Align2, Context, Frame, Id, Margin, Order, Stroke, Ui, vec2};

/// Official Material 3 Expressive **Dialog** (`28dp` extra-large corner container centered over `scrim`).
pub fn m3_dialog<R>(
    ctx: &Context,
    id: Id,
    width: f32,
    anim_t: f32,
    cs: &ColorScheme,
    content: impl FnOnce(&mut Ui) -> R,
) -> (bool, R) {
    let screen = ctx.content_rect();
    let t = anim_t.clamp(0.0, 1.0);
    let mut scrim_clicked = false;

    // Full-screen tonal scrim.
    let scrim_layer = egui::LayerId::new(Order::Middle, id.with("scrim"));
    let sp = ctx.layer_painter(scrim_layer);
    sp.rect_filled(screen, 0.0, ColorScheme::with_alpha(cs.scrim, t));

    egui::Area::new(id.with("scrim_hit"))
        .order(Order::Middle)
        .fixed_pos(screen.min)
        .show(ctx, |ui| {
            let resp = ui.allocate_response(screen.size(), egui::Sense::click());
            if resp.clicked() {
                scrim_clicked = true;
            }
        });

    let y_off = (1.0 - t) * 18.0;
    let out = egui::Area::new(id.with("card"))
        .order(Order::Foreground)
        .anchor(Align2::CENTER_CENTER, vec2(0.0, y_off))
        .show(ctx, |ui| {
            Frame::NONE
                .fill(cs.surface_container_high)
                .corner_radius(M3Shape::uniform(M3Shape::EXTRA_LARGE))
                .inner_margin(Margin::same(24))
                .stroke(Stroke::NONE)
                .shadow(M3Elevation::Level4.shadow(cs))
                .show(ui, |ui| {
                    ui.set_width(width);
                    content(ui)
                })
                .inner
        })
        .inner;

    (scrim_clicked, out)
}
