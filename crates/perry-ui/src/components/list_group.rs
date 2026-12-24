use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Density, M3Shape};
use egui::{CornerRadius, CursorIcon, Layout, Rect, Response, Sense, Ui, pos2, vec2};

/// Position of an item inside a **Metrolist-style grouped M3 Expressive card stack**.
/// Outer corners of the group are `24dp` (`group_outer_radius`); inner touching edges are `5dp` (`group_inner_radius`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum GroupPosition {
    Single,
    First,
    Middle,
    Last,
}

impl GroupPosition {
    pub fn from_index(index: usize, count: usize) -> Self {
        if count <= 1 {
            Self::Single
        } else if index == 0 {
            Self::First
        } else if index + 1 == count {
            Self::Last
        } else {
            Self::Middle
        }
    }

    pub fn radius(self, dm: &M3Density) -> CornerRadius {
        let o = dm.group_outer_radius;
        let i = dm.group_inner_radius;
        match self {
            Self::Single => M3Shape::corners(o, o, o, o),
            Self::First => M3Shape::corners(o, o, i, i),
            Self::Middle => M3Shape::corners(i, i, i, i),
            Self::Last => M3Shape::corners(i, i, o, o),
        }
    }
}

/// Metrolist-style colored M3 Expressive section header above grouped list/settings cards.
pub fn m3_section_header(ui: &mut Ui, title: &str, cs: &ColorScheme, dm: &M3Density) {
    ui.horizontal(|ui| {
        ui.add_space(12.0);
        ui.label(
            egui::RichText::new(title)
                .font(dm.ty.title_small())
                .color(cs.primary),
        );
    });
    ui.add_space(8.0);
}

/// Renders one item inside a Metrolist grouped card stack with exact outer/inner corners,
/// leading tonal icon container, title + supporting subtitle, and arbitrary trailing slot.
pub fn m3_grouped_row<R>(
    ui: &mut Ui,
    width: f32,
    position: GroupPosition,
    icon: Option<IconKind>,
    icon_container: Option<(egui::Color32, egui::Color32)>,
    title: &str,
    subtitle: Option<&str>,
    clickable: bool,
    cs: &ColorScheme,
    dm: &M3Density,
    trailing: impl FnOnce(&mut Ui) -> R,
) -> (Response, R) {
    m3_grouped_row_impl(
        ui,
        width,
        position,
        icon,
        icon_container,
        title,
        subtitle,
        clickable,
        false,
        cs,
        dm,
        trailing,
    )
}

/// Same as `m3_grouped_row`, adding a superscript Perry Orange `*` on the title for settings
/// that require manually clicking Apply.
pub fn m3_grouped_row_manual_apply<R>(
    ui: &mut Ui,
    width: f32,
    position: GroupPosition,
    icon: Option<IconKind>,
    icon_container: Option<(egui::Color32, egui::Color32)>,
    title: &str,
    subtitle: Option<&str>,
    clickable: bool,
    cs: &ColorScheme,
    dm: &M3Density,
    trailing: impl FnOnce(&mut Ui) -> R,
) -> (Response, R) {
    m3_grouped_row_impl(
        ui,
        width,
        position,
        icon,
        icon_container,
        title,
        subtitle,
        clickable,
        true,
        cs,
        dm,
        trailing,
    )
}

#[allow(clippy::too_many_arguments)]
fn m3_grouped_row_impl<R>(
    ui: &mut Ui,
    width: f32,
    position: GroupPosition,
    icon: Option<IconKind>,
    icon_container: Option<(egui::Color32, egui::Color32)>,
    title: &str,
    subtitle: Option<&str>,
    clickable: bool,
    manual_apply: bool,
    cs: &ColorScheme,
    dm: &M3Density,
    trailing: impl FnOnce(&mut Ui) -> R,
) -> (Response, R) {
    let min_h = if subtitle.is_some() {
        if dm.compact { 58.0 } else { 70.0 }
    } else if dm.compact {
        48.0
    } else {
        56.0
    };
    let (rect, resp) = ui.allocate_exact_size(
        vec2(width, min_h),
        if clickable { Sense::click() } else { Sense::hover() },
    );
    if clickable {
        crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    }

    let enabled_motion = motion_enabled(ui.ctx());
    let hov = if clickable {
        spring_bool(ui.ctx(), resp.id.with("lgh"), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion)
    } else {
        0.0
    };
    let press = if clickable {
        spring_bool(ui.ctx(), resp.id.with("lgp"), resp.is_pointer_button_down_on(), SpringSpec::FAST_SPATIAL, enabled_motion)
    } else {
        0.0
    };

    let mut fill = cs.surface_container_low;
    if hov > 0.01 {
        fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, cs.on_surface, StateLayer::Hover), hov);
    }
    if press > 0.01 {
        fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, cs.on_surface, StateLayer::Pressed), press.clamp(0.0, 1.0));
    }

    ui.painter().rect_filled(rect, position.radius(dm), fill);

    let pad_x = if dm.compact { 14.0 } else { 18.0 };
    let mut text_left = rect.left() + pad_x;

    // Leading tonal rounded-square icon badge (Metrolist signature).
    if let Some(ic) = icon {
        let box_sz = if dm.compact { 34.0 } else { 40.0 };
        let (bg, fg) = icon_container.unwrap_or((cs.secondary_container, cs.on_secondary_container));
        let ir = Rect::from_center_size(
            pos2(text_left + box_sz * 0.5, rect.center().y),
            vec2(box_sz, box_sz),
        );
        ui.painter().rect_filled(ir, M3Shape::uniform(box_sz * 0.36), bg);
        paint_icon(ui.painter(), ir.center(), box_sz * 0.48, ic, fg);
        text_left += box_sz + if dm.compact { 12.0 } else { 16.0 };
    }

    // Reserve right side for trailing widgets cleanly using a child UI.
    let trail_rect = Rect::from_min_max(
        pos2(rect.left() + rect.width() * 0.52, rect.top()),
        pos2(rect.right() - pad_x, rect.bottom()),
    );
    let mut trail_ui = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(trail_rect)
            .layout(Layout::right_to_left(egui::Align::Center)),
    );
    let out = trailing(&mut trail_ui);
    let text_right = (trail_ui.min_rect().left() - 12.0).max(text_left + 80.0);
    let text_clip = ui
        .clip_rect()
        .intersect(Rect::from_min_max(pos2(text_left, rect.top() + 4.0), pos2(text_right, rect.bottom() - 4.0)));

    let tg = ui.painter().layout_no_wrap(title.to_owned(), dm.ty.title_medium(), cs.on_surface);
    let tw = tg.size().x;
    let paint_star = |top_y: f32| {
        if manual_apply {
            let sf = egui::FontId::new(
                (dm.ty.title_medium().size * 0.85).max(10.0),
                egui::FontFamily::Name(crate::tokens::FONT_BLACK.into()),
            );
            let sg = ui.painter().layout_no_wrap("*".to_owned(), sf, cs.secondary);
            ui.painter()
                .with_clip_rect(text_clip)
                .galley(pos2(text_left + tw + 2.0, top_y - 2.0), sg, cs.secondary);
        }
    };
    if let Some(sub) = subtitle {
        let sg = ui.painter().layout_no_wrap(sub.to_owned(), dm.ty.body_small(), cs.on_surface_variant);
        let total_h = tg.size().y + 3.0 + sg.size().y;
        let top_y = rect.center().y - total_h * 0.5;
        ui.painter().with_clip_rect(text_clip).galley(pos2(text_left, top_y), tg, cs.on_surface);
        paint_star(top_y);
        ui.painter().with_clip_rect(text_clip).galley(pos2(text_left, top_y + 18.0), sg, cs.on_surface_variant);
    } else {
        let top_y = rect.center().y - tg.size().y * 0.5;
        ui.painter().with_clip_rect(text_clip).galley(pos2(text_left, top_y), tg, cs.on_surface);
        paint_star(top_y);
    }

    if clickable {
        crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, rect, position.radius(dm), false, cs);
    }
    if clickable && resp.hovered() {
        ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
    }

    (resp, out)
}

/// Renders a free-form custom content block inside a Metrolist grouped card stack.
pub fn m3_grouped_block<R>(
    ui: &mut Ui,
    width: f32,
    height: f32,
    position: GroupPosition,
    fill: egui::Color32,
    cs: &ColorScheme,
    dm: &M3Density,
    content: impl FnOnce(&mut Ui) -> R,
) -> (Rect, R) {
    let _ = cs;
    let (rect, _) = ui.allocate_exact_size(vec2(width, height), Sense::hover());
    ui.painter().rect_filled(rect, position.radius(dm), fill);
    let inner = rect.shrink(dm.card_pad);
    let mut child = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(inner)
            .layout(Layout::top_down(egui::Align::Min)),
    );
    child.set_clip_rect(ui.clip_rect().intersect(rect));
    let out = content(&mut child);
    (rect, out)
}
