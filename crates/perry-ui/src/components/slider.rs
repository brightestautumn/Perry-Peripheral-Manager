use crate::color::ColorScheme;
use crate::motion::{SpringSpec, motion_enabled, spring_bool};
use crate::tokens::{M3Shape, M3Type};
use egui::{Align2, CursorIcon, Rect, Response, Sense, Ui, pos2, vec2};

/// Official Material 3 Expressive **Slider** size tiers.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum M3SliderSize {
    /// Default expressive slider: 14px thick track, 36px vertical pill handle.
    Xs,
    /// Small prominent slider: 20px thick track, 40px vertical pill handle.
    Sm,
}

impl M3SliderSize {
    fn track_h(self) -> f32 {
        match self {
            Self::Xs => 14.0,
            Self::Sm => 20.0,
        }
    }

    fn handle_h(self) -> f32 {
        match self {
            Self::Xs => 34.0,
            Self::Sm => 40.0,
        }
    }
}

/// Official Material 3 Expressive **Slider**:
/// - Thick rounded active & inactive tracks with **2dp inner corners** facing the handle.
/// - **6dp gap** around the **vertical pill handle** (`4dp` wide resting → `2.5dp` while dragged!).
/// - **4dp stop indicator dot** at end of inactive track (plus discrete stops if `step_stops > 0`).
/// - Floating **`inverseSurface` value pill tooltip** while dragging or hovering.
pub fn m3_slider(
    ui: &mut Ui,
    value: &mut f32,
    range: std::ops::RangeInclusive<f32>,
    size: M3SliderSize,
    step_stops: usize,
    value_label: Option<&str>,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Response {
    m3_slider_ex(ui, value, range, size, step_stops, value_label, true, false, cs, ty)
}

/// Extended slider supporting non-focusable embedded mode (e.g. inside a focusable DPI tile)
/// and modal edit hint (`Enter` to enter adjust mode, `Left`/`Right` to adjust, `Esc` to exit).
#[allow(clippy::too_many_arguments)]
pub fn m3_slider_ex(
    ui: &mut Ui,
    value: &mut f32,
    range: std::ops::RangeInclusive<f32>,
    size: M3SliderSize,
    step_stops: usize,
    value_label: Option<&str>,
    focusable: bool,
    force_active_hint: bool,
    cs: &ColorScheme,
    ty: &M3Type,
) -> Response {
    let min = *range.start();
    let max = (*range.end()).max(min + f32::EPSILON);
    let track_h = size.track_h();
    let handle_h = size.handle_h();
    let width = ui.available_width().max(80.0);

    let sense = if focusable {
        Sense::click_and_drag()
    } else {
        Sense::click_and_drag() - Sense::FOCUSABLE
    };
    let (outer, mut resp) = ui.allocate_exact_size(vec2(width, handle_h), sense);
    if focusable {
        crate::kb_nav::record_page_focus_candidate(ui.ctx(), resp.id);
    }
    let enabled_motion = motion_enabled(ui.ctx());
    let dragging = resp.dragged() || resp.is_pointer_button_down_on();
    let editing = focusable && crate::kb_nav::is_slider_editing(ui.ctx(), resp.id);
    if editing && !resp.has_focus() {
        crate::kb_nav::set_active_slider_edit(ui.ctx(), None);
    }
    let active_m = spring_bool(
        ui.ctx(),
        resp.id.with("sl_act"),
        dragging || editing || force_active_hint,
        SpringSpec::FAST_SPATIAL,
        enabled_motion,
    );
    let hov = spring_bool(
        ui.ctx(),
        resp.id.with("sl_hov"),
        resp.hovered() || dragging || editing || force_active_hint,
        SpringSpec::FAST_EFFECTS,
        enabled_motion,
    );

    let outer_r = track_h * 0.5;
    let pad_x = outer_r.max(6.0);
    let usable_w = (outer.width() - pad_x * 2.0).max(20.0);
    if dragging || resp.clicked() {
        if let Some(pos) = resp.interact_pointer_pos() {
            let norm = ((pos.x - (outer.left() + pad_x)) / usable_w).clamp(0.0, 1.0);
            let next = min + norm * (max - min);
            if (next - *value).abs() > f32::EPSILON {
                *value = next;
                resp.mark_changed();
            }
        }
    }
    if focusable && resp.has_focus() {
        let enter_pressed = ui.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
        if enter_pressed {
            if editing {
                crate::kb_nav::set_active_slider_edit(ui.ctx(), None);
            } else {
                crate::kb_nav::set_active_slider_edit(ui.ctx(), Some(resp.id));
            }
        } else if editing {
            ui.memory_mut(|m| {
                m.set_focus_lock_filter(
                    resp.id,
                    egui::EventFilter {
                        horizontal_arrows: true,
                        vertical_arrows: true,
                        ..Default::default()
                    },
                );
            });
            let step = if step_stops > 1 {
                (max - min) / step_stops as f32
            } else {
                ((max - min) / 20.0).max(1.0).min(max - min)
            };
            let mut next = *value;
            ui.input_mut(|i| {
                if i.consume_key(egui::Modifiers::NONE, egui::Key::ArrowLeft) {
                    next = (*value - step).clamp(min, max);
                } else if i.consume_key(egui::Modifiers::NONE, egui::Key::ArrowRight) {
                    next = (*value + step).clamp(min, max);
                } else if i.consume_key(egui::Modifiers::NONE, egui::Key::Home) {
                    next = min;
                } else if i.consume_key(egui::Modifiers::NONE, egui::Key::End) {
                    next = max;
                }
            });
            if (next - *value).abs() > f32::EPSILON {
                *value = next;
                resp.mark_changed();
            }
        }
    }

    let norm = ((*value - min) / (max - min)).clamp(0.0, 1.0);
    let handle_x = outer.left() + pad_x + norm * usable_w;
    let cy = outer.center().y;

    let gap = 6.0; // Official M3E `thumbTrackGapSize = 6dp`.
    let handle_w = 4.5 - 1.7 * active_m.clamp(0.0, 1.0);
    let inner_r = 2.0; // Official M3E `trackInsideCornerSize = 2dp`.

    // Active track (left of handle).
    let act_right = (handle_x - gap - handle_w * 0.5).max(outer.left());
    if act_right - outer.left() > 2.0 {
        let act_r = Rect::from_min_max(
            pos2(outer.left(), cy - track_h * 0.5),
            pos2(act_right, cy + track_h * 0.5),
        );
        ui.painter().rect_filled(
            act_r,
            M3Shape::corners(outer_r, inner_r, outer_r, inner_r),
            cs.primary,
        );
    }

    // Inactive track (right of handle).
    let inact_left = (handle_x + gap + handle_w * 0.5).min(outer.right());
    if outer.right() - inact_left > 2.0 {
        let inact_r = Rect::from_min_max(
            pos2(inact_left, cy - track_h * 0.5),
            pos2(outer.right(), cy + track_h * 0.5),
        );
        ui.painter().rect_filled(
            inact_r,
            M3Shape::corners(inner_r, outer_r, inner_r, outer_r),
            cs.surface_container_highest,
        );
        // Official M3E 4dp end stop indicator dot (continuous sliders only; discrete sliders draw exact stops below).
        if step_stops <= 1 {
            let dot_x = outer.right() - pad_x;
            if dot_x > inact_left + 4.0 {
                ui.painter().circle_filled(pos2(dot_x, cy), 2.2, cs.primary);
            }
        }
    }

    // Optional discrete stop indicators along track (`4dp` dots).
    if step_stops > 1 {
        for i in 0..=step_stops {
            let t = i as f32 / step_stops as f32;
            let sx = outer.left() + pad_x + t * usable_w;
            if (sx - handle_x).abs() > gap + handle_w + 4.0 {
                let col = if sx < handle_x {
                    cs.on_primary
                } else {
                    cs.primary
                };
                ui.painter().circle_filled(pos2(sx, cy), 2.0, ColorScheme::with_alpha(col, 0.75));
            }
        }
    }

    // Vertical pill handle (thumb).
    let hh = handle_h * (1.0 - 0.06 * (1.0 - active_m.clamp(0.0, 1.0)));
    let handle_rect = Rect::from_center_size(pos2(handle_x, cy), vec2(handle_w, hh));
    ui.painter().rect_filled(handle_rect, M3Shape::pill(handle_w), cs.primary);

    // Floating value indicator bubble when hovering/dragging.
    if hov > 0.05 {
        let txt = value_label
            .map(|s| s.to_owned())
            .unwrap_or_else(|| format!("{:.0}", *value));
        let font = ty.label_medium();
        let g = ui.painter().layout_no_wrap(txt.clone(), font.clone(), cs.inverse_on_surface);
        let bw = (g.size().x + 18.0).max(36.0);
        let bh = 26.0;
        let tip_rect = Rect::from_center_size(
            pos2(handle_x.clamp(outer.left() + bw * 0.5, outer.right() - bw * 0.5), outer.top() - 14.0 - 4.0 * hov),
            vec2(bw, bh),
        );
        let fg_painter = ui.ctx().layer_painter(egui::LayerId::new(
            egui::Order::Tooltip,
            resp.id.with("sl_tip"),
        ));
        fg_painter.rect_filled(
            tip_rect,
            M3Shape::pill(bh),
            ColorScheme::with_alpha(cs.inverse_surface, hov.clamp(0.0, 1.0)),
        );
        fg_painter.text(
            tip_rect.center(),
            Align2::CENTER_CENTER,
            txt,
            font,
            ColorScheme::with_alpha(cs.inverse_on_surface, hov.clamp(0.0, 1.0)),
        );
    }

    if focusable {
        let is_ed = crate::kb_nav::is_slider_editing(ui.ctx(), resp.id);
        crate::kb_nav::paint_kb_focus_and_scroll(ui, &resp, outer, M3Shape::pill(handle_h), is_ed, cs);
    }
    resp.widget_info(|| {
        let lbl = value_label
            .map(|s| s.to_owned())
            .unwrap_or_else(|| format!("{:.0}", *value));
        egui::WidgetInfo::slider(ui.is_enabled(), *value as f64, lbl)
    });
    if resp.hovered() || dragging {
        ui.ctx().set_cursor_icon(CursorIcon::Grab);
    }
    resp
}
