use crate::controller::{AppController, ModuleCardInfo};
use egui::{Align, Align2, FontId, Layout, Rect, Sense, Ui, pos2, vec2};
use perry_sdk::{ConnectionStatus, DeviceCategory, ModuleStatus};
use perry_ui::{
    ArtworkCache, CanvasMode, CanvasParams, ColorScheme, GroupPosition, IconKind, M3BadgeTone,
    M3ButtonSize, M3ButtonStyle, M3CardStyle, M3Density, M3Shape, SpringSpec, ThemeLabels,
    lerp_color, m3_badge, m3_button, m3_button_ex, m3_card, m3_connected_button_group,
    m3_filter_chip, m3_grouped_block, m3_grouped_row, m3_icon_button, m3_search_bar,
    m3_section_header, m3_switch, motion_enabled, paint_kb_focus_and_scroll,
    paint_m3_tile_elevation, show_device_canvas, spring_bool,
};
use serde_json::Value;
use std::collections::HashMap;
use std::path::PathBuf;

pub enum HomeAction {
    OpenDevice(String),
    OpenPair,
    GoModules,
}

pub enum ModulesAction {
    OpenAddModal,
    ManageModule(String),
    ConfirmUninstall(String),
}

#[derive(Clone)]
pub struct CatalogItem {
    pub id: String,
    pub name: String,
    pub manufacturer: String,
    pub version: String,
    pub category: DeviceCategory,
    pub status: ModuleStatus,
    pub description: String,
    pub base_url: String,
    pub illustration: String,
    pub files: Vec<String>,
    pub download_url: String,
}

fn module_status_badge(status: ModuleStatus) -> (&'static str, M3BadgeTone) {
    match status {
        ModuleStatus::Tested => (status.label(), M3BadgeTone::Success),
        ModuleStatus::Untested => (status.label(), M3BadgeTone::Warning),
        ModuleStatus::Unverified => (status.label(), M3BadgeTone::Error),
    }
}

#[derive(Default)]
pub struct ModulesUiState {
    pub browsing_catalog: bool,
    pub search_query: String,
    pub category_filter: Option<DeviceCategory>,
    pub catalog_items: Vec<CatalogItem>,
    pub catalog_status: String,
    pub catalog_loading: bool,
    catalog_rx: Option<std::sync::mpsc::Receiver<Result<Vec<CatalogItem>, String>>>,
    pub installing_id: Option<String>,
    install_rx: Option<std::sync::mpsc::Receiver<Result<(String, tempfile::TempDir), String>>>,
    thumb_paths: HashMap<String, String>,
    thumb_inflight: std::collections::HashSet<String>,
    thumb_rx: Option<std::sync::mpsc::Receiver<(String, Option<String>)>>,
    thumb_tx: Option<std::sync::mpsc::Sender<(String, Option<String>)>>,
}

impl ModulesUiState {
    pub fn has_pending_thumbs(&self) -> bool {
        !self.thumb_inflight.is_empty()
    }
}

#[derive(Clone)]
pub enum UpdateCheckState {
    Idle,
    Checking,
    UpToDate(String),
    Available { version: String, url: String },
    Error(String),
}

impl Default for UpdateCheckState {
    fn default() -> Self {
        Self::Idle
    }
}

#[derive(Default)]
pub struct SettingsUiState {
    pub show_logs_dialog: bool,
    pub update_state: UpdateCheckState,
    update_rx: Option<std::sync::mpsc::Receiver<Result<(String, String), String>>>,
}

pub fn current_session_label() -> &'static str {
    if std::env::var_os("WAYLAND_DISPLAY").is_some_and(|v| !v.is_empty()) {
        return "Wayland";
    }
    match std::env::var("XDG_SESSION_TYPE")
        .unwrap_or_default()
        .to_ascii_lowercase()
        .as_str()
    {
        "wayland" => "Wayland",
        "x11" => "X11",
        _ if std::env::var_os("DISPLAY").is_some_and(|v| !v.is_empty()) => "X11",
        _ => "Desktop",
    }
}

fn open_url_external(url: &str) {
    if !url.starts_with("https://") {
        return;
    }
    let _ = std::process::Command::new("xdg-open")
        .arg(url)
        .stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null())
        .spawn();
}

fn parse_semver_tuple(raw: &str) -> Option<(u64, u64, u64)> {
    let clean = raw.trim().trim_start_matches('v').split(['-', '+']).next()?;
    let mut parts = clean.split('.');
    let major = parts.next()?.parse().ok()?;
    let minor = parts.next().unwrap_or("0").parse().ok()?;
    let patch = parts.next().unwrap_or("0").parse().ok()?;
    Some((major, minor, patch))
}

fn is_newer_version(latest: &str, current: &str) -> bool {
    match (parse_semver_tuple(latest), parse_semver_tuple(current)) {
        (Some(l), Some(c)) => l > c,
        _ => latest.trim().trim_start_matches('v') != current.trim().trim_start_matches('v'),
    }
}

pub fn poll_update_check(state: &mut SettingsUiState) -> bool {
    let Some(rx) = &state.update_rx else {
        return false;
    };
    match rx.try_recv() {
        Ok(Ok((tag, html_url))) => {
            let ver = tag.trim().trim_start_matches('v').to_string();
            let releases_fallback = format!("{}/releases/latest", perry_sdk::GITHUB_CORE_URL);
            let safe_url = if html_url.starts_with("https://github.com/") {
                html_url
            } else {
                releases_fallback
            };
            state.update_state = if is_newer_version(&ver, perry_sdk::APP_VERSION) {
                UpdateCheckState::Available {
                    version: ver,
                    url: safe_url,
                }
            } else {
                UpdateCheckState::UpToDate(perry_sdk::APP_VERSION.to_string())
            };
            state.update_rx = None;
            true
        }
        Ok(Err(msg)) => {
            state.update_state = UpdateCheckState::Error(msg);
            state.update_rx = None;
            true
        }
        Err(std::sync::mpsc::TryRecvError::Disconnected) => {
            state.update_state = UpdateCheckState::Error("Update check cancelled.".into());
            state.update_rx = None;
            true
        }
        Err(std::sync::mpsc::TryRecvError::Empty) => false,
    }
}

fn start_update_check(state: &mut SettingsUiState) {
    let (tx, rx) = std::sync::mpsc::channel();
    state.update_state = UpdateCheckState::Checking;
    state.update_rx = Some(rx);
    let api_url = "https://api.github.com/repos/brightestautumn/Perry-Peripheral-Manager/releases/latest".to_string();
    std::thread::spawn(move || {
        use std::io::Read;
        let res = (|| -> Result<(String, String), String> {
            let cfg = ureq::config::Config::builder()
                .max_redirects(0)
                .timeout_global(Some(std::time::Duration::from_secs(8)))
                .build();
            let agent: ureq::Agent = cfg.into();
            let mut resp = agent
                .get(&api_url)
                .header("User-Agent", &format!("Perry/{}", perry_sdk::APP_VERSION))
                .header("Accept", "application/vnd.github+json")
                .call()
                .map_err(|e| format!("Could not check GitHub releases ({e})."))?;
            let mut buf = Vec::new();
            resp.body_mut()
                .as_reader()
                .take(256 * 1024)
                .read_to_end(&mut buf)
                .map_err(|e| format!("Failed reading release info ({e})."))?;
            let val: Value = serde_json::from_slice(&buf)
                .map_err(|_| "Invalid release JSON returned.".to_string())?;
            let tag = val
                .get("tag_name")
                .and_then(Value::as_str)
                .ok_or_else(|| "No release tag found.".to_string())?
                .to_string();
            let html = val
                .get("html_url")
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_string();
            Ok((tag, html))
        })();
        let _ = tx.send(res);
    });
}

/// Centered scrollable column leaving breathing room above the floating bottom navigation pill.
pub fn show_centered_scroll(
    ui: &mut Ui,
    max_w: f32,
    dm: &M3Density,
    content: impl FnOnce(&mut Ui, f32),
) {
    let avail_w = ui.available_width();
    let content_w = (avail_w - dm.page_pad * 2.0).clamp(320.0, max_w);
    egui::ScrollArea::vertical()
        .auto_shrink([false, false])
        .show(ui, |ui| {
            ui.add_space(dm.page_pad * 0.6);
            ui.horizontal(|ui| {
                let side = ((avail_w - content_w) * 0.5).max(dm.page_pad);
                ui.add_space(side);
                ui.vertical(|ui| {
                    ui.set_width(content_w);
                    content(ui, content_w);
                });
            });
            ui.add_space(dm.bottom_clear);
        });
}

/// Home (`Devices`) — clean Metrolist-inspired bento tile grid respecting `manifest.card_size` (`1x1`, `1x2`, `2x1`, `2x2`).
pub fn show_home_page(
    ui: &mut Ui,
    ctrl: &mut AppController,
    cache: &mut ArtworkCache,
    cs: &ColorScheme,
    dm: &M3Density,
) -> Option<HomeAction> {
    let mut action = None;
    let cards = ctrl.module_cards();
    let connected = cards
        .iter()
        .filter(|c| matches!(c.status, ConnectionStatus::Wired | ConnectionStatus::Wireless))
        .count();

    show_centered_scroll(ui, 1140.0, dm, |ui, cw| {
        // Expressive header row
        ui.horizontal(|ui| {
            ui.vertical(|ui| {
                ui.spacing_mut().item_spacing.y = 3.0;
                ui.label(
                    egui::RichText::new(ThemeLabels::TITLE_HOME)
                        .font(dm.ty.display_small())
                        .color(cs.on_surface),
                );
                let sub = if cards.is_empty() {
                    "Install a device module to get started".to_string()
                } else if ctrl.is_global_simulate() {
                    format!("{} configured · Simulation mode active", cards.len())
                } else if connected == 0 {
                    format!("{} installed · Ready to connect", cards.len())
                } else {
                    format!("{connected} connected · {} installed", cards.len())
                };
                ui.label(
                    egui::RichText::new(sub)
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface_variant),
                );
            });
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                if m3_button_ex(
                    ui,
                    ThemeLabels::ACT_PAIR,
                    M3ButtonStyle::Tonal,
                    M3ButtonSize::Sm,
                    Some(IconKind::Add),
                    None,
                    true,
                    false,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    action = Some(HomeAction::OpenPair);
                }
            });
        });

        ui.add_space(dm.section_gap + 4.0);

        if cards.is_empty() {
            m3_card(ui, cw, 220.0, M3CardStyle::FilledLow, dm.card_radius, dm.card_pad, cs, |ui| {
                ui.vertical_centered(|ui| {
                    ui.add_space(28.0);
                    ui.label(
                        egui::RichText::new("No devices installed yet")
                            .font(dm.ty.headline_small())
                            .color(cs.on_surface),
                    );
                    ui.add_space(6.0);
                    ui.label(
                        egui::RichText::new("Browse or add a sandboxed Luau module to configure your hardware.")
                            .font(dm.ty.body_medium())
                            .color(cs.on_surface_variant),
                    );
                    ui.add_space(18.0);
                    if m3_button(
                        ui,
                        "Open Modules",
                        M3ButtonStyle::Filled,
                        M3ButtonSize::Sm,
                        Some(IconKind::Module),
                        None,
                        cs,
                        &dm.ty,
                    )
                    .clicked()
                    {
                        action = Some(HomeAction::GoModules);
                    }
                });
            });
            return;
        }

        // Fixed unit-cell bento packing obeying `manifest.card_size` (`1x1`, `2x1`, `1x2`, `2x2`).
        let gap = if dm.compact { 12.0 } else { 18.0 };
        let cols: usize = if cw >= 920.0 {
            4
        } else if cw >= 660.0 {
            3
        } else {
            2
        };
        let cell_w = ((cw - gap * (cols as f32 - 1.0)) / cols as f32).max(160.0);
        let cell_h = cell_w.clamp(176.0, 238.0);

        let spans: Vec<(usize, usize)> = cards
            .iter()
            .map(|c| {
                if let Some((sx, sy)) = c.manifest.card_span() {
                    (sx.clamp(1, cols), sy.clamp(1, 2))
                } else if let Some(aspect) = cache.artwork_aspect(ui.ctx(), &c.resolved_svg) {
                    if aspect > 1.38 && cols >= 2 {
                        (2, 1)
                    } else if aspect < 0.66 {
                        (1, 2)
                    } else {
                        (1, 1)
                    }
                } else {
                    (1, 1)
                }
            })
            .collect();

        let mut occ: Vec<Vec<bool>> = Vec::new();
        let ensure_rows = |occ: &mut Vec<Vec<bool>>, need: usize| {
            while occ.len() < need {
                occ.push(vec![false; cols]);
            }
        };
        let mut placements: Vec<(usize, usize, usize, usize)> = Vec::with_capacity(cards.len());
        let mut max_row = 1usize;

        for (sw, sh) in spans {
            let mut placed = None;
            'search: for r in 0..64 {
                ensure_rows(&mut occ, r + sh);
                for c in 0..=cols.saturating_sub(sw) {
                    let mut free = true;
                    for dr in 0..sh {
                        for dc in 0..sw {
                            if occ[r + dr][c + dc] {
                                free = false;
                            }
                        }
                    }
                    if free {
                        for dr in 0..sh {
                            for dc in 0..sw {
                                occ[r + dr][c + dc] = true;
                            }
                        }
                        placed = Some((c, r, sw, sh));
                        max_row = max_row.max(r + sh);
                        break 'search;
                    }
                }
            }
            placements.push(placed.unwrap_or((0, max_row, 1, 1)));
        }

        let total_h = max_row as f32 * cell_h + max_row.saturating_sub(1) as f32 * gap + 16.0;
        let (grid_r, _) = ui.allocate_exact_size(vec2(cw, total_h), Sense::hover());
        let motion = motion_enabled(ui.ctx());

        let mut hovered_idx: Option<usize> = None;
        let mut tile_info: Vec<(Rect, usize, f32, egui::Response)> = Vec::with_capacity(cards.len());

        for (idx, (col, row, sw, sh)) in placements.iter().enumerate() {
            let base_r = Rect::from_min_size(
                pos2(
                    grid_r.left() + *col as f32 * (cell_w + gap),
                    grid_r.top() + *row as f32 * (cell_h + gap) + 4.0,
                ),
                vec2(
                    *sw as f32 * cell_w + sw.saturating_sub(1) as f32 * gap,
                    *sh as f32 * cell_h + sh.saturating_sub(1) as f32 * gap,
                ),
            );
            let resp = ui.interact(
                base_r,
                ui.scope_id().with(("home_tile", &cards[idx].manifest.id)),
                Sense::click(),
            );
            perry_ui::set_preferred_page_first_focus(ui.ctx(), resp.id);
            perry_ui::record_page_focus_candidate(ui.ctx(), resp.id);
            let kb_foc = perry_ui::is_kb_focus_visible(ui.ctx()) && resp.has_focus();
            let hov = spring_bool(
                ui.ctx(),
                resp.id.with("h"),
                resp.hovered() || kb_foc,
                SpringSpec::FAST_SPATIAL,
                motion,
            );
            if resp.hovered() {
                hovered_idx = Some(idx);
                ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
            }
            if resp.clicked() {
                action = Some(HomeAction::OpenDevice(cards[idx].manifest.id.clone()));
            }
            tile_info.push((base_r, idx, hov, resp));
        }

        // Paint non-hovered first, then hovered on top so hover growth never clips behind siblings.
        for (r, idx, hov, resp) in &tile_info {
            if hovered_idx != Some(*idx) {
                paint_device_tile(ui, *r, &cards[*idx], cache, *hov, cs, dm, true);
                let fr = r.expand(*hov * 5.0);
                paint_kb_focus_and_scroll(ui, resp, fr, M3Shape::uniform(dm.group_outer_radius + 4.0 * *hov), false, cs);
            }
        }
        if let Some(hi) = hovered_idx {
            let (r, idx, hov, resp) = &tile_info[hi];
            paint_device_tile(ui, *r, &cards[*idx], cache, *hov, cs, dm, true);
            let fr = r.expand(*hov * 5.0);
            paint_kb_focus_and_scroll(ui, resp, fr, M3Shape::uniform(dm.group_outer_radius + 4.0 * *hov), false, cs);
        }
    });

    action
}

fn paint_device_tile(
    ui: &mut Ui,
    base_rect: Rect,
    card: &ModuleCardInfo,
    cache: &mut ArtworkCache,
    hov: f32,
    cs: &ColorScheme,
    dm: &M3Density,
    show_status: bool,
) {
    let grow = hov * 5.0;
    let rect = base_rect.expand(grow);
    let r = dm.group_outer_radius + 4.0 * hov.clamp(0.0, 1.0);
    let cr = M3Shape::uniform(r);

    paint_m3_tile_elevation(ui.painter(), rect, r, hov.clamp(0.0, 1.0), false, cs);
    let bg_rest = lerp_color(cs.surface_container_low, cs.primary_container, if cs.is_dark { 0.14 } else { 0.12 });
    let bg_hov = lerp_color(cs.surface_container_high, cs.primary_container, if cs.is_dark { 0.24 } else { 0.22 });
    let bg = lerp_color(bg_rest, bg_hov, hov.clamp(0.0, 1.0));
    ui.painter().rect_filled(rect, cr, bg);

    if show_status {
        let dot_col = match card.status {
            ConnectionStatus::Wired | ConnectionStatus::Wireless => cs.success,
            ConnectionStatus::Simulated => cs.secondary,
            ConnectionStatus::Error => cs.error,
            _ => cs.outline_variant,
        };
        let dot_c = pos2(rect.right() - 18.0, rect.top() + 18.0);
        ui.painter().circle_filled(dot_c, 4.5, dot_col);
        if let Some(pct) = card.battery_percent {
            ui.painter().text(
                pos2(rect.left() + 18.0, rect.top() + 18.0),
                Align2::LEFT_CENTER,
                format!("{pct}%"),
                dm.ty.mono_small(),
                cs.on_surface_variant,
            );
        }
    }

    // Center artwork + gap + name as one balanced group with generous uniform padding.
    let outer_pad = if dm.compact { 22.0 } else { 30.0 };
    let gap_lbl = if dm.compact { 10.0 } else { 14.0 };
    let name_font = dm.ty.title_medium();
    let g = ui.painter().layout_no_wrap(card.manifest.name.clone(), name_font, cs.on_surface);
    let label_h = g.size().y;

    let max_art_w = (rect.width() - outer_pad * 2.0).max(40.0);
    let max_art_h = (rect.height() - outer_pad * 2.0 - gap_lbl - label_h).max(40.0);
    let (draw_w, draw_h) = if let Some(art) = cache.get_or_load(ui.ctx(), &card.resolved_svg) {
        let aspect = art.content_aspect().clamp(0.25, 4.0);
        let h_by_w = max_art_w / aspect;
        if h_by_w <= max_art_h {
            (max_art_w, h_by_w)
        } else {
            (max_art_h * aspect, max_art_h)
        }
    } else {
        (max_art_w * 0.72, max_art_h * 0.72)
    };

    let group_h = draw_h + gap_lbl + label_h;
    let group_top = rect.center().y - group_h * 0.5;
    let art_rect = Rect::from_center_size(
        pos2(rect.center().x, group_top + draw_h * 0.5),
        vec2(draw_w + 6.0, draw_h + 6.0),
    );
    let mut nh = None;
    let eov = HashMap::new();
    let mut art_ui = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(art_rect)
            .layout(Layout::centered_and_justified(egui::Direction::TopDown)),
    );
    art_ui.set_clip_rect(ui.clip_rect().intersect(art_rect));
    show_device_canvas(
        &mut art_ui,
        cache,
        art_rect.size(),
        CanvasParams {
            mode: CanvasMode::ThumbnailOnly,
            category: card.manifest.category,
            artwork_path: &card.resolved_svg,
            inputs: &[],
            bindings: &[],
            anchor_overrides: &eov,
            selected_control: "",
            hovered_control: &mut nh,
            pick_anchors: false,
        },
        cs,
    );

    let name_top = group_top + draw_h + gap_lbl;
    let tx = (rect.center().x - g.size().x * 0.5).max(rect.left() + 14.0);
    let clip = Rect::from_min_max(
        pos2(rect.left() + 12.0, name_top - 2.0),
        pos2(rect.right() - 12.0, name_top + label_h + 4.0),
    );
    ui.painter()
        .with_clip_rect(ui.clip_rect().intersect(clip))
        .galley(pos2(tx, name_top), g, cs.on_surface);
}

/// Modules — 2 Metrolist grouped sections (`Sources & Setup` + `Installed Modules`) + `Module Browser`.
pub fn show_modules_page(
    ui: &mut Ui,
    ctrl: &mut AppController,
    cache: &mut ArtworkCache,
    state: &mut ModulesUiState,
    cs: &ColorScheme,
    dm: &M3Density,
) -> Option<ModulesAction> {
    if state.browsing_catalog {
        return show_module_browser(ui, ctrl, cache, state, cs, dm);
    }
    let mut action = None;
    let cards = ctrl.module_cards();
    let local_dir_raw = ctrl.user_modules_dir().display().to_string();
    let local_dir = std::env::var("HOME")
        .ok()
        .filter(|h| !h.is_empty())
        .and_then(|h| local_dir_raw.strip_prefix(&h).map(|rest| format!("~{rest}")))
        .unwrap_or(local_dir_raw);
    let repo_url = if ctrl.prefs.catalog_url.trim().is_empty() {
        "Not configured".to_string()
    } else {
        ctrl.prefs.catalog_url.clone()
    };

    show_centered_scroll(ui, 1080.0, dm, |ui, cw| {
        ui.horizontal(|ui| {
            ui.label(
                egui::RichText::new(ThemeLabels::NAV_MODULES)
                    .font(dm.ty.display_small())
                    .color(cs.on_surface),
            );
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                if m3_button(
                    ui,
                    ThemeLabels::ACT_ADD_MOD,
                    M3ButtonStyle::Filled,
                    M3ButtonSize::Sm,
                    Some(IconKind::Add),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    action = Some(ModulesAction::OpenAddModal);
                }
                let browse_resp = m3_button(
                    ui,
                    ThemeLabels::ACT_BROWSE_MOD,
                    M3ButtonStyle::Tonal,
                    M3ButtonSize::Sm,
                    Some(IconKind::Search),
                    None,
                    cs,
                    &dm.ty,
                );
                perry_ui::set_preferred_page_first_focus(ui.ctx(), browse_resp.id);
                if browse_resp.clicked() {
                    state.browsing_catalog = true;
                    if state.catalog_items.is_empty() {
                        fetch_catalog(ctrl, state);
                    }
                }
            });
        });

        ui.add_space(dm.section_gap);

        // SECTION 1 — Sources & Setup (Metrolist grouped cards)
        m3_section_header(ui, ThemeLabels::SECTION_SOURCES, cs, dm);
        let repo_disp = ellipsize_mono(ui, &repo_url, (cw * 0.62).max(200.0), dm.ty.mono_small());
        let (r_repo, _) = m3_grouped_row(
            ui,
            cw,
            GroupPosition::First,
            Some(IconKind::Link),
            Some((cs.primary_container, cs.on_primary_container)),
            "Module Repository",
            Some(&repo_disp),
            false,
            cs,
            dm,
            |ui| {
                m3_badge(ui, ThemeLabels::BADGE_OFFLINE, M3BadgeTone::Neutral, cs, &dm.ty);
            },
        );
        r_repo.on_hover_text(&repo_url);
        ui.add_space(dm.group_item_gap);
        let dir_disp = ellipsize_mono(ui, &local_dir, (cw * 0.62).max(200.0), dm.ty.mono_small());
        let (r_dir, _) = m3_grouped_row(
            ui,
            cw,
            GroupPosition::Last,
            Some(IconKind::Folder),
            Some((cs.secondary_container, cs.on_secondary_container)),
            "Local Install Directory",
            Some(&dir_disp),
            false,
            cs,
            dm,
            |ui| {
                m3_badge(ui, ThemeLabels::BADGE_SANDBOX, M3BadgeTone::Secondary, cs, &dm.ty);
            },
        );
        r_dir.on_hover_text(&local_dir);

        ui.add_space(dm.section_gap + 4.0);

        // SECTION 2 — Installed Modules Grid
        ui.horizontal(|ui| {
            ui.add_space(12.0);
            ui.label(
                egui::RichText::new(ThemeLabels::SECTION_INSTALLED)
                    .font(dm.ty.title_small())
                    .color(cs.primary),
            );
            ui.add_space(8.0);
            m3_badge(ui, &cards.len().to_string(), M3BadgeTone::Primary, cs, &dm.ty);
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                if m3_button(
                    ui,
                    ThemeLabels::ACT_SYNC_UDEV,
                    M3ButtonStyle::Tonal,
                    M3ButtonSize::Xs,
                    Some(IconKind::Shield),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    ctrl.sync_udev_rules();
                }
                let available_updates = state
                    .catalog_items
                    .iter()
                    .filter(|cat| {
                        cards
                            .iter()
                            .any(|c| c.manifest.id == cat.id && is_newer_version(&cat.version, &c.manifest.version))
                    })
                    .count();
                let has_updates = available_updates > 0;
                let upd_lbl = if has_updates {
                    format!("{} ({available_updates})", ThemeLabels::ACT_UPDATE_ALL)
                } else {
                    ThemeLabels::ACT_UPDATE_ALL.to_string()
                };
                let upd_resp = m3_button_ex(
                    ui,
                    &upd_lbl,
                    if has_updates { M3ButtonStyle::Filled } else { M3ButtonStyle::Tonal },
                    M3ButtonSize::Xs,
                    Some(IconKind::Sync),
                    None,
                    has_updates,
                    has_updates,
                    cs,
                    &dm.ty,
                );
                let upd_tip = if has_updates {
                    format!("{available_updates} module update(s) available")
                } else {
                    "No module updates available".to_string()
                };
                if upd_resp.on_hover_text(upd_tip).clicked() && has_updates {
                    fetch_catalog(ctrl, state);
                    ctrl.toast(
                        format!("Found {available_updates} module update(s) in catalog"),
                        false,
                    );
                }
            });
        });
        ui.add_space(8.0);

        let cols = if cw >= 860.0 {
            4
        } else if cw >= 600.0 {
            3
        } else {
            2
        };
        let gap = if dm.compact { 12.0 } else { 16.0 };
        let tile_w = ((cw - gap * (cols as f32 - 1.0)) / cols as f32).max(156.0);
        let tile_h = (tile_w * 0.98).clamp(172.0, 232.0);
        let rows = if cards.is_empty() { 1 } else { cards.len().div_ceil(cols) };
        let card_h = dm.card_pad * 2.0 + if cards.is_empty() {
            92.0
        } else {
            rows as f32 * tile_h + rows.saturating_sub(1) as f32 * gap
        };

        m3_card(ui, cw, card_h, M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, cs, |ui| {
            let iw = ui.available_width();
            if cards.is_empty() {
                ui.add_space(28.0);
                ui.vertical_centered(|ui| {
                    ui.label(
                        egui::RichText::new("No modules installed yet.")
                            .font(dm.ty.body_large())
                            .color(cs.on_surface_variant),
                    );
                });
                return;
            }
            let tw = ((iw - gap * (cols as f32 - 1.0)) / cols as f32).max(140.0);
            let motion = motion_enabled(ui.ctx());
            for row_start in (0..cards.len()).step_by(cols) {
                let row_end = (row_start + cols).min(cards.len());
                let (rr, _) = ui.allocate_exact_size(vec2(iw, tile_h), Sense::hover());
                for (ci, card) in cards[row_start..row_end].iter().enumerate() {
                    let tr = Rect::from_min_size(
                        pos2(rr.left() + ci as f32 * (tw + gap), rr.top()),
                        vec2(tw, tile_h),
                    );
                    let resp = ui.interact(tr, ui.scope_id().with(("inst_p", &card.manifest.id)), Sense::click());
                    perry_ui::record_page_focus_candidate(ui.ctx(), resp.id);
                    let ptr_inside = ui.input(|i| i.pointer.hover_pos()).is_some_and(|p| tr.contains(p));
                    let kb_foc = perry_ui::is_kb_focus_visible(ui.ctx()) && resp.has_focus();
                    let hov = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() || ptr_inside || kb_foc, SpringSpec::FAST_SPATIAL, motion);
                    let (rm_clicked, rm_hov) = paint_module_tile(ui, tr, card, cache, hov, cs, dm);
                    paint_kb_focus_and_scroll(
                        ui,
                        &resp,
                        tr.expand(hov * 4.0),
                        M3Shape::uniform(dm.group_outer_radius - 2.0 + 4.0 * hov),
                        false,
                        cs,
                    );
                    if rm_clicked {
                        action = Some(ModulesAction::ConfirmUninstall(card.manifest.id.clone()));
                    } else if resp.clicked() && !rm_hov {
                        action = Some(ModulesAction::ManageModule(card.manifest.id.clone()));
                    } else if resp.hovered() && !rm_hov {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                    }
                }
                if row_end < cards.len() {
                    ui.add_space(gap);
                }
            }
        });
    });

    action
}

fn paint_module_tile(
    ui: &mut Ui,
    base_rect: Rect,
    card: &ModuleCardInfo,
    cache: &mut ArtworkCache,
    hov: f32,
    cs: &ColorScheme,
    dm: &M3Density,
) -> (bool, bool) {
    let rect = base_rect.expand(hov * 4.0);
    let r = dm.group_outer_radius - 2.0 + 4.0 * hov.clamp(0.0, 1.0);
    let cr = M3Shape::uniform(r);
    paint_m3_tile_elevation(ui.painter(), rect, r, hov.clamp(0.0, 1.0), false, cs);
    let bg_rest = lerp_color(cs.surface_container, cs.primary_container, if cs.is_dark { 0.14 } else { 0.12 });
    let bg_hov = lerp_color(cs.surface_container_highest, cs.primary_container, if cs.is_dark { 0.22 } else { 0.20 });
    let bg = lerp_color(bg_rest, bg_hov, hov.clamp(0.0, 1.0));
    ui.painter().rect_filled(rect, cr, bg);

    // Top-left verification status badge (Tested=green, Untested=yellow, Placeholder=red).
    let (st_lbl, st_tone) = module_status_badge(card.manifest.status);
    let badge_rect = Rect::from_min_size(pos2(rect.left() + 12.0, rect.top() + 10.0), vec2(rect.width() - 44.0, 24.0));
    let mut badge_ui = ui.new_child(
        egui::UiBuilder::new()
            .id_salt(("inst_st_badge", &card.manifest.id))
            .max_rect(badge_rect)
            .layout(Layout::left_to_right(Align::Center)),
    );
    m3_badge(&mut badge_ui, st_lbl, st_tone, cs, &dm.ty);

    // Crisp enabled status indicator dot (no glow halo).
    let dot_col = if !card.abi_error.is_empty() {
        cs.error
    } else if card.manifest.enabled {
        cs.primary
    } else {
        cs.outline_variant
    };
    let dot_c = pos2(rect.right() - 16.0, rect.top() + 21.0);
    ui.painter().circle_filled(dot_c, 4.0, dot_col);

    // Reserve bottom-right corner for the compact bin icon button.
    let btn_sz = if dm.compact { 28.0 } else { 32.0 };
    let btn_inset = 11.0;
    let btn_rect = Rect::from_min_size(
        pos2(rect.right() - btn_inset - btn_sz, rect.bottom() - btn_inset - btn_sz),
        vec2(btn_sz, btn_sz),
    );

    // Center artwork + name cleanly below badge band and above the bin icon band.
    let outer_pad = if dm.compact { 14.0 } else { 18.0 };
    let gap_lbl = if dm.compact { 8.0 } else { 10.0 };
    let g = ui.painter().layout_no_wrap(card.manifest.name.clone(), dm.ty.title_small(), cs.on_surface);
    let area_top = rect.top() + 36.0;
    let area_bottom = (btn_rect.top() - 6.0).max(area_top + 60.0);
    let area_h = area_bottom - area_top;
    let max_art_w = (rect.width() - outer_pad * 2.0).max(40.0);
    let max_art_h = (area_h - gap_lbl - g.size().y).max(36.0);
    let (draw_w, draw_h) = if let Some(art) = cache.get_or_load(ui.ctx(), &card.resolved_svg) {
        let aspect = art.content_aspect().clamp(0.25, 4.0);
        let h_by_w = max_art_w / aspect;
        if h_by_w <= max_art_h {
            (max_art_w, h_by_w)
        } else {
            (max_art_h * aspect, max_art_h)
        }
    } else {
        (max_art_w * 0.72, max_art_h * 0.72)
    };
    let group_h = draw_h + gap_lbl + g.size().y;
    let group_top = (area_top + area_bottom) * 0.5 - group_h * 0.5;
    let art_rect = Rect::from_center_size(
        pos2(rect.center().x, group_top + draw_h * 0.5),
        vec2(draw_w + 4.0, draw_h + 4.0),
    );
    let mut nh = None;
    let eov = HashMap::new();
    let mut art_ui = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(art_rect)
            .layout(Layout::centered_and_justified(egui::Direction::TopDown)),
    );
    art_ui.set_clip_rect(ui.clip_rect().intersect(art_rect));
    show_device_canvas(
        &mut art_ui,
        cache,
        art_rect.size(),
        CanvasParams {
            mode: CanvasMode::ThumbnailOnly,
            category: card.manifest.category,
            artwork_path: &card.resolved_svg,
            inputs: &[],
            bindings: &[],
            anchor_overrides: &eov,
            selected_control: "",
            hovered_control: &mut nh,
            pick_anchors: false,
        },
        cs,
    );

    let name_y = group_top + draw_h + gap_lbl;
    let name_clip = Rect::from_min_max(
        pos2(rect.left() + 10.0, name_y - 2.0),
        pos2(rect.right() - 10.0, name_y + g.size().y + 4.0),
    );
    ui.painter()
        .with_clip_rect(ui.clip_rect().intersect(name_clip))
        .galley(pos2((rect.center().x - g.size().x * 0.5).max(rect.left() + 12.0), name_y), g, cs.on_surface);

    // Compact bottom-right bin icon button (opens confirmation dialog).
    let mut btn_ui = ui.new_child(
        egui::UiBuilder::new()
            .id_salt(("uninst_bin", &card.manifest.id))
            .max_rect(btn_rect)
            .layout(Layout::centered_and_justified(egui::Direction::LeftToRight)),
    );
    let btn_resp = m3_icon_button(
        &mut btn_ui,
        IconKind::Delete,
        "Uninstall module",
        M3ButtonStyle::ErrorTonal,
        btn_sz,
        false,
        cs,
    );
    (btn_resp.clicked(), btn_resp.hovered())
}

fn catalog_thumb_cache_dir() -> PathBuf {
    std::env::var_os("XDG_CACHE_HOME")
        .map(PathBuf::from)
        .filter(|p| !p.as_os_str().is_empty())
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".cache")))
        .unwrap_or_else(|| PathBuf::from("/tmp"))
        .join("perry")
        .join("catalog_thumbs")
}

fn is_image_file(rel: &str) -> bool {
    let lower = rel.to_ascii_lowercase();
    lower.ends_with(".png")
        || lower.ends_with(".webp")
        || lower.ends_with(".svg")
        || lower.ends_with(".jpg")
        || lower.ends_with(".jpeg")
}

/// Polls background catalog thumbnail downloads; returns true while downloads are still in flight.
pub fn poll_catalog_thumbs(state: &mut ModulesUiState) -> bool {
    if let Some(rx) = &state.thumb_rx {
        while let Ok((id, path_opt)) = rx.try_recv() {
            state.thumb_inflight.remove(&id);
            state.thumb_paths.insert(id, path_opt.unwrap_or_default());
        }
    }
    !state.thumb_inflight.is_empty()
}

fn resolve_catalog_thumb(
    ctrl: &AppController,
    state: &mut ModulesUiState,
    item: &CatalogItem,
) -> Option<String> {
    // Prefer the installed local module asset immediately when present.
    if let Some(rec) = ctrl.registry.find_module(&item.id) {
        if let Some(p) = rec.manifest.resolved_illustration_path() {
            if p.exists() {
                return Some(p.display().to_string());
            }
        }
    }
    if item.illustration.is_empty() {
        return None;
    }
    if let Some(cached) = state.thumb_paths.get(&item.id) {
        return if cached.is_empty() { None } else { Some(cached.clone()) };
    }
    if state.thumb_inflight.contains(&item.id) {
        return None;
    }

    let safe_id: String = item
        .id
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || matches!(c, '-' | '_' | '.') { c } else { '_' })
        .collect();
    let ext = PathBuf::from(&item.illustration)
        .extension()
        .and_then(|s| s.to_str())
        .unwrap_or("png")
        .to_ascii_lowercase();
    let cache_dir = catalog_thumb_cache_dir();
    let dst = cache_dir.join(format!("{safe_id}.{ext}"));
    if dst.is_file() {
        let s = dst.display().to_string();
        state.thumb_paths.insert(item.id.clone(), s.clone());
        return Some(s);
    }

    let Ok(base) = perry_sdk::validate_catalog_url(item.base_url.trim_end_matches('/')) else {
        state.thumb_paths.insert(item.id.clone(), String::new());
        return None;
    };
    if !perry_sdk::is_safe_relative_subpath(&item.illustration) {
        state.thumb_paths.insert(item.id.clone(), String::new());
        return None;
    }

    if state.thumb_tx.is_none() {
        let (tx, rx) = std::sync::mpsc::channel();
        state.thumb_tx = Some(tx);
        state.thumb_rx = Some(rx);
    }
    let tx = state.thumb_tx.clone().unwrap();
    let id = item.id.clone();
    let url = format!("{base}/{}", item.illustration);
    state.thumb_inflight.insert(id.clone());
    std::thread::spawn(move || {
        use std::io::Read;
        let fetched = (|| -> Option<String> {
            let config = ureq::config::Config::builder()
                .max_redirects(0)
                .timeout_global(Some(std::time::Duration::from_secs(8)))
                .build();
            let agent: ureq::Agent = config.into();
            let mut resp = agent.get(&url).call().ok()?;
            let mut buf = Vec::new();
            resp.body_mut()
                .as_reader()
                .take((MAX_CATALOG_BYTES + 1) as u64)
                .read_to_end(&mut buf)
                .ok()?;
            if buf.is_empty() || buf.len() > MAX_CATALOG_BYTES {
                return None;
            }
            std::fs::create_dir_all(&cache_dir).ok()?;
            let tmp = cache_dir.join(format!("{safe_id}.{ext}.tmp"));
            std::fs::write(&tmp, &buf).ok()?;
            std::fs::rename(&tmp, &dst).ok()?;
            Some(dst.display().to_string())
        })();
        let _ = tx.send((id, fetched));
    });
    None
}

fn show_module_browser(
    ui: &mut Ui,
    ctrl: &mut AppController,
    cache: &mut ArtworkCache,
    state: &mut ModulesUiState,
    cs: &ColorScheme,
    dm: &M3Density,
) -> Option<ModulesAction> {
    show_centered_scroll(ui, 1080.0, dm, |ui, cw| {
        ui.horizontal(|ui| {
            let back_resp = m3_button(
                ui,
                "Back",
                M3ButtonStyle::Tonal,
                M3ButtonSize::Xs,
                Some(IconKind::ArrowBack),
                None,
                cs,
                &dm.ty,
            );
            perry_ui::set_preferred_page_first_focus(ui.ctx(), back_resp.id);
            if back_resp.clicked() {
                state.browsing_catalog = false;
            }
            ui.add_space(6.0);
            ui.label(
                egui::RichText::new("Browse Modules")
                    .font(dm.ty.headline_large())
                    .color(cs.on_surface),
            );
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                if m3_button(
                    ui,
                    "Refresh",
                    M3ButtonStyle::Text,
                    M3ButtonSize::Xs,
                    Some(IconKind::Sync),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    fetch_catalog(ctrl, state);
                }
            });
        });

        ui.add_space(dm.section_gap);

        // Full-pill M3 Expressive Search Bar (click-to-edit so arrow nav stays on buttons/toggles)
        m3_search_bar(ui, &mut state.search_query, "Search mice, keyboards, controllers…", cw, cs, dm);
        ui.add_space(12.0);

        // Dynamic filter chips: show "All" plus ONLY categories present in the catalog.
        let mut present_cats: Vec<DeviceCategory> = Vec::new();
        for cat in [
            DeviceCategory::Mouse,
            DeviceCategory::Keyboard,
            DeviceCategory::Speaker,
            DeviceCategory::Gamepad,
            DeviceCategory::Headset,
            DeviceCategory::Mic,
            DeviceCategory::Monitor,
            DeviceCategory::Other,
        ] {
            if state.catalog_items.iter().any(|it| it.category == cat) {
                present_cats.push(cat);
            }
        }
        if let Some(sel) = state.category_filter {
            if !present_cats.contains(&sel) {
                state.category_filter = None;
            }
        }
        ui.horizontal_wrapped(|ui| {
            ui.spacing_mut().item_spacing = vec2(8.0, 8.0);
            if m3_filter_chip(ui, "All", state.category_filter.is_none(), None, cs, &dm.ty).clicked() {
                state.category_filter = None;
            }
            for cat in &present_cats {
                let (lbl, ic) = match cat {
                    DeviceCategory::Mouse => ("Mouse", Some(IconKind::Mouse)),
                    DeviceCategory::Keyboard => ("Keyboard", Some(IconKind::Keyboard)),
                    DeviceCategory::Speaker => ("Speakers", Some(IconKind::Devices)),
                    DeviceCategory::Gamepad => ("Gamepad", Some(IconKind::Controller)),
                    DeviceCategory::Headset => ("Headset", Some(IconKind::Headset)),
                    DeviceCategory::Mic => ("Mic", Some(IconKind::Devices)),
                    DeviceCategory::Monitor => ("Monitor", Some(IconKind::Devices)),
                    DeviceCategory::Other => ("Other", Some(IconKind::Devices)),
                };
                if m3_filter_chip(ui, lbl, state.category_filter == Some(*cat), ic, cs, &dm.ty).clicked() {
                    state.category_filter = Some(*cat);
                }
            }
        });

        ui.add_space(dm.section_gap);

        let q = state.search_query.trim().to_ascii_lowercase();
        let filtered: Vec<CatalogItem> = state
            .catalog_items
            .iter()
            .filter(|item| {
                let cat_ok = state.category_filter.is_none_or(|sel| item.category == sel);
                let q_ok = q.is_empty()
                    || item.name.to_ascii_lowercase().contains(&q)
                    || item.manufacturer.to_ascii_lowercase().contains(&q)
                    || item.description.to_ascii_lowercase().contains(&q);
                cat_ok && q_ok
            })
            .cloned()
            .collect();

        if filtered.is_empty() {
            m3_card(ui, cw, 160.0, M3CardStyle::FilledLow, M3Shape::MEDIUM, dm.card_pad, cs, |ui| {
                ui.vertical_centered(|ui| {
                    ui.add_space(36.0);
                    let msg = if !state.catalog_status.is_empty() {
                        state.catalog_status.as_str()
                    } else if state.catalog_items.is_empty() {
                        "No catalog entries loaded yet. Verify your repository URL in Sources & Setup."
                    } else {
                        "No modules match your search or filter."
                    };
                    ui.label(
                        egui::RichText::new(msg)
                            .font(dm.ty.body_medium())
                            .color(cs.on_surface_variant),
                    );
                });
            });
            return;
        }

        // Larger, softer-radius square cards (12dp) with dedicated artwork well and unclipped bottom Install button.
        let cols = if cw >= 960.0 { 3 } else if cw >= 620.0 { 2 } else { 1 };
        let gap = if dm.compact { 14.0 } else { 18.0 };
        let tw = ((cw - gap * (cols as f32 - 1.0)) / cols as f32).max(220.0);
        let th = tw;
        let card_r = M3Shape::MEDIUM;
        for row_start in (0..filtered.len()).step_by(cols) {
            let row_end = (row_start + cols).min(filtered.len());
            let (rr, _) = ui.allocate_exact_size(vec2(cw, th), Sense::hover());
            for (ci, item) in filtered[row_start..row_end].iter().enumerate() {
                let cr = Rect::from_min_size(pos2(rr.left() + ci as f32 * (tw + gap), rr.top()), vec2(tw, th));
                let installed = ctrl.registry.find_module(&item.id).is_some();
                let (st_lbl, st_tone) = module_status_badge(item.status);
                let thumb_path = resolve_catalog_thumb(ctrl, state, item);

                ui.painter().rect_filled(cr, M3Shape::uniform(card_r), cs.surface_container_low);
                let pad = 16.0;
                let inner_clip = ui.clip_rect().intersect(cr);

                // Top-left status badge
                let badge_rect = Rect::from_min_size(pos2(cr.left() + pad, cr.top() + pad), vec2(tw - pad * 2.0, 24.0));
                let mut bui = ui.new_child(egui::UiBuilder::new().max_rect(badge_rect).layout(Layout::left_to_right(Align::Center)));
                bui.set_clip_rect(inner_clip);
                m3_badge(&mut bui, st_lbl, st_tone, cs, &dm.ty);

                // Dedicated centered artwork well displaying the module asset image
                let btn_h = 34.0;
                let meta_h = 46.0;
                let well_top = cr.top() + pad + 28.0;
                let well_bottom = cr.bottom() - pad - btn_h - 12.0 - meta_h - 10.0;
                let well_rect = Rect::from_min_max(
                    pos2(cr.left() + pad, well_top),
                    pos2(cr.right() - pad, (well_bottom).max(well_top + 88.0)),
                );
                ui.painter().rect_filled(well_rect, M3Shape::uniform(M3Shape::SMALL), cs.surface_container);
                if let Some(ref p) = thumb_path {
                    let mut aui = ui.new_child(egui::UiBuilder::new().max_rect(well_rect.shrink(10.0)).layout(Layout::centered_and_justified(egui::Direction::TopDown)));
                    aui.set_clip_rect(inner_clip.intersect(well_rect));
                    show_device_canvas(
                        &mut aui,
                        cache,
                        well_rect.shrink(10.0).size(),
                        CanvasParams {
                            artwork_path: p,
                            mode: CanvasMode::ThumbnailOnly,
                            category: item.category,
                            inputs: &[],
                            bindings: &[],
                            anchor_overrides: &HashMap::new(),
                            selected_control: "",
                            hovered_control: &mut None,
                            pick_anchors: false,
                        },
                        cs,
                    );
                } else {
                    let (ic, ic_bg, ic_fg) = match item.category {
                        DeviceCategory::Mouse => (IconKind::Mouse, cs.primary_container, cs.on_primary_container),
                        DeviceCategory::Keyboard => (IconKind::Keyboard, cs.secondary_container, cs.on_secondary_container),
                        DeviceCategory::Gamepad => (IconKind::Controller, cs.tertiary_container, cs.on_tertiary_container),
                        DeviceCategory::Headset => (IconKind::Headset, cs.success_container, cs.on_success_container),
                        _ => (IconKind::Devices, cs.primary_container, cs.on_primary_container),
                    };
                    let ir = Rect::from_center_size(well_rect.center(), vec2(56.0, 56.0));
                    ui.painter().rect_filled(ir, M3Shape::uniform(M3Shape::MEDIUM), ic_bg);
                    perry_ui::paint_icon(ui.painter(), ir.center(), 28.0, ic, ic_fg);
                }

                // Name + manufacturer/version (centered, clipped inside tile width)
                let meta_rect = Rect::from_min_size(
                    pos2(cr.left() + pad, well_rect.bottom() + 10.0),
                    vec2(tw - pad * 2.0, meta_h),
                );
                let mut mui = ui.new_child(egui::UiBuilder::new().max_rect(meta_rect).layout(Layout::top_down(Align::Center)));
                mui.set_clip_rect(inner_clip.intersect(meta_rect));
                mui.add(
                    egui::Label::new(
                        egui::RichText::new(&item.name)
                            .font(dm.ty.title_medium())
                            .color(cs.on_surface),
                    )
                    .truncate(),
                );
                mui.add(
                    egui::Label::new(
                        egui::RichText::new(format!("{} · v{}", item.manufacturer, item.version))
                            .font(dm.ty.body_small())
                            .color(cs.on_surface_variant),
                    )
                    .truncate(),
                );

                // Bottom-anchored Install button — guaranteed unclipped inside the tile
                let btn_w = (tw - pad * 2.0).min(148.0);
                let btn_rect = Rect::from_min_size(
                    pos2(cr.center().x - btn_w * 0.5, cr.bottom() - pad - btn_h),
                    vec2(btn_w, btn_h),
                );
                let mut bt_ui = ui.new_child(egui::UiBuilder::new().max_rect(btn_rect).layout(Layout::centered_and_justified(egui::Direction::LeftToRight)));
                bt_ui.set_clip_rect(inner_clip);
                let is_installing = state.installing_id.as_deref() == Some(item.id.as_str());
                let can_install = !installed
                    && state.installing_id.is_none()
                    && (!item.base_url.is_empty() || !item.download_url.is_empty());
                let lbl = if installed {
                    "Installed"
                } else if is_installing {
                    "Installing…"
                } else {
                    "Install"
                };
                let style = if installed { M3ButtonStyle::Outlined } else { M3ButtonStyle::Filled };
                if m3_button_ex(&mut bt_ui, lbl, style, M3ButtonSize::Sm, None, Some(btn_w), can_install, false, cs, &dm.ty).clicked() {
                    start_catalog_install(ctrl, state, item.clone());
                }
            }
            if row_end < filtered.len() {
                ui.add_space(gap);
            }
        }
    });
    None
}

const MAX_CATALOG_BYTES: usize = 2 * 1024 * 1024;
const MAX_MODULE_FILES: usize = 16;

/// Polls an in-flight catalog module download and installs it safely via `perry-sdk`.
pub fn poll_catalog_install(ctrl: &mut AppController, state: &mut ModulesUiState) -> bool {
    let Some(rx) = &state.install_rx else {
        return false;
    };
    match rx.try_recv() {
        Ok(Ok((_name, tmp_dir))) => {
            state.installing_id = None;
            state.install_rx = None;
            let _ = ctrl.install_module_from_dir(tmp_dir.path());
            true
        }
        Ok(Err(msg)) => {
            state.installing_id = None;
            state.install_rx = None;
            ctrl.toast(msg, true);
            true
        }
        Err(std::sync::mpsc::TryRecvError::Disconnected) => {
            state.installing_id = None;
            state.install_rx = None;
            ctrl.toast("Module download cancelled unexpectedly.", true);
            true
        }
        Err(std::sync::mpsc::TryRecvError::Empty) => false,
    }
}

/// Downloads a catalog module's files over HTTPS into a tempdir for sandbox validation and install.
fn start_catalog_install(ctrl: &mut AppController, state: &mut ModulesUiState, item: CatalogItem) {
    let base = item.base_url.trim_end_matches('/').to_string();
    let validated_base = match perry_sdk::validate_catalog_url(&base) {
        Ok(u) => u,
        Err(msg) => {
            ctrl.toast(format!("Invalid module source URL: {msg}"), true);
            return;
        }
    };
    let files = if item.files.is_empty() {
        vec!["manifest.json".to_string(), "module.luau".to_string()]
    } else {
        item.files.clone()
    };
    if files.len() > MAX_MODULE_FILES {
        ctrl.toast("Module lists too many files to install safely.", true);
        return;
    }
    for rel in &files {
        if !perry_sdk::is_safe_relative_subpath(rel) {
            ctrl.toast(format!("Blocked unsafe module file path: {rel}"), true);
            return;
        }
    }

    let (tx, rx) = std::sync::mpsc::channel();
    let mod_name = item.name.clone();
    state.installing_id = Some(item.id.clone());
    state.install_rx = Some(rx);
    ctrl.toast(format!("Downloading {mod_name}…"), false);

    std::thread::spawn(move || {
        use std::io::Read;
        let result = (|| -> Result<(String, tempfile::TempDir), String> {
            let tmp = tempfile::tempdir().map_err(|e| format!("Temp dir failed: {e}"))?;
            let config = ureq::config::Config::builder()
                .max_redirects(0)
                .timeout_global(Some(std::time::Duration::from_secs(10)))
                .build();
            let agent: ureq::Agent = config.into();
            for rel in &files {
                let url = format!("{validated_base}/{rel}");
                let mut resp = agent
                    .get(&url)
                    .call()
                    .map_err(|e| format!("Failed downloading {rel} ({e})."))?;
                let mut buf = Vec::new();
                resp.body_mut()
                    .as_reader()
                    .take((MAX_CATALOG_BYTES + 1) as u64)
                    .read_to_end(&mut buf)
                    .map_err(|e| format!("Failed reading {rel} ({e})."))?;
                if buf.len() > MAX_CATALOG_BYTES {
                    return Err(format!("File {rel} exceeded 2 MiB safety limit."));
                }
                let dst = tmp.path().join(rel);
                if let Some(parent) = dst.parent() {
                    std::fs::create_dir_all(parent)
                        .map_err(|e| format!("Failed creating dir for {rel}: {e}"))?;
                }
                std::fs::write(&dst, &buf)
                    .map_err(|e| format!("Failed writing {rel}: {e}"))?;
            }
            Ok((mod_name, tmp))
        })();
        let _ = tx.send(result);
    });
}

/// Polls an in-flight background catalog fetch without blocking the UI thread.
pub fn poll_catalog(state: &mut ModulesUiState) -> bool {
    let Some(rx) = &state.catalog_rx else {
        return false;
    };
    match rx.try_recv() {
        Ok(Ok(items)) => {
            state.catalog_items = items;
            state.catalog_status.clear();
            state.catalog_loading = false;
            state.catalog_rx = None;
            true
        }
        Ok(Err(msg)) => {
            state.catalog_status = msg;
            state.catalog_loading = false;
            state.catalog_rx = None;
            true
        }
        Err(std::sync::mpsc::TryRecvError::Disconnected) => {
            state.catalog_status = "Catalog fetch cancelled unexpectedly.".into();
            state.catalog_loading = false;
            state.catalog_rx = None;
            true
        }
        Err(std::sync::mpsc::TryRecvError::Empty) => false,
    }
}

/// Fetches the configured offline-optional catalog URL off the UI thread with HTTPS validation and a 2 MiB body cap.
pub fn fetch_catalog(ctrl: &mut AppController, state: &mut ModulesUiState) {
    let raw = ctrl.prefs.catalog_url.trim().to_string();
    let url = match perry_sdk::validate_catalog_url(&raw) {
        Ok(u) => u,
        Err(msg) => {
            state.catalog_status = msg;
            return;
        }
    };
    let (tx, rx) = std::sync::mpsc::channel();
    state.catalog_loading = true;
    state.catalog_status = "Loading catalog…".into();
    state.catalog_rx = Some(rx);
    std::thread::spawn(move || {
        use std::io::Read;
        let result = (|| -> Result<Vec<CatalogItem>, String> {
            let config = ureq::config::Config::builder()
                .max_redirects(0)
                .timeout_global(Some(std::time::Duration::from_secs(8)))
                .build();
            let agent: ureq::Agent = config.into();
            let mut resp = agent
                .get(&url)
                .call()
                .map_err(|e| format!("Could not reach repository ({e})."))?;
            let mut buf = Vec::new();
            resp.body_mut()
                .as_reader()
                .take((MAX_CATALOG_BYTES + 1) as u64)
                .read_to_end(&mut buf)
                .map_err(|e| format!("Failed reading catalog ({e})."))?;
            if buf.len() > MAX_CATALOG_BYTES {
                return Err("Catalog response exceeded 2 MiB safety limit.".into());
            }
            let val: Value = serde_json::from_slice(&buf)
                .map_err(|_| "Catalog response was not valid JSON module data.".to_string())?;
            let list = val
                .get("modules")
                .and_then(Value::as_array)
                .or_else(|| val.as_array())
                .ok_or_else(|| "Catalog response was not valid JSON module data.".to_string())?;
            let catalog_parent = url
                .rsplit_once('/')
                .map(|(dir, _)| dir.to_string())
                .unwrap_or_default();
            let items = list
                .iter()
                .filter_map(|v| {
                    let id = v.get("id")?.as_str()?.to_string();
                    let name = v.get("name")?.as_str()?.to_string();
                    let slug = v
                        .get("slug")
                        .and_then(Value::as_str)
                        .map(ToString::to_string)
                        .unwrap_or_else(|| id.rsplit('.').next().unwrap_or(&id).to_string());
                    let base_url = v
                        .get("base_url")
                        .and_then(Value::as_str)
                        .map(ToString::to_string)
                        .unwrap_or_else(|| {
                            if !catalog_parent.is_empty() && !slug.is_empty() {
                                format!("{catalog_parent}/{slug}")
                            } else {
                                String::new()
                            }
                        });
                    let files: Vec<String> = v
                        .get("files")
                        .and_then(Value::as_array)
                        .map(|arr| {
                            arr.iter()
                                .filter_map(Value::as_str)
                                .map(ToString::to_string)
                                .collect()
                        })
                        .unwrap_or_else(|| vec!["manifest.json".into(), "module.luau".into()]);
                    let illustration = v
                        .get("illustration")
                        .and_then(Value::as_str)
                        .filter(|s| !s.is_empty())
                        .map(ToString::to_string)
                        .or_else(|| files.iter().find(|f| is_image_file(f)).cloned())
                        .unwrap_or_default();
                    Some(CatalogItem {
                        id,
                        name,
                        manufacturer: v.get("manufacturer").and_then(Value::as_str).unwrap_or("").to_string(),
                        version: v.get("version").and_then(Value::as_str).unwrap_or("1.0.0").to_string(),
                        category: v.get("category").and_then(Value::as_str).map(DeviceCategory::parse_lossy).unwrap_or(DeviceCategory::Other),
                        status: v.get("status").and_then(Value::as_str).map(ModuleStatus::parse_lossy).unwrap_or(ModuleStatus::Untested),
                        description: v.get("description").and_then(Value::as_str).unwrap_or("").to_string(),
                        base_url,
                        illustration,
                        files,
                        download_url: v.get("download_url").or_else(|| v.get("url")).and_then(Value::as_str).unwrap_or("").to_string(),
                    })
                })
                .collect();
            Ok(items)
        })();
        let _ = tx.send(result);
    });
}

/// Settings — Pure **Metrolist** Material 3 Expressive grouped preference cards!
pub fn show_settings_page(
    ui: &mut Ui,
    ctrl: &mut AppController,
    current_palette: perry_ui::ColorPalette,
    current_theme: perry_ui::AppTheme,
    compact_density: bool,
    state: &mut SettingsUiState,
    cs: &ColorScheme,
    dm: &M3Density,
    on_palette: &mut Option<perry_ui::ColorPalette>,
    on_theme: &mut Option<perry_ui::AppTheme>,
    on_density: &mut Option<bool>,
) {
    let sys_dark = ui.ctx().system_theme() == Some(egui::Theme::Dark);
    show_centered_scroll(ui, 820.0, dm, |ui, cw| {
        ui.horizontal(|ui| {
            ui.label(
                egui::RichText::new(ThemeLabels::NAV_SETTINGS)
                    .font(dm.ty.display_small())
                    .color(cs.on_surface),
            );
            ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                if m3_icon_button(
                    ui,
                    IconKind::GitHub,
                    "Open Perry repository on GitHub",
                    M3ButtonStyle::Tonal,
                    36.0,
                    false,
                    cs,
                )
                .clicked()
                {
                    open_url_external(perry_sdk::GITHUB_CORE_URL);
                }
                m3_badge(
                    ui,
                    current_session_label(),
                    M3BadgeTone::Neutral,
                    cs,
                    &dm.ty,
                );
            });
        });

        ui.add_space(dm.section_gap);

        // APPEARANCE — Independent Color Theme (9 options in a 3x3 grid: 7 presets + GTK/Qt sync) + Theme Type.
        m3_section_header(ui, ThemeLabels::SECTION_APPEARANCE, cs, dm);
        let cols = 3usize;
        let pal_rows = perry_ui::ColorPalette::ALL.len().div_ceil(cols);
        let pal_tile_h = if dm.compact { 58.0 } else { 66.0 };
        let pal_gap = if dm.compact { 8.0 } else { 10.0 };
        let pal_hdr_h = if dm.compact { 24.0 } else { 28.0 };
        let pal_hdr_gap = if dm.compact { 8.0 } else { 10.0 };
        let pal_card_h = dm.card_pad * 2.0
            + pal_hdr_h
            + pal_hdr_gap
            + pal_tile_h * pal_rows as f32
            + pal_gap * pal_rows.saturating_sub(1) as f32;

        m3_grouped_block(
            ui,
            cw,
            pal_card_h,
            GroupPosition::First,
            cs.surface_container_low,
            cs,
            dm,
            |ui| {
                ui.spacing_mut().item_spacing.y = 0.0;
                ui.allocate_ui_with_layout(
                    vec2(ui.available_width(), pal_hdr_h),
                    Layout::left_to_right(Align::Center),
                    |ui| {
                        ui.label(
                            egui::RichText::new(ThemeLabels::LABEL_COLOR_THEME)
                                .font(dm.ty.title_small())
                                .color(cs.on_surface),
                        );
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            let badge_txt = if current_palette.is_system_sync() {
                                format!("{} · Sync", current_palette.label())
                            } else {
                                current_palette.label().to_string()
                            };
                            m3_badge(ui, &badge_txt, M3BadgeTone::Primary, cs, &dm.ty);
                        });
                    },
                );
                ui.add_space(pal_hdr_gap);

                let iw = ui.available_width();
                let tw = ((iw - pal_gap * (cols as f32 - 1.0)) / cols as f32).max(110.0);
                let motion = motion_enabled(ui.ctx());

                for row_start in (0..perry_ui::ColorPalette::ALL.len()).step_by(cols) {
                    let row_end = (row_start + cols).min(perry_ui::ColorPalette::ALL.len());
                    let (rr, _) = ui.allocate_exact_size(vec2(iw, pal_tile_h), Sense::hover());
                    for (ci, pal) in perry_ui::ColorPalette::ALL[row_start..row_end].iter().enumerate() {
                        let (psurf, pprim, psec, ptert) = pal.preview_colors(current_theme, sys_dark);
                        let tr = Rect::from_min_size(
                            pos2(rr.left() + ci as f32 * (tw + pal_gap), rr.top()),
                            vec2(tw, pal_tile_h),
                        );
                        let resp = ui.interact(tr, ui.scope_id().with(("pal_opt", pal.as_str())), Sense::click());
                        perry_ui::record_page_focus_candidate(ui.ctx(), resp.id);
                        let active = current_palette == *pal;
                        let sel_t = spring_bool(ui.ctx(), resp.id.with("s"), active, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
                        let hov_t = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() && !active, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);
                        let r = M3Shape::LARGE + 2.0 * sel_t;
                        let cr = M3Shape::uniform(r);
                        let sel_bg = lerp_color(cs.surface_container_highest, cs.primary_container, 0.28);
                        let bg = lerp_color(
                            lerp_color(cs.surface_container, cs.surface_container_high, hov_t),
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

                        // Compact 3-tone swatch pill on the palette's real surface color.
                        let sw_h = if dm.compact { 18.0 } else { 22.0 };
                        let sw = Rect::from_min_max(
                            pos2(tr.left() + 10.0, tr.top() + 10.0),
                            pos2(tr.right() - 10.0, tr.top() + 10.0 + sw_h),
                        );
                        ui.painter().rect_filled(sw, M3Shape::uniform(7.0), psurf);
                        let sw_stroke_col = ColorScheme::with_alpha(cs.outline_variant, 0.45);
                        if current_theme == perry_ui::AppTheme::Amoled {
                            ui.painter().rect_stroke(sw, M3Shape::uniform(7.0), egui::Stroke::new(1.0, sw_stroke_col), egui::StrokeKind::Inside);
                        }
                        let seg_gap = 4.0;
                        let seg_w = ((sw.width() - 12.0 - seg_gap * 2.0) / 3.0).max(8.0);
                        for (si, scol) in [pprim, psec, ptert].iter().enumerate() {
                            let sr = Rect::from_min_size(
                                pos2(sw.left() + 6.0 + si as f32 * (seg_w + seg_gap), sw.top() + 4.0),
                                vec2(seg_w, sw.height() - 8.0),
                            );
                            ui.painter().rect_filled(sr, 4.0, *scol);
                        }

                        ui.painter().text(
                            pos2(tr.left() + 12.0, tr.bottom() - 15.0),
                            Align2::LEFT_CENTER,
                            pal.label(),
                            dm.ty.label_large(),
                            cs.on_surface,
                        );
                        if active {
                            let d = pos2(tr.right() - 18.0, tr.bottom() - 15.0);
                            ui.painter().circle_filled(d, 8.0, cs.primary);
                            perry_ui::paint_icon(ui.painter(), d, 9.5, IconKind::Check, cs.on_primary);
                        }
                        if resp.hovered() {
                            ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                        }
                        if resp.clicked() && !active {
                            *on_palette = Some(*pal);
                        }
                    }
                    if row_end < perry_ui::ColorPalette::ALL.len() {
                        ui.add_space(pal_gap);
                    }
                }
            },
        );

        ui.add_space(dm.group_item_gap);

        let th_hdr_h = if dm.compact { 24.0 } else { 28.0 };
        let th_hdr_gap = if dm.compact { 8.0 } else { 10.0 };
        let th_tile_h = if dm.compact { 88.0 } else { 102.0 };
        let th_card_h = dm.card_pad * 2.0 + th_hdr_h + th_hdr_gap + th_tile_h;
        m3_grouped_block(
            ui,
            cw,
            th_card_h,
            GroupPosition::Last,
            cs.surface_container_low,
            cs,
            dm,
            |ui| {
                ui.spacing_mut().item_spacing.y = 0.0;
                ui.allocate_ui_with_layout(
                    vec2(ui.available_width(), th_hdr_h),
                    Layout::left_to_right(Align::Center),
                    |ui| {
                        ui.label(
                            egui::RichText::new(ThemeLabels::LABEL_THEME_TYPE)
                                .font(dm.ty.title_small())
                                .color(cs.on_surface),
                        );
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            m3_badge(ui, current_theme.label(), M3BadgeTone::Secondary, cs, &dm.ty);
                        });
                    },
                );
                ui.add_space(th_hdr_gap);

                let iw = ui.available_width();
                let gap = if dm.compact { 8.0 } else { 12.0 };
                let tw = ((iw - gap * 3.0) / 4.0).max(80.0);
                let (rr, _) = ui.allocate_exact_size(vec2(iw, th_tile_h), Sense::hover());
                let motion = motion_enabled(ui.ctx());

                for (i, mode) in perry_ui::AppTheme::ALL.iter().enumerate() {
                    let (preview_bg, preview_a, preview_b) = mode.preview_swatch(current_palette, cs.primary);
                    let tr = Rect::from_min_size(
                        pos2(rr.left() + i as f32 * (tw + gap), rr.top()),
                        vec2(tw, th_tile_h),
                    );
                    let resp = ui.interact(tr, ui.scope_id().with(("theme_opt", i)), Sense::click());
                    perry_ui::record_page_focus_candidate(ui.ctx(), resp.id);
                    let active = current_theme == *mode;
                    let sel_t = spring_bool(ui.ctx(), resp.id.with("s"), active, SpringSpec::FAST_SPATIAL, motion).clamp(0.0, 1.0);
                    let hov_t = spring_bool(ui.ctx(), resp.id.with("h"), resp.hovered() && !active, SpringSpec::FAST_EFFECTS, motion).clamp(0.0, 1.0);
                    let r = M3Shape::LARGE + 2.0 * sel_t;
                    let cr = M3Shape::uniform(r);
                    let _ = paint_m3_tile_elevation;
                    let sel_bg = lerp_color(cs.surface_container_highest, cs.primary_container, 0.30);
                    let bg = lerp_color(
                        lerp_color(cs.surface_container, cs.surface_container_high, hov_t),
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

                    // Mini Expressive UI preview swatch reflecting the selected `ColorPalette` + mode!
                    let pv = Rect::from_min_max(
                        pos2(tr.left() + 10.0, tr.top() + 10.0),
                        pos2(tr.right() - 10.0, tr.bottom() - 30.0),
                    );
                    ui.painter().rect_filled(pv, M3Shape::uniform(12.0), preview_bg);
                    if *mode == perry_ui::AppTheme::Amoled {
                        ui.painter().rect_stroke(
                            pv,
                            M3Shape::uniform(12.0),
                            egui::Stroke::new(1.0, cs.outline_variant),
                            egui::StrokeKind::Inside,
                        );
                    }
                    if *mode == perry_ui::AppTheme::System {
                        let half = Rect::from_min_max(pos2(pv.center().x, pv.top()), pv.max);
                        ui.painter().rect_filled(half, M3Shape::corners(0.0, 12.0, 0.0, 12.0), preview_a);
                        ui.painter().circle_filled(pv.center(), 8.5, preview_b);
                    } else {
                        let bar = Rect::from_min_size(pos2(pv.left() + 8.0, pv.top() + 7.0), vec2(pv.width() - 16.0, 9.0));
                        ui.painter().rect_filled(bar, 4.5, preview_a);
                        let c1 = Rect::from_min_max(pos2(pv.left() + 8.0, pv.top() + 21.0), pos2(pv.center().x - 3.0, pv.bottom() - 7.0));
                        let c2 = Rect::from_min_max(pos2(pv.center().x + 3.0, pv.top() + 21.0), pos2(pv.right() - 8.0, pv.bottom() - 7.0));
                        ui.painter().rect_filled(c1, 7.0, preview_a);
                        ui.painter().rect_filled(c2, 7.0, preview_b);
                    }

                    let fg = cs.on_surface;
                    ui.painter().text(pos2(tr.left() + 12.0, tr.bottom() - 15.0), Align2::LEFT_CENTER, mode.label(), dm.ty.label_large(), fg);
                    if active {
                        let d = pos2(tr.right() - 18.0, tr.bottom() - 15.0);
                        ui.painter().circle_filled(d, 8.0, cs.primary);
                        perry_ui::paint_icon(ui.painter(), d, 9.5, IconKind::Check, cs.on_primary);
                    }
                    if resp.hovered() {
                        ui.ctx().set_cursor_icon(egui::CursorIcon::PointingHand);
                    }
                    if resp.clicked() && !active {
                        *on_theme = Some(*mode);
                    }
                }
            },
        );

        ui.add_space(dm.section_gap);

        // EXPERIENCE — Density Connected Button Group + Smooth Animations M3E Switch
        m3_section_header(ui, ThemeLabels::SECTION_EXPERIENCE, cs, dm);
        m3_grouped_row(
            ui,
            cw,
            GroupPosition::First,
            Some(IconKind::Layers),
            Some((cs.primary_container, cs.on_primary_container)),
            "Layout Density",
            Some("Scales spacing, corners, type, and controls"),
            false,
            cs,
            dm,
            |ui| {
                let sel = if compact_density { 1 } else { 0 };
                if let Some(picked) = m3_connected_button_group(
                    ui,
                    ui.scope_id().with("density_cbg"),
                    &[ThemeLabels::ACT_COMFY, ThemeLabels::ACT_COMPACT],
                    sel,
                    if dm.compact { 32.0 } else { 36.0 },
                    Some(176.0),
                    cs,
                    &dm.ty,
                ) {
                    *on_density = Some(picked == 1);
                }
            },
        );
        ui.add_space(dm.group_item_gap);
        let mut anim = ctrl.prefs.animations;
        m3_grouped_row(
            ui,
            cw,
            GroupPosition::Last,
            Some(IconKind::Sparkle),
            Some((cs.tertiary_container, cs.on_tertiary_container)),
            "Smooth Animations",
            Some("Material 3 Expressive spring physics & shape morphs"),
            false,
            cs,
            dm,
            |ui| {
                if m3_switch(ui, &mut anim, dm.compact, cs).changed() || anim != ctrl.prefs.animations {
                    let mut p = ctrl.prefs.clone();
                    p.animations = anim;
                    ctrl.update_preferences(p);
                }
            },
        );

        ui.add_space(dm.section_gap);

        // SECURITY & ISOLATION
        m3_section_header(ui, ThemeLabels::SECTION_SECURITY, cs, dm);
        m3_grouped_row(
            ui,
            cw,
            GroupPosition::Single,
            Some(IconKind::Shield),
            Some((cs.secondary_container, cs.on_secondary_container)),
            "keyd & udev Isolation",
            Some("Laptop keyboards stay owned by keyd; modules run sandboxed in Luau"),
            false,
            cs,
            dm,
            |ui| {
                if m3_button(
                    ui,
                    ThemeLabels::ACT_SYNC_UDEV,
                    M3ButtonStyle::Tonal,
                    M3ButtonSize::Xs,
                    Some(IconKind::Shield),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                {
                    ctrl.sync_udev_rules();
                }
            },
        );

        ui.add_space(dm.section_gap);

        // UPDATES
        m3_section_header(ui, "Updates", cs, dm);
        let (upd_sub, upd_checking, dl_url) = match &state.update_state {
            UpdateCheckState::Idle => (
                format!("Installed version v{} · Check GitHub Releases", perry_sdk::APP_VERSION),
                false,
                format!("{}/releases/latest", perry_sdk::GITHUB_CORE_URL),
            ),
            UpdateCheckState::Checking => (
                "Checking GitHub Releases…".to_string(),
                true,
                format!("{}/releases/latest", perry_sdk::GITHUB_CORE_URL),
            ),
            UpdateCheckState::UpToDate(v) => (
                format!("Up to date · v{v}"),
                false,
                format!("{}/releases/latest", perry_sdk::GITHUB_CORE_URL),
            ),
            UpdateCheckState::Available { version, url } => (
                format!("Update available: v{version} (current v{})", perry_sdk::APP_VERSION),
                false,
                url.clone(),
            ),
            UpdateCheckState::Error(msg) => (
                msg.clone(),
                false,
                format!("{}/releases/latest", perry_sdk::GITHUB_CORE_URL),
            ),
        };
        let has_update = matches!(state.update_state, UpdateCheckState::Available { .. });
        m3_grouped_row(
            ui,
            cw,
            GroupPosition::Single,
            Some(IconKind::Download),
            Some((
                if has_update { cs.success_container } else { cs.primary_container },
                if has_update { cs.on_success_container } else { cs.on_primary_container },
            )),
            "Check for Updates",
            Some(&upd_sub),
            false,
            cs,
            dm,
            |ui| {
                ui.spacing_mut().item_spacing.x = 8.0;
                let dl_style = if has_update {
                    M3ButtonStyle::Filled
                } else {
                    M3ButtonStyle::Tonal
                };
                if m3_button(
                    ui,
                    "Download Now",
                    dl_style,
                    M3ButtonSize::Xs,
                    Some(IconKind::ExternalLink),
                    None,
                    cs,
                    &dm.ty,
                )
                .on_hover_text("Open Perry releases page on GitHub")
                .clicked()
                {
                    open_url_external(&dl_url);
                }
                let chk_lbl = if upd_checking { "Checking…" } else { "Check" };
                if m3_button(
                    ui,
                    chk_lbl,
                    M3ButtonStyle::Outlined,
                    M3ButtonSize::Xs,
                    Some(IconKind::Sync),
                    None,
                    cs,
                    &dm.ty,
                )
                .clicked()
                    && !upd_checking
                {
                    start_update_check(state);
                }
            },
        );

        ui.add_space(dm.section_gap);

        // DATA & BACKUP
        m3_section_header(ui, ThemeLabels::SECTION_DATA, cs, dm);
        let (r_exp, _) = m3_grouped_row(
            ui,
            cw,
            GroupPosition::First,
            Some(IconKind::Download),
            Some((cs.primary_container, cs.on_primary_container)),
            "Export All Profiles",
            Some("Save an offline JSON backup of profiles, macros, and preferences"),
            true,
            cs,
            dm,
            |ui| {
                let (ir, _) = ui.allocate_exact_size(vec2(20.0, 20.0), Sense::hover());
                perry_ui::paint_icon(
                    ui.painter(),
                    ir.center(),
                    18.0,
                    IconKind::ChevronRight,
                    cs.on_surface_variant,
                );
            },
        );
        if r_exp.clicked() {
            let dest = PathBuf::from(std::env::var("HOME").unwrap_or_default()).join("perry-backup.json");
            match ctrl.storage.export_backup_file(&dest) {
                Ok(()) => ctrl.toast(format!("Exported backup to {}", dest.display()), false),
                Err(e) => ctrl.toast(format!("Export failed: {e}"), true),
            }
        }
        ui.add_space(dm.group_item_gap);
        let (r_imp, _) = m3_grouped_row(
            ui,
            cw,
            GroupPosition::Middle,
            Some(IconKind::Upload),
            Some((cs.secondary_container, cs.on_secondary_container)),
            "Import Backup",
            Some("Restore profiles and settings from a local JSON file"),
            true,
            cs,
            dm,
            |ui| {
                let (ir, _) = ui.allocate_exact_size(vec2(20.0, 20.0), Sense::hover());
                perry_ui::paint_icon(
                    ui.painter(),
                    ir.center(),
                    18.0,
                    IconKind::ChevronRight,
                    cs.on_surface_variant,
                );
            },
        );
        if r_imp.clicked()
            && let Some(file) = rfd::FileDialog::new().add_filter("JSON", &["json"]).pick_file()
        {
            match ctrl.storage.restore_backup_file(&file) {
                Ok(_) => ctrl.toast("Imported backup cleanly", false),
                Err(e) => ctrl.toast(format!("Import failed: {e}"), true),
            }
        }
        ui.add_space(dm.group_item_gap);
        let (r_logs, _) = m3_grouped_row(
            ui,
            cw,
            GroupPosition::Last,
            Some(IconKind::Terminal),
            Some((cs.surface_container_highest, cs.on_surface_variant)),
            "Runtime Logs",
            Some("Inspect local daemon, HID broker, and Luau module logs"),
            true,
            cs,
            dm,
            |ui| {
                let (ir, _) = ui.allocate_exact_size(vec2(20.0, 20.0), Sense::hover());
                perry_ui::paint_icon(
                    ui.painter(),
                    ir.center(),
                    18.0,
                    IconKind::ChevronRight,
                    cs.on_surface_variant,
                );
            },
        );
        if r_logs.clicked() {
            state.show_logs_dialog = true;
        }
    });
}

fn ellipsize_mono(ui: &Ui, text: &str, max_w: f32, font: FontId) -> String {
    if ui.painter().layout_no_wrap(text.to_owned(), font.clone(), egui::Color32::WHITE).size().x <= max_w {
        return text.to_string();
    }
    let chars: Vec<char> = text.chars().collect();
    let mut lo = 0usize;
    let mut hi = chars.len();
    while lo < hi {
        let mid = (lo + hi).div_ceil(2);
        let cand: String = chars[..mid].iter().chain(std::iter::once(&'…')).collect();
        if ui.painter().layout_no_wrap(cand, font.clone(), egui::Color32::WHITE).size().x <= max_w {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    chars[..lo].iter().chain(std::iter::once(&'…')).collect()
}
