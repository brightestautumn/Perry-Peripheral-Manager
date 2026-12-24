use crate::controller::AppController;
use egui::{Align, Frame, Id, Layout, Margin, Order, Rect, Sense, Stroke, Ui, pos2, vec2};
use perry_sdk::{ActionOptionSpec, ControlBindingState};
use perry_ui::{
    ArtworkCache, CanvasMode, CanvasParams, ColorScheme, ColorWheelCache, IconKind, M3BadgeTone,
    M3ButtonSize, M3ButtonStyle, M3CardStyle, M3Density, M3Elevation, M3Shape, M3SliderSize,
    SpringSpec, ThemeLabels, format_hex_color, lerp_color, m3_badge, m3_button, m3_button_ex,
    m3_card, m3_card_rect, m3_connected_button_group, m3_effect_preview_card, m3_icon_button,
    m3_manual_apply_title, m3_search_bar, m3_slider, m3_switch, motion_enabled, paint_icon,
    parse_hex_color, show_color_wheel, show_device_canvas, show_palette_slot_chip, spring_bool,
};
use serde_json::{Value, json};
use std::time::{Duration, Instant};

#[derive(Default)]
pub struct ControlsUiState {
    pub selected_control_id: String,
    pub hovered_control: Option<String>,
    pub action_search: String,
    pub pick_anchors: bool,
    pub popover_open: bool,
    pub popover_anchor_rect: Option<Rect>,
    pub popover_opened_at: Option<Instant>,
}

#[derive(Default)]
pub struct LightingUiState {
    pub zone_index: usize,
    pub selected_palette_slot: usize,
    pub last_active_mode: String,
    pub hex_input: String,
    pub hex_synced_from: String,
}

/// Device — Controls: spacious M3 Expressive stage + floating key-anchored mapping sheet/popover.
pub fn show_controls_tab(
    ui: &mut Ui,
    ctrl: &mut AppController,
    cache: &mut ArtworkCache,
    ui_st: &mut ControlsUiState,
    cs: &ColorScheme,
    dm: &M3Density,
) {
    let svg_path = ctrl.active_svg_path();
    let overrides = ctrl.active_anchor_overrides_map();
    let Some(desc) = ctrl.active_controls_descriptor().cloned() else {
        crate::shell_pages::show_centered_scroll(ui, 720.0, dm, |ui, cw| {
            m3_card(ui, cw, 120.0, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
                ui.label(
                    egui::RichText::new("This device does not expose remappable controls.")
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface_variant),
                );
            });
        });
        return;
    };
    let bindings = ctrl.active_bindings().to_vec();
    let category = ctrl.active_category();

    if ui_st.selected_control_id.is_empty() {
        if let Some(first) = desc.inputs.first() {
            ui_st.selected_control_id = first.id.clone();
        }
    }

    let avail = ui.available_size();
    let stage_w = (avail.x - dm.page_pad * 2.0).max(400.0);
    let stage_h = (avail.y - dm.bottom_clear - 16.0).clamp(440.0, 780.0);
    let stage_outer = Rect::from_min_size(
        pos2(ui.max_rect().left() + dm.page_pad, ui.cursor().top() + 8.0),
        vec2(stage_w, stage_h),
    );
    ui.allocate_exact_size(vec2(stage_w, stage_h + dm.bottom_clear), Sense::hover());

    let mut save_anchor = None;
    let mut clear_anchors = false;
    let mut assign_action: Option<(String, ActionOptionSpec)> = None;

    m3_card_rect(ui, stage_outer, M3CardStyle::FilledLow, dm.card_radius, 18.0, cs, |ui| {
        ui.horizontal(|ui| {
            if ui_st.pick_anchors {
                m3_badge(ui, ThemeLabels::BADGE_CALIBRATE, M3BadgeTone::Secondary, cs, &dm.ty);
                ui.add_space(6.0);
                ui.label(
                    egui::RichText::new("Click the illustration to place the selected button anchor")
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface),
                );
            } else {
                m3_manual_apply_title(ui, "Button Mapping", dm.ty.title_small(), cs.on_surface, cs);
                ui.add_space(6.0);
                ui.label(
                    egui::RichText::new("Click any callout pill to remap")
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface_variant),
                );
            }
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                if ui_st.pick_anchors {
                    if m3_button_ex(ui, ThemeLabels::ACT_DONE, M3ButtonStyle::Filled, M3ButtonSize::Xs, Some(IconKind::Check), None, true, false, cs, &dm.ty).clicked() {
                        ui_st.pick_anchors = false;
                    }
                    if m3_button_ex(ui, ThemeLabels::ACT_RESET, M3ButtonStyle::Tonal, M3ButtonSize::Xs, Some(IconKind::Restart), None, true, false, cs, &dm.ty).clicked() {
                        clear_anchors = true;
                    }
                } else if m3_button_ex(ui, ThemeLabels::ACT_CALIBRATE, M3ButtonStyle::Tonal, M3ButtonSize::Xs, Some(IconKind::Crosshair), None, true, false, cs, &dm.ty).clicked() {
                    ui_st.pick_anchors = true;
                    ui_st.popover_open = false;
                }
            });
        });

        ui.add_space(6.0);
        let show_batt = ctrl.active_capabilities().battery
            && ctrl.active_connection().battery_percent.is_some();
        let batt_reserve = if show_batt { 44.0 } else { 0.0 };
        let canvas_sz = vec2(ui.available_width(), (stage_h - 86.0 - batt_reserve).max(280.0));
    let selected_id = if ui_st.popover_open || ui_st.pick_anchors {
        ui_st.selected_control_id.as_str()
    } else {
        ""
    };
    let out = show_device_canvas(
        ui,
        cache,
        canvas_sz,
        CanvasParams {
            mode: CanvasMode::ControlsOverlay,
            category,
            artwork_path: &svg_path,
            inputs: &desc.inputs,
            bindings: &bindings,
            anchor_overrides: &overrides,
            selected_control: selected_id,
            hovered_control: &mut ui_st.hovered_control,
            pick_anchors: ui_st.pick_anchors,
        },
        cs,
    );
        if let Some(cid) = out.clicked_control {
            ui_st.selected_control_id = cid;
            ui_st.popover_anchor_rect = out.clicked_anchor_rect;
            ui_st.popover_open = !ui_st.pick_anchors;
            ui_st.popover_opened_at = Some(Instant::now());
            ui_st.action_search.clear();
        }
        if let Some((cid, ax, ay)) = out.placed_anchor {
            save_anchor = Some((cid, ax, ay));
        }

        // Minimal CMF-style battery indicator under device illustration (no device name).
        if show_batt {
            if let Some(bp) = ctrl.active_connection().battery_percent {
                let pct = bp.clamp(0, 100);
                let charging = ctrl.active_connection().charging;
                ui.add_space(6.0);
                ui.vertical_centered(|ui| {
                    let bar_w = 112.0;
                    let bar_h = 3.5;
                    let (bar_r, bar_resp) = ui.allocate_exact_size(vec2(bar_w, bar_h), Sense::hover());
                    let fill_col = if charging {
                        cs.success
                    } else if pct <= 15 {
                        cs.error
                    } else {
                        cs.on_surface
                    };
                    ui.painter().rect_filled(bar_r, M3Shape::pill(bar_h), cs.surface_container_highest);
                    let fw = (bar_w * (pct as f32 / 100.0)).max(if pct > 0 { 4.0 } else { 0.0 });
                    if fw > 0.0 {
                        let fill_r = Rect::from_min_size(bar_r.min, vec2(fw, bar_h));
                        ui.painter().rect_filled(fill_r, M3Shape::pill(bar_h), fill_col);
                    }
                    let txt = if charging {
                        format!("Charging {pct}%")
                    } else {
                        format!("{pct}%")
                    };
                    bar_resp.widget_info(|| {
                        egui::WidgetInfo::labeled(
                            egui::Role::ProgressIndicator,
                            true,
                            format!("Battery {txt}"),
                        )
                    });
                    ui.add_space(6.0);
                    ui.label(
                        egui::RichText::new(txt)
                            .font(dm.ty.mono_medium())
                            .color(cs.on_surface_variant),
                    );
                });
            }
        }
    });

    // Anchored M3 Expressive floating mapping popover (left or right of the clicked button!).
    if ui_st.popover_open && !ui_st.pick_anchors {
        if let Some(sel_inp) = desc.inputs.iter().find(|i| i.id == ui_st.selected_control_id).cloned() {
            let cur_bind = bindings
                .iter()
                .find(|b| b.control_id == sel_inp.id)
                .cloned()
                .unwrap_or(ControlBindingState {
                    control_id: sel_inp.id.clone(),
                    kind: "none".into(),
                    action: "none".into(),
                    label: "Unassigned".into(),
                });

            let screen = ui.ctx().content_rect();
            let pop_w = if dm.compact { 268.0 } else { 296.0 };
            let pop_h = (screen.height() * 0.56).clamp(320.0, 440.0);
            let anchor = ui_st.popover_anchor_rect.unwrap_or(Rect::from_center_size(stage_outer.center(), vec2(120.0, 44.0)));

            // Open left-side callouts on the left and right-side callouts on the right, clamped cleanly inside viewport.
            let x = if anchor.center().x < stage_outer.center().x {
                (anchor.left() - pop_w - 14.0).max(screen.left() + 16.0)
            } else {
                (anchor.right() + 14.0).min(screen.right() - pop_w - 16.0)
            };
            let y = (anchor.center().y - pop_h * 0.45).clamp(screen.top() + 72.0, screen.bottom() - pop_h - dm.bottom_clear);
            let pop_rect = Rect::from_min_size(pos2(x, y), vec2(pop_w, pop_h));

            let grace_over = ui_st
                .popover_opened_at
                .is_none_or(|t| t.elapsed() > Duration::from_millis(180));
            let clicked_outside = grace_over
                && ui.input(|i| i.pointer.any_pressed())
                && ui
                    .input(|i| i.pointer.press_origin())
                    .is_some_and(|p| !pop_rect.contains(p) && !anchor.contains(p));

            if clicked_outside {
                ui_st.popover_open = false;
            } else {
                let mut close_btn = false;
                egui::Area::new(Id::unique("m3_map_popover"))
                    .order(Order::Foreground)
                    .fixed_pos(pop_rect.min)
                    .show(ui.ctx(), |ui| {
                        Frame::NONE
                            .fill(cs.surface_container_high)
                            .corner_radius(M3Shape::uniform(M3Shape::EXTRA_LARGE))
                            .inner_margin(Margin::same(16))
                            .stroke(Stroke::NONE)
                            .shadow(M3Elevation::Level4.shadow(cs))
                            .show(ui, |ui| {
                                let iw = pop_w - 32.0;
                                ui.set_width(iw);
                                ui.horizontal(|ui| {
                                    ui.vertical(|ui| {
                                        ui.spacing_mut().item_spacing.y = 4.0;
                                        m3_manual_apply_title(ui, &sel_inp.label, dm.ty.title_large(), cs.on_surface, cs);
                                        m3_badge(ui, &cur_bind.label, M3BadgeTone::Primary, cs, &dm.ty);
                                    });
                                    ui.with_layout(Layout::right_to_left(Align::Min), |ui| {
                                        if m3_icon_button(ui, IconKind::Close, "Close", M3ButtonStyle::Tonal, 32.0, false, cs).clicked() {
                                            close_btn = true;
                                        }
                                    });
                                });
                                ui.add_space(10.0);
                                m3_search_bar(ui, &mut ui_st.action_search, "Filter actions…", iw, cs, dm);
                                ui.add_space(10.0);

                                let q = ui_st.action_search.trim().to_ascii_lowercase();
                                let mut opts: Vec<ActionOptionSpec> = desc
                                    .available_actions
                                    .iter()
                                    .filter(|a| {
                                        q.is_empty()
                                            || a.label.to_ascii_lowercase().contains(&q)
                                            || a.category.to_ascii_lowercase().contains(&q)
                                    })
                                    .cloned()
                                    .collect();
                                if sel_inp.supports_macros {
                                    for m in &ctrl.macros {
                                        if q.is_empty() || m.name.to_ascii_lowercase().contains(&q) {
                                            opts.push(ActionOptionSpec {
                                                id: format!("macro:{}", m.id),
                                                category: "Macro".into(),
                                                label: m.name.clone(),
                                                kind: "macro".into(),
                                                action: m.id.clone(),
                                                detail: format!("{} events", m.events.len()),
                                                host_only: true,
                                            });
                                        }
                                    }
                                }

                                let motion = motion_enabled(ui.ctx());
                                egui::ScrollArea::vertical()
                                    .max_height((pop_h - 170.0).max(120.0))
                                    .auto_shrink([false, false])
                                    .show(ui, |ui| {
                                        let cnt = opts.len();
                                        for (idx, opt) in opts.iter().enumerate() {
                                            let active = opt.action == cur_bind.action && opt.kind == cur_bind.kind;
                                            let (rr, resp) = ui.allocate_exact_size(vec2(iw - 4.0, 38.0), Sense::click());
                                            let sel_t = spring_bool(ui.ctx(), resp.id.with("s"), active, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
                                            let hov = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() && !active, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);
                                            let cr = if active {
                                                M3Shape::pill(38.0)
                                            } else if cnt == 1 {
                                                M3Shape::uniform(14.0)
                                            } else if idx == 0 {
                                                M3Shape::corners(14.0, 14.0, 5.0, 5.0)
                                            } else if idx + 1 == cnt {
                                                M3Shape::corners(5.0, 5.0, 14.0, 14.0)
                                            } else {
                                                M3Shape::uniform(5.0)
                                            };
                                            let bg = lerp_color(
                                                lerp_color(cs.surface_container, cs.surface_container_highest, hov),
                                                cs.secondary_container,
                                                sel_t,
                                            );
                                            let fg = lerp_color(cs.on_surface, cs.on_secondary_container, sel_t);
                                            ui.painter().rect_filled(rr, cr, bg);
                                            let g = ui.painter().layout_no_wrap(opt.label.clone(), dm.ty.label_large(), fg);
                                            ui.painter().galley(pos2(rr.left() + 14.0, rr.center().y - g.size().y * 0.5), g, fg);
                                            if active {
                                                paint_icon(ui.painter(), pos2(rr.right() - 16.0, rr.center().y), 14.0, IconKind::Check, cs.on_secondary_container);
                                            } else if !opt.category.is_empty() {
                                                ui.painter().text(
                                                    pos2(rr.right() - 12.0, rr.center().y),
                                                    egui::Align2::RIGHT_CENTER,
                                                    &opt.category,
                                                    dm.ty.mono_small(),
                                                    cs.on_surface_variant,
                                                );
                                            }
                                            if resp.hovered() {
                                                ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                                            }
                                            if resp.clicked() && sel_inp.programmable && desc.remap_allowed {
                                                assign_action = Some((sel_inp.id.clone(), opt.clone()));
                                            }
                                            if idx + 1 < cnt {
                                                ui.add_space(2.0);
                                            }
                                        }
                                    });
                            });
                    });
                if close_btn {
                    ui_st.popover_open = false;
                }
            }
        }
    }

    if let Some((cid, ax, ay)) = save_anchor {
        ctrl.save_anchor_override(&cid, ax, ay);
        ctrl.toast(format!("Saved anchor for {cid}"), false);
    }
    if clear_anchors {
        ctrl.clear_anchor_overrides();
        ctrl.toast("Reset button anchors to manifest defaults", false);
    }
    if let Some((cid, opt)) = assign_action {
        let bind = ControlBindingState {
            control_id: cid.clone(),
            kind: opt.kind,
            action: opt.action,
            label: opt.label,
        };
        ctrl.write_binding_async(cid, bind);
    }
}

fn default_palette_vec() -> Vec<String> {
    ColorScheme::DEFAULT_LIGHTING_HEXES
        .iter()
        .map(|s| (*s).to_string())
        .collect()
}

fn is_dpi_lighting_mode(mode: &str) -> bool {
    let m = mode.to_ascii_lowercase();
    m == "dpi_static" || m == "dpi_breathing" || m.starts_with("dpi_")
}

fn mode_palette_from_state(
    st_snap: &Value,
    mode_key: &str,
    use_legacy_fallback: bool,
) -> Vec<String> {
    if let Some(arr) = st_snap
        .pointer(&format!("/lighting/mode_palettes/{mode_key}"))
        .and_then(Value::as_array)
    {
        let v: Vec<String> = arr.iter().filter_map(|x| x.as_str().map(String::from)).take(6).collect();
        if v.len() == 6 {
            return v;
        }
    }
    if use_legacy_fallback {
        if let Some(arr) = st_snap
            .pointer("/lighting/palette")
            .or_else(|| st_snap.pointer("/lighting/user_colors"))
            .and_then(Value::as_array)
        {
            let v: Vec<String> = arr.iter().filter_map(|x| x.as_str().map(String::from)).take(6).collect();
            if v.len() == 6 {
                return v;
            }
        }
    }
    default_palette_vec()
}

fn mode_color_from_state(
    st_snap: &Value,
    mode_key: &str,
    pal: &[String],
    fallback: &str,
    use_legacy_fallback: bool,
) -> String {
    if let Some(c) = st_snap
        .pointer(&format!("/lighting/mode_colors/{mode_key}"))
        .and_then(Value::as_str)
    {
        if parse_hex_color(c).is_some() {
            return c.to_ascii_uppercase();
        }
    }
    if use_legacy_fallback {
        if let Some(c) = st_snap.pointer("/lighting/color").and_then(Value::as_str) {
            if parse_hex_color(c).is_some() {
                return c.to_ascii_uppercase();
            }
        }
    }
    pal.first().cloned().unwrap_or_else(|| fallback.to_string())
}

/// Device — Lighting: M3 Expressive RGB Effect cards + master toggle + per-mode palettes / DPI stage colors + hex input.
pub fn show_lighting_tab(
    ui: &mut Ui,
    ctrl: &mut AppController,
    wheel: &mut ColorWheelCache,
    ui_st: &mut LightingUiState,
    elapsed: f32,
    animate: bool,
    cs: &ColorScheme,
    dm: &M3Density,
) {
    let st_snap = ctrl.active_state().clone();
    let Some(desc) = ctrl.active_lighting_descriptor().cloned() else {
        crate::shell_pages::show_centered_scroll(ui, 720.0, dm, |ui, cw| {
            m3_card(ui, cw, 120.0, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
                ui.label(
                    egui::RichText::new("This module does not expose RGB lighting controls.")
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface_variant),
                );
            });
        });
        return;
    };

    let visible_effects: Vec<_> = desc.effects.iter().filter(|e| e.id != "off").collect();
    let cur_mode = st_snap
        .pointer("/lighting/mode")
        .and_then(Value::as_str)
        .unwrap_or("single_static")
        .to_string();
    if cur_mode != "off" {
        ui_st.last_active_mode = cur_mode.clone();
    } else if ui_st.last_active_mode.is_empty() {
        ui_st.last_active_mode = visible_effects
            .first()
            .map(|e| e.id.clone())
            .unwrap_or_else(|| "single_static".into());
    }
    let effective_mode = if cur_mode == "off" {
        ui_st.last_active_mode.clone()
    } else {
        cur_mode.clone()
    };
    let dpi_mode = is_dpi_lighting_mode(&effective_mode);

    let dpi_stage_colors: Vec<(String, i64)> = st_snap
        .get("dpi_stages")
        .and_then(Value::as_array)
        .map(|arr| {
            arr.iter()
                .take(6)
                .enumerate()
                .map(|(i, s)| {
                    let col = s
                        .get("color")
                        .and_then(Value::as_str)
                        .filter(|h| parse_hex_color(h).is_some())
                        .map(|h| h.to_ascii_uppercase())
                        .unwrap_or_else(|| ColorScheme::DEFAULT_LIGHTING_HEXES[i % 6].to_string());
                    let val = s.get("value").and_then(Value::as_i64).unwrap_or(800);
                    (col, val)
                })
                .collect()
        })
        .unwrap_or_default();

    let pal_hexes = mode_palette_from_state(&st_snap, &effective_mode, true);
    let slot_cap = if dpi_mode && !dpi_stage_colors.is_empty() {
        dpi_stage_colors.len()
    } else {
        pal_hexes.len().max(1)
    };
    let sel_slot = ui_st.selected_palette_slot.min(slot_cap.saturating_sub(1));
    ui_st.selected_palette_slot = sel_slot;

    let fallback_hex = format_hex_color(cs.primary);
    let cur_hex = if dpi_mode && !dpi_stage_colors.is_empty() {
        dpi_stage_colors[sel_slot].0.clone()
    } else {
        mode_color_from_state(&st_snap, &effective_mode, &pal_hexes, &fallback_hex, true)
    };
    let mut cur_color = parse_hex_color(&cur_hex).unwrap_or(cs.primary);
    let mut brightness = st_snap
        .pointer("/lighting/brightness")
        .and_then(Value::as_i64)
        .unwrap_or(desc.max_brightness as i64) as f32;
    let mut speed = st_snap
        .pointer("/lighting/speed")
        .and_then(Value::as_i64)
        .unwrap_or(desc.max_speed as i64 / 2) as f32;
    let pal_colors: Vec<egui::Color32> = if dpi_mode && !dpi_stage_colors.is_empty() {
        dpi_stage_colors
            .iter()
            .filter_map(|(h, _)| parse_hex_color(h))
            .collect()
    } else {
        pal_hexes.iter().filter_map(|h| parse_hex_color(h)).collect()
    };
    let uses_user_colors = st_snap.pointer("/lighting/user_colors").is_some()
        && st_snap.pointer("/lighting/palette").is_none();

    let mut pending_patch: Option<(Value, bool)> = None;
    let mut pending_dpi_color: Option<(usize, String, bool)> = None;
    let mut pending_mode_pal_save: Option<(String, Vec<String>, String)> = None;
    let mut pending_reset_dpi_colors = false;

    let avail = ui.available_size();
    let cw = (avail.x - dm.page_pad * 2.0).clamp(320.0, 1140.0);
    let side_x = ((avail.x - cw) * 0.5).max(dm.page_pad);
    let top_pad = dm.page_pad * 0.6;
    let stage_h = (avail.y - top_pad - dm.bottom_clear).max(460.0);
    let side_w = (cw * 0.34).clamp(270.0, 348.0);
    let gap = dm.section_gap;
    let left_w = (cw - side_w - gap).max(320.0);

    let (full_rect, _) = ui.allocate_exact_size(avail, Sense::hover());
    let origin = pos2(full_rect.left() + side_x, full_rect.top() + top_pad);
    let zone_h = 56.0;
    let zone_rect = Rect::from_min_size(origin, vec2(left_w, zone_h));
    let grid_rect = Rect::from_min_size(
        pos2(origin.x, zone_rect.bottom() + 14.0),
        vec2(left_w, (stage_h - zone_h - 14.0).max(160.0)),
    );
    let side_rect = Rect::from_min_size(
        pos2(origin.x + left_w + gap, origin.y),
        vec2(side_w, stage_h),
    );

    // LEFT TOP — Static RGB Effects header + master LED on/off toggle (zone pill only when >1 zone!)
    m3_card_rect(ui, zone_rect, M3CardStyle::FilledLow, dm.group_outer_radius, 12.0, cs, |ui| {
        ui.horizontal(|ui| {
            ui.add_space(6.0);
            ui.label(egui::RichText::new(ThemeLabels::SECTION_RGB).font(dm.ty.title_large()).color(cs.on_surface));
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 12.0;
                let mut on = cur_mode != "off";
                let sw_resp = m3_switch(ui, &mut on, dm.compact, cs)
                    .on_hover_text("Toggle LED lighting on or off");
                if sw_resp.changed() {
                    let next = if on { ui_st.last_active_mode.clone() } else { "off".into() };
                    pending_patch = Some((json!({ "mode": next }), false));
                }
                if desc.zones.len() > 1 {
                    let zones: Vec<&str> = desc.zones.iter().map(|z| z.name.as_str()).collect();
                    if let Some(p) = m3_connected_button_group(
                        ui,
                        ui.scope_id().with("zone_cbg"),
                        &zones,
                        ui_st.zone_index.min(zones.len().saturating_sub(1)),
                        32.0,
                        None,
                        cs,
                        &dm.ty,
                    ) {
                        ui_st.zone_index = p;
                    }
                }
            });
        });
    });

    // LEFT BODY — Independently scrollable RGB Effects grid (no "LED Off" card)
    let mut left_ui = ui.new_child(
        egui::UiBuilder::new()
            .id_salt("rgb_effects_area")
            .max_rect(grid_rect)
            .layout(Layout::top_down(Align::Min)),
    );
    left_ui.set_clip_rect(ui.clip_rect().intersect(grid_rect));
    egui::ScrollArea::vertical()
        .id_salt("rgb_effects_scroll")
        .auto_shrink([false, false])
        .show(&mut left_ui, |ui| {
            let cols = if left_w >= 520.0 { 3 } else { 2 };
            let egap = if dm.compact { 10.0 } else { 14.0 };
            let ew = ((left_w - egap * (cols as f32 - 1.0) - 8.0) / cols as f32).max(140.0);
            let eh = if dm.compact { 126.0 } else { 144.0 };

            for row_start in (0..visible_effects.len()).step_by(cols) {
                let row_end = (row_start + cols).min(visible_effects.len());
                let (rr, _) = ui.allocate_exact_size(vec2(left_w - 8.0, eh), Sense::hover());
                for (ci, fx) in visible_effects[row_start..row_end].iter().enumerate() {
                    let er = Rect::from_min_size(pos2(rr.left() + ci as f32 * (ew + egap), rr.top()), vec2(ew, eh));
                    if m3_effect_preview_card(
                        ui,
                        er,
                        fx,
                        cur_mode == fx.id,
                        cur_color,
                        &pal_colors,
                        elapsed,
                        animate,
                        cs,
                        &dm.ty,
                    )
                    .clicked()
                    {
                        let next_pal = mode_palette_from_state(&st_snap, &fx.id, false);
                        let next_col = mode_color_from_state(&st_snap, &fx.id, &next_pal, &cur_hex, false);
                        ui_st.selected_palette_slot = next_pal
                            .iter()
                            .position(|h| h.eq_ignore_ascii_case(&next_col))
                            .unwrap_or(0);
                        ui_st.hex_input = next_col.clone();
                        ui_st.hex_synced_from = next_col.clone();
                        let mut obj = json!({ "mode": fx.id, "color": next_col });
                        if uses_user_colors {
                            obj["user_colors"] = json!(next_pal);
                        } else {
                            obj["palette"] = json!(next_pal);
                        }
                        pending_mode_pal_save = Some((fx.id.clone(), next_pal, next_col));
                        pending_patch = Some((obj, false));
                    }
                }
                if row_end < visible_effects.len() {
                    ui.add_space(egap);
                }
            }
            ui.add_space(16.0);
        });

    // RIGHT — Static, full-height Active Effect sidebar
    let active_fx = desc.effects.iter().find(|e| e.id == cur_mode);
    m3_card_rect(ui, side_rect, M3CardStyle::FilledLow, dm.card_radius, dm.card_pad, cs, |ui| {
        ui.vertical(|ui| {
            ui.spacing_mut().item_spacing.y = 2.0;
            ui.horizontal(|ui| {
                ui.label(egui::RichText::new(ThemeLabels::SECTION_ACTIVE_EFFECT).font(dm.ty.label_small()).color(cs.primary));
                ui.add_space(4.0);
                m3_badge(ui, "Instant", M3BadgeTone::Secondary, cs, &dm.ty);
            });
            ui.label(
                egui::RichText::new(active_fx.map(|e| e.name.as_str()).unwrap_or("Off"))
                    .font(dm.ty.headline_small())
                    .color(cs.on_surface),
            );
        });

        ui.add_space(22.0);
        let pct = ((brightness - desc.min_brightness as f32) / (desc.max_brightness - desc.min_brightness).max(1) as f32 * 100.0).round() as i32;
        ui.horizontal(|ui| {
            ui.label(egui::RichText::new("Brightness").font(dm.ty.label_large()).color(cs.on_surface_variant));
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.label(egui::RichText::new(format!("{pct}%")).font(dm.ty.mono_medium()).color(cs.on_surface));
            });
        });
        ui.add_space(6.0);
        let pct_txt = format!("{pct}%");
        if m3_slider(
            ui,
            &mut brightness,
            desc.min_brightness as f32..=desc.max_brightness as f32,
            M3SliderSize::Sm,
            0,
            Some(&pct_txt),
            cs,
            &dm.ty,
        )
        .changed()
        {
            pending_patch = Some((json!({ "brightness": brightness.round() as i32 }), true));
        }

        if active_fx.is_some_and(|e| e.uses_speed) {
            ui.add_space(18.0);
            let spd_i = speed.round() as i32;
            ui.horizontal(|ui| {
                ui.label(egui::RichText::new("Speed").font(dm.ty.label_large()).color(cs.on_surface_variant));
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.label(egui::RichText::new(format!("{spd_i}")).font(dm.ty.mono_medium()).color(cs.on_surface));
                });
            });
            ui.add_space(6.0);
            let spd_txt = format!("{spd_i}");
            if m3_slider(
                ui,
                &mut speed,
                desc.min_speed as f32..=desc.max_speed as f32,
                M3SliderSize::Sm,
                (desc.max_speed - desc.min_speed).max(0) as usize,
                Some(&spd_txt),
                cs,
                &dm.ty,
            )
            .changed()
            {
                pending_patch = Some((json!({ "speed": speed.round() as i32 }), true));
            }
        }

        ui.add_space(22.0);
        let pal_title = if dpi_mode && !dpi_stage_colors.is_empty() {
            "DPI Stage Colors"
        } else {
            "Color Palette"
        };
        ui.horizontal(|ui| {
            ui.label(egui::RichText::new(pal_title).font(dm.ty.label_large()).color(cs.on_surface_variant));
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                let reset_tip = if dpi_mode {
                    "Reset DPI stage colors to FF0000 · FFFF00 · 00FF00 · 00FFFF · 0000FF · FF00FF"
                } else {
                    "Reset this mode's palette to FF0000 · FFFF00 · 00FF00 · 00FFFF · 0000FF · FF00FF"
                };
                if m3_button(
                    ui,
                    "Reset",
                    M3ButtonStyle::Text,
                    M3ButtonSize::Xs,
                    Some(IconKind::Restart),
                    None,
                    cs,
                    &dm.ty,
                )
                .on_hover_text(reset_tip)
                .clicked()
                {
                    if dpi_mode && !dpi_stage_colors.is_empty() {
                        pending_reset_dpi_colors = true;
                        let sel_hex = ColorScheme::DEFAULT_LIGHTING_HEXES[sel_slot % 6].to_string();
                        ui_st.hex_input = sel_hex.clone();
                        ui_st.hex_synced_from = sel_hex;
                    } else {
                        let defaults = default_palette_vec();
                        let sel_hex = defaults[sel_slot.min(defaults.len() - 1)].clone();
                        ui_st.hex_input = sel_hex.clone();
                        ui_st.hex_synced_from = sel_hex.clone();
                        let patch = if uses_user_colors {
                            json!({ "color": sel_hex, "user_colors": defaults })
                        } else {
                            json!({ "color": sel_hex, "palette": defaults })
                        };
                        pending_mode_pal_save = Some((effective_mode.clone(), defaults, sel_hex));
                        pending_patch = Some((patch, false));
                    }
                }
            });
        });
        ui.add_space(10.0);
        let swatch_sz = if dm.compact { 28.0 } else { 34.0 };
        if dpi_mode && !dpi_stage_colors.is_empty() {
            ui.horizontal(|ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                for (si, (hex, dpi_val)) in dpi_stage_colors.iter().enumerate() {
                    let col = parse_hex_color(hex).unwrap_or(cs.primary);
                    ui.allocate_ui_with_layout(
                        vec2(swatch_sz, swatch_sz + 18.0),
                        Layout::top_down(Align::Center),
                        |ui| {
                            ui.spacing_mut().item_spacing.y = 4.0;
                            let resp = show_palette_slot_chip(ui, swatch_sz, col, sel_slot == si, cs)
                                .on_hover_text(format!("Stage {}: {dpi_val} DPI ({hex})", si + 1));
                            if resp.clicked() {
                                ui_st.selected_palette_slot = si;
                                ui_st.hex_input = hex.clone();
                                ui_st.hex_synced_from = hex.clone();
                            }
                            ui.label(
                                egui::RichText::new(format!("S{}", si + 1))
                                    .font(dm.ty.label_small())
                                    .color(if sel_slot == si { cs.primary } else { cs.on_surface_variant }),
                            );
                        },
                    );
                }
            });
        } else {
            ui.horizontal(|ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                for (si, hex) in pal_hexes.iter().take(6).enumerate() {
                    let col = parse_hex_color(hex).unwrap_or(cs.primary);
                    if show_palette_slot_chip(ui, swatch_sz, col, sel_slot == si, cs).clicked() {
                        ui_st.selected_palette_slot = si;
                        let up = hex.to_ascii_uppercase();
                        ui_st.hex_input = up.clone();
                        ui_st.hex_synced_from = up.clone();
                        pending_mode_pal_save = Some((effective_mode.clone(), pal_hexes.clone(), up.clone()));
                        pending_patch = Some((json!({ "color": up }), false));
                    }
                }
            });
        }

        // Keep editable hex field synced when color changes from wheel/slot/state,
        // without clobbering what the user is actively typing.
        if ui_st.hex_synced_from != cur_hex {
            ui_st.hex_input = cur_hex.to_ascii_uppercase();
            ui_st.hex_synced_from = cur_hex.clone();
        }

        let rem_h = ui.available_height();
        let footer_h = 46.0;
        let wheel_d = (side_w - 64.0)
            .min((rem_h - footer_h - 36.0).max(150.0))
            .clamp(160.0, 260.0);
        let extra_pad = ((rem_h - footer_h - wheel_d) * 0.42).max(16.0);
        ui.add_space(extra_pad);
        ui.vertical_centered(|ui| {
            if show_color_wheel(ui, wheel, wheel_d, &mut cur_color, cs) {
                let hex = format_hex_color(cur_color);
                ui_st.hex_input = hex.clone();
                ui_st.hex_synced_from = hex.clone();
                if dpi_mode && !dpi_stage_colors.is_empty() {
                    pending_dpi_color = Some((sel_slot, hex, true));
                } else {
                    let mut next_pal = pal_hexes.clone();
                    let slot = sel_slot.min(next_pal.len().saturating_sub(1));
                    if !next_pal.is_empty() {
                        next_pal[slot] = hex.clone();
                    }
                    let patch = if uses_user_colors {
                        json!({ "color": hex, "user_colors": next_pal })
                    } else {
                        json!({ "color": hex, "palette": next_pal })
                    };
                    pending_mode_pal_save = Some((effective_mode.clone(), next_pal, hex));
                    pending_patch = Some((patch, true));
                }
            }
        });

        // Bottom editable hex input strip anchored neatly at the foot of the sidebar
        let bot_gap = (ui.available_height() - footer_h).max(12.0);
        ui.add_space(bot_gap);
        let hex_valid = parse_hex_color(&ui_st.hex_input).is_some();
        Frame::NONE
            .fill(cs.surface_container)
            .stroke(if hex_valid {
                Stroke::NONE
            } else {
                Stroke::new(1.5, cs.error)
            })
            .corner_radius(M3Shape::pill(footer_h))
            .inner_margin(Margin::symmetric(14, 8))
            .show(ui, |ui| {
                ui.set_width(ui.available_width());
                ui.horizontal(|ui| {
                    let (sw_r, _) = ui.allocate_exact_size(vec2(18.0, 18.0), Sense::hover());
                    ui.painter().circle_filled(sw_r.center(), 9.0, cur_color);
                    ui.painter().circle_stroke(sw_r.center(), 9.0, Stroke::new(1.0, cs.outline_variant));
                    ui.add_space(6.0);
                    ui.spacing_mut().interact_size.y = 0.0;
                    let hex_edit_flag = Id::unique("lighting_hex_editing");
                    let hex_focus_once = Id::unique("lighting_hex_focus_once");
                    let mut hex_editing = ui.ctx().data(|d| d.get_temp::<bool>(hex_edit_flag).unwrap_or(false));
                    if hex_editing {
                        let hex_resp = ui.add_sized(
                            vec2(96.0, 26.0),
                            egui::TextEdit::singleline(&mut ui_st.hex_input)
                                .id(Id::unique("lighting_hex_te"))
                                .frame(egui::Frame::NONE)
                                .font(dm.ty.mono_medium())
                                .text_color(if hex_valid { cs.on_surface } else { cs.error })
                                .hint_text("#FF0000")
                                .char_limit(7),
                        );
                        let want_focus = ui.ctx().data(|d| d.get_temp::<bool>(hex_focus_once).unwrap_or(false));
                        if want_focus {
                            hex_resp.request_focus();
                            ui.ctx().data_mut(|d| d.remove::<bool>(hex_focus_once));
                        } else if !hex_resp.has_focus() {
                            ui.ctx().data_mut(|d| d.remove::<bool>(hex_edit_flag));
                        }
                        hex_resp.widget_info(|| {
                            egui::WidgetInfo::labeled(
                                egui::Role::TextInput,
                                ui.is_enabled(),
                                "Hex color code",
                            )
                        });
                        if hex_resp.changed() {
                            if let Some(parsed) = parse_hex_color(&ui_st.hex_input) {
                                let hex = format_hex_color(parsed);
                                ui_st.hex_synced_from = hex.clone();
                                if dpi_mode && !dpi_stage_colors.is_empty() {
                                    pending_dpi_color = Some((sel_slot, hex, true));
                                } else {
                                    let mut next_pal = pal_hexes.clone();
                                    let slot = sel_slot.min(next_pal.len().saturating_sub(1));
                                    if !next_pal.is_empty() {
                                        next_pal[slot] = hex.clone();
                                    }
                                    let patch = if uses_user_colors {
                                        json!({ "color": hex, "user_colors": next_pal })
                                    } else {
                                        json!({ "color": hex, "palette": next_pal })
                                    };
                                    pending_mode_pal_save = Some((effective_mode.clone(), next_pal, hex));
                                    pending_patch = Some((patch, true));
                                }
                            }
                        }
                    } else {
                        let (hr, hresp) = ui.allocate_exact_size(vec2(96.0, 26.0), Sense::click() - Sense::FOCUSABLE);
                        ui.painter().text(
                            pos2(hr.left(), hr.center().y),
                            egui::Align2::LEFT_CENTER,
                            &ui_st.hex_input,
                            dm.ty.mono_medium(),
                            if hex_valid { cs.on_surface } else { cs.error },
                        );
                        if hresp.hovered() {
                            ui.ctx().set_cursor_icon(egui::CursorIcon::Text);
                        }
                        if hresp.clicked() {
                            hex_editing = true;
                            ui.ctx().data_mut(|d| {
                                d.insert_temp(hex_edit_flag, true);
                                d.insert_temp(hex_focus_once, true);
                            });
                            let _ = hex_editing;
                        }
                    }
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        let status_txt = if hex_valid { "Instant" } else { "Invalid hex" };
                        let status_col = if hex_valid { cs.on_surface_variant } else { cs.error };
                        ui.label(egui::RichText::new(status_txt).font(dm.ty.label_small()).color(status_col));
                    });
                });
            });
    });

    let mut did_edit = false;
    let mut debounce_edit = false;

    if pending_reset_dpi_colors {
        if let Some(st) = ctrl.active_state_mut() {
            if let Some(stages) = st.get_mut("dpi_stages").and_then(Value::as_array_mut) {
                for (i, s) in stages.iter_mut().take(6).enumerate() {
                    if let Some(obj) = s.as_object_mut() {
                        obj.insert("color".into(), json!(ColorScheme::DEFAULT_LIGHTING_HEXES[i % 6]));
                    }
                }
            }
        }
        did_edit = true;
    }

    if let Some((si, hex, deb)) = pending_dpi_color {
        if let Some(st) = ctrl.active_state_mut() {
            if let Some(obj) = st
                .get_mut("dpi_stages")
                .and_then(Value::as_array_mut)
                .and_then(|a| a.get_mut(si))
                .and_then(Value::as_object_mut)
            {
                obj.insert("color".into(), json!(hex));
            }
        }
        did_edit = true;
        debounce_edit = deb;
    }

    if let Some((mode_key, pal, col)) = pending_mode_pal_save {
        if let Some(st) = ctrl.active_state_mut() {
            if !st.get("lighting").is_some_and(Value::is_object) {
                st["lighting"] = json!({});
            }
            if !st["lighting"].get("mode_palettes").is_some_and(Value::is_object) {
                st["lighting"]["mode_palettes"] = json!({});
            }
            if !st["lighting"].get("mode_colors").is_some_and(Value::is_object) {
                st["lighting"]["mode_colors"] = json!({});
            }
            st["lighting"]["mode_palettes"][&mode_key] = json!(pal);
            st["lighting"]["mode_colors"][&mode_key] = json!(col);
        }
    }

    if let Some((patch, debounce)) = pending_patch {
        if let Some(st) = ctrl.active_state_mut() {
            if !st.get("lighting").is_some_and(Value::is_object) {
                st["lighting"] = json!({});
            }
            if let (Some(dst), Some(src)) = (st["lighting"].as_object_mut(), patch.as_object()) {
                for (k, v) in src {
                    dst.insert(k.clone(), v.clone());
                }
            }
        }
        did_edit = true;
        debounce_edit = debounce_edit || debounce;
    }

    if did_edit {
        ctrl.mark_instant_lighting_edited(debounce_edit);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dpi_mode_detection_matches_dpi_effects() {
        assert!(is_dpi_lighting_mode("dpi_static"));
        assert!(is_dpi_lighting_mode("dpi_breathing"));
        assert!(is_dpi_lighting_mode("DPI_Wave"));
        assert!(!is_dpi_lighting_mode("single_static"));
        assert!(!is_dpi_lighting_mode("mono_water"));
    }

    #[test]
    fn per_mode_palettes_stay_isolated_with_six_defaults() {
        let st = json!({
            "lighting": {
                "mode": "single_static",
                "color": "#112233",
                "user_colors": ["#112233", "#445566", "#778899", "#AABBCC", "#DDEEFF", "#123456"],
                "mode_palettes": {
                    "single_static": ["#112233", "#445566", "#778899", "#AABBCC", "#DDEEFF", "#123456"]
                },
                "mode_colors": {
                    "single_static": "#112233"
                }
            }
        });
        let single_pal = mode_palette_from_state(&st, "single_static", true);
        assert_eq!(single_pal[0], "#112233");

        // Switching to an unvisited mode must NOT leak single_static's colors.
        let water_pal = mode_palette_from_state(&st, "mono_water", false);
        assert_eq!(water_pal, default_palette_vec());
        let water_col = mode_color_from_state(&st, "mono_water", &water_pal, "#000000", false);
        assert_eq!(water_col, "#FF0000");
    }
}
