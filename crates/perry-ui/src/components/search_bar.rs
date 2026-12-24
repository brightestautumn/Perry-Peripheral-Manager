use crate::color::ColorScheme;
use crate::components::button::{M3ButtonStyle, m3_icon_button};
use crate::icons::{IconKind, paint_icon};
use crate::tokens::{M3Density, M3Elevation, M3Shape};
use egui::{Align, Frame, Layout, Margin, Sense, TextEdit, Ui, pos2, vec2};

/// Official Material 3 Expressive **Search Bar** (`52dp` Comfy / `44dp` Compact full-pill container).
/// Non-editing state is excluded from keyboard arrow focus so navigation stays on buttons/toggles;
/// clicking the bar enables text editing immediately.
pub fn m3_search_bar(
    ui: &mut Ui,
    query: &mut String,
    hint: &str,
    width: f32,
    cs: &ColorScheme,
    dm: &M3Density,
) -> egui::Response {
    let h = if dm.compact { 44.0 } else { 52.0 };
    let bar_id = ui.scope_id().with("m3_search_bar");
    let edit_flag_id = bar_id.with("editing");
    let focus_once_id = bar_id.with("focus_once");
    let (rect, bar_resp) = ui.allocate_exact_size(vec2(width, h), Sense::click() - Sense::FOCUSABLE);
    let cr = M3Shape::pill(h);
    M3Elevation::Level1.paint(ui.painter(), rect, cr, cs);
    ui.painter().rect_filled(rect, cr, cs.surface_container_high);

    let icon_x = rect.left() + 22.0;
    paint_icon(ui.painter(), pos2(icon_x, rect.center().y), 19.0, IconKind::Search, cs.on_surface_variant);

    let right_pad = if query.is_empty() { 20.0 } else { 48.0 };
    let edit_h = (dm.ty.body_large().size * 1.35).clamp(18.0, h - 10.0);
    let edit_rect = egui::Rect::from_min_max(
        pos2(rect.left() + 46.0, rect.center().y - edit_h * 0.5),
        pos2(rect.right() - right_pad, rect.center().y + edit_h * 0.5),
    );

    let mut editing = ui.ctx().data(|d| d.get_temp::<bool>(edit_flag_id).unwrap_or(false));
    if bar_resp.clicked() && !editing {
        editing = true;
        ui.ctx().data_mut(|d| {
            d.insert_temp(edit_flag_id, true);
            d.insert_temp(focus_once_id, true);
        });
    }

    let resp = if editing {
        let mut child = ui.new_child(
            egui::UiBuilder::new()
                .max_rect(edit_rect)
                .layout(Layout::left_to_right(Align::Center)),
        );
        child.spacing_mut().interact_size.y = 0.0;
        let te_resp = child.add_sized(
            vec2(edit_rect.width(), edit_h),
            TextEdit::singleline(query)
                .id(bar_id.with("te"))
                .hint_text(egui::RichText::new(hint).color(cs.on_surface_variant))
                .font(dm.ty.body_large())
                .text_color(cs.on_surface)
                .frame(Frame::NONE)
                .margin(Margin::ZERO)
                .desired_width(edit_rect.width()),
        );
        let want_focus = ui.ctx().data(|d| d.get_temp::<bool>(focus_once_id).unwrap_or(false));
        if want_focus {
            te_resp.request_focus();
            ui.ctx().data_mut(|d| d.remove::<bool>(focus_once_id));
        } else if !te_resp.has_focus() {
            ui.ctx().data_mut(|d| d.remove::<bool>(edit_flag_id));
        }
        te_resp
    } else {
        let (disp, fg) = if query.is_empty() {
            (hint, cs.on_surface_variant)
        } else {
            (query.as_str(), cs.on_surface)
        };
        let clip = ui.clip_rect().intersect(edit_rect);
        let galley = ui.painter().layout_no_wrap(disp.to_string(), dm.ty.body_large(), fg);
        let gy = edit_rect.center().y - galley.size().y * 0.5;
        ui.painter().with_clip_rect(clip).galley(pos2(edit_rect.left(), gy), galley, fg);
        if bar_resp.hovered() {
            ui.ctx().set_cursor_icon(egui::CursorIcon::Text);
        }
        bar_resp
    };

    if !query.is_empty() {
        let cr_rect = egui::Rect::from_center_size(pos2(rect.right() - 24.0, rect.center().y), vec2(32.0, 32.0));
        let mut clr_ui = ui.new_child(egui::UiBuilder::new().max_rect(cr_rect));
        if m3_icon_button(&mut clr_ui, IconKind::Close, "Clear search", M3ButtonStyle::Text, 32.0, false, cs).clicked() {
            query.clear();
            ui.ctx().data_mut(|d| d.remove::<bool>(edit_flag_id));
        }
    }

    resp
}
