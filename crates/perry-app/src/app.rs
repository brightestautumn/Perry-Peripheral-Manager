use crate::controller::{AppController, ProfilePreset};
use crate::controls_lighting::{ControlsUiState, LightingUiState, show_controls_tab, show_lighting_tab};
use crate::perf_macros_device::{
    DeviceAction, DeviceUiState, MacrosUiState, PerfAction, PerfUiState, show_device_tab,
    show_macros_tab, show_performance_tab,
};
use crate::shell_pages::{
    ModulesAction, ModulesUiState, HomeAction, SettingsUiState, UpdateCheckState,
    fetch_catalog, poll_catalog, poll_catalog_install, poll_catalog_thumbs, poll_update_check,
    show_home_page, show_modules_page, show_settings_page,
};
use egui::{Align, CornerRadius, Frame, Id, Layout, Margin, Rect, pos2, vec2};
use perry_sdk::{ConnectionStatus, DeviceTabId, DiagnosticReport, ProfileStorageKind};
use perry_ui::{
    AppTheme, ArtworkCache, ColorPalette, ColorWheelCache, IconKind, M3BadgeTone, M3ButtonSize,
    M3ButtonStyle, M3Shape, NavDestination, PerryTheme, ThemeLabels, apply_m3_theme,
    emphasized_decelerate, floating_nav_bar_width, install_fonts, m3_badge, m3_button,
    m3_connected_button_group, m3_dialog, m3_extended_fab, m3_filter_chip, m3_floating_nav_bar,
    m3_icon_button, m3_icon_button_ex, m3_snackbar, m3_switch, m3_top_app_bar,
    paint_ambient_backdrop, set_motion_enabled,
};
use std::path::PathBuf;
use std::sync::{
    Arc,
    atomic::{AtomicBool, Ordering},
};
use std::time::{Duration, Instant};

#[derive(Debug, Clone)]
pub struct AppLaunchOptions {
    pub simulate: bool,
    pub extra_modules_dirs: Vec<PathBuf>,
    pub open_module: Option<String>,
    pub pick_anchors: bool,
    pub shell_tab: Option<String>,
    pub device_tab: Option<String>,
    pub theme_override: Option<String>,
    pub palette_override: Option<String>,
    pub width: f32,
    pub height: f32,
    pub snapshot_path: Option<PathBuf>,
}

impl Default for AppLaunchOptions {
    fn default() -> Self {
        Self {
            simulate: false,
            extra_modules_dirs: Vec::new(),
            open_module: None,
            pick_anchors: false,
            shell_tab: None,
            device_tab: None,
            theme_override: None,
            palette_override: None,
            width: 1280.0,
            height: 860.0,
            snapshot_path: None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ShellTab {
    Home,
    Modules,
    Settings,
}

pub type DeviceTab = DeviceTabId;

fn tab_nav_destination(tab: DeviceTabId) -> NavDestination<'static> {
    match tab {
        DeviceTabId::Controls => NavDestination { label: ThemeLabels::TAB_CONTROLS, icon: IconKind::Crosshair },
        DeviceTabId::Audio => NavDestination { label: ThemeLabels::TAB_AUDIO, icon: IconKind::Headset },
        DeviceTabId::Display => NavDestination { label: ThemeLabels::TAB_DISPLAY, icon: IconKind::Devices },
        DeviceTabId::Lighting => NavDestination { label: ThemeLabels::TAB_LIGHTING, icon: IconKind::Palette },
        DeviceTabId::Performance => NavDestination { label: ThemeLabels::TAB_PERFORMANCE, icon: IconKind::Speed },
        DeviceTabId::Macros => NavDestination { label: ThemeLabels::TAB_MACROS, icon: IconKind::Macro },
        DeviceTabId::Device => NavDestination { label: ThemeLabels::TAB_DEVICE, icon: IconKind::Info },
    }
}

pub struct PerryApp {
    pub controller: AppController,
    pub artwork_cache: ArtworkCache,
    pub color_wheel: ColorWheelCache,
    pub start_instant: Instant,

    pub shell_tab: ShellTab,
    pub device_tab: DeviceTab,
    pub current_theme: AppTheme,
    pub current_palette: ColorPalette,
    pub compact_density: bool,
    last_applied_theme_key: (ColorPalette, AppTheme, bool, bool, bool),

    last_view_key: (bool, ShellTab, DeviceTab),
    transition_start: Option<Instant>,
    modal_anim_start: Option<Instant>,
    had_modal_open: bool,

    pub modules_ui: ModulesUiState,
    pub settings_ui: SettingsUiState,
    pub controls_ui: ControlsUiState,
    pub lighting_ui: LightingUiState,
    pub perf_ui: PerfUiState,
    pub macros_ui: MacrosUiState,
    pub device_ui: DeviceUiState,

    pub show_pair_modal: bool,
    pub show_new_profile_modal: bool,
    pub new_profile_name: String,
    pub new_profile_onboard: bool,
    pub new_profile_preset_idx: Option<usize>,
    pub disconnected_prompt_id: Option<String>,
    pub show_add_mod_modal: bool,
    pub add_mod_tab: usize,
    pub add_mod_repo_buf: String,
    pub add_mod_local_buf: String,
    pub manage_mod_id: Option<String>,
    pub confirm_uninstall_mod_id: Option<String>,
    pub diagnostics_modal: Option<DiagnosticReport>,
    pub crash_logs_expanded: bool,
    pending_focus_first_page_item: bool,

    snapshot_path: Option<PathBuf>,
    snapshot_frames_rendered: u32,
    snapshot_requested: bool,
    snapshot_done: Arc<AtomicBool>,
    pub clear_color: egui::Color32,
}

impl PerryApp {
    pub fn new(egui_ctx: &egui::Context, opts: AppLaunchOptions) -> Self {
        install_fonts(egui_ctx);
        let mut controller = AppController::new(opts.simulate, opts.extra_modules_dirs);

        let theme_str = opts
            .theme_override
            .as_deref()
            .unwrap_or(&controller.prefs.theme);
        let current_theme = AppTheme::from_str_lossy(theme_str);
        let palette_str = opts
            .palette_override
            .as_deref()
            .unwrap_or(&controller.prefs.color_palette);
        let current_palette = ColorPalette::from_str_lossy(palette_str);
        let compact_density = controller.prefs.density.eq_ignore_ascii_case("compact");
        let animations = controller.prefs.animations && opts.snapshot_path.is_none();

        let sys_dark = egui_ctx.system_theme() == Some(egui::Theme::Dark);
        let theme = PerryTheme::resolve(current_palette, current_theme, sys_dark, compact_density, animations);
        apply_m3_theme(egui_ctx, &theme.colors, theme.density.compact, theme.animations);
        set_motion_enabled(egui_ctx, theme.animations);

        let mut modules_ui = ModulesUiState::default();
        let shell_tab = match opts.shell_tab.as_deref().unwrap_or("home").to_ascii_lowercase().as_str() {
            "modules" | "mod" => ShellTab::Modules,
            "browse" => {
                modules_ui.browsing_catalog = true;
                fetch_catalog(&mut controller, &mut modules_ui);
                ShellTab::Modules
            }
            "settings" => ShellTab::Settings,
            _ => ShellTab::Home,
        };
        let device_tab = opts
            .device_tab
            .as_deref()
            .and_then(DeviceTabId::parse_lossy)
            .unwrap_or_else(|| {
                controller.active_category().standard_tabs()[0]
            });

        let mut controls_ui = ControlsUiState::default();
        controls_ui.pick_anchors = opts.pick_anchors;
        if let Some(mod_id) = opts.open_module.as_deref() {
            controller.open_module_workspace(mod_id, opts.simulate);
        }

        let macros_ui = MacrosUiState::from_controller(&controller);
        let in_device = controller.has_active_workspace();
        let repo_buf = controller.prefs.catalog_url.clone();
        crate::controller::trim_allocator_heap();

        Self {
            controller,
            artwork_cache: ArtworkCache::default(),
            color_wheel: ColorWheelCache::default(),
            start_instant: Instant::now(),
            shell_tab,
            device_tab,
            current_theme,
            current_palette,
            compact_density,
            last_applied_theme_key: (current_palette, current_theme, sys_dark, compact_density, animations),
            last_view_key: (in_device, shell_tab, device_tab),
            transition_start: None,
            modal_anim_start: None,
            had_modal_open: false,
            modules_ui,
            settings_ui: SettingsUiState::default(),
            controls_ui,
            lighting_ui: LightingUiState::default(),
            perf_ui: PerfUiState::default(),
            macros_ui,
            device_ui: DeviceUiState::default(),
            show_pair_modal: false,
            show_new_profile_modal: false,
            new_profile_name: String::new(),
            new_profile_onboard: false,
            new_profile_preset_idx: None,
            disconnected_prompt_id: None,
            show_add_mod_modal: false,
            add_mod_tab: 0,
            add_mod_repo_buf: repo_buf,
            add_mod_local_buf: String::new(),
            manage_mod_id: None,
            confirm_uninstall_mod_id: None,
            diagnostics_modal: None,
            crash_logs_expanded: false,
            pending_focus_first_page_item: false,
            snapshot_path: opts.snapshot_path,
            snapshot_frames_rendered: 0,
            snapshot_requested: false,
            snapshot_done: Arc::new(AtomicBool::new(false)),
            clear_color: theme.colors.surface,
        }
    }

    fn set_theme(&mut self, ctx: &egui::Context, theme: AppTheme) {
        self.current_theme = theme;
        let mut p = self.controller.prefs.clone();
        p.theme = theme.as_str().to_string();
        self.controller.update_preferences(p);
        let sys_dark = ctx.system_theme() == Some(egui::Theme::Dark);
        let anim = self.controller.prefs.animations && self.snapshot_path.is_none();
        let theme = PerryTheme::resolve(self.current_palette, theme, sys_dark, self.compact_density, anim);
        apply_m3_theme(ctx, &theme.colors, self.compact_density, anim);
        set_motion_enabled(ctx, anim);
        self.last_applied_theme_key = (theme.palette, theme.mode, sys_dark, self.compact_density, anim);
    }

    fn set_palette(&mut self, ctx: &egui::Context, palette: ColorPalette) {
        self.current_palette = palette;
        let mut p = self.controller.prefs.clone();
        p.color_palette = palette.as_str().to_string();
        self.controller.update_preferences(p);
        let sys_dark = ctx.system_theme() == Some(egui::Theme::Dark);
        let anim = self.controller.prefs.animations && self.snapshot_path.is_none();
        let theme = PerryTheme::resolve(palette, self.current_theme, sys_dark, self.compact_density, anim);
        apply_m3_theme(ctx, &theme.colors, self.compact_density, anim);
        set_motion_enabled(ctx, anim);
        self.last_applied_theme_key = (theme.palette, theme.mode, sys_dark, self.compact_density, anim);
    }

    fn set_density(&mut self, ctx: &egui::Context, compact: bool) {
        self.compact_density = compact;
        let mut p = self.controller.prefs.clone();
        p.density = if compact { "compact" } else { "comfortable" }.to_string();
        self.controller.update_preferences(p);
        let sys_dark = ctx.system_theme() == Some(egui::Theme::Dark);
        let anim = self.controller.prefs.animations && self.snapshot_path.is_none();
        let theme = PerryTheme::resolve(self.current_palette, self.current_theme, sys_dark, compact, anim);
        apply_m3_theme(ctx, &theme.colors, compact, anim);
        set_motion_enabled(ctx, anim);
        self.last_applied_theme_key = (self.current_palette, self.current_theme, sys_dark, compact, anim);
    }

    fn request_open_device(&mut self, device_id: &str) {
        let unified_opt = self
            .controller
            .unified_devices()
            .into_iter()
            .find(|u| {
                u.id == device_id
                    || u.endpoints
                        .iter()
                        .any(|e| e.endpoint_id == format!("luau:{device_id}"))
            });

        if let Some(u) = unified_opt {
            let luau_id = u.endpoints.iter().find_map(|e| {
                e.endpoint_id
                    .strip_prefix("luau:")
                    .map(str::to_string)
            });
            if let Some(ref mid) = luau_id {
                let cards = self.controller.module_cards();
                if let Some(card) = cards.iter().find(|c| &c.manifest.id == mid) {
                    if !card.abi_error.is_empty() {
                        self.controller.toast(card.abi_error.clone(), true);
                        return;
                    }
                    if !card.manifest.enabled {
                        self.controller.toast("Enable this module in Modules first", true);
                        return;
                    }
                    let connected =
                        matches!(card.status, ConnectionStatus::Wired | ConnectionStatus::Wireless);
                    if !connected && !self.controller.is_global_simulate() {
                        self.disconnected_prompt_id = Some(u.id.clone());
                        return;
                    }
                }
            }
            let use_sim = self.controller.is_global_simulate()
                || luau_id.as_deref().is_some_and(|mid| {
                    self.controller.module_cards().iter().any(|c| {
                        c.manifest.id == mid
                            && !matches!(c.status, ConnectionStatus::Wired | ConnectionStatus::Wireless)
                    })
                });
            if self.controller.open_unified_workspace(&u.id, use_sim) {
                self.device_tab = crate::unified_backend::initial_tab_for_unified(&u);
                self.controls_ui.popover_open = false;
                self.controls_ui.pick_anchors = false;
                self.macros_ui = MacrosUiState::from_controller(&self.controller);
            }
            return;
        }
        self.controller.toast("Device not found", true);
    }

    fn handle_snapshot(&mut self, ctx: &egui::Context) {
        if self.snapshot_path.is_none() || self.snapshot_done.load(Ordering::Acquire) {
            return;
        }
        self.snapshot_frames_rendered += 1;
        if (self.controller.is_opening_workspace()
            || self.modules_ui.catalog_loading
            || self.modules_ui.has_pending_thumbs())
            && self.snapshot_frames_rendered < 120
        {
            ctx.request_repaint_after(Duration::from_millis(25));
            return;
        }
        if self.snapshot_frames_rendered >= 4 {
            self.snapshot_requested = true;
        }
        ctx.request_repaint();
    }

    pub fn take_snapshot_target(&mut self) -> Option<PathBuf> {
        if self.snapshot_requested && !self.snapshot_done.load(Ordering::Acquire) {
            self.snapshot_requested = false;
            self.snapshot_path.clone()
        } else {
            None
        }
    }

    pub fn mark_snapshot_done(&self) {
        self.snapshot_done.store(true, Ordering::Release);
    }

    pub fn should_close(&self) -> bool {
        self.snapshot_done.load(Ordering::Acquire)
    }

    fn any_modal_open(&self) -> bool {
        self.show_pair_modal
            || self.show_new_profile_modal
            || self.disconnected_prompt_id.is_some()
            || self.show_add_mod_modal
            || self.manage_mod_id.is_some()
            || self.confirm_uninstall_mod_id.is_some()
            || self.diagnostics_modal.is_some()
            || self.settings_ui.show_logs_dialog
            || (self.controller.module_crashed && self.controller.show_crash_popup)
    }

    fn handle_escape_key(&mut self, ctx: &egui::Context) {
        if !ctx.input(|i| i.key_pressed(egui::Key::Escape)) {
            return;
        }
        let in_device = self.controller.has_active_workspace();
        if self.controls_ui.popover_open {
            self.controls_ui.popover_open = false;
        } else if let Some(s_idx) = self.perf_ui.color_popup_stage.take() {
            self.perf_ui.auto_focus_hex = false;
            self.perf_ui.pending_focus_dpi_stage = Some(s_idx);
        } else if let Some(s_idx) = self.perf_ui.editing_dpi_stage.take() {
            self.perf_ui.pending_focus_dpi_stage = Some(s_idx);
        } else if let Some(sl_id) = perry_ui::take_active_slider_edit(ctx) {
            ctx.memory_mut(|m| m.request_focus(sl_id));
        } else if self.controller.module_crashed && self.controller.show_crash_popup {
            self.controller.show_crash_popup = false;
        } else if self.show_pair_modal {
            self.show_pair_modal = false;
        } else if self.show_new_profile_modal {
            self.show_new_profile_modal = false;
        } else if self.disconnected_prompt_id.is_some() {
            self.disconnected_prompt_id = None;
        } else if self.show_add_mod_modal {
            self.show_add_mod_modal = false;
        } else if self.manage_mod_id.is_some() {
            self.manage_mod_id = None;
        } else if self.confirm_uninstall_mod_id.is_some() {
            self.confirm_uninstall_mod_id = None;
        } else if self.diagnostics_modal.is_some() {
            self.diagnostics_modal = None;
        } else if self.settings_ui.show_logs_dialog {
            self.settings_ui.show_logs_dialog = false;
        } else if !in_device && self.shell_tab == ShellTab::Modules && self.modules_ui.browsing_catalog {
            self.modules_ui.browsing_catalog = false;
        } else if in_device {
            self.controller.close_workspace();
            self.shell_tab = ShellTab::Home;
        } else if self.shell_tab != ShellTab::Home {
            self.shell_tab = ShellTab::Home;
        }
    }

    fn render_dialogs(&mut self, ctx: &egui::Context, theme: &PerryTheme, anim_t: f32) {
        let cs = &theme.colors;
        let dm = &theme.density;
        // 1. Disconnected -> Run Simulation?
        if let Some(mod_id) = self.disconnected_prompt_id.clone() {
            let mod_name = self
                .controller
                .registry
                .find_module(&mod_id)
                .map(|r| r.manifest.name.clone())
                .unwrap_or_else(|| mod_id.clone());
            let mut dismiss = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_offline"), 390.0, anim_t, cs, |ui| {
                ui.label(egui::RichText::new("Device Not Connected").font(dm.ty.headline_small()).color(cs.on_surface));
                ui.add_space(10.0);
                ui.label(
                    egui::RichText::new(format!("{mod_name} wasn't detected on USB/HID. Open this module in simulation mode instead?"))
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface_variant),
                );
                ui.add_space(22.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.spacing_mut().item_spacing.x = 8.0;
                    if m3_button(ui, "Run Simulation", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        self.disconnected_prompt_id = None;
                        if self.controller.open_unified_workspace(&mod_id, true) {
                            self.device_tab = DeviceTab::Controls;
                            self.macros_ui = MacrosUiState::from_controller(&self.controller);
                        }
                    }
                    if m3_button(ui, "Cancel", M3ButtonStyle::Text, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if dismiss || scrim {
                self.disconnected_prompt_id = None;
            }
        }

        // 2. Add Source (2-tab dialog: Repository | Local Folder)
        if self.show_add_mod_modal {
            let mut dismiss = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_add_mod"), 460.0, anim_t, cs, |ui| {
                ui.label(egui::RichText::new("Add Source").font(dm.ty.headline_small()).color(cs.on_surface));
                ui.add_space(14.0);
                if let Some(p) = m3_connected_button_group(
                    ui,
                    Id::unique("add_mod_tabs"),
                    &["Repository URL", "Local Folder"],
                    self.add_mod_tab,
                    36.0,
                    Some(ui.available_width()),
                    cs,
                    &dm.ty,
                ) {
                    self.add_mod_tab = p;
                }
                ui.add_space(16.0);
                if self.add_mod_tab == 0 {
                    ui.label(egui::RichText::new("Catalog JSON URL").font(dm.ty.label_medium()).color(cs.on_surface_variant));
                    ui.add_space(6.0);
                    Frame::NONE
                        .fill(cs.surface_container_highest)
                        .corner_radius(M3Shape::uniform(M3Shape::MEDIUM))
                        .inner_margin(Margin::symmetric(12, 8))
                        .show(ui, |ui| {
                            ui.spacing_mut().interact_size.y = 0.0;
                            ui.add_sized(
                                vec2(ui.available_width(), dm.ty.mono_small().size * 1.45),
                                egui::TextEdit::singleline(&mut self.add_mod_repo_buf)
                                    .hint_text("https://example.com/perry-catalog.json")
                                    .font(dm.ty.mono_small())
                                    .frame(Frame::NONE)
                                    .margin(Margin::ZERO)
                                    .desired_width(ui.available_width()),
                            );
                        });
                } else {
                    ui.label(egui::RichText::new("Module Directory Path").font(dm.ty.label_medium()).color(cs.on_surface_variant));
                    ui.add_space(6.0);
                    Frame::NONE
                        .fill(cs.surface_container_highest)
                        .corner_radius(M3Shape::uniform(M3Shape::MEDIUM))
                        .inner_margin(Margin::symmetric(12, 8))
                        .show(ui, |ui| {
                            ui.spacing_mut().interact_size.y = 0.0;
                            ui.horizontal(|ui| {
                                ui.spacing_mut().interact_size.y = 0.0;
                                let field_w = (ui.available_width() - 88.0).max(120.0);
                                ui.add_sized(
                                    vec2(field_w, dm.ty.mono_small().size * 1.45),
                                    egui::TextEdit::singleline(&mut self.add_mod_local_buf)
                                        .hint_text("/path/to/my-device-module")
                                        .font(dm.ty.mono_small())
                                        .frame(Frame::NONE)
                                        .margin(Margin::ZERO)
                                        .desired_width(field_w),
                                );
                                if m3_button(ui, "Pick", M3ButtonStyle::Tonal, M3ButtonSize::Xs, None, None, cs, &dm.ty).clicked() {
                                    if let Some(dir) = rfd::FileDialog::new().pick_folder() {
                                        self.add_mod_local_buf = dir.display().to_string();
                                    }
                                }
                            });
                        });
                }
                ui.add_space(22.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.spacing_mut().item_spacing.x = 8.0;
                    if self.add_mod_tab == 0 {
                        if m3_button(ui, "Save Source", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                            self.controller.set_catalog_url(&self.add_mod_repo_buf);
                            fetch_catalog(&mut self.controller, &mut self.modules_ui);
                            self.show_add_mod_modal = false;
                        }
                    } else if m3_button(ui, "Install", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        let p = PathBuf::from(self.add_mod_local_buf.trim());
                        if self.controller.install_module_from_dir(&p) {
                            self.show_add_mod_modal = false;
                        }
                    }
                    if m3_button(ui, "Cancel", M3ButtonStyle::Text, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if dismiss || scrim {
                self.show_add_mod_modal = false;
            }
        }

        // 3. Manage Installed Module dialog
        if let Some(id) = self.manage_mod_id.clone() {
            if let Some(rec) = self.controller.registry.find_module(&id).cloned() {
                let mut dismiss = false;
                let mut enabled = rec.manifest.enabled;
                let mut remove = false;
                let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_manage_mod"), 420.0, anim_t, cs, |ui| {
                    ui.label(egui::RichText::new(&rec.manifest.name).font(dm.ty.headline_small()).color(cs.on_surface));
                    ui.label(egui::RichText::new(format!("{} · v{}", rec.manifest.manufacturer, rec.manifest.version)).font(dm.ty.body_small()).color(cs.on_surface_variant));
                    ui.add_space(16.0);
                    ui.horizontal(|ui| {
                        ui.label(egui::RichText::new("Enabled").font(dm.ty.title_small()).color(cs.on_surface));
                        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                            if m3_switch(ui, &mut enabled, dm.compact, cs).changed() {
                                self.controller.set_module_enabled(&id, enabled);
                            }
                        });
                    });
                    ui.add_space(20.0);
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        ui.spacing_mut().item_spacing.x = 8.0;
                        if m3_button(ui, "Done", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                            dismiss = true;
                        }
                        if m3_button(ui, "Uninstall", M3ButtonStyle::ErrorTonal, M3ButtonSize::Sm, Some(IconKind::Delete), None, cs, &dm.ty).clicked() {
                            remove = true;
                        }
                    });
                });
                if remove {
                    self.manage_mod_id = None;
                    self.confirm_uninstall_mod_id = Some(id);
                } else if dismiss || scrim {
                    self.manage_mod_id = None;
                }
            } else {
                self.manage_mod_id = None;
            }
        }

        // 3b. Confirm Uninstall Module dialog
        if let Some(id) = self.confirm_uninstall_mod_id.clone() {
            let mod_name = self
                .controller
                .registry
                .find_module(&id)
                .map(|r| r.manifest.name.clone())
                .unwrap_or_else(|| id.clone());
            let mut dismiss = false;
            let mut confirmed = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_confirm_uninst"), 410.0, anim_t, cs, |ui| {
                ui.horizontal(|ui| {
                    let (ir, _) = ui.allocate_exact_size(vec2(38.0, 38.0), egui::Sense::hover());
                    ui.painter().rect_filled(ir, M3Shape::uniform(12.0), cs.error_container);
                    perry_ui::paint_icon(ui.painter(), ir.center(), 19.0, IconKind::Delete, cs.on_error_container);
                    ui.add_space(10.0);
                    ui.label(
                        egui::RichText::new(format!("Uninstall {mod_name}?"))
                            .font(dm.ty.headline_small())
                            .color(cs.on_surface),
                    );
                });
                ui.add_space(12.0);
                ui.label(
                    egui::RichText::new(format!(
                        "This removes the {mod_name} Luau module from ~/.local/share/perry/modules. You can reinstall it later from Modules."
                    ))
                    .font(dm.ty.body_medium())
                    .color(cs.on_surface_variant),
                );
                ui.add_space(22.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.spacing_mut().item_spacing.x = 8.0;
                    if m3_button(
                        ui,
                        ThemeLabels::ACT_UNINSTALL,
                        M3ButtonStyle::Error,
                        M3ButtonSize::Sm,
                        Some(IconKind::Delete),
                        None,
                        cs,
                        &dm.ty,
                    )
                    .clicked()
                    {
                        confirmed = true;
                    }
                    if m3_button(ui, ThemeLabels::ACT_CANCEL, M3ButtonStyle::Text, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if confirmed {
                self.controller.uninstall_module(&id);
                self.confirm_uninstall_mod_id = None;
            } else if dismiss || scrim || ctx.input(|i| i.key_pressed(egui::Key::Escape)) {
                self.confirm_uninstall_mod_id = None;
            }
        }

        // 4. New Profile dialog (with quick presets)
        if self.show_new_profile_modal {
            let mut dismiss = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_new_prof"), 460.0, anim_t, cs, |ui| {
                ui.label(egui::RichText::new("New Profile").font(dm.ty.headline_small()).color(cs.on_surface));
                ui.add_space(12.0);
                ui.label(egui::RichText::new("Preset").font(dm.ty.label_medium()).color(cs.on_surface_variant));
                ui.add_space(6.0);
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().item_spacing = vec2(6.0, 6.0);
                    if m3_filter_chip(ui, "Current", self.new_profile_preset_idx.is_none(), None, cs, &dm.ty).clicked() {
                        self.new_profile_preset_idx = None;
                    }
                    for (pi, preset) in ProfilePreset::ALL.iter().enumerate() {
                        let sel = self.new_profile_preset_idx == Some(pi);
                        if m3_filter_chip(ui, preset.label, sel, None, cs, &dm.ty).clicked() {
                            self.new_profile_preset_idx = Some(pi);
                            if self.new_profile_name.trim().is_empty()
                                || ProfilePreset::ALL.iter().any(|p| p.suggested_name == self.new_profile_name.trim())
                            {
                                self.new_profile_name = preset.suggested_name.to_string();
                            }
                        }
                    }
                });
                ui.add_space(14.0);
                ui.label(egui::RichText::new("Name").font(dm.ty.label_medium()).color(cs.on_surface_variant));
                ui.add_space(6.0);
                Frame::NONE
                    .fill(cs.surface_container_highest)
                    .corner_radius(M3Shape::uniform(M3Shape::MEDIUM))
                    .inner_margin(Margin::symmetric(12, 8))
                    .show(ui, |ui| {
                        ui.spacing_mut().interact_size.y = 0.0;
                        ui.add_sized(
                            vec2(ui.available_width(), dm.ty.body_large().size * 1.4),
                            egui::TextEdit::singleline(&mut self.new_profile_name)
                                .hint_text("e.g. FPS Low Sens")
                                .font(dm.ty.body_large())
                                .frame(Frame::NONE)
                                .margin(Margin::ZERO)
                                .desired_width(ui.available_width()),
                        );
                    });
                ui.add_space(12.0);
                let idx = if self.new_profile_onboard { 1 } else { 0 };
                if let Some(p) = m3_connected_button_group(ui, Id::unique("new_prof_kind"), &["Host", "Onboard"], idx, 34.0, Some(ui.available_width()), cs, &dm.ty) {
                    self.new_profile_onboard = p == 1;
                }
                ui.add_space(20.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.spacing_mut().item_spacing.x = 8.0;
                    if m3_button(ui, "Create", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        let preset = self.new_profile_preset_idx.and_then(|i| ProfilePreset::ALL.get(i));
                        let nm = if self.new_profile_name.trim().is_empty() {
                            preset
                                .map(|p| p.suggested_name.to_string())
                                .unwrap_or_else(|| format!("Profile {}", self.controller.active_data.profiles.len() + 1))
                        } else {
                            self.new_profile_name.trim().to_string()
                        };
                        let kind = if self.new_profile_onboard { ProfileStorageKind::OnboardFirmware } else { ProfileStorageKind::HostSide };
                        self.controller.create_profile_with_preset(&nm, kind, preset);
                        self.new_profile_name.clear();
                        self.new_profile_preset_idx = None;
                        self.show_new_profile_modal = false;
                    }
                    if m3_button(ui, "Cancel", M3ButtonStyle::Text, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if dismiss || scrim {
                self.show_new_profile_modal = false;
            }
        }

        // 5. Pair Device guide dialog
        if self.show_pair_modal {
            let mut dismiss = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_pair"), 420.0, anim_t, cs, |ui| {
                ui.label(egui::RichText::new("Connect a Peripheral").font(dm.ty.headline_small()).color(cs.on_surface));
                ui.add_space(10.0);
                ui.label(
                    egui::RichText::new("Plug in a supported USB or 2.4 GHz dongle device. If permissions are missing, sync udev rules from Modules or Settings.")
                        .font(dm.ty.body_medium())
                        .color(cs.on_surface_variant),
                );
                ui.add_space(20.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    ui.spacing_mut().item_spacing.x = 8.0;
                    if m3_button(ui, "Rescan", M3ButtonStyle::Filled, M3ButtonSize::Sm, Some(IconKind::Sync), None, cs, &dm.ty).clicked() {
                        self.controller.rescan_modules_and_devices();
                        self.controller.toast("Rescanned HID devices", false);
                        dismiss = true;
                    }
                    if m3_button(ui, "Close", M3ButtonStyle::Text, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if dismiss || scrim {
                self.show_pair_modal = false;
            }
        }

        // 6. Diagnostics Report dialog
        if let Some(rep) = self.diagnostics_modal.clone() {
            let mut dismiss = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_diag"), 480.0, anim_t, cs, |ui| {
                ui.horizontal(|ui| {
                    ui.label(egui::RichText::new("Diagnostics").font(dm.ty.headline_small()).color(cs.on_surface));
                    ui.add_space(8.0);
                    m3_badge(ui, if rep.ok { "OK" } else { "Check" }, if rep.ok { M3BadgeTone::Success } else { M3BadgeTone::Error }, cs, &dm.ty);
                });
                ui.add_space(10.0);
                ui.label(egui::RichText::new(&rep.summary).font(dm.ty.body_medium()).color(cs.on_surface_variant));
                if !rep.packet_log.is_empty() {
                    ui.add_space(10.0);
                    Frame::NONE
                        .fill(cs.surface_container_lowest)
                        .corner_radius(M3Shape::uniform(12.0))
                        .inner_margin(Margin::same(12))
                        .show(ui, |ui| {
                            egui::ScrollArea::vertical().max_height(180.0).show(ui, |ui| {
                                ui.label(egui::RichText::new(&rep.packet_log).font(dm.ty.mono_small()).color(cs.on_surface));
                            });
                        });
                }
                ui.add_space(18.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if m3_button(ui, "Close", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if dismiss || scrim {
                self.diagnostics_modal = None;
            }
        }

        // 7. Runtime Logs dialog
        if self.settings_ui.show_logs_dialog {
            let mut dismiss = false;
            let entries = perry_sdk::LogStore::global().entries();
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_logs"), 580.0, anim_t, cs, |ui| {
                ui.label(egui::RichText::new("Runtime Logs").font(dm.ty.headline_small()).color(cs.on_surface));
                ui.add_space(12.0);
                Frame::NONE
                    .fill(cs.surface_container_lowest)
                    .corner_radius(M3Shape::uniform(16.0))
                    .inner_margin(Margin::same(14))
                    .show(ui, |ui| {
                        egui::ScrollArea::vertical().max_height(300.0).auto_shrink([false, false]).show(ui, |ui| {
                            for e in entries.iter().rev().take(80) {
                                ui.label(
                                    egui::RichText::new(format!("[{}] {}: {}", e.level.tag(), e.scope, e.message))
                                        .font(dm.ty.mono_small())
                                        .color(cs.on_surface_variant),
                                );
                            }
                        });
                    });
                ui.add_space(16.0);
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    if m3_button(ui, "Close", M3ButtonStyle::Filled, M3ButtonSize::Sm, None, None, cs, &dm.ty).clicked() {
                        dismiss = true;
                    }
                });
            });
            if dismiss || scrim {
                self.settings_ui.show_logs_dialog = false;
            }
        }

        // 8. Isolated Module Crash popup (close button + reason + expandable crash-only log + Restart & Copy Logs)
        if self.controller.module_crashed && self.controller.show_crash_popup {
            let reason = self
                .controller
                .module_error
                .clone()
                .unwrap_or_else(|| "The module subprocess stopped unexpectedly.".into());
            let crash_lines = self.controller.module_crash_logs.clone();
            let mut dismiss = false;
            let mut do_restart = false;
            let mut do_copy = false;
            let (scrim, ()) = m3_dialog(ctx, Id::unique("dlg_module_crash"), 500.0, anim_t, cs, |ui| {
                ui.horizontal(|ui| {
                    m3_badge(ui, "Module Crashed", M3BadgeTone::Error, cs, &dm.ty);
                    ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                        if m3_icon_button(ui, IconKind::Close, "Close crash popup", M3ButtonStyle::Tonal, 32.0, false, cs).clicked() {
                            dismiss = true;
                        }
                    });
                });
                ui.add_space(10.0);
                ui.label(
                    egui::RichText::new("The module subprocess crashed and was isolated so Perry stayed safe.")
                        .font(dm.ty.title_small())
                        .color(cs.on_surface),
                );
                ui.add_space(8.0);
                Frame::NONE
                    .fill(cs.error_container)
                    .corner_radius(M3Shape::uniform(M3Shape::MEDIUM))
                    .inner_margin(Margin::symmetric(12, 8))
                    .show(ui, |ui| {
                        ui.set_width(ui.available_width());
                        ui.label(
                            egui::RichText::new(&reason)
                                .font(dm.ty.mono_small())
                                .color(cs.on_error_container),
                        );
                    });
                ui.add_space(10.0);
                let exp_icon = if self.crash_logs_expanded {
                    IconKind::ChevronDown
                } else {
                    IconKind::ChevronRight
                };
                let exp_lbl = if self.crash_logs_expanded {
                    "Hide crash log"
                } else {
                    "Show crash log"
                };
                if m3_button(ui, exp_lbl, M3ButtonStyle::Text, M3ButtonSize::Xs, Some(exp_icon), None, cs, &dm.ty).clicked() {
                    self.crash_logs_expanded = !self.crash_logs_expanded;
                }
                if self.crash_logs_expanded {
                    ui.add_space(6.0);
                    Frame::NONE
                        .fill(cs.surface_container_lowest)
                        .corner_radius(M3Shape::uniform(12.0))
                        .inner_margin(Margin::same(10))
                        .show(ui, |ui| {
                            egui::ScrollArea::vertical().max_height(150.0).auto_shrink([false, true]).show(ui, |ui| {
                                for line in &crash_lines {
                                    ui.label(
                                        egui::RichText::new(line)
                                            .font(dm.ty.mono_small())
                                            .color(cs.on_surface_variant),
                                    );
                                }
                            });
                        });
                }
                ui.add_space(18.0);
                ui.horizontal(|ui| {
                    ui.spacing_mut().item_spacing.x = 10.0;
                    if m3_button(
                        ui,
                        "Restart Module",
                        M3ButtonStyle::Filled,
                        M3ButtonSize::Sm,
                        Some(IconKind::Restart),
                        None,
                        cs,
                        &dm.ty,
                    )
                    .clicked()
                    {
                        do_restart = true;
                    }
                    if m3_button(
                        ui,
                        "Copy Logs",
                        M3ButtonStyle::Tonal,
                        M3ButtonSize::Sm,
                        Some(IconKind::Copy),
                        None,
                        cs,
                        &dm.ty,
                    )
                    .clicked()
                    {
                        do_copy = true;
                    }
                });
            });
            if do_copy {
                ctx.copy_text(self.controller.crash_log_text());
                self.controller.toast("Copied crash logs", false);
            }
            if do_restart {
                self.controller.reload_active_workspace();
                self.crash_logs_expanded = false;
            } else if dismiss || scrim {
                self.controller.show_crash_popup = false;
            }
        }
    }
}

impl PerryApp {
    pub fn raw_input_hook(&mut self, ctx: &egui::Context, raw_input: &mut egui::RawInput) {
        // Track :focus-visible mode strictly: true on keyboard navigation, false on pointer click.
        let mut saw_pointer_press = false;
        let mut saw_nav_key = false;
        for ev in &raw_input.events {
            match ev {
                egui::Event::PointerButton { pressed: true, .. } => saw_pointer_press = true,
                egui::Event::Key {
                    key,
                    pressed: true,
                    ..
                } if matches!(
                    key,
                    egui::Key::ArrowUp
                        | egui::Key::ArrowDown
                        | egui::Key::ArrowLeft
                        | egui::Key::ArrowRight
                        | egui::Key::Tab
                        | egui::Key::Enter
                        | egui::Key::Space
                ) => {
                    saw_nav_key = true;
                }
                _ => {}
            }
        }
        if saw_pointer_press {
            perry_ui::set_kb_focus_visible(ctx, false);
        } else if saw_nav_key {
            perry_ui::set_kb_focus_visible(ctx, true);
        }

        if self.any_modal_open() || self.perf_ui.color_popup_stage.is_some() || ctx.text_edit_focused() {
            return;
        }
        // Intercept Tab/Shift+Tab before egui's focus manager runs so Tab ONLY switches pages/tabs.
        let mut page_delta: isize = 0;
        let mut focus_first_from_arrow = false;
        let nothing_focused = ctx.memory(|m| m.focused().is_none());
        let editing_slider =
            self.perf_ui.editing_dpi_stage.is_some() || perry_ui::has_active_slider_edit(ctx);
        raw_input.events.retain(|ev| {
            if let egui::Event::Key {
                key,
                pressed: true,
                modifiers,
                ..
            } = ev
            {
                if *key == egui::Key::Tab && !modifiers.ctrl && !modifiers.alt && !modifiers.mac_cmd {
                    page_delta += if modifiers.shift { -1 } else { 1 };
                    return false;
                }
                if nothing_focused
                    && !editing_slider
                    && !modifiers.any()
                    && matches!(
                        key,
                        egui::Key::ArrowUp
                            | egui::Key::ArrowDown
                            | egui::Key::ArrowLeft
                            | egui::Key::ArrowRight
                    )
                {
                    focus_first_from_arrow = true;
                    return false;
                }
            }
            true
        });
        if page_delta != 0 {
            let in_device = self.controller.has_active_workspace();
            if in_device {
                let tabs = self.controller.active_category().standard_tabs();
                if !tabs.is_empty() {
                    let cur = tabs.iter().position(|&t| t == self.device_tab).unwrap_or(0) as isize;
                    let next = (cur + page_delta).rem_euclid(tabs.len() as isize) as usize;
                    self.device_tab = tabs[next];
                    self.controls_ui.popover_open = false;
                }
            } else {
                let shell = [ShellTab::Home, ShellTab::Modules, ShellTab::Settings];
                let cur = shell.iter().position(|&t| t == self.shell_tab).unwrap_or(0) as isize;
                let next = (cur + page_delta).rem_euclid(shell.len() as isize) as usize;
                self.shell_tab = shell[next];
            }
            self.perf_ui.editing_dpi_stage = None;
            self.perf_ui.color_popup_stage = None;
            self.perf_ui.auto_focus_hex = false;
            self.pending_focus_first_page_item = false;
            perry_ui::set_active_slider_edit(ctx, None);
            perry_ui::clear_last_scrolled_focus(ctx);
            ctx.memory_mut(|m| {
                if let Some(id) = m.focused() {
                    m.surrender_focus(id);
                }
            });
        } else if focus_first_from_arrow {
            self.pending_focus_first_page_item = true;
        }
    }

    pub fn ui(&mut self, ui: &mut egui::Ui) {
        let ctx = ui.ctx().clone();
        if self.controller.tick() {
            ctx.request_repaint();
        }
        if poll_catalog(&mut self.modules_ui) || self.modules_ui.catalog_loading {
            ctx.request_repaint_after(Duration::from_millis(40));
        }
        if poll_catalog_install(&mut self.controller, &mut self.modules_ui)
            || self.modules_ui.installing_id.is_some()
            || self.modules_ui.installing_service.is_some()
            || self.modules_ui.uninstalling_service.is_some()
        {
            ctx.request_repaint_after(Duration::from_millis(50));
        }
        if poll_catalog_thumbs(&mut self.modules_ui) {
            ctx.request_repaint_after(Duration::from_millis(60));
        }
        if poll_update_check(&mut self.settings_ui)
            || matches!(self.settings_ui.update_state, UpdateCheckState::Checking)
        {
            ctx.request_repaint_after(Duration::from_millis(60));
        }
        if let Some(rep) = self.controller.take_completed_diagnostics() {
            self.device_ui.last_report = Some(rep.clone());
            self.diagnostics_modal = Some(rep);
        }
        if let Some(delay) = self.controller.pending_repaint_delay() {
            ctx.request_repaint_after(delay);
        }

        self.handle_escape_key(&ctx);

        let sys_dark = ctx.system_theme() == Some(egui::Theme::Dark);
        let anim_on = self.controller.prefs.animations && self.snapshot_path.is_none();
        let theme = PerryTheme::resolve(self.current_palette, self.current_theme, sys_dark, self.compact_density, anim_on);
        let cs = theme.colors;
        self.clear_color = cs.surface;
        let dm = theme.density;
        set_motion_enabled(&ctx, anim_on);

        let key = (self.current_palette, self.current_theme, sys_dark, self.compact_density, anim_on);
        if key != self.last_applied_theme_key {
            apply_m3_theme(&ctx, &cs, self.compact_density, anim_on);
            self.last_applied_theme_key = key;
        }

        let in_device = self.controller.has_active_workspace();
        let cur_view = (in_device, self.shell_tab, self.device_tab);
        if cur_view != self.last_view_key {
            self.last_view_key = cur_view;
            self.transition_start = Some(Instant::now());
        }

        let modal_open = self.any_modal_open();
        if modal_open && !self.had_modal_open {
            self.modal_anim_start = Some(Instant::now());
        }
        self.had_modal_open = modal_open;
        let modal_t = if !anim_on {
            1.0
        } else {
            self.modal_anim_start
                .map(|t| {
                    let p = (t.elapsed().as_secs_f32() / 0.22).clamp(0.0, 1.0);
                    if p < 1.0 { ctx.request_repaint(); }
                    emphasized_decelerate(p)
                })
                .unwrap_or(1.0)
        };

        let page_t = if !anim_on {
            1.0
        } else {
            self.transition_start
                .map(|t| {
                    let p = (t.elapsed().as_secs_f32() / 0.24).clamp(0.0, 1.0);
                    if p < 1.0 { ctx.request_repaint(); }
                    emphasized_decelerate(p)
                })
                .unwrap_or(1.0)
        };

        let mut pending_theme: Option<AppTheme> = None;
        let mut pending_palette: Option<ColorPalette> = None;
        let mut pending_density: Option<bool> = None;
        let mut pending_home_action: Option<HomeAction> = None;
        let mut pending_mod_action: Option<ModulesAction> = None;
        let mut pending_perf_action: Option<PerfAction> = None;
        let mut pending_dev_action: Option<DeviceAction> = None;

        // Seamless full-viewport ambient chromatic wash (Perry Teal + Perry Orange + Fedora whisper).
        paint_ambient_backdrop(
            &ctx.layer_painter(egui::LayerId::background()),
            ctx.content_rect(),
            &cs,
        );

        // TOP APP BAR (clean Metrolist M3E header — zero clutter!)
        let mut close_dev = false;
        let top_name = self
            .controller
            .active_manifest()
            .map(|m| m.name.clone())
            .unwrap_or_else(|| "Device".into());
        let top_badge = if in_device {
            let conn = self.controller.active_connection();
            let hz_opt = self
                .controller
                .active_state()
                .get("polling_rate")
                .and_then(serde_json::Value::as_i64);
            let sim = conn.status == ConnectionStatus::Simulated || self.controller.is_global_simulate();
            let txt = match (sim, conn.battery_percent, hz_opt) {
                (true, _, Some(hz)) => format!("Sim · {hz} Hz"),
                (true, _, None) => ThemeLabels::STATUS_SIMULATION.to_string(),
                (false, Some(bp), Some(hz)) => format!("{bp}% · {hz} Hz"),
                (false, Some(bp), None) => format!("{bp}%"),
                (false, None, Some(hz)) => format!("{hz} Hz"),
                (false, None, None) => "Connected".to_string(),
            };
            (txt, if sim { M3BadgeTone::Secondary } else { M3BadgeTone::Success })
        } else {
            let cards = self.controller.module_cards();
            let (txt, tone) = match self.shell_tab {
                ShellTab::Home => {
                    if self.controller.is_global_simulate() {
                        (ThemeLabels::STATUS_SIMULATION.to_string(), M3BadgeTone::Secondary)
                    } else {
                        let on = cards
                            .iter()
                            .filter(|c| matches!(c.status, ConnectionStatus::Wired | ConnectionStatus::Wireless))
                            .count();
                        let label = if on == 1 { "1 Online".into() } else { format!("{on} Online") };
                        let tone = if on > 0 { M3BadgeTone::Success } else { M3BadgeTone::Neutral };
                        (label, tone)
                    }
                }
                ShellTab::Modules => {
                    let label = if cards.len() == 1 { "1 Module".into() } else { format!("{} Modules", cards.len()) };
                    (label, M3BadgeTone::Primary)
                }
                ShellTab::Settings => (format!("v{}", perry_sdk::APP_VERSION), M3BadgeTone::Tertiary),
            };
            (txt, tone)
        };
        egui::Panel::top("m3_top_bar")
            .exact_size(dm.top_bar_h + 6.0)
            .frame(Frame::NONE.fill(egui::Color32::TRANSPARENT).inner_margin(Margin::symmetric(dm.page_pad as i8, 6)))
            .show(ui, |ui| {
                let w = ui.available_width();
                m3_top_app_bar(
                    ui,
                    w,
                    &cs,
                    &dm,
                    |ui| {
                        ui.spacing_mut().item_spacing.x = 12.0;
                        if in_device {
                            if m3_icon_button_ex(ui, IconKind::ArrowBack, "Back to Devices", M3ButtonStyle::Tonal, 38.0, false, false, &cs).clicked() {
                                close_dev = true;
                            }
                            ui.label(egui::RichText::new(&top_name).font(dm.ty.title_large()).color(cs.on_surface));
                        }
                    },
                    |ui| {
                        ui.spacing_mut().item_spacing.x = 8.0;
                        m3_badge(ui, &top_badge.0, top_badge.1, &cs, &dm.ty);
                        if in_device
                            && m3_icon_button_ex(
                                ui,
                                IconKind::Restart,
                                "Restart module",
                                M3ButtonStyle::Tonal,
                                36.0,
                                false,
                                false,
                                &cs,
                            )
                            .clicked()
                        {
                            self.controller.reload_active_workspace();
                        }
                    },
                );
            });
        if close_dev {
            self.controller.close_workspace();
            self.controls_ui.popover_open = false;
        }

        // MAIN CONTENT CANVAS
        egui::CentralPanel::default()
            .frame(Frame::NONE.fill(egui::Color32::TRANSPARENT))
            .show(ui, |ui| {
                perry_ui::begin_page_focus_scope(&ctx);
                if page_t < 0.99 {
                    ui.set_opacity(0.65 + 0.35 * page_t);
                }
                if in_device {
                    // Ensure active tab belongs to this device category's canonical tab list.
                    let tabs = self.controller.active_category().standard_tabs();
                    if !tabs.contains(&self.device_tab) {
                        self.device_tab = tabs[0];
                    }

                    // Non-blocking crash isolation banner or async opening state.
                    if self.controller.is_opening_workspace() {
                        crate::shell_pages::show_centered_scroll(ui, 560.0, &dm, |ui, cw| {
                            perry_ui::m3_card(ui, cw, 124.0, perry_ui::M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, &cs, |ui| {
                                ui.vertical_centered(|ui| {
                                    ui.add_space(18.0);
                                    ui.label(egui::RichText::new("Starting isolated module…").font(dm.ty.title_medium()).color(cs.on_surface));
                                    ui.add_space(6.0);
                                    ui.label(egui::RichText::new("Perry remains responsive while the sandboxed Luau worker initializes.").font(dm.ty.body_small()).color(cs.on_surface_variant));
                                });
                            });
                        });
                    } else if let Some(err_msg) = self.controller.module_error.clone().filter(|_| self.controller.module_crashed) {
                        let mut do_reload = false;
                        let mut do_close = false;
                        let mut show_popup = false;
                        crate::shell_pages::show_centered_scroll(ui, 720.0, &dm, |ui, cw| {
                            perry_ui::m3_card(ui, cw, 180.0, perry_ui::M3CardStyle::FilledLow, dm.group_outer_radius, dm.card_pad, &cs, |ui| {
                                ui.horizontal(|ui| {
                                    m3_badge(ui, "Module Crashed & Isolated", M3BadgeTone::Error, &cs, &dm.ty);
                                });
                                ui.add_space(10.0);
                                ui.label(egui::RichText::new("The module subprocess stopped unexpectedly. Perry stayed safe and responsive.").font(dm.ty.title_small()).color(cs.on_surface));
                                ui.add_space(6.0);
                                ui.label(egui::RichText::new(&err_msg).font(dm.ty.mono_small()).color(cs.error));
                                ui.add_space(14.0);
                                ui.horizontal(|ui| {
                                    ui.spacing_mut().item_spacing.x = 10.0;
                                    if m3_button(ui, "Restart Module", M3ButtonStyle::Filled, M3ButtonSize::Sm, Some(IconKind::Restart), None, &cs, &dm.ty).clicked() {
                                        do_reload = true;
                                    }
                                    if m3_button(ui, "Crash Details", M3ButtonStyle::Tonal, M3ButtonSize::Sm, Some(IconKind::Warning), None, &cs, &dm.ty).clicked() {
                                        show_popup = true;
                                    }
                                    if m3_button(ui, "Back to Devices", M3ButtonStyle::Text, M3ButtonSize::Sm, Some(IconKind::ArrowBack), None, &cs, &dm.ty).clicked() {
                                        do_close = true;
                                    }
                                });
                            });
                        });
                        if do_reload {
                            self.controller.reload_active_workspace();
                        } else if show_popup {
                            self.controller.show_crash_popup = true;
                        } else if do_close {
                            self.controller.close_workspace();
                            self.controls_ui.popover_open = false;
                        }
                    } else {
                        match self.device_tab {
                            DeviceTabId::Controls => show_controls_tab(ui, &mut self.controller, &mut self.artwork_cache, &mut self.controls_ui, &cs, &dm),
                            DeviceTabId::Lighting => {
                                let elapsed = self.start_instant.elapsed().as_secs_f32();
                                show_lighting_tab(ui, &mut self.controller, &mut self.color_wheel, &mut self.lighting_ui, elapsed, anim_on, &cs, &dm);
                                if anim_on {
                                    ctx.request_repaint_after(Duration::from_millis(50));
                                }
                            }
                            DeviceTabId::Performance | DeviceTabId::Audio | DeviceTabId::Display => {
                                pending_perf_action = show_performance_tab(ui, &mut self.controller, &mut self.color_wheel, &mut self.perf_ui, &cs, &dm);
                            }
                            DeviceTabId::Macros => show_macros_tab(ui, &mut self.controller, &mut self.macros_ui, &cs, &dm),
                            DeviceTabId::Device => {
                                pending_dev_action = show_device_tab(ui, &mut self.controller, &mut self.device_ui, &cs, &dm);
                            }
                        }
                    }
                } else {
                    match self.shell_tab {
                        ShellTab::Home => {
                            pending_home_action = show_home_page(ui, &mut self.controller, &mut self.artwork_cache, &cs, &dm);
                        }
                        ShellTab::Modules => {
                            pending_mod_action = show_modules_page(ui, &mut self.controller, &mut self.artwork_cache, &mut self.modules_ui, &cs, &dm);
                        }
                        ShellTab::Settings => {
                            show_settings_page(
                                ui,
                                &mut self.controller,
                                self.current_palette,
                                self.current_theme,
                                self.compact_density,
                                &mut self.settings_ui,
                                &cs,
                                &dm,
                                &mut pending_palette,
                                &mut pending_theme,
                                &mut pending_density,
                            );
                        }
                    }
                }
                let first_page_item = perry_ui::end_page_focus_scope(&ctx);
                if self.pending_focus_first_page_item {
                    self.pending_focus_first_page_item = false;
                    if let Some(first_id) = first_page_item {
                        ctx.memory_mut(|m| m.request_focus(first_id));
                        ctx.request_repaint();
                    }
                }
            });

        // FLOATING NAVIGATION PILL TOOLBAR (+ paired Expressive Extended FAB "Apply" in device view!)
        let screen = ctx.content_rect();
        let bottom_y = screen.bottom() - dm.float_nav_bottom_margin;
        egui::Area::new(Id::unique("m3_floating_nav"))
            .order(egui::Order::Middle)
            .fixed_pos(screen.min)
            .show(&ctx, |ui| {
                ui.set_clip_rect(screen);
                if in_device {
                    let tabs = self.controller.active_category().standard_tabs();
                    let nav_items: Vec<NavDestination<'static>> =
                        tabs.iter().copied().map(tab_nav_destination).collect();
                    let sel = tabs.iter().position(|&t| t == self.device_tab).unwrap_or(0);
                    let nav_w = floating_nav_bar_width(ui.painter(), &nav_items, &cs, &dm);
                    let fab_w = if dm.compact { 104.0 } else { 122.0 };
                    let fab_rect = Rect::from_min_size(
                        pos2(screen.right() - dm.page_pad - fab_w, bottom_y - dm.float_nav_h),
                        vec2(fab_w, dm.float_nav_h),
                    );
                    let max_nav_cx = (fab_rect.left() - 12.0 - nav_w * 0.5).max(screen.left() + dm.page_pad + nav_w * 0.5);
                    let nav_cx = screen.center().x.min(max_nav_cx);
                    if let Some(p) = m3_floating_nav_bar(ui, Id::unique("dev_nav"), &nav_items, sel, nav_cx, bottom_y, &cs, &dm) {
                        self.device_tab = tabs[p.min(tabs.len() - 1)];
                        self.controls_ui.popover_open = false;
                    }
                    let on_lighting = self.device_tab == DeviceTabId::Lighting;
                    let dirty = self.controller.dirty;
                    let busy = self.controller.worker_busy();
                    let fab_enabled = dirty && !on_lighting && !self.controller.module_crashed && !busy;
                    let fab_label = if busy {
                        "Syncing…"
                    } else if dirty && !on_lighting {
                        ThemeLabels::STATUS_APPLY
                    } else {
                        ThemeLabels::STATUS_APPLIED
                    };
                    let fab_icon = if dirty && !on_lighting {
                        IconKind::Check
                    } else {
                        IconKind::CheckCircle
                    };
                    let fab_resp = m3_extended_fab(
                        ui,
                        fab_rect,
                        fab_label,
                        fab_icon,
                        fab_enabled,
                        fab_enabled,
                        &cs,
                        &dm.ty,
                    );
                    if on_lighting {
                        fab_resp.on_hover_text("Lighting changes apply instantly");
                    } else if !dirty {
                        fab_resp.on_hover_text("All changes applied");
                    } else if fab_resp.clicked() {
                        self.controller.apply_active_profile();
                    }
                } else {
                    let nav_items = [
                        NavDestination { label: ThemeLabels::NAV_DEVICES, icon: IconKind::Devices },
                        NavDestination { label: ThemeLabels::NAV_MODULES, icon: IconKind::Module },
                        NavDestination { label: ThemeLabels::NAV_SETTINGS, icon: IconKind::Settings },
                    ];
                    let sel = match self.shell_tab {
                        ShellTab::Home => 0,
                        ShellTab::Modules => 1,
                        ShellTab::Settings => 2,
                    };
                    if let Some(p) = m3_floating_nav_bar(ui, Id::unique("shell_nav"), &nav_items, sel, screen.center().x, bottom_y, &cs, &dm) {
                        self.shell_tab = match p {
                            0 => ShellTab::Home,
                            1 => ShellTab::Modules,
                            _ => ShellTab::Settings,
                        };
                    }
                }
            });

        // Handle deferred actions
        if let Some(p) = pending_palette {
            self.set_palette(&ctx, p);
        }
        if let Some(t) = pending_theme {
            self.set_theme(&ctx, t);
        }
        if let Some(d) = pending_density {
            self.set_density(&ctx, d);
        }
        if let Some(act) = pending_home_action {
            match act {
                HomeAction::OpenDevice(id) => self.request_open_device(&id),
                HomeAction::OpenPair => self.show_pair_modal = true,
                HomeAction::GoModules => self.shell_tab = ShellTab::Modules,
            }
        }
        if let Some(act) = pending_mod_action {
            match act {
                ModulesAction::OpenAddModal => {
                    self.add_mod_repo_buf = self.controller.prefs.catalog_url.clone();
                    self.show_add_mod_modal = true;
                }
                ModulesAction::ManageModule(id) => self.manage_mod_id = Some(id),
                ModulesAction::ConfirmUninstall(id) => self.confirm_uninstall_mod_id = Some(id),
            }
        }
        if let Some(PerfAction::OpenNewProfile) = pending_perf_action {
            self.show_new_profile_modal = true;
        }
        if let Some(DeviceAction::ConfirmUninstall(id)) = pending_dev_action {
            self.confirm_uninstall_mod_id = Some(id);
        }

        // Modal dialogs
        self.render_dialogs(&ctx, &theme, modal_t);

        // Floating Snackbar above nav pill
        if let Some((msg, is_err, ts)) = &self.controller.last_toast {
            let age = ts.elapsed().as_secs_f32();
            if age < 3.6 {
                let a = if age < 0.18 {
                    age / 0.18
                } else if age > 3.1 {
                    (3.6 - age) / 0.5
                } else {
                    1.0
                };
                m3_snackbar(&ctx, msg, *is_err, dm.float_nav_h + dm.float_nav_bottom_margin + 14.0, a, &cs, &dm.ty);
                ctx.request_repaint_after(Duration::from_millis(32));
            }
        }

        let _ = CornerRadius::ZERO;
        self.handle_snapshot(&ctx);
    }
}
