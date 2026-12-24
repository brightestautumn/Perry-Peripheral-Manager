use crate::color::{AppTheme, ColorPalette, ColorScheme};
use crate::tokens::M3Density;

/// Centralized reusable UI labels for Perry so every screen, navigation bar,
/// section header, badge, and action shares one consistent vocabulary.
pub struct ThemeLabels;

impl ThemeLabels {
    // Brand
    pub const APP_NAME: &'static str = "Perry";
    pub const PLATFORM_LABEL: &'static str = "Wayland/X11";

    // Top-level Shell Navigation
    pub const NAV_DEVICES: &'static str = "Devices";
    pub const NAV_MODULES: &'static str = "Modules";
    pub const NAV_SETTINGS: &'static str = "Settings";

    // Device Workspace Navigation (standardized per DeviceCategory)
    pub const TAB_CONTROLS: &'static str = "Controls";
    pub const TAB_AUDIO: &'static str = "Audio";
    pub const TAB_DISPLAY: &'static str = "Display";
    pub const TAB_LIGHTING: &'static str = "Lighting";
    pub const TAB_PERFORMANCE: &'static str = "Perf";
    pub const TAB_MACROS: &'static str = "Macros";
    pub const TAB_DEVICE: &'static str = "Device";

    // Theme Modes
    pub const THEME_LIGHT: &'static str = "Light";
    pub const THEME_DARK: &'static str = "Dark";
    pub const THEME_AMOLED: &'static str = "AMOLED";
    pub const THEME_SYSTEM: &'static str = "System";

    // Color Palettes
    pub const LABEL_COLOR_THEME: &'static str = "Color Theme";
    pub const LABEL_THEME_TYPE: &'static str = "Theme Type";
    pub const PALETTE_PERRY: &'static str = "Perry";
    pub const PALETTE_GRUVBOX: &'static str = "Gruvbox";
    pub const PALETTE_TOKYONIGHT: &'static str = "Tokyo Night";
    pub const PALETTE_DRACULA: &'static str = "Dracula";
    pub const PALETTE_CATPPUCCIN: &'static str = "Catppuccin";
    pub const PALETTE_NORD: &'static str = "Nord";
    pub const PALETTE_ROSEPINE: &'static str = "Rosé Pine";
    pub const PALETTE_GTK: &'static str = "GTK";
    pub const PALETTE_QT: &'static str = "Qt";

    // Headings & Sections
    pub const TITLE_HOME: &'static str = "Your Devices";
    pub const TITLE_BROWSE_MOD: &'static str = "Browse Modules";
    pub const SECTION_APPEARANCE: &'static str = "Appearance";
    pub const SECTION_EXPERIENCE: &'static str = "Experience";
    pub const SECTION_SECURITY: &'static str = "Security & Isolation";
    pub const SECTION_DATA: &'static str = "Data & Diagnostics";
    pub const SECTION_SOURCES: &'static str = "Sources & Setup";
    pub const SECTION_INSTALLED: &'static str = "Installed Modules";
    pub const SECTION_PROFILES: &'static str = "Profiles";
    pub const SECTION_DPI: &'static str = "DPI Stages";
    pub const SECTION_RGB: &'static str = "RGB Effects";
    pub const SECTION_ACTIVE_EFFECT: &'static str = "ACTIVE EFFECT";
    pub const SECTION_IDENTITY: &'static str = "Hardware Identity";
    pub const SECTION_DIAGNOSTICS: &'static str = "Sync & Diagnostics";
    pub const SECTION_MAINTENANCE: &'static str = "Maintenance";
    pub const SECTION_DANGER: &'static str = "Danger Zone";

    // Status & Storage Badges
    pub const STATUS_SIMULATION: &'static str = "Simulation";
    pub const STATUS_APPLY: &'static str = "Apply";
    pub const STATUS_APPLIED: &'static str = "Applied";
    pub const STATUS_ACTIVE: &'static str = "Active";
    pub const STATUS_HOST: &'static str = "Host";
    pub const STATUS_ONBOARD: &'static str = "Onboard";
    pub const BADGE_OFFLINE: &'static str = "Offline-first";
    pub const BADGE_SANDBOX: &'static str = "Luau Sandbox";
    pub const BADGE_CALIBRATE: &'static str = "CALIBRATE MODE";

    // Common Actions
    pub const ACT_PAIR: &'static str = "Pair";
    pub const ACT_BACK: &'static str = "Back";
    pub const ACT_REFRESH: &'static str = "Refresh";
    pub const ACT_SYNC_UDEV: &'static str = "Sync udev";
    pub const ACT_UPDATE_ALL: &'static str = "Update All";
    pub const ACT_ADD_MOD: &'static str = "Add Module";
    pub const ACT_BROWSE_MOD: &'static str = "Browse Modules";
    pub const ACT_NEW_PROFILE: &'static str = "New Profile";
    pub const ACT_DELETE: &'static str = "Delete";
    pub const ACT_UNINSTALL: &'static str = "Uninstall";
    pub const ACT_CANCEL: &'static str = "Cancel";
    pub const ACT_CLOSE: &'static str = "Close";
    pub const ACT_DONE: &'static str = "Done";
    pub const ACT_RESET: &'static str = "Reset";
    pub const ACT_CALIBRATE: &'static str = "Calibrate";
    pub const ACT_REMOVE: &'static str = "Remove";
    pub const ACT_RUN: &'static str = "Run";
    pub const ACT_COMFY: &'static str = "Comfy";
    pub const ACT_COMPACT: &'static str = "Compact";
}

/// Complete resolved Perry theme bundle combining the chosen `ColorPalette` + `AppTheme`
/// mode into a `ColorScheme`, density metrics, and motion preference.
#[derive(Debug, Clone, Copy)]
pub struct PerryTheme {
    pub palette: ColorPalette,
    pub mode: AppTheme,
    pub colors: ColorScheme,
    pub density: M3Density,
    pub animations: bool,
}

impl PerryTheme {
    pub fn resolve(
        palette: ColorPalette,
        mode: AppTheme,
        system_is_dark: bool,
        compact: bool,
        animations: bool,
    ) -> Self {
        Self {
            palette,
            mode,
            colors: ColorScheme::for_palette_and_theme(palette, mode, system_is_dark),
            density: M3Density::for_compact(compact),
            animations,
        }
    }
}
