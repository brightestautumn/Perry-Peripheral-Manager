use crate::color::ColorScheme;
use crate::tokens::{M3Elevation, M3Shape, M3Type};
use egui::{Align2, Context, Id, Order, Rect, vec2};

/// Official Material 3 Expressive **Snackbar** (`inverseSurface` pill floating above the navigation toolbar).
pub fn m3_snackbar(
    ctx: &Context,
    message: &str,
    is_error: bool,
    bottom_offset: f32,
    alpha: f32,
    cs: &ColorScheme,
    ty: &M3Type,
) {
    let a = alpha.clamp(0.0, 1.0);
    if a <= 0.02 || message.is_empty() {
        return;
    }
    let screen = ctx.content_rect();
    let bg = ColorScheme::with_alpha(
        if is_error { cs.error_container } else { cs.inverse_surface },
        a,
    );
    let fg = ColorScheme::with_alpha(
        if is_error { cs.on_error_container } else { cs.inverse_on_surface },
        a,
    );

    let painter = ctx.layer_painter(egui::LayerId::new(Order::Tooltip, Id::unique("m3_snackbar")));
    let font = ty.body_medium();
    let max_w = (screen.width() - 64.0).clamp(240.0, 560.0);
    let g = painter.layout(message.to_owned(), font, fg, max_w - 36.0);
    let w = (g.size().x + 36.0).clamp(180.0, max_w);
    let h = (g.size().y + 22.0).max(42.0);
    let rect = Rect::from_center_size(
        egui::pos2(screen.center().x, screen.bottom() - bottom_offset - h * 0.5),
        vec2(w, h),
    );
    M3Elevation::Level3.paint(&painter, rect, M3Shape::uniform(M3Shape::LARGE), cs);
    painter.rect_filled(rect, M3Shape::uniform(M3Shape::LARGE), bg);
    painter.galley(
        egui::pos2(rect.center().x - g.size().x * 0.5, rect.center().y - g.size().y * 0.5),
        g,
        fg,
    );
    let _ = Align2::CENTER_CENTER;
}
