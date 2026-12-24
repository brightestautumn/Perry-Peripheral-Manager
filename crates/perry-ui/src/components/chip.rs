use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Shape, M3Type};
use egui::{CursorIcon, Response, Sense, Stroke, StrokeKind, Ui, pos2, vec2};

/// Official Material 3 Expressive **Filter Chip** (`8dp` resting → full pill + checkmark + `secondaryContainer` when selected).
pub fn m3_filter_chip(
    ui: &mut Ui,
    label: &str,
    selected: bool,
    leading_icon: Option<IconKind>,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Response {
    let h = 34.0;
    let font = ty.label_large();
    let g = ui.painter().layout_no_wrap(label.to_owned(), font.clone(), cs.on_surface);
    let icon_w = if selected || leading_icon.is_some() { 22.0 } else { 0.0 };
    let w = g.size().x + 28.0 + icon_w;

    let (rect, resp) = ui.allocate_exact_size(vec2(w, h), Sense::click());
    crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    let enabled_motion = motion_enabled(ui.ctx());
    let sel_t = spring_bool(ui.ctx(), resp.id.with("cs"), selected, SpringSpec::FAST_SPATIAL, enabled_motion).clamp(0.0, 1.0);
    let hov = spring_bool(ui.ctx(), resp.id.with("ch"), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion);

    let r = M3Shape::SMALL + (h * 0.5 - M3Shape::SMALL) * sel_t;
    let cr = M3Shape::uniform(r);

    let mut fill = lerp_color(cs.surface_container_low, cs.secondary_container, sel_t);
    let fg = lerp_color(cs.on_surface_variant, cs.on_secondary_container, sel_t);
    if hov > 0.01 {
        fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Hover), hov);
    }
    ui.painter().rect_filled(rect, cr, fill);
    if sel_t < 0.99 {
        ui.painter().rect_stroke(
            rect,
            cr,
            Stroke::new(1.0, ColorScheme::with_alpha(cs.outline_variant, 1.0 - sel_t)),
            StrokeKind::Inside,
        );
    }

    let mut x = rect.left() + 14.0;
    if selected {
        paint_icon(ui.painter(), pos2(x + 7.0, rect.center().y), 14.0, IconKind::Check, fg);
        x += 22.0;
    } else if let Some(ic) = leading_icon {
        paint_icon(ui.painter(), pos2(x + 7.0, rect.center().y), 14.0, ic, fg);
        x += 22.0;
    }
    let g2 = ui.painter().layout_no_wrap(label.to_owned(), font, fg);
    ui.painter().galley(pos2(x, rect.center().y - g2.size().y * 0.5), g2, fg);

    crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, cr, false, cs);
    resp.widget_info(|| {
        egui::WidgetInfo::selected(egui::Role::CheckBox, ui.is_enabled(), selected, label)
    });
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    resp
}
