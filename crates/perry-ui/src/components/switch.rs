use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::M3Shape;
use egui::{CursorIcon, Response, Sense, Stroke, StrokeKind, Ui, pos2, vec2};

/// Official Material 3 Expressive **Switch** (`52 × 32` track, morphing thumb `16 → 24 → 28`, inner check icon).
pub fn m3_switch(ui: &mut Ui, on: &mut bool, compact: bool, cs: &ColorScheme) -> Response {
    let (tw, th) = if compact { (46.0, 28.0) } else { (52.0, 32.0) };
    let (rect, mut resp) = ui.allocate_exact_size(vec2(tw, th), Sense::click());
    crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    if resp.clicked() {
        *on = !*on;
        resp.mark_changed();
    }

    let enabled_motion = motion_enabled(ui.ctx());
    let t = spring_bool(ui.ctx(), resp.id.with("sw_t"), *on, SpringSpec::FAST_SPATIAL, enabled_motion);
    let t_col = t.clamp(0.0, 1.0);
    let hov = spring_bool(ui.ctx(), resp.id.with("sw_h"), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion);
    let press = spring_bool(ui.ctx(), resp.id.with("sw_p"), resp.is_pointer_button_down_on(), SpringSpec::FAST_SPATIAL, enabled_motion);

    // Track: outlined surfaceContainerHighest when OFF → solid primary when ON.
    let track_bg = lerp_color(cs.surface_container_highest, cs.primary, t_col);
    ui.painter().rect_filled(rect, M3Shape::pill(th), track_bg);
    if t_col < 0.99 {
        let outline_col = ColorScheme::with_alpha(cs.outline, 1.0 - t_col);
        ui.painter().rect_stroke(
            rect,
            M3Shape::pill(th),
            Stroke::new(2.0, outline_col),
            StrokeKind::Inside,
        );
    }

    // Thumb diameter: exact official M3E spec (16 OFF → 24 ON → 28 pressed).
    let scale = if compact { 0.875 } else { 1.0 };
    let d_off = 16.0 * scale;
    let d_on = 24.0 * scale;
    let d_press = 28.0 * scale;
    let base_d = d_off + (d_on - d_off) * t_col;
    let thumb_d = base_d + (d_press - base_d) * press.clamp(0.0, 1.0);

    let x_off = rect.left() + (th * 0.5);
    let x_on = rect.right() - (th * 0.5);
    let cx = x_off + (x_on - x_off) * t;
    let cy = rect.center().y;

    // Subtle M3 state halo on hover/press.
    if hov > 0.01 || press > 0.01 {
        let halo_col = lerp_color(cs.on_surface, cs.primary, t_col);
        let a = (hov * StateLayer::Hover.opacity() + press.clamp(0.0, 1.0) * StateLayer::Pressed.opacity()).min(0.16);
        ui.painter().circle_filled(pos2(cx, cy), th * 0.62, ColorScheme::with_alpha(halo_col, a));
    }

    let thumb_col = lerp_color(cs.outline, cs.on_primary, t_col);
    ui.painter().circle_filled(pos2(cx, cy), thumb_d * 0.5, thumb_col);

    // Checkmark inside active thumb (`t_col > 0.4`).
    if t_col > 0.35 {
        let ic_alpha = ((t_col - 0.35) / 0.65).clamp(0.0, 1.0);
        paint_icon(
            ui.painter(),
            pos2(cx, cy),
            thumb_d * 0.62,
            IconKind::Check,
            ColorScheme::with_alpha(cs.primary, ic_alpha),
        );
    }

    crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, M3Shape::pill(th), false, cs);
    resp.widget_info(|| {
        egui::WidgetInfo::selected(egui::Role::Switch, ui.is_enabled(), *on, "Toggle")
    });
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    resp
}
