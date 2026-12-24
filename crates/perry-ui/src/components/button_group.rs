use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Shape, M3Type};
use egui::{CursorIcon, Id, Rect, Sense, Ui, pos2, vec2};

/// Official Material 3 Expressive **Connected Button Group** (replaces deprecated Segmented Buttons).
///
/// Spec highlights:
/// - Fixed **2dp inner spacing** (`gap = 2.0`) between adjacent buttons.
/// - Outer buttons have full pill outer corners (`h / 2`); unselected inner edges use `4dp`–`8dp`.
/// - The **selected button morphs to a full pill (`h / 2`)** and subtly expands weight via `FAST_SPATIAL` spring!
pub fn m3_connected_button_group(
    ui: &mut Ui,
    id: Id,
    labels: &[&str],
    selected_idx: usize,
    height: f32,
    fill_width: Option<f32>,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Option<usize> {
    m3_connected_button_group_ex(ui, id, labels, selected_idx, height, fill_width, true, cs, ty)
}

#[allow(clippy::too_many_arguments)]
pub fn m3_connected_button_group_ex(
    ui: &mut Ui,
    id: Id,
    labels: &[&str],
    selected_idx: usize,
    height: f32,
    fill_width: Option<f32>,
    focusable: bool,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Option<usize> {
    if labels.is_empty() {
        return None;
    }
    let count = labels.len();
    let gap = 2.0;
    let enabled_motion = motion_enabled(ui.ctx());
    let font = ty.label_large();

    // Measure intrinsic width + animated spring weights for selected expansion.
    let mut base_widths = Vec::with_capacity(count);
    let mut sel_factors = Vec::with_capacity(count);
    for (i, lbl) in labels.iter().enumerate() {
        let g = ui.painter().layout_no_wrap((*lbl).to_owned(), font.clone(), cs.on_surface);
        base_widths.push(g.size().x + 28.0);
        let sf = spring_bool(
            ui.ctx(),
            id.with(("seg", i)),
            i == selected_idx,
            SpringSpec::FAST_SPATIAL,
            enabled_motion,
        );
        sel_factors.push(sf);
    }

    let total_w = if let Some(fw) = fill_width {
        fw.max(count as f32 * 44.0)
    } else {
        base_widths.iter().sum::<f32>() + gap * count.saturating_sub(1) as f32 + 10.0
    };

    let (outer_rect, _) = ui.allocate_exact_size(vec2(total_w, height), Sense::hover());
    let avail = (total_w - gap * count.saturating_sub(1) as f32).max(1.0);

    // Expressive width expansion: selected segment takes slightly more space (~1.12×).
    let weights: Vec<f32> = (0..count)
        .map(|i| {
            let base = if fill_width.is_some() { 1.0 } else { base_widths[i] };
            base * (1.0 + 0.12 * sel_factors[i].clamp(0.0, 1.25))
        })
        .collect();
    let w_sum: f32 = weights.iter().sum::<f32>().max(0.01);

    let outer_r = height * 0.5;
    let inner_rest = if height <= 34.0 {
        M3Shape::EXTRA_SMALL
    } else {
        M3Shape::SMALL
    };

    let mut x = outer_rect.left();
    let mut clicked = None;
    for (i, lbl) in labels.iter().enumerate() {
        let w = avail * (weights[i] / w_sum);
        let seg_r = Rect::from_min_size(pos2(x, outer_rect.top()), vec2(w, height));
        x += w + gap;

        let sense = if focusable {
            Sense::click()
        } else {
            Sense::click() - Sense::FOCUSABLE
        };
        let resp = ui.interact(seg_r, id.with(("hit", i)), sense);
        if focusable {
            crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
        }
        let is_sel = i == selected_idx;
        let sel_t = sel_factors[i].clamp(0.0, 1.0);
        let hov = spring_bool(
            ui.ctx(),
            id.with(("hov", i)),
            resp.hovered(),
            SpringSpec::FAST_EFFECTS,
            enabled_motion,
        );
        let press = spring_bool(
            ui.ctx(),
            id.with(("prs", i)),
            resp.is_pointer_button_down_on(),
            SpringSpec::FAST_SPATIAL,
            enabled_motion,
        );

        // Outer edges stay full pill; inner edges morph from `inner_rest` to full pill when selected/pressed.
        let inner_r = inner_rest + (outer_r - inner_rest) * (sel_t * 0.95 + press * 0.25).clamp(0.0, 1.0);
        let nw = if i == 0 { outer_r } else { inner_r };
        let sw = if i == 0 { outer_r } else { inner_r };
        let ne = if i + 1 == count { outer_r } else { inner_r };
        let se = if i + 1 == count { outer_r } else { inner_r };
        let cr = M3Shape::corners(nw, ne, sw, se);

        let bg_rest = lerp_color(cs.surface_container_highest, cs.primary, sel_t);
        let fg = lerp_color(cs.on_surface_variant, cs.on_primary, sel_t);
        let mut fill = bg_rest;
        if hov > 0.01 {
            fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Hover), hov);
        }
        if press > 0.01 {
            fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Pressed), press.clamp(0.0, 1.0));
        }

        ui.painter().rect_filled(seg_r, cr, fill);
        let g = ui.painter().layout_no_wrap((*lbl).to_owned(), font.clone(), fg);
        let clip = ui.clip_rect().intersect(seg_r.shrink2(vec2(6.0, 2.0)));
        ui.painter().with_clip_rect(clip).galley(
            pos2(seg_r.center().x - g.size().x * 0.5, seg_r.center().y - g.size().y * 0.5),
            g,
            fg,
        );

        if resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        if focusable {
            crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, seg_r, cr, false, cs);
        }
        resp.widget_info(|| egui::WidgetInfo::selected(egui::Role::RadioButton, ui.is_enabled(), is_sel, *lbl));
        if resp.clicked() && !is_sel {
            clicked = Some(i);
        }
    }

    clicked
}

/// Official Material 3 Expressive **Standard Button Group** (spaced pill/square morphing choices).
pub fn m3_standard_button_group(
    ui: &mut Ui,
    id: Id,
    labels: &[&str],
    selected_idx: usize,
    width: f32,
    height: f32,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Option<usize> {
    if labels.is_empty() {
        return None;
    }
    let count = labels.len();
    let gap = 8.0;
    let enabled_motion = motion_enabled(ui.ctx());
    let font = ty.mono_medium();
    let cols = if width < 260.0 && count >= 4 {
        2
    } else {
        count.min(4)
    };
    let bw = ((width - gap * cols.saturating_sub(1) as f32) / cols as f32).max(48.0);
    let mut clicked = None;

    for row_start in (0..count).step_by(cols) {
        let row_end = (row_start + cols).min(count);
        let (rr, _) = ui.allocate_exact_size(vec2(width, height), Sense::hover());
        for (ci, lbl) in labels[row_start..row_end].iter().enumerate() {
            let idx = row_start + ci;
            let br = Rect::from_min_size(pos2(rr.left() + ci as f32 * (bw + gap), rr.top()), vec2(bw, height));
            let resp = ui.interact(br, id.with(("std", idx)), Sense::click());
            crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
            let sel_t = spring_bool(ui.ctx(), id.with(("ss", idx)), idx == selected_idx, SpringSpec::FAST_SPATIAL, enabled_motion).clamp(0.0, 1.0);
            let hov = spring_bool(ui.ctx(), id.with(("sh", idx)), resp.hovered(), SpringSpec::FAST_EFFECTS, enabled_motion);
            let press = spring_bool(ui.ctx(), id.with(("sp", idx)), resp.is_pointer_button_down_on(), SpringSpec::FAST_SPATIAL, enabled_motion);

            let rest_r = M3Shape::MEDIUM;
            let pill_r = height * 0.5;
            let r = rest_r + (pill_r - rest_r) * (sel_t - press * 0.45).clamp(0.0, 1.0);
            let mut fill = lerp_color(cs.surface_container_highest, cs.primary, sel_t);
            let fg = lerp_color(cs.on_surface, cs.on_primary, sel_t);
            if hov > 0.01 {
                fill = lerp_color(fill, ColorScheme::apply_state_layer(fill, fg, StateLayer::Hover), hov);
            }
            ui.painter().rect_filled(br, M3Shape::uniform(r), fill);
            let g = ui.painter().layout_no_wrap((*lbl).to_owned(), font.clone(), fg);
            ui.painter().galley(pos2(br.center().x - g.size().x * 0.5, br.center().y - g.size().y * 0.5), g, fg);

            if resp.hovered() {
                ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
            }
            crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, br, M3Shape::uniform(r), false, cs);
            resp.widget_info(|| egui::WidgetInfo::selected(egui::Role::RadioButton, ui.is_enabled(), idx == selected_idx, *lbl));
            if resp.clicked() && idx != selected_idx {
                clicked = Some(idx);
            }
        }
        if row_end < count {
            ui.add_space(gap);
        }
    }

    clicked
}
