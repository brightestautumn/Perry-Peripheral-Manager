use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Elevation, M3Shape, M3Type};
use egui::{CursorIcon, Rect, Response, Sense, Ui, pos2};

/// Official Material 3 Expressive **FAB / Extended FAB** (paired beside the Floating Toolbar!).
pub fn m3_extended_fab(
    ui: &mut Ui,
    rect_center_or_min: Rect,
    label: &str,
    icon: IconKind,
    accent: bool,
    enabled: bool,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Response {
    let resp = ui.interact(
        rect_center_or_min,
        ui.scope_id().with(("efab", label)),
        if enabled { Sense::click() - Sense::FOCUSABLE } else { Sense::hover() },
    );
    let enabled_motion = motion_enabled(ui.ctx());
    let hov = if enabled {
        spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion)
    } else {
        0.0
    };
    let press = if enabled {
        spring_bool(ui.ctx(), resp.id.with("p"), resp.is_pointer_button_down_on(), SpringSpec::FAST_SPATIAL, enabled_motion)
    } else {
        0.0
    };

    let (base_bg, fg) = if !enabled {
        // Greyed-out disabled state with a subtle Perry Orange tint for Applied / instant tabs.
        let bg = lerp_color(
            cs.surface_container_high,
            cs.secondary_container,
            if cs.is_dark { 0.34 } else { 0.42 },
        );
        let content = lerp_color(
            ColorScheme::with_alpha(cs.on_surface_variant, 0.56),
            ColorScheme::with_alpha(cs.on_secondary_container, 0.62),
            0.35,
        );
        (bg, content)
    } else if accent {
        // Pending changes pop in iconic Perry Orange.
        (cs.secondary, cs.on_secondary)
    } else {
        (cs.secondary_container, cs.on_secondary_container)
    };

    let h = rect_center_or_min.height();
    // Expressive rounded-square FAB morphing slightly tighter on press.
    let rest_r = if h >= 52.0 { M3Shape::LARGE } else { M3Shape::LARGE };
    let r = rest_r - 5.0 * press.clamp(0.0, 1.0);
    let cr = M3Shape::uniform(r);

    if enabled {
        M3Elevation::Level3.paint(ui.painter(), rect_center_or_min, cr, cs);
    }

    let mut fill = base_bg;
    if hov > 0.01 {
        fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Hover), hov);
    }
    if press > 0.01 {
        fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Pressed), press.clamp(0.0, 1.0));
    }

    ui.painter().rect_filled(rect_center_or_min, cr, fill);

    let font = ty.label_large();
    let g = ui.painter().layout_no_wrap(label.to_owned(), font, fg);
    let ic_sz = 18.0;
    let total_w = ic_sz + 8.0 + g.size().x;
    let sx = rect_center_or_min.center().x - total_w * 0.5;
    paint_icon(
        ui.painter(),
        pos2(sx + ic_sz * 0.5, rect_center_or_min.center().y),
        ic_sz,
        icon,
        fg,
    );
    ui.painter().galley(
        pos2(sx + ic_sz + 8.0, rect_center_or_min.center().y - g.size().y * 0.5),
        g,
        fg,
    );

    // Intentionally excluded from keyboard arrow traversal (Tab switches tabs, arrows stay inside page).
    resp.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, enabled, label));
    if enabled && resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    resp
}
