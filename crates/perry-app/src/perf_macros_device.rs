use crate::controller::AppController;
use egui::{Align, CornerRadius, Frame, Layout, Margin, Rect, Sense, Ui, pos2, vec2};
use perry_sdk::{
    DiagnosticReport, MacroBackend, MacroDef, MacroEvent, PerfControlType, PerfItemSpec,
    ProfileStorageKind,
};
use perry_ui::{
    ColorScheme, ColorWheelCache, GroupPosition, IconKind, M3BadgeTone, M3ButtonSize,
    M3ButtonStyle, M3CardStyle, M3Density, M3Elevation, M3Shape, M3SliderSize, SpringSpec,
    ThemeLabels, format_hex_color, lerp_color, m3_badge, m3_button, m3_button_ex, m3_card,
    m3_connected_button_group, m3_connected_button_group_ex, m3_grouped_row,
    m3_grouped_row_manual_apply, m3_icon_button, m3_manual_apply_title, m3_section_header, m3_slider, m3_slider_ex, m3_standard_button_group,
    m3_switch, motion_enabled, paint_icon, paint_kb_focus_and_scroll, parse_hex_color,
    record_page_focus_candidate, set_preferred_page_first_focus, show_color_wheel, spring_bool,
};
use serde_json::{Value, json};
use std::time::{Duration, Instant};

#[derive(Default)]
pub struct PerfUiState {
    pub color_popup_stage: Option<usize>,
    pub color_popup_anchor: Option<Rect>,
    pub color_popup_opened_at: Option<Instant>,
    pub color_hex_input: String,
    pub color_hex_synced: String,
    pub auto_focus_hex: bool,
    pub editing_dpi_stage: Option<usize>,
    pub last_dpi_enter: Option<(usize, Instant)>,
    pub pending_focus_dpi_stage: Option<usize>,
}

pub enum PerfAction {
    OpenNewProfile,
}

pub enum DeviceAction {
    ConfirmUninstall(String),
}

#[derive(Default)]
pub struct MacrosUiState {
    pub macros: Vec<MacroDef>,
    pub selected_idx: usize,
    pub recording: bool,
    pub last_event_at: Option<Instant>,
}

impl MacrosUiState {
    pub fn from_controller(ctrl: &AppController) -> Self {
        Self {
            macros: ctrl.macros.clone(),
            selected_idx: 0,
            recording: false,
            last_event_at: None,
        }
    }

    pub fn poll_keyboard_recording(&mut self, ctx: &egui::Context) -> bool {
        if !self.recording {
            return false;
        }
        let Some(m) = self.macros.get_mut(self.selected_idx) else {
            return false;
        };
        let mut changed = false;
        ctx.input(|inp| {
            for ev in &inp.events {
                if let egui::Event::Key {
                    key,
                    pressed,
                    repeat: false,
                    ..
                } = ev
                {
                    let delay = self
                        .last_event_at
                        .map(|t| t.elapsed().as_millis().clamp(0, 5000) as i32)
                        .unwrap_or(0);
                    self.last_event_at = Some(Instant::now());
                    m.events.push(MacroEvent {
                        kind: if *pressed { "key_down" } else { "key_up" }.into(),
                        value: format!("KEY_{}", format!("{key:?}").to_ascii_uppercase()),
                        delay_ms: delay,
                    });
                    changed = true;
                }
            }
        });
        changed
    }
}

#[derive(Default)]
pub struct DeviceUiState {
    pub last_report: Option<DiagnosticReport>,
}

/// Device — Performance: Profiles Grid + DPI Stages Grid (with stage color popup) + Polling Rate + Speed Slider.
pub fn show_performance_tab(
    ui: &mut Ui,
    ctrl: &mut AppController,
    wheel: &mut ColorWheelCache,
    perf_ui: &mut PerfUiState,
    cs: &ColorScheme,
    dm: &M3Density,
) -> Option<PerfAction> {
    let mut action = None;
    let st_snap = ctrl.active_state().clone();
    let sections = ctrl.active_performance_sections().to_vec();

    let mut select_prof: Option<String> = None;
    let mut delete_prof: Option<String> = None;
    let mut pending_updates: Vec<(String, Value)> = Vec::new();
    let mut instant_dpi_updates: Vec<(String, Value, bool)> = Vec::new();
    let mut new_active_stage: Option<(i64, bool)> = None;

    crate::shell_pages::show_centered_scroll(ui, 1080.0, dm, |ui, cw| {
        // SECTION 1 — Profiles Grid Card (moved out of top bar, clean grid!)
        let profiles = ctrl.active_data.profiles.clone();
        let active_pid = ctrl.active_data.active_profile_id.clone();

        ui.horizontal(|ui| {
            ui.add_space(12.0);
            ui.label(
                egui::RichText::new(ThemeLabels::SECTION_PROFILES)
                    .font(dm.ty.title_small())
                    .color(cs.primary),
            );
            ui.add_space(8.0);
            m3_badge(ui, &profiles.len().to_string(), M3BadgeTone::Primary, cs, &dm.ty);
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                if m3_button(
                    ui,
                    ThemeLabels::ACT_NEW_PROFILE,
                    M3ButtonStyle::Filled,
                    M3ButtonSize::Xs,
                    Some(IconKind::Add),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    action = Some(PerfAction::OpenNewProfile);
                }
                if profiles.len() > 1
                    && m3_button(
                        ui,
                        ThemeLabels::ACT_DELETE,
                        M3ButtonStyle::ErrorTonal,
                        M3ButtonSize::Xs,
                        Some(IconKind::Delete),
                        None,
                        cs,
                        &dm.ty,
                    )
                    .clicked()
                {
                    delete_prof = Some(active_pid.clone());
                }
            });
        });

        let pcols = if cw >= 820.0 { 4 } else if cw >= 560.0 { 3 } else { 2 };
        let pgap = if dm.compact { 10.0 } else { 12.0 };
        let prow_h = if dm.compact { 62.0 } else { 72.0 };
        let prows = profiles.len().max(1).div_ceil(pcols);
        let pcard_h = dm.card_pad * 2.0 + prows as f32 * prow_h + prows.saturating_sub(1) as f32 * pgap;

        m3_card(ui, cw, pcard_h, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
            let iw = ui.available_width();
            let pw = ((iw - pgap * (pcols as f32 - 1.0)) / pcols as f32).max(110.0);
            let motion = motion_enabled(ui.ctx());
            for row_start in (0..profiles.len()).step_by(pcols) {
                let row_end = (row_start + pcols).min(profiles.len());
                let (rr, _) = ui.allocate_exact_size(vec2(iw, prow_h), Sense::hover());
                for (ci, pr) in profiles[row_start..row_end].iter().enumerate() {
                    let tr = Rect::from_min_size(pos2(rr.left() + ci as f32 * (pw + pgap), rr.top()), vec2(pw, prow_h));
                    let resp = ui.interact(tr, ui.scope_id().with(("pgrid", &pr.id)), Sense::click());
                    set_preferred_page_first_focus(ui.ctx(), resp.id);
                    record_page_focus_candidate(ui.ctx(), resp.id);
                    let is_act = pr.id == active_pid;
                    let sel_t = spring_bool(ui.ctx(), resp.id.with("s"), is_act, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
                    let hov = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() && !is_act, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);
                    let rad = M3Shape::LARGE + 2.0 * sel_t;
                    let cr = M3Shape::uniform(rad);
                    let sel_bg = lerp_color(cs.surface_container_highest, cs.primary_container, 0.30);
                    let bg = lerp_color(
                        lerp_color(cs.surface_container, cs.surface_container_high, hov),
                        sel_bg,
                        sel_t,
                    );
                    ui.painter().rect_filled(tr, cr, bg);
                    if sel_t > 0.05 {
                        ui.painter().rect_stroke(
                            tr,
                            cr,
                            egui::Stroke::new(2.0, ColorScheme::with_alpha(cs.primary, sel_t)),
                            egui::StrokeKind::Inside,
                        );
                    }
                    paint_kb_focus_and_scroll(ui, &resp, tr, cr, false, cs);
                    let fg = cs.on_surface;
                    let sub_fg = if is_act { cs.primary } else { cs.on_surface_variant };
                    let kind = match pr.storage_kind {
                        ProfileStorageKind::OnboardFirmware => ThemeLabels::STATUS_ONBOARD,
                        ProfileStorageKind::HostSide => ThemeLabels::STATUS_HOST,
                    };
                    let sub = if is_act { format!("{kind} · {}", ThemeLabels::STATUS_ACTIVE) } else { kind.to_string() };
                    let clip = ui.clip_rect().intersect(tr.shrink2(vec2(12.0, 6.0)));
                    let tg = ui.painter().layout_no_wrap(pr.name.clone(), dm.ty.title_small(), fg);
                    let sg = ui.painter().layout_no_wrap(sub, dm.ty.mono_small(), sub_fg);
                    ui.painter().with_clip_rect(clip).galley(pos2(tr.left() + 14.0, tr.top() + 14.0), tg, fg);
                    ui.painter().with_clip_rect(clip).galley(pos2(tr.left() + 14.0, tr.bottom() - 26.0), sg, sub_fg);
                    if is_act {
                        let d = pos2(tr.right() - 18.0, tr.top() + 20.0);
                        ui.painter().circle_filled(d, 8.5, cs.primary);
                        paint_icon(ui.painter(), d, 10.0, IconKind::Check, cs.on_primary);
                    }
                    if resp.hovered() {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                    }
                    if resp.clicked() && !is_act {
                        select_prof = Some(pr.id.clone());
                    }
                }
                if row_end < profiles.len() {
                    ui.add_space(pgap);
                }
            }
        });

        ui.add_space(dm.section_gap);

        // SECTION 2 — DPI Stages (from state directly if present)
        if let Some(stages) = st_snap.get("dpi_stages").and_then(Value::as_array) {
            let active_stage = st_snap.get("active_dpi_stage").and_then(Value::as_i64).unwrap_or(0) as usize;
            let active_dpi = stages
                .get(active_stage)
                .and_then(|s| s.get("value"))
                .and_then(Value::as_i64)
                .unwrap_or(800);

            ui.horizontal(|ui| {
                ui.add_space(12.0);
                ui.label(
                    egui::RichText::new(ThemeLabels::SECTION_DPI)
                        .font(dm.ty.title_small())
                        .color(cs.primary),
                );
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    m3_badge(ui, &format!("Active: {active_dpi} DPI"), M3BadgeTone::Primary, cs, &dm.ty);
                });
            });
            ui.add_space(8.0);

            let dpi_steps: Vec<i64> = sections
                .iter()
                .flat_map(|s| s.items.iter())
                .find(|it| {
                    matches!(it.control_type, PerfControlType::DpiStages)
                        && !it.discrete_steps.is_empty()
                })
                .map(|it| it.discrete_steps.iter().map(|v| v.round() as i64).collect())
                .unwrap_or_else(|| {
                    vec![
                        600, 800, 1000, 1200, 1400, 1600, 1800, 2000, 2400, 3200, 4000, 4800,
                        5600, 6400, 7200, 8000, 8800, 9600, 10400, 11200, 12800,
                    ]
                });
            let max_step_idx = dpi_steps.len().saturating_sub(1).max(1) as f32;

            let cols = if cw >= 780.0 { 3 } else { 2 };
            let gap = if dm.compact { 12.0 } else { 14.0 };
            let sw = ((cw - gap * (cols as f32 - 1.0)) / cols as f32).max(180.0);
            let sh = if dm.compact { 128.0 } else { 146.0 };
            let motion = motion_enabled(ui.ctx());

            for row_start in (0..stages.len()).step_by(cols) {
                let row_end = (row_start + cols).min(stages.len());
                let (rr, _) = ui.allocate_exact_size(vec2(cw, sh), Sense::hover());
                for (ci, stg) in stages[row_start..row_end].iter().enumerate() {
                    let idx = row_start + ci;
                    let is_act = idx == active_stage;
                    let cur_dpi = stg.get("value").and_then(Value::as_i64).unwrap_or(800);
                    let cur_stage_hex = stg
                        .get("color")
                        .and_then(Value::as_str)
                        .filter(|h| parse_hex_color(h).is_some())
                        .map(|h| h.to_ascii_uppercase())
                        .unwrap_or_else(|| ColorScheme::DEFAULT_LIGHTING_HEXES[idx % 6].to_string());
                    let cur_stage_col = parse_hex_color(&cur_stage_hex).unwrap_or(cs.primary);
                    let mut step_pos = nearest_step_index(&dpi_steps, cur_dpi) as f32;
                    let mut en = stg.get("enabled").and_then(Value::as_bool).unwrap_or(true);
                    let sr = Rect::from_min_size(pos2(rr.left() + ci as f32 * (sw + gap), rr.top()), vec2(sw, sh));
                    let card_resp = ui.interact(sr, ui.scope_id().with(("dpi_card", idx)), Sense::click());
                    record_page_focus_candidate(ui.ctx(), card_resp.id);
                    if perf_ui.pending_focus_dpi_stage == Some(idx) {
                        card_resp.request_focus();
                        perf_ui.pending_focus_dpi_stage = None;
                    }
                    let mut is_editing = perf_ui.editing_dpi_stage == Some(idx);
                    if is_editing && !card_resp.has_focus() && perf_ui.color_popup_stage.is_none() {
                        perf_ui.editing_dpi_stage = None;
                        is_editing = false;
                    }

                    let mut kb_open_color = false;
                    if card_resp.has_focus() && perf_ui.color_popup_stage.is_none() {
                        let enter = ui.input_mut(|i| i.consume_key(egui::Modifiers::NONE, egui::Key::Enter));
                        if enter {
                            let is_double = perf_ui
                                .last_dpi_enter
                                .is_some_and(|(prev, ts)| prev == idx && ts.elapsed() <= Duration::from_millis(450));
                            if is_double {
                                kb_open_color = true;
                                perf_ui.editing_dpi_stage = None;
                                perf_ui.last_dpi_enter = None;
                                is_editing = false;
                            } else if is_editing {
                                perf_ui.editing_dpi_stage = None;
                                perf_ui.last_dpi_enter = Some((idx, Instant::now()));
                                is_editing = false;
                            } else {
                                perf_ui.editing_dpi_stage = Some(idx);
                                perf_ui.last_dpi_enter = Some((idx, Instant::now()));
                                new_active_stage = Some((idx as i64, false));
                                is_editing = true;
                            }
                        }
                        if is_editing {
                            ui.memory_mut(|m| {
                                m.set_focus_lock_filter(
                                    card_resp.id,
                                    egui::EventFilter {
                                        horizontal_arrows: true,
                                        vertical_arrows: true,
                                        ..Default::default()
                                    },
                                );
                            });
                            let cur_si = step_pos.round() as isize;
                            let max_si = dpi_steps.len().saturating_sub(1) as isize;
                            let mut next_si = cur_si;
                            ui.input_mut(|i| {
                                if i.consume_key(egui::Modifiers::NONE, egui::Key::ArrowLeft) {
                                    next_si = (cur_si - 1).clamp(0, max_si);
                                } else if i.consume_key(egui::Modifiers::NONE, egui::Key::ArrowRight) {
                                    next_si = (cur_si + 1).clamp(0, max_si);
                                } else if i.consume_key(egui::Modifiers::NONE, egui::Key::Home) {
                                    next_si = 0;
                                } else if i.consume_key(egui::Modifiers::NONE, egui::Key::End) {
                                    next_si = max_si;
                                }
                            });
                            if next_si != cur_si {
                                step_pos = next_si as f32;
                                let snapped = dpi_steps[next_si as usize];
                                instant_dpi_updates.push((format!("dpi_stages.{idx}.value"), json!(snapped), true));
                                if !is_act {
                                    new_active_stage = Some((idx as i64, true));
                                }
                            }
                        }
                    }

                    let sel_t = spring_bool(ui.ctx(), ui.scope_id().with(("dpi_sel", idx)), is_act, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
                    let hov_t = spring_bool(ui.ctx(), ui.scope_id().with(("dpi_hov", idx)), card_resp.hovered() && !is_act, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);
                    let rad = M3Shape::LARGE_INCREASED;
                    let cr = M3Shape::uniform(rad);
                    let sel_bg = lerp_color(cs.surface_container_high, cs.primary_container, 0.30);
                    let bg = lerp_color(
                        lerp_color(cs.surface_container_low, cs.surface_container_high, hov_t),
                        sel_bg,
                        sel_t,
                    );
                    let fg = cs.on_surface;
                    let sub_fg = cs.on_surface_variant;

                    ui.painter().rect_filled(sr, cr, bg);
                    if sel_t > 0.05 && !is_editing {
                        ui.painter().rect_stroke(
                            sr,
                            cr,
                            egui::Stroke::new(2.0, ColorScheme::with_alpha(cs.primary, sel_t)),
                            egui::StrokeKind::Inside,
                        );
                    }
                    paint_kb_focus_and_scroll(ui, &card_resp, sr, cr, is_editing, cs);
                    card_resp.widget_info(|| {
                        egui::WidgetInfo::selected(
                            egui::Role::Button,
                            ui.is_enabled(),
                            is_act,
                            format!(
                                "Stage {} {cur_dpi} DPI (Enter to adjust, double-Enter for color)",
                                idx + 1
                            ),
                        )
                    });
                    let pad = if dm.compact { 14.0 } else { 18.0 };
                    let inner = sr.shrink(pad);
                    let mut child = ui.new_child(egui::UiBuilder::new().max_rect(inner).layout(Layout::top_down(Align::Min)));
                    child.set_clip_rect(ui.clip_rect().intersect(sr));
                    child.spacing_mut().item_spacing.y = 0.0;

                    let (head_resp, dot_clicked, dot_rect) = child.allocate_ui_with_layout(
                        vec2(inner.width(), 24.0),
                        Layout::left_to_right(Align::Center),
                        |ui| {
                            // Borderless DPI stage color circle before stage name.
                            let dot_d = 13.0;
                            let (dr, dresp) = ui.allocate_exact_size(vec2(dot_d, dot_d), Sense::click() - Sense::FOCUSABLE);
                            ui.painter().circle_filled(dr.center(), dot_d * 0.5, cur_stage_col);
                            dresp.widget_info(|| {
                                egui::WidgetInfo::labeled(
                                    egui::Role::ColorWell,
                                    ui.is_enabled(),
                                    format!("Stage {} color {}", idx + 1, cur_stage_hex),
                                )
                            });
                            let dresp = dresp.on_hover_text(format!("Stage {} color ({cur_stage_hex}) — click or double-Enter to change", idx + 1));
                            if dresp.hovered() {
                                ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                            }
                            ui.add_space(7.0);

                            let lbl = if is_editing {
                                format!("STAGE {} · ← →", idx + 1)
                            } else if is_act {
                                format!("STAGE {} · ACTIVE", idx + 1)
                            } else {
                                format!("STAGE {}", idx + 1)
                            };
                            let r_lbl = ui.add(
                                egui::Label::new(
                                    egui::RichText::new(lbl)
                                        .font(dm.ty.label_small())
                                        .color(if is_editing { cs.secondary } else if is_act { cs.primary } else { sub_fg }),
                                )
                                .sense(Sense::click() - Sense::FOCUSABLE),
                            );
                            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                ui.label(egui::RichText::new(format!("{cur_dpi}")).font(dm.ty.mono_large()).color(fg));
                            });
                            (r_lbl, dresp.clicked(), dr)
                        },
                    ).inner;
                    if dot_clicked || kb_open_color {
                        perf_ui.color_popup_stage = Some(idx);
                        perf_ui.color_popup_anchor = Some(dot_rect);
                        perf_ui.color_popup_opened_at = Some(Instant::now());
                        perf_ui.color_hex_input = cur_stage_hex.clone();
                        perf_ui.color_hex_synced = cur_stage_hex;
                        perf_ui.auto_focus_hex = true;
                    }
                    if card_resp.hovered() || head_resp.hovered() {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                    }
                    if !dot_clicked && !kb_open_color && (head_resp.clicked() || card_resp.clicked()) {
                        new_active_stage = Some((idx as i64, false));
                    }

                    child.add_space(if dm.compact { 8.0 } else { 10.0 });
                    let dpi_lbl = format!("{cur_dpi} DPI");
                    if m3_slider_ex(&mut child, &mut step_pos, 0.0..=max_step_idx, M3SliderSize::Xs, 0, Some(&dpi_lbl), false, is_editing, cs, &dm.ty).changed() {
                        let next_i = (step_pos.round() as usize).min(dpi_steps.len().saturating_sub(1));
                        let snapped = dpi_steps[next_i];
                        if snapped != cur_dpi {
                            instant_dpi_updates.push((format!("dpi_stages.{idx}.value"), json!(snapped), true));
                        }
                        if !is_act {
                            new_active_stage = Some((idx as i64, true));
                        }
                    }
                    child.add_space(if dm.compact { 8.0 } else { 12.0 });
                    child.allocate_ui_with_layout(
                        vec2(inner.width(), 28.0),
                        Layout::left_to_right(Align::Center),
                        |ui| {
                            let tier = if cur_dpi <= 800 {
                                "Precision"
                            } else if cur_dpi <= 1400 {
                                "Tactical"
                            } else if cur_dpi <= 2800 {
                                "Desktop"
                            } else if cur_dpi <= 4800 {
                                "Rapid"
                            } else {
                                "Ultra"
                            };
                            ui.label(egui::RichText::new(tier).font(dm.ty.label_medium()).color(sub_fg));
                            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                if m3_switch(ui, &mut en, true, cs).changed() {
                                    instant_dpi_updates.push((format!("dpi_stages.{idx}.enabled"), json!(en), false));
                                }
                            });
                        },
                    );
                }
                if row_end < stages.len() {
                    ui.add_space(gap);
                }
            }
            ui.add_space(dm.section_gap);
        }

        // SECTION 3 — Polling Rate & Double-Click Speed (clean side-by-side M3E cards)
        let two_col = cw >= 620.0;
        let gap = dm.section_gap;
        let hw = if two_col { (cw - gap) * 0.5 } else { cw };
        let card_h = if dm.compact { 104.0 } else { 118.0 };

        if st_snap.get("polling_rate").is_some() || st_snap.get("double_click_ms").is_some() {
            let draw_poll = |ui: &mut Ui, w: f32, updates: &mut Vec<(String, Value)>| {
                m3_card(ui, w, card_h, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
                    m3_manual_apply_title(ui, "USB Polling Rate", dm.ty.title_medium(), cs.on_surface, cs);
                    ui.add_space(12.0);
                    let cur_hz = st_snap.get("polling_rate").and_then(Value::as_i64).unwrap_or(500);
                    let rates = [125, 250, 500, 1000];
                    let sel = rates.iter().position(|&r| r == cur_hz).unwrap_or(2);
                    if let Some(p) = m3_standard_button_group(
                        ui,
                        ui.scope_id().with("poll_bg"),
                        &["125 Hz", "250 Hz", "500 Hz", "1000 Hz"],
                        sel,
                        ui.available_width(),
                        if dm.compact { 34.0 } else { 38.0 },
                        cs,
                        &dm.ty,
                    ) {
                        updates.push(("polling_rate".into(), json!(rates[p])));
                    }
                });
            };
            let draw_dclick = |ui: &mut Ui, w: f32, updates: &mut Vec<(String, Value)>| {
                m3_card(ui, w, card_h, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
                    let mut dc = st_snap.get("double_click_ms").and_then(Value::as_i64).unwrap_or(200) as f32;
                    ui.horizontal(|ui| {
                        m3_manual_apply_title(ui, "Double Click Speed", dm.ty.title_medium(), cs.on_surface, cs);
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            ui.label(egui::RichText::new(format!("{:.0} ms", dc)).font(dm.ty.mono_medium()).color(cs.on_surface_variant));
                        });
                    });
                    ui.add_space(10.0);
                    let lbl = format!("{:.0} ms", dc);
                    if m3_slider(ui, &mut dc, 8.0..=300.0, M3SliderSize::Xs, 0, Some(&lbl), cs, &dm.ty).changed() {
                        updates.push(("double_click_ms".into(), json!(dc.round() as i64)));
                    }
                });
            };

            if two_col {
                ui.horizontal(|ui| {
                    ui.spacing_mut().item_spacing.x = gap;
                    draw_poll(ui, hw, &mut pending_updates);
                    draw_dclick(ui, hw, &mut pending_updates);
                });
            } else {
                draw_poll(ui, cw, &mut pending_updates);
                ui.add_space(gap);
                draw_dclick(ui, cw, &mut pending_updates);
            }
        }

        // Additional module-declared performance items not already rendered above
        for sec in &sections {
            let extras: Vec<&PerfItemSpec> = sec
                .items
                .iter()
                .filter(|it| {
                    !matches!(
                        it.key.as_str(),
                        "dpi_stages" | "polling_rate" | "double_click_ms"
                    ) && !matches!(it.control_type, PerfControlType::DpiStages)
                })
                .collect();
            if extras.is_empty() {
                continue;
            }
            ui.add_space(dm.section_gap);
            m3_section_header(ui, &sec.title, cs, dm);
            for (ei, item) in extras.iter().enumerate() {
                let pos = GroupPosition::from_index(ei, extras.len());
                m3_grouped_row_manual_apply(
                    ui,
                    cw,
                    pos,
                    Some(IconKind::Tune),
                    Some((cs.secondary_container, cs.on_secondary_container)),
                    &item.label,
                    if item.description.is_empty() { None } else { Some(&item.description) },
                    false,
                    cs,
                    dm,
                    |ui| match item.control_type {
                        PerfControlType::Toggle => {
                            let mut v = get_json_path(&st_snap, &item.key)
                                .and_then(Value::as_bool)
                                .unwrap_or(false);
                            if m3_switch(ui, &mut v, true, cs).changed() {
                                pending_updates.push((item.key.clone(), json!(v)));
                            }
                        }
                        PerfControlType::Segmented => {
                            let cur = get_json_path(&st_snap, &item.key)
                                .map(|v| v.to_string().trim_matches('"').to_string())
                                .unwrap_or_default();
                            let lbls: Vec<&str> = item.choices.iter().map(|(_, l)| l.as_str()).collect();
                            let sel = item.choices.iter().position(|(v, _)| *v == cur).unwrap_or(0);
                            if let Some(p) = m3_connected_button_group(
                                ui,
                                ui.scope_id().with(&item.key),
                                &lbls,
                                sel,
                                32.0,
                                None,
                                cs,
                                &dm.ty,
                            ) {
                                pending_updates.push((item.key.clone(), json!(item.choices[p].0)));
                            }
                        }
                        _ => {
                            let mut v = get_json_path(&st_snap, &item.key)
                                .and_then(Value::as_f64)
                                .unwrap_or(item.min_val) as f32;
                            ui.set_width(180.0);
                            if m3_slider(
                                ui,
                                &mut v,
                                item.min_val as f32..=item.max_val.max(item.min_val + 1.0) as f32,
                                M3SliderSize::Xs,
                                0,
                                None,
                                cs,
                                &dm.ty,
                            )
                            .changed()
                            {
                                pending_updates.push((item.key.clone(), json!(v.round() as i64)));
                            }
                        }
                    },
                );
                if ei + 1 < extras.len() {
                    ui.add_space(dm.group_item_gap);
                }
            }
        }
    });

    if let Some(pid) = select_prof {
        ctrl.select_profile(&pid);
    }
    if let Some(pid) = delete_prof {
        ctrl.delete_profile(&pid);
    }
    if let Some((idx, debounce)) = new_active_stage {
        if let Some(st) = ctrl.active_state_mut() {
            st["active_dpi_stage"] = json!(idx);
        }
        ctrl.mark_instant_state_edited(debounce);
    }
    if !instant_dpi_updates.is_empty() {
        let mut any_immediate = false;
        if let Some(st) = ctrl.active_state_mut() {
            for (path, val, debounce) in instant_dpi_updates {
                set_json_path(st, &path, val);
                if !debounce {
                    any_immediate = true;
                }
            }
        }
        ctrl.mark_instant_state_edited(!any_immediate);
    }
    if !pending_updates.is_empty() {
        if let Some(st) = ctrl.active_state_mut() {
            for (path, val) in pending_updates {
                set_json_path(st, &path, val);
            }
        }
        ctrl.mark_state_edited(false);
    }

    // Anchored DPI stage color wheel + hex editor popup (red border when hex is invalid).
    if let Some(s_idx) = perf_ui.color_popup_stage {
        let cur_hex = ctrl
            .active_state()
            .get("dpi_stages")
            .and_then(Value::as_array)
            .and_then(|a| a.get(s_idx))
            .and_then(|s| s.get("color"))
            .and_then(Value::as_str)
            .filter(|h| parse_hex_color(h).is_some())
            .map(|h| h.to_ascii_uppercase())
            .unwrap_or_else(|| ColorScheme::DEFAULT_LIGHTING_HEXES[s_idx % 6].to_string());
        if perf_ui.color_hex_synced != cur_hex {
            perf_ui.color_hex_input = cur_hex.clone();
            perf_ui.color_hex_synced = cur_hex.clone();
        }
        let mut cur_col = parse_hex_color(&cur_hex).unwrap_or(cs.primary);

        let screen = ui.ctx().content_rect();
        let pop_w = 248.0;
        let pop_h = 374.0;
        let anchor = perf_ui
            .color_popup_anchor
            .unwrap_or(Rect::from_center_size(screen.center(), vec2(14.0, 14.0)));
        let x = if anchor.right() + pop_w + 12.0 <= screen.right() {
            anchor.left()
        } else {
            (anchor.right() - pop_w).max(screen.left() + 16.0)
        };
        let y = if anchor.bottom() + pop_h + 10.0 <= screen.bottom() - dm.bottom_clear {
            anchor.bottom() + 8.0
        } else {
            (anchor.top() - pop_h - 8.0).max(screen.top() + 68.0)
        };
        let pop_rect = Rect::from_min_size(pos2(x, y), vec2(pop_w, pop_h));

        let grace_over = perf_ui
            .color_popup_opened_at
            .is_none_or(|t| t.elapsed() > Duration::from_millis(180));
        let clicked_outside = grace_over
            && ui.input(|i| i.pointer.any_pressed())
            && ui
                .input(|i| i.pointer.press_origin())
                .is_some_and(|p| !pop_rect.contains(p) && !anchor.contains(p));
        if clicked_outside {
            perf_ui.color_popup_stage = None;
            perf_ui.auto_focus_hex = false;
            perf_ui.pending_focus_dpi_stage = Some(s_idx);
        } else {
            let mut close_pop = false;
            let mut stage_col_update: Option<(String, bool)> = None;
            egui::Area::new(egui::Id::unique("m3_dpi_color_popover"))
                .order(egui::Order::Foreground)
                .fixed_pos(pop_rect.min)
                .show(ui.ctx(), |ui| {
                    Frame::NONE
                        .fill(cs.surface_container_high)
                        .corner_radius(M3Shape::uniform(M3Shape::EXTRA_LARGE))
                        .inner_margin(Margin::same(16))
                        .shadow(M3Elevation::Level4.shadow(cs))
                        .show(ui, |ui| {
                            let iw = pop_w - 32.0;
                            ui.set_width(iw);
                            ui.horizontal(|ui| {
                                ui.label(
                                    egui::RichText::new(format!("Stage {} Color", s_idx + 1))
                                        .font(dm.ty.title_small())
                                        .color(cs.on_surface),
                                );
                                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                    if m3_icon_button(ui, IconKind::Close, "Close color picker", M3ButtonStyle::Tonal, 28.0, false, cs).clicked() {
                                        close_pop = true;
                                    }
                                });
                            });
                            ui.add_space(10.0);
                            ui.vertical_centered(|ui| {
                                if show_color_wheel(ui, wheel, 178.0, &mut cur_col, cs) {
                                    let hx = format_hex_color(cur_col);
                                    perf_ui.color_hex_input = hx.clone();
                                    perf_ui.color_hex_synced = hx.clone();
                                    stage_col_update = Some((hx, true));
                                }
                            });
                            ui.add_space(10.0);
                            // 6 uneditable default color swatches for quick switching
                            ui.horizontal(|ui| {
                                ui.spacing_mut().item_spacing.x = 8.0;
                                let sw_sz = 26.0;
                                let row_w = sw_sz * 6.0 + 8.0 * 5.0;
                                let pad = ((iw - row_w) * 0.5).max(0.0);
                                if pad > 0.0 {
                                    ui.add_space(pad);
                                }
                                for hx in ColorScheme::DEFAULT_LIGHTING_HEXES {
                                    let col = parse_hex_color(hx).unwrap_or(cs.primary);
                                    let is_cur = cur_hex.eq_ignore_ascii_case(hx);
                                    let (sr, sresp) = ui.allocate_exact_size(vec2(sw_sz, sw_sz), Sense::click());
                                    ui.painter().rect_filled(
                                        sr,
                                        M3Shape::uniform(if is_cur { 9.0 } else { 7.0 }),
                                        col,
                                    );
                                    if is_cur {
                                        ui.painter().rect_stroke(
                                            sr.expand(2.0),
                                            M3Shape::uniform(10.0),
                                            egui::Stroke::new(2.0, cs.on_surface),
                                            egui::StrokeKind::Outside,
                                        );
                                    }
                                    paint_kb_focus_and_scroll(ui, &sresp, sr, M3Shape::uniform(if is_cur { 9.0 } else { 7.0 }), false, cs);
                                    sresp.widget_info(|| {
                                        egui::WidgetInfo::labeled(
                                            egui::Role::Button,
                                            ui.is_enabled(),
                                            format!("Quick color {hx}"),
                                        )
                                    });
                                    if sresp.hovered() {
                                        ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                                    }
                                    if sresp.on_hover_text(hx).clicked() {
                                        let up = hx.to_string();
                                        perf_ui.color_hex_input = up.clone();
                                        perf_ui.color_hex_synced = up.clone();
                                        stage_col_update = Some((up, false));
                                    }
                                }
                            });
                            ui.add_space(10.0);
                            let hex_valid = parse_hex_color(&perf_ui.color_hex_input).is_some();
                            Frame::NONE
                                .fill(cs.surface_container)
                                .stroke(if hex_valid {
                                    egui::Stroke::NONE
                                } else {
                                    egui::Stroke::new(1.5, cs.error)
                                })
                                .corner_radius(M3Shape::pill(36.0))
                                .inner_margin(Margin::symmetric(12, 6))
                                .show(ui, |ui| {
                                    ui.set_width(iw);
                                    ui.horizontal(|ui| {
                                        let (sw_r, _) = ui.allocate_exact_size(vec2(14.0, 14.0), Sense::hover());
                                        ui.painter().circle_filled(sw_r.center(), 7.0, cur_col);
                                        ui.add_space(6.0);
                                        ui.spacing_mut().interact_size.y = 0.0;
                                        let resp = ui.add_sized(
                                            vec2(88.0, 22.0),
                                            egui::TextEdit::singleline(&mut perf_ui.color_hex_input)
                                                .frame(Frame::NONE)
                                                .font(dm.ty.mono_medium())
                                                .text_color(if hex_valid { cs.on_surface } else { cs.error })
                                                .hint_text("#FF0000")
                                                .char_limit(7),
                                        );
                                        if perf_ui.auto_focus_hex {
                                            resp.request_focus();
                                            let len = perf_ui.color_hex_input.chars().count();
                                            if let Some(mut state) = egui::TextEdit::load_state(ui.ctx(), resp.id) {
                                                state.cursor.set_char_range(Some(egui::text::CCursorRange::two(
                                                    egui::text::CCursor::new(0),
                                                    egui::text::CCursor::new(len),
                                                )));
                                                state.store(ui.ctx(), resp.id);
                                            }
                                            perf_ui.auto_focus_hex = false;
                                        }
                                        resp.widget_info(|| {
                                            egui::WidgetInfo::labeled(
                                                egui::Role::TextInput,
                                                ui.is_enabled(),
                                                format!("Stage {} hex color code", s_idx + 1),
                                            )
                                        });
                                        if resp.changed() {
                                            if let Some(parsed) = parse_hex_color(&perf_ui.color_hex_input) {
                                                let hx = format_hex_color(parsed);
                                                perf_ui.color_hex_synced = hx.clone();
                                                stage_col_update = Some((hx, true));
                                            }
                                        }
                                        if !hex_valid {
                                            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                                ui.label(
                                                    egui::RichText::new("Invalid")
                                                        .font(dm.ty.label_small())
                                                        .color(cs.error),
                                                );
                                            });
                                        }
                                    });
                                });
                            ui.add_space(10.0);
                            ui.horizontal(|ui| {
                                if m3_button(ui, "Reset", M3ButtonStyle::Text, M3ButtonSize::Xs, Some(IconKind::Restart), None, cs, &dm.ty).clicked() {
                                    let def_hx = ColorScheme::DEFAULT_LIGHTING_HEXES[s_idx % 6].to_string();
                                    perf_ui.color_hex_input = def_hx.clone();
                                    perf_ui.color_hex_synced = def_hx.clone();
                                    stage_col_update = Some((def_hx, false));
                                }
                                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                                    if m3_button(ui, "Done", M3ButtonStyle::Filled, M3ButtonSize::Xs, None, None, cs, &dm.ty).clicked() {
                                        close_pop = true;
                                    }
                                });
                            });
                        });
                });
            if let Some((hx, deb)) = stage_col_update {
                if let Some(st) = ctrl.active_state_mut() {
                    set_json_path(st, &format!("dpi_stages.{s_idx}.color"), json!(hx));
                }
                ctrl.mark_instant_state_edited(deb);
            }
            if close_pop {
                perf_ui.color_popup_stage = None;
            }
        }
    }
    action
}

/// Device — Macros: Metrolist grouped library + Sequence Editor + dynamic-width Timeline chips + Connected Button Groups.
pub fn show_macros_tab(
    ui: &mut Ui,
    ctrl: &mut AppController,
    st: &mut MacrosUiState,
    cs: &ColorScheme,
    dm: &M3Density,
) {
    let mut dirty = st.poll_keyboard_recording(ui.ctx());
    if st.selected_idx >= st.macros.len() && !st.macros.is_empty() {
        st.selected_idx = st.macros.len() - 1;
    }

    let mut del_ev: Option<usize> = None;
    let mut add_key = false;
    let mut add_delay = false;
    let mut del_macro = false;
    let mut clear_macro = false;

    crate::shell_pages::show_centered_scroll(ui, 1140.0, dm, |ui, cw| {
        let side_w = (cw * 0.28).clamp(210.0, 260.0);
        let gap = dm.section_gap;
        let main_w = (cw - side_w - gap).max(320.0);

        ui.horizontal_top(|ui| {
            ui.spacing_mut().item_spacing.x = gap;

            // LEFT — Metrolist grouped Macro Library
            ui.vertical(|ui| {
                ui.set_width(side_w);
                ui.horizontal(|ui| {
                    ui.label(egui::RichText::new("Macros").font(dm.ty.title_large()).color(cs.on_surface));
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if m3_button_ex(ui, "New", M3ButtonStyle::Tonal, M3ButtonSize::Xs, Some(IconKind::Add), None, true, false, cs, &dm.ty).clicked() {
                            let n = st.macros.len() + 1;
                            st.macros.push(MacroDef {
                                id: format!("macro-{n}"),
                                name: format!("Macro {n}"),
                                repeat: "once".into(),
                                repeat_count: 1,
                                backend: MacroBackend::HostDaemon,
                                events: vec![
                                    MacroEvent { kind: "key_down".into(), value: "KEY_E".into(), delay_ms: 18 },
                                    MacroEvent { kind: "key_up".into(), value: "KEY_E".into(), delay_ms: 40 },
                                ],
                            });
                            st.selected_idx = st.macros.len() - 1;
                            dirty = true;
                        }
                    });
                });
                ui.add_space(10.0);

                if st.macros.is_empty() {
                    m3_card(ui, side_w, 120.0, M3CardStyle::FilledLow, dm.group_outer_radius, 16.0, cs, |ui| {
                        ui.label(egui::RichText::new("No macros yet. Click New to create a sequence.").font(dm.ty.body_small()).color(cs.on_surface_variant));
                    });
                } else {
                    let motion = motion_enabled(ui.ctx());
                    let cnt = st.macros.len();
                    for (i, m) in st.macros.iter().enumerate() {
                        let is_sel = i == st.selected_idx;
                        let total_ms: i32 = m.events.iter().map(|e| e.delay_ms).sum();
                        let (rr, resp) = ui.allocate_exact_size(vec2(side_w, 60.0), Sense::click());
                        set_preferred_page_first_focus(ui.ctx(), resp.id);
                        record_page_focus_candidate(ui.ctx(), resp.id);
                        let sel_t = spring_bool(ui.ctx(), resp.id.with("s"), is_sel, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
                        let hov = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() && !is_sel, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);
                        let cr = M3Shape::uniform(dm.group_outer_radius - 4.0);
                        let sel_bg = lerp_color(cs.surface_container_highest, cs.primary_container, 0.30);
                        let bg = lerp_color(
                            lerp_color(cs.surface_container_low, cs.surface_container_high, hov),
                            sel_bg,
                            sel_t,
                        );
                        let row_cr = if is_sel { cr } else { GroupPosition::from_index(i, cnt).radius(dm) };
                        ui.painter().rect_filled(rr, row_cr, bg);
                        if sel_t > 0.05 {
                            ui.painter().rect_stroke(
                                rr,
                                cr,
                                egui::Stroke::new(2.0, ColorScheme::with_alpha(cs.primary, sel_t)),
                                egui::StrokeKind::Inside,
                            );
                        }
                        paint_kb_focus_and_scroll(ui, &resp, rr, row_cr, false, cs);
                        resp.widget_info(|| {
                            egui::WidgetInfo::selected(egui::Role::ListItem, ui.is_enabled(), is_sel, &m.name)
                        });
                        let fg = cs.on_surface;
                        let sfg = if is_sel { cs.primary } else { cs.on_surface_variant };
                        let clip = ui.clip_rect().intersect(rr.shrink2(vec2(12.0, 6.0)));
                        let tg = ui.painter().layout_no_wrap(m.name.clone(), dm.ty.title_small(), fg);
                        let sg = ui.painter().layout_no_wrap(format!("{} events · {} ms", m.events.len(), total_ms), dm.ty.mono_small(), sfg);
                        ui.painter().with_clip_rect(clip).galley(pos2(rr.left() + 14.0, rr.top() + 12.0), tg, fg);
                        ui.painter().with_clip_rect(clip).galley(pos2(rr.left() + 14.0, rr.bottom() - 24.0), sg, sfg);
                        if is_sel {
                            let d = pos2(rr.right() - 16.0, rr.top() + 20.0);
                            ui.painter().circle_filled(d, 7.5, cs.primary);
                            paint_icon(ui.painter(), d, 9.0, IconKind::Check, cs.on_primary);
                        }
                        if resp.hovered() {
                            ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                        }
                        if resp.clicked() {
                            st.selected_idx = i;
                        }
                        if i + 1 < cnt {
                            ui.add_space(dm.group_item_gap);
                        }
                    }
                }
            });

            // RIGHT — Sequence Editor
            ui.vertical(|ui| {
                ui.set_width(main_w);
                if st.macros.is_empty() {
                    m3_card(ui, main_w, 220.0, M3CardStyle::FilledLow, dm.card_radius, dm.card_pad, cs, |ui| {
                        ui.vertical_centered(|ui| {
                            ui.add_space(60.0);
                            ui.label(egui::RichText::new("Select or create a macro to edit its timeline.").font(dm.ty.body_large()).color(cs.on_surface_variant));
                        });
                    });
                    return;
                }

                // Header bar card
                m3_card(ui, main_w, 96.0, M3CardStyle::FilledLow, dm.group_outer_radius, 16.0, cs, |ui| {
                    ui.horizontal(|ui| {
                        ui.vertical(|ui| {
                            ui.spacing_mut().item_spacing.y = 4.0;
                            ui.label(egui::RichText::new("Sequence Editor").font(dm.ty.title_large()).color(cs.on_surface));
                            ui.horizontal(|ui| {
                                ui.label(egui::RichText::new("Editing").font(dm.ty.body_small()).color(cs.on_surface_variant));
                                let m = &mut st.macros[st.selected_idx];
                                Frame::NONE
                                    .fill(cs.surface_container_high)
                                    .corner_radius(M3Shape::uniform(10.0))
                                    .inner_margin(Margin::symmetric(10, 5))
                                    .show(ui, |ui| {
                                        ui.spacing_mut().interact_size.y = 0.0;
                                        ui.allocate_ui_with_layout(
                                            vec2(176.0, 22.0),
                                            Layout::left_to_right(Align::Center),
                                            |ui| {
                                                ui.spacing_mut().interact_size.y = 0.0;
                                                if ui.add_sized(
                                                    vec2(176.0, 20.0),
                                                    egui::TextEdit::singleline(&mut m.name)
                                                        .font(dm.ty.label_large())
                                                        .text_color(cs.on_surface)
                                                        .frame(Frame::NONE)
                                                        .margin(Margin::ZERO)
                                                        .desired_width(172.0),
                                                )
                                                .changed()
                                                {
                                                    dirty = true;
                                                }
                                            },
                                        );
                                    });
                            });
                        });
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            ui.spacing_mut().item_spacing.x = 8.0;
                            let rec_lbl = if st.recording { "Stop" } else { "Record" };
                            let rec_style = if st.recording { M3ButtonStyle::Error } else { M3ButtonStyle::Filled };
                            if m3_button_ex(ui, rec_lbl, rec_style, M3ButtonSize::Xs, Some(if st.recording { IconKind::Stop } else { IconKind::Record }), None, true, false, cs, &dm.ty).clicked() {
                                st.recording = !st.recording;
                                st.last_event_at = None;
                            }
                            if m3_button_ex(ui, "Clear", M3ButtonStyle::Tonal, M3ButtonSize::Xs, None, None, true, false, cs, &dm.ty).clicked() {
                                clear_macro = true;
                            }
                            if m3_button_ex(ui, "Delete", M3ButtonStyle::ErrorTonal, M3ButtonSize::Xs, Some(IconKind::Delete), None, true, false, cs, &dm.ty).clicked() {
                                del_macro = true;
                            }
                        });
                    });
                });

                ui.add_space(dm.section_gap * 0.75);

                // Timeline well card with dynamically measured wrapping chips
                let total_ms: i32 = st.macros[st.selected_idx].events.iter().map(|e| e.delay_ms).sum();
                let well_w = (main_w - 76.0).max(200.0);
                let chip_font = dm.ty.mono_medium();
                let rows_idx: Vec<Vec<usize>> = {
                    let events = &st.macros[st.selected_idx].events;
                    let len = events.len();
                    let mut rows = Vec::new();
                    let mut cur = Vec::new();
                    let mut cur_w = 0.0f32;
                    for (i, ev) in events.iter().enumerate() {
                        let tw = ui.painter().layout_no_wrap(ev.value.clone(), chip_font.clone(), cs.on_surface).size().x;
                        let vw = (tw + 8.0).clamp(44.0, 160.0);
                        let has_d = i + 1 < len || ev.delay_ms > 0;
                        let iw = 16.0 + 22.0 + vw + 32.0 + if has_d { 86.0 } else { 0.0 };
                        if !cur.is_empty() && cur_w + iw > well_w {
                            rows.push(cur);
                            cur = Vec::new();
                            cur_w = 0.0;
                        }
                        cur.push(i);
                        cur_w += iw + 8.0;
                    }
                    if !cur.is_empty() {
                        rows.push(cur);
                    }
                    rows
                };
                let n_rows = rows_idx.len().max(1);
                let row_h = 48.0;
                let well_h = (n_rows as f32 * row_h + (n_rows - 1) as f32 * 8.0 + 28.0).max(78.0);
                let tl_h = dm.card_pad * 2.0 + 28.0 + 14.0 + well_h + 18.0 + 40.0 + 8.0;

                m3_card(ui, main_w, tl_h, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
                    let iw = ui.available_width();
                    ui.horizontal(|ui| {
                        ui.label(egui::RichText::new("Timeline").font(dm.ty.title_medium()).color(cs.on_surface));
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            ui.label(egui::RichText::new(format!("Total Duration: {total_ms} ms")).font(dm.ty.mono_small()).color(cs.on_surface_variant));
                        });
                    });
                    ui.add_space(14.0);

                    let (well_r, _) = ui.allocate_exact_size(vec2(iw, well_h), Sense::hover());
                    ui.painter().rect_filled(well_r, M3Shape::uniform(M3Shape::LARGE), cs.surface_container);
                    let mut well_ui = ui.new_child(egui::UiBuilder::new().max_rect(well_r.shrink(14.0)).layout(Layout::top_down(Align::Min)));
                    well_ui.set_clip_rect(ui.clip_rect().intersect(well_r));

                    let m = &mut st.macros[st.selected_idx];
                    let ev_len = m.events.len();
                    if ev_len == 0 {
                        well_ui.label(egui::RichText::new("Empty timeline — press Record or add a keystroke below.").font(dm.ty.body_small()).color(cs.on_surface_variant));
                    } else {
                        for (ri, ridx) in rows_idx.iter().enumerate() {
                            well_ui.allocate_ui_with_layout(
                                vec2(iw - 28.0, row_h),
                                Layout::left_to_right(Align::Center),
                                |ui| {
                                    ui.spacing_mut().item_spacing.x = 6.0;
                                    ui.spacing_mut().interact_size.y = 22.0;
                                    for &i in ridx {
                                        let ev = &mut m.events[i];
                                        let down = ev.kind == "key_down";
                                        let tw = ui.painter().layout_no_wrap(ev.value.clone(), chip_font.clone(), cs.on_surface).size().x;
                                        let vw = (tw + 8.0).clamp(44.0, 160.0);
                                        Frame::NONE
                                            .fill(cs.surface_container_lowest)
                                            .corner_radius(M3Shape::uniform(M3Shape::MEDIUM))
                                            .inner_margin(Margin::symmetric(10, 5))
                                            .show(ui, |ui| {
                                                ui.with_layout(Layout::left_to_right(Align::Center), |ui| {
                                                    ui.spacing_mut().item_spacing.x = 6.0;
                                                    ui.label(
                                                        egui::RichText::new(if down { "↓" } else { "↑" })
                                                            .font(chip_font.clone())
                                                            .color(if down { cs.primary } else { cs.on_surface_variant }),
                                                    );
                                                    if ui
                                                        .add(
                                                            egui::TextEdit::singleline(&mut ev.value)
                                                                .frame(Frame::NONE)
                                                                .margin(Margin::ZERO)
                                                                .font(chip_font.clone())
                                                                .text_color(cs.on_surface)
                                                                .desired_width(vw),
                                                        )
                                                        .changed()
                                                    {
                                                        dirty = true;
                                                    }
                                                    let (xr, xresp) = ui.allocate_exact_size(vec2(16.0, 16.0), Sense::click() - Sense::FOCUSABLE);
                                                    if xresp.hovered() {
                                                        ui.painter().circle_filled(xr.center(), 8.0, cs.surface_container_high);
                                                        ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                                                    }
                                                    paint_icon(ui.painter(), xr.center(), 9.0, IconKind::Close, if xresp.hovered() { cs.on_surface } else { cs.on_surface_variant });
                                                    if xresp.on_hover_text("Remove event").clicked() {
                                                        del_ev = Some(i);
                                                    }
                                                });
                                            });
                                        if i + 1 < ev_len || ev.delay_ms > 0 {
                                            Frame::NONE
                                                .fill(cs.surface_container_high)
                                                .corner_radius(CornerRadius::same(12))
                                                .inner_margin(Margin::symmetric(10, 5))
                                                .show(ui, |ui| {
                                                    ui.spacing_mut().interact_size.y = 0.0;
                                                    if ui
                                                        .add(
                                                            egui::DragValue::new(&mut ev.delay_ms)
                                                                .range(0..=5000)
                                                                .suffix(" ms"),
                                                        )
                                                        .changed()
                                                    {
                                                        dirty = true;
                                                    }
                                                });
                                        }
                                    }
                                },
                            );
                            if ri + 1 < rows_idx.len() {
                                well_ui.add_space(10.0);
                            }
                        }
                    }

                    ui.add_space(16.0);
                    ui.horizontal(|ui| {
                        ui.spacing_mut().item_spacing.x = 8.0;
                        if m3_button_ex(ui, "Add Keystroke", M3ButtonStyle::Tonal, M3ButtonSize::Xs, Some(IconKind::Keyboard), None, true, false, cs, &dm.ty).clicked() {
                            add_key = true;
                        }
                        if m3_button_ex(ui, "Insert Delay", M3ButtonStyle::Outlined, M3ButtonSize::Xs, Some(IconKind::Speed), None, true, false, cs, &dm.ty).clicked() {
                            add_delay = true;
                        }
                    });
                });

                ui.add_space(dm.section_gap * 0.75);

                // Repeat Mode & Timing Precision using M3E Connected Button Groups
                let bw = (main_w - gap) * 0.5;
                ui.horizontal(|ui| {
                    ui.spacing_mut().item_spacing.x = gap;
                    m3_card(ui, bw, 98.0, M3CardStyle::FilledLow, dm.group_outer_radius, 18.0, cs, |ui| {
                        ui.label(egui::RichText::new("Repeat Mode").font(dm.ty.title_small()).color(cs.on_surface));
                        ui.add_space(10.0);
                        let modes = ["once", "hold", "toggle"];
                        let cur = modes.iter().position(|&k| k == st.macros[st.selected_idx].repeat).unwrap_or(0);
                        if let Some(p) = m3_connected_button_group_ex(ui, ui.scope_id().with("rep_cbg"), &["Once", "Hold", "Toggle"], cur, 32.0, Some(ui.available_width()), false, cs, &dm.ty) {
                            st.macros[st.selected_idx].repeat = modes[p].into();
                            dirty = true;
                        }
                    });
                    m3_card(ui, bw, 98.0, M3CardStyle::FilledLow, dm.group_outer_radius, 18.0, cs, |ui| {
                        ui.label(egui::RichText::new("Playback Engine").font(dm.ty.title_small()).color(cs.on_surface));
                        ui.add_space(10.0);
                        let cur = if st.macros[st.selected_idx].backend == MacroBackend::OnboardFirmware { 1 } else { 0 };
                        if let Some(p) = m3_connected_button_group_ex(ui, ui.scope_id().with("eng_cbg"), &["Host Daemon", "Onboard"], cur, 32.0, Some(ui.available_width()), false, cs, &dm.ty) {
                            st.macros[st.selected_idx].backend = if p == 1 { MacroBackend::OnboardFirmware } else { MacroBackend::HostDaemon };
                            dirty = true;
                        }
                    });
                });
            });
        });
    });

    if let Some(i) = del_ev {
        st.macros[st.selected_idx].events.remove(i);
        dirty = true;
    }
    if add_key {
        st.macros[st.selected_idx].events.push(MacroEvent { kind: "key_down".into(), value: "KEY_R".into(), delay_ms: 20 });
        st.macros[st.selected_idx].events.push(MacroEvent { kind: "key_up".into(), value: "KEY_R".into(), delay_ms: 20 });
        dirty = true;
    }
    if add_delay {
        if let Some(last) = st.macros[st.selected_idx].events.last_mut() {
            last.delay_ms += 50;
            dirty = true;
        }
    }
    if clear_macro {
        st.macros[st.selected_idx].events.clear();
        dirty = true;
    }
    if del_macro {
        st.macros.remove(st.selected_idx);
        st.selected_idx = st.selected_idx.saturating_sub(1);
        dirty = true;
    }
    if dirty {
        ctrl.save_macros_and_sync(st.macros.clone());
    }
}

/// Device — Device Info, Diagnostics, Maintenance & Danger Zone (pure Metrolist grouped cards!).
pub fn show_device_tab(
    ui: &mut Ui,
    ctrl: &mut AppController,
    _dev_ui: &mut DeviceUiState,
    cs: &ColorScheme,
    dm: &M3Density,
) -> Option<DeviceAction> {
    let conn = ctrl.active_connection().clone();
    let manifest_opt = ctrl.active_manifest().cloned();
    let maint = ctrl.active_maintenance_actions().to_vec();
    let mut run_maint: Option<String> = None;
    let mut do_pull = false;
    let mut do_diag = false;
    let mut confirm_uninstall: Option<String> = None;

    crate::shell_pages::show_centered_scroll(ui, 820.0, dm, |ui, cw| {
        m3_section_header(ui, ThemeLabels::SECTION_IDENTITY, cs, dm);
        let name = manifest_opt.as_ref().map(|m| m.name.as_str()).unwrap_or("Device");
        let ver = manifest_opt.as_ref().map(|m| m.version.as_str()).unwrap_or("1.0.0");
        let fw = if conn.firmware_version.is_empty() { "Simulated / Unknown" } else { &conn.firmware_version };
        let vid_pid = format!("{:04X}:{:04X}", conn.vid, conn.pid);

        m3_grouped_row(
            ui, cw, GroupPosition::First,
            Some(IconKind::Info), Some((cs.primary_container, cs.on_primary_container)),
            name, Some(&format!("Module v{ver} · Firmware {fw}")), false, cs, dm,
            |ui| { m3_badge(ui, &vid_pid, M3BadgeTone::Neutral, cs, &dm.ty); },
        );
        ui.add_space(dm.group_item_gap);
        m3_grouped_row(
            ui, cw, GroupPosition::Last,
            Some(IconKind::Memory), Some((cs.secondary_container, cs.on_secondary_container)),
            "Transport", Some(if conn.device_path.is_empty() { "Simulated transport" } else { &conn.device_path }), false, cs, dm,
            |ui| {
                let is_sim = conn.status == perry_sdk::ConnectionStatus::Simulated
                    || conn.device_path.starts_with("simulated://");
                let bp = if let Some(p) = conn.battery_percent {
                    (format!("{p}%"), M3BadgeTone::Success)
                } else if is_sim {
                    (ThemeLabels::STATUS_SIMULATION.to_string(), M3BadgeTone::Secondary)
                } else {
                    ("Wired".to_string(), M3BadgeTone::Success)
                };
                m3_badge(ui, &bp.0, bp.1, cs, &dm.ty);
            },
        );

        ui.add_space(dm.section_gap);
        m3_section_header(ui, ThemeLabels::SECTION_DIAGNOSTICS, cs, dm);
        let (r_pull, _) = m3_grouped_row(
            ui, cw, GroupPosition::First,
            Some(IconKind::Download), Some((cs.primary_container, cs.on_primary_container)),
            "Pull Live State", Some("Read current DPI, lighting, and bindings from hardware"), true, cs, dm,
            |ui| {
                let (ir, _) = ui.allocate_exact_size(vec2(20.0, 20.0), Sense::hover());
                paint_icon(ui.painter(), ir.center(), 18.0, IconKind::ChevronRight, cs.on_surface_variant);
            },
        );
        if r_pull.clicked() {
            do_pull = true;
        }
        ui.add_space(dm.group_item_gap);
        let (r_diag, _) = m3_grouped_row(
            ui, cw, GroupPosition::Last,
            Some(IconKind::CheckCircle), Some((cs.success_container, cs.on_success_container)),
            "Run Diagnostics", Some("Verify HID packets, report sync, and device permissions"), true, cs, dm,
            |ui| {
                let (ir, _) = ui.allocate_exact_size(vec2(20.0, 20.0), Sense::hover());
                paint_icon(ui.painter(), ir.center(), 18.0, IconKind::ChevronRight, cs.on_surface_variant);
            },
        );
        if r_diag.clicked() {
            do_diag = true;
        }

        if !maint.is_empty() {
            ui.add_space(dm.section_gap);
            m3_section_header(ui, ThemeLabels::SECTION_MAINTENANCE, cs, dm);
            for (i, act) in maint.iter().enumerate() {
                let pos = GroupPosition::from_index(i, maint.len());
                let colors = if act.destructive {
                    (cs.error_container, cs.on_error_container)
                } else {
                    (cs.tertiary_container, cs.on_tertiary_container)
                };
                let (rr, _) = m3_grouped_row(
                    ui, cw, pos,
                    Some(if act.destructive { IconKind::Warning } else { IconKind::Tune }),
                    Some(colors),
                    &act.label,
                    Some(&act.description),
                    true, cs, dm,
                    |ui| {
                        m3_button(ui, "Run", if act.destructive { M3ButtonStyle::ErrorTonal } else { M3ButtonStyle::Tonal }, M3ButtonSize::Xs, None, None, cs, &dm.ty);
                    },
                );
                if rr.clicked() {
                    run_maint = Some(act.id.clone());
                }
                if i + 1 < maint.len() {
                    ui.add_space(dm.group_item_gap);
                }
            }
        }

        let active_unified = ctrl.active_unified().cloned();
        let all_unified = ctrl.unified_devices();
        let mut pending_owner_change: Option<(perry_sdk::CapabilityDomain, String)> = None;
        let mut pending_split = false;
        let mut pending_link: Option<String> = None;

        if let Some(ref u) = active_unified {
            ui.add_space(dm.section_gap);
            m3_section_header(ui, "Sources & Merging", cs, dm);
            for (i, ep) in u.endpoints.iter().enumerate() {
                let pos = GroupPosition::from_index(i, u.endpoints.len());
                let ep_id_str = match (ep.vid, ep.pid) {
                    (Some(v), Some(p)) => format!("{v:04X}:{p:04X}"),
                    _ => ep
                        .serial
                        .clone()
                        .unwrap_or_else(|| "Service".to_string()),
                };
                m3_grouped_row(
                    ui,
                    cw,
                    pos,
                    Some(IconKind::Layers),
                    Some((cs.secondary_container, cs.on_secondary_container)),
                    ep.backend.label(),
                    Some(&ep.detail),
                    false,
                    cs,
                    dm,
                    |ui| {
                        m3_badge(ui, &ep_id_str, M3BadgeTone::Neutral, cs, &dm.ty);
                    },
                );
                if i + 1 < u.endpoints.len() {
                    ui.add_space(dm.group_item_gap);
                }
            }

            // Per-domain owner switcher whenever 2+ services provide the same capability.
            let contested: Vec<(perry_sdk::CapabilityDomain, Vec<perry_sdk::BackendEndpoint>, String)> =
                perry_sdk::CapabilityDomain::ALL
                    .iter()
                    .copied()
                    .filter_map(|dom| {
                        let cands: Vec<perry_sdk::BackendEndpoint> = u
                            .candidates_for(dom)
                            .into_iter()
                            .cloned()
                            .collect();
                        if cands.len() < 2 {
                            return None;
                        }
                        let cur = u.domain_owners.get(&dom)?.clone();
                        Some((dom, cands, cur))
                    })
                    .collect();

            if !contested.is_empty() {
                ui.add_space(8.0);
                for (i, (dom, cands, cur_id)) in contested.iter().enumerate() {
                    let pos = GroupPosition::from_index(i, contested.len());
                    m3_grouped_row(
                        ui,
                        cw,
                        pos,
                        Some(IconKind::Tune),
                        Some((cs.primary_container, cs.on_primary_container)),
                        &format!("{} Source", dom.label()),
                        Some("Choose which service handles this tab"),
                        false,
                        cs,
                        dm,
                        |ui| {
                            ui.horizontal(|ui| {
                                for c in cands {
                                    let active = &c.endpoint_id == cur_id;
                                    let style = if active {
                                        M3ButtonStyle::Filled
                                    } else {
                                        M3ButtonStyle::Tonal
                                    };
                                    if m3_button(
                                        ui,
                                        c.backend.label(),
                                        style,
                                        M3ButtonSize::Xs,
                                        None,
                                        None,
                                        cs,
                                        &dm.ty,
                                    )
                                    .clicked()
                                        && !active
                                    {
                                        pending_owner_change = Some((*dom, c.endpoint_id.clone()));
                                    }
                                }
                            });
                        },
                    );
                    if i + 1 < contested.len() {
                        ui.add_space(dm.group_item_gap);
                    }
                }
            }

            if u.is_merged {
                ui.add_space(8.0);
                if m3_button(
                    ui,
                    "Split into separate devices",
                    M3ButtonStyle::Tonal,
                    M3ButtonSize::Xs,
                    Some(IconKind::Layers),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    pending_split = true;
                }
            } else {
                let others: Vec<_> = all_unified
                    .iter()
                    .filter(|o| o.id != u.id)
                    .collect();
                if !others.is_empty() {
                    ui.add_space(8.0);
                    ui.horizontal_wrapped(|ui| {
                        ui.label(
                            egui::RichText::new("Link with:")
                                .font(dm.ty.body_small())
                                .color(cs.on_surface_variant),
                        );
                        for o in others.iter().take(6) {
                            let lbl = format!(
                                "{} ({})",
                                o.display_name,
                                o.source_badges()
                                    .iter()
                                    .map(|b| b.label())
                                    .collect::<Vec<_>>()
                                    .join("+")
                            );
                            if m3_button(
                                ui,
                                &lbl,
                                M3ButtonStyle::Outlined,
                                M3ButtonSize::Xs,
                                Some(IconKind::Add),
                                None,
                                cs,
                                &dm.ty,
                            )
                            .clicked()
                            {
                                pending_link = Some(o.id.clone());
                            }
                        }
                    });
                }
            }
        }

        if let Some((dom, eid)) = pending_owner_change {
            ctrl.set_active_domain_owner(dom, &eid);
        }
        if pending_split {
            ctrl.split_active_device();
        }
        if let Some(other_id) = pending_link {
            ctrl.link_active_device_with(&other_id);
        }

        if let Some(m) = &manifest_opt {
            if !ctrl.is_active_external_only() {
                ui.add_space(dm.section_gap);
                m3_section_header(ui, ThemeLabels::SECTION_DANGER, cs, dm);
                let mut btn_clicked = false;
                let (r_rm, _) = m3_grouped_row(
                    ui, cw, GroupPosition::Single,
                    Some(IconKind::Delete), Some((cs.error_container, cs.on_error_container)),
                    "Uninstall Module", Some("Remove this Luau module from ~/.local/share/perry/modules"), true, cs, dm,
                    |ui| {
                        btn_clicked = m3_button(
                            ui,
                            ThemeLabels::ACT_UNINSTALL,
                            M3ButtonStyle::ErrorTonal,
                            M3ButtonSize::Xs,
                            Some(IconKind::Delete),
                            None,
                            cs,
                            &dm.ty,
                        )
                        .clicked();
                    },
                );
                if r_rm.clicked() || btn_clicked {
                    confirm_uninstall = Some(m.id.clone());
                }
            }
        }
    });

    if do_pull {
        ctrl.pull_state_from_device();
    }
    if do_diag {
        ctrl.run_diagnostics_async();
    }
    if let Some(id) = run_maint {
        ctrl.run_maintenance_action(&id);
    }
    confirm_uninstall.map(DeviceAction::ConfirmUninstall)
}

fn get_json_path<'a>(root: &'a Value, key: &str) -> Option<&'a Value> {
    let mut cur = root;
    for seg in key.split('.') {
        if let Ok(idx) = seg.parse::<usize>() {
            cur = cur.get(idx)?;
        } else {
            cur = cur.get(seg)?;
        }
    }
    Some(cur)
}

/// Safely updates a dot-delimited JSON path without panicking on missing or out-of-bounds indices.
fn set_json_path(root: &mut Value, key: &str, val: Value) -> bool {
    let segs: Vec<&str> = key.split('.').filter(|s| !s.is_empty()).collect();
    if segs.is_empty() {
        return false;
    }
    let mut cur = root;
    for seg in &segs[..segs.len() - 1] {
        if let Ok(idx) = seg.parse::<usize>() {
            match cur.get_mut(idx) {
                Some(next) => cur = next,
                None => return false,
            }
        } else {
            let Some(obj) = cur.as_object_mut() else {
                return false;
            };
            match obj.get(*seg) {
                Some(Value::Object(_)) | Some(Value::Array(_)) => {}
                Some(_) => return false,
                None => {
                    obj.insert((*seg).to_string(), json!({}));
                }
            }
            match cur.get_mut(*seg) {
                Some(next) => cur = next,
                None => return false,
            }
        }
    }
    let last = segs[segs.len() - 1];
    if let Ok(idx) = last.parse::<usize>() {
        match cur.get_mut(idx) {
            Some(slot) => {
                *slot = val;
                true
            }
            None => false,
        }
    } else if let Some(obj) = cur.as_object_mut() {
        obj.insert(last.to_string(), val);
        true
    } else {
        false
    }
}

fn nearest_step_index(steps: &[i64], raw: i64) -> usize {
    steps
        .iter()
        .enumerate()
        .min_by_key(|(_, v)| (**v - raw).abs())
        .map(|(i, _)| i)
        .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn set_json_path_never_panics_on_oob_or_wrong_type() {
        let mut st = json!({ "dpi_stages": [{ "value": 800 }] });
        assert!(set_json_path(&mut st, "dpi_stages.0.value", json!(1600)));
        assert_eq!(st["dpi_stages"][0]["value"], 1600);
        assert!(!set_json_path(&mut st, "dpi_stages.5.value", json!(3200)));
        assert!(!set_json_path(&mut st, "missing.0.value", json!(1200)));
        assert!(!set_json_path(&mut st, "dpi_stages.0.value.nested", json!(1)));
        assert!(!set_json_path(&mut st, "", json!(1)));
    }
}
