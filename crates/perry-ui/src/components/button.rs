use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Elevation, M3Shape, M3Type};
use egui::{Align2, CursorIcon, Response, Sense, Stroke, StrokeKind, Ui, pos2, vec2};

/// Official Material 3 Expressive button styles.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum M3ButtonStyle {
    Filled,
    Tonal,
    Elevated,
    Outlined,
    Text,
    Error,
    ErrorTonal,
}

/// Official Material 3 Expressive button size tiers (`XS=32`, `S=40`, `M=52`, `L=68`, `XL=88`).
/// (Desktop-calibrated heights matching M3E proportions.)
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum M3ButtonSize {
    Xs,
    Sm,
    Md,
    Lg,
}

impl M3ButtonSize {
    pub fn height(self) -> f32 {
        match self {
            Self::Xs => 32.0,
            Self::Sm => 40.0,
            Self::Md => 50.0,
            Self::Lg => 64.0,
        }
    }

    pub fn h_pad(self) -> f32 {
        match self {
            Self::Xs => 12.0,
            Self::Sm => 20.0,
            Self::Md => 24.0,
            Self::Lg => 32.0,
        }
    }

    pub fn icon_size(self) -> f32 {
        match self {
            Self::Xs => 15.0,
            Self::Sm => 18.0,
            Self::Md => 20.0,
            Self::Lg => 24.0,
        }
    }

    pub fn pressed_radius(self) -> f32 {
        match self {
            Self::Xs => M3Shape::SMALL,
            Self::Sm => M3Shape::MEDIUM,
            Self::Md => M3Shape::LARGE,
            Self::Lg => M3Shape::LARGE_INCREASED,
        }
    }
}

/// Material 3 Expressive Button with spring-morphed corners (pill → rounded square on press)
/// and official M3 state layers (`0.08` hover / `0.10` press).
pub fn m3_button(
    ui: &mut Ui,
    label: &str,
    style: M3ButtonStyle,
    size: M3ButtonSize,
    icon: Option<IconKind>,
    min_width: Option<f32>,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Response {
    m3_button_ex(ui, label, style, size, icon, min_width, true, true, cs, ty)
}

#[allow(clippy::too_many_arguments)]
pub fn m3_button_ex(
    ui: &mut Ui,
    label: &str,
    style: M3ButtonStyle,
    size: M3ButtonSize,
    icon: Option<IconKind>,
    min_width: Option<f32>,
    enabled: bool,
    focusable: bool,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Response {
    let font = ty.label_large();
    let g = ui.painter().layout_no_wrap(label.to_owned(), font.clone(), cs.on_primary);
    let icon_gap = if icon.is_some() { size.icon_size() + 8.0 } else { 0.0 };
    let content_w = g.size().x + icon_gap;
    let w = min_width
        .unwrap_or(content_w + size.h_pad() * 2.0)
        .max(content_w + 18.0);
    let h = size.height();

    let sense = if !enabled {
        Sense::hover()
    } else if focusable {
        Sense::click()
    } else {
        Sense::click() - Sense::FOCUSABLE
    };
    let (rect, resp) = ui.allocate_exact_size(vec2(w, h), sense);
    if enabled && focusable {
        crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    }
    let enabled_motion = motion_enabled(ui.ctx());
    let hov = if enabled {
        spring_bool(ui.ctx(), resp.id.with("hov"), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion)
    } else {
        0.0
    };
    let press = if enabled {
        spring_bool(ui.ctx(), resp.id.with("prs"), resp.is_pointer_button_down_on(), SpringSpec::FAST_SPATIAL, enabled_motion)
    } else {
        0.0
    };

    let (base_bg, fg, stroke) = if !enabled {
        (
            cs.surface_container_highest,
            ColorScheme::with_alpha(cs.on_surface_variant, 0.50),
            Stroke::NONE,
        )
    } else {
        match style {
            M3ButtonStyle::Filled => (cs.primary, cs.on_primary, Stroke::NONE),
            M3ButtonStyle::Tonal => (cs.secondary_container, cs.on_secondary_container, Stroke::NONE),
            M3ButtonStyle::Elevated => (cs.surface_container_low, cs.primary, Stroke::NONE),
            M3ButtonStyle::Outlined => (egui::Color32::TRANSPARENT, cs.primary, Stroke::new(1.2, cs.outline)),
            M3ButtonStyle::Text => (egui::Color32::TRANSPARENT, cs.primary, Stroke::NONE),
            M3ButtonStyle::Error => (cs.error, cs.on_error, Stroke::NONE),
            M3ButtonStyle::ErrorTonal => (cs.error_container, cs.on_error_container, Stroke::NONE),
        }
    };

    // Expressive shape morph: full pill at rest → rounded square when pressed.
    let pill_r = h * 0.5;
    let r = pill_r + (size.pressed_radius() - pill_r) * press.clamp(0.0, 1.25);
    let cr = M3Shape::uniform(r.max(4.0));

    if style == M3ButtonStyle::Elevated {
        M3Elevation::Level1.paint(ui.painter(), rect, cr, cs);
    }

    let mut fill = base_bg;
    if fill.a() > 0 {
        if hov > 0.01 {
            fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Hover), hov);
        }
        if press > 0.01 {
            fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Pressed), press.clamp(0.0, 1.0));
        }
    } else if hov > 0.01 || press > 0.01 {
        let a = (hov * StateLayer::Hover.opacity() + press.clamp(0.0, 1.0) * StateLayer::Pressed.opacity()).min(0.18);
        fill = ColorScheme::with_alpha(fg, a);
    }

    if fill.a() > 0 {
        ui.painter().rect_filled(rect, cr, fill);
    }
    if stroke.width > 0.0 {
        ui.painter().rect_stroke(rect, cr, stroke, StrokeKind::Inside);
    }
    if enabled && focusable {
        crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, cr, false, cs);
    }
    resp.widget_info(|| {
        egui::WidgetInfo::labeled(egui::Role::Button, enabled && ui.is_enabled(), label)
    });

    let start_x = rect.center().x - content_w * 0.5;
    if let Some(ic) = icon {
        let ic_sz = size.icon_size();
        paint_icon(
            ui.painter(),
            pos2(start_x + ic_sz * 0.5, rect.center().y),
            ic_sz,
            ic,
            fg,
        );
    }
    let tx = start_x + icon_gap;
    let g_fg = ui.painter().layout_no_wrap(label.to_owned(), font, fg);
    ui.painter()
        .galley(pos2(tx, rect.center().y - g_fg.size().y * 0.5), g_fg, fg);

    if enabled && resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    resp
}

/// Official Material 3 Expressive Icon Button (`Standard`, `Filled`, `Tonal`, `Outlined`).
/// Morphs between circular (rest) and rounded square (selected/pressed) via `FAST_SPATIAL` spring!
pub fn m3_icon_button(
    ui: &mut Ui,
    icon: IconKind,
    tooltip: &str,
    style: M3ButtonStyle,
    size_px: f32,
    selected: bool,
    cs: &ColorScheme,
) -> Response {
    m3_icon_button_ex(ui, icon, tooltip, style, size_px, selected, true, cs)
}

#[allow(clippy::too_many_arguments)]
pub fn m3_icon_button_ex(
    ui: &mut Ui,
    icon: IconKind,
    tooltip: &str,
    style: M3ButtonStyle,
    size_px: f32,
    selected: bool,
    focusable: bool,
    cs: &ColorScheme,
) -> Response {
    let sense = if focusable {
        Sense::click()
    } else {
        Sense::click() - Sense::FOCUSABLE
    };
    let (rect, resp) = ui.allocate_exact_size(vec2(size_px, size_px), sense);
    if focusable {
        crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    }
    let enabled_motion = motion_enabled(ui.ctx());
    let hov = spring_bool(ui.ctx(), resp.id.with("hov"), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion);
    let press = spring_bool(ui.ctx(), resp.id.with("prs"), resp.is_pointer_button_down_on(), SpringSpec::FAST_SPATIAL, enabled_motion);
    let sel_m = spring_bool(ui.ctx(), resp.id.with("sel"), selected, SpringSpec::FAST_SPATIAL, enabled_motion);

    let (base_bg, fg, stroke) = match (style, selected) {
        (M3ButtonStyle::Filled, _) => (cs.primary, cs.on_primary, Stroke::NONE),
        (M3ButtonStyle::Tonal, true) => (cs.primary, cs.on_primary, Stroke::NONE),
        (M3ButtonStyle::Tonal, false) => (cs.surface_container_high, cs.on_surface_variant, Stroke::NONE),
        (M3ButtonStyle::Outlined, true) => (cs.inverse_surface, cs.inverse_on_surface, Stroke::NONE),
        (M3ButtonStyle::Outlined, false) => (egui::Color32::TRANSPARENT, cs.on_surface_variant, Stroke::new(1.1, cs.outline)),
        (M3ButtonStyle::Error | M3ButtonStyle::ErrorTonal, _) => (cs.error_container, cs.on_error_container, Stroke::NONE),
        (_, true) => (cs.secondary_container, cs.on_secondary_container, Stroke::NONE),
        (_, false) => (egui::Color32::TRANSPARENT, cs.on_surface_variant, Stroke::NONE),
    };

    let morph = (sel_m * 0.7 + press * 0.6).clamp(0.0, 1.0);
    let r = (size_px * 0.5) + (size_px * 0.28 - size_px * 0.5) * morph;
    let cr = M3Shape::uniform(r.max(6.0));

    let mut fill = base_bg;
    if fill.a() > 0 {
        if hov > 0.01 {
            fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Hover), hov);
        }
        if press > 0.01 {
            fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Pressed), press.clamp(0.0, 1.0));
        }
    } else if hov > 0.01 || press > 0.01 {
        let a = (hov * StateLayer::Hover.opacity() + press.clamp(0.0, 1.0) * StateLayer::Pressed.opacity()).min(0.18);
        fill = ColorScheme::with_alpha(cs.on_surface, a);
    }

    if fill.a() > 0 {
        ui.painter().rect_filled(rect, cr, fill);
    }
    if stroke.width > 0.0 {
        ui.painter().rect_stroke(rect, cr, stroke, StrokeKind::Inside);
    }

    paint_icon(ui.painter(), rect.center(), size_px * 0.48, icon, fg);
    if focusable {
        crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, cr, false, cs);
    }
    let acc_label = if tooltip.is_empty() { "Icon button" } else { tooltip };
    resp.widget_info(|| {
        egui::WidgetInfo::labeled(egui::Role::Button, ui.is_enabled(), acc_label)
    });
    if resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }
    if !tooltip.is_empty() {
        resp.on_hover_text(tooltip)
    } else {
        resp
    }
}

/// Compact M3 status / count badge (`primary_container`, `tertiary_container`, `success_container`, neutral).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum M3BadgeTone {
    Neutral,
    Primary,
    Secondary,
    Tertiary,
    Success,
    Warning,
    Error,
}

pub fn m3_badge(ui: &mut Ui, text: &str, tone: M3BadgeTone, cs: &ColorScheme, ty: &M3Type) {
    let (bg, fg) = match tone {
        M3BadgeTone::Neutral => (cs.surface_container_highest, cs.on_surface_variant),
        M3BadgeTone::Primary => (cs.primary_container, cs.on_primary_container),
        M3BadgeTone::Secondary => (cs.secondary_container, cs.on_secondary_container),
        M3BadgeTone::Tertiary => (cs.tertiary_container, cs.on_tertiary_container),
        M3BadgeTone::Success => (cs.success_container, cs.on_success_container),
        M3BadgeTone::Warning => {
            if cs.is_dark {
                (egui::Color32::from_rgb(78, 56, 12), egui::Color32::from_rgb(255, 214, 102))
            } else {
                (egui::Color32::from_rgb(255, 236, 179), egui::Color32::from_rgb(102, 60, 0))
            }
        }
        M3BadgeTone::Error => (cs.error_container, cs.on_error_container),
    };
    let font = ty.label_small();
    let g = ui.painter().layout_no_wrap(text.to_owned(), font.clone(), fg);
    let w = (g.size().x + 16.0).max(24.0);
    let h = 22.0;
    let (r, _) = ui.allocate_exact_size(vec2(w, h), Sense::hover());
    ui.painter().rect_filled(r, M3Shape::pill(h), bg);
    ui.painter().text(r.center(), Align2::CENTER_CENTER, text, font, fg);
}

/// Renders a setting title with a crisp superscript Perry Orange `*` at its top-right
/// indicating changes require clicking the manual Apply button.
pub fn m3_manual_apply_title(
    ui: &mut Ui,
    text: &str,
    font: egui::FontId,
    color: egui::Color32,
    cs: &ColorScheme,
) -> Response {
    let g = ui.painter().layout_no_wrap(text.to_owned(), font.clone(), color);
    let star_font = egui::FontId::new(
        (font.size * 0.85).max(10.0),
        egui::FontFamily::Name(crate::tokens::FONT_BLACK.into()),
    );
    let sg = ui.painter().layout_no_wrap("*".to_owned(), star_font, cs.secondary);
    let tw = g.size().x + sg.size().x + 2.0;
    let th = g.size().y + 3.0;
    let (rect, resp) = ui.allocate_exact_size(vec2(tw, th), Sense::hover());
    ui.painter()
        .galley(pos2(rect.left(), rect.bottom() - g.size().y), g, color);
    ui.painter()
        .galley(pos2(rect.right() - sg.size().x, rect.top() - 1.5), sg, cs.secondary);
    resp.on_hover_text("Requires clicking Apply")
}
