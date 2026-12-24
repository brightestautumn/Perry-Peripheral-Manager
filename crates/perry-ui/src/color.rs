use crate::theme::ThemeLabels;
use egui::Color32;

/// Independent base color palette selectable separately from `AppTheme` (Light / Dark / AMOLED / System).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum ColorPalette {
    Perry,
    Gruvbox,
    TokyoNight,
    Dracula,
    Catppuccin,
    Nord,
    RosePine,
    GtkSync,
    QtSync,
}

impl ColorPalette {
    pub const ALL: [Self; 9] = [
        Self::Perry,
        Self::Gruvbox,
        Self::TokyoNight,
        Self::Dracula,
        Self::Catppuccin,
        Self::Nord,
        Self::RosePine,
        Self::GtkSync,
        Self::QtSync,
    ];

    pub fn from_str_lossy(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().replace(['-', '_', ' '], "").as_str() {
            "gruvbox" | "gruv" => Self::Gruvbox,
            "tokyonight" | "tokyo" => Self::TokyoNight,
            "dracula" | "drac" => Self::Dracula,
            "catppuccin" | "catpuccin" | "mocha" | "latte" => Self::Catppuccin,
            "nord" => Self::Nord,
            "rosepine" | "rosépine" | "rose" => Self::RosePine,
            "gtk" | "gtksync" => Self::GtkSync,
            "qt" | "qtsync" => Self::QtSync,
            _ => Self::Perry,
        }
    }

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Perry => "perry",
            Self::Gruvbox => "gruvbox",
            Self::TokyoNight => "tokyonight",
            Self::Dracula => "dracula",
            Self::Catppuccin => "catppuccin",
            Self::Nord => "nord",
            Self::RosePine => "rosepine",
            Self::GtkSync => "gtk",
            Self::QtSync => "qt",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Perry => ThemeLabels::PALETTE_PERRY,
            Self::Gruvbox => ThemeLabels::PALETTE_GRUVBOX,
            Self::TokyoNight => ThemeLabels::PALETTE_TOKYONIGHT,
            Self::Dracula => ThemeLabels::PALETTE_DRACULA,
            Self::Catppuccin => ThemeLabels::PALETTE_CATPPUCCIN,
            Self::Nord => ThemeLabels::PALETTE_NORD,
            Self::RosePine => ThemeLabels::PALETTE_ROSEPINE,
            Self::GtkSync => ThemeLabels::PALETTE_GTK,
            Self::QtSync => ThemeLabels::PALETTE_QT,
        }
    }

    pub fn is_system_sync(self) -> bool {
        matches!(self, Self::GtkSync | Self::QtSync)
    }

    /// Preview colors `(surface, primary, secondary, tertiary)` under the active mode.
    pub fn preview_colors(self, mode: AppTheme, system_is_dark: bool) -> (Color32, Color32, Color32, Color32) {
        let s = ColorScheme::for_palette_and_theme(self, mode, system_is_dark);
        (s.surface, s.primary, s.secondary, s.tertiary)
    }
}

/// User-facing theme mode matching Perry's persisted preferences.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum AppTheme {
    Light,
    Dark,
    Amoled,
    System,
}

impl AppTheme {
    pub const ALL: [Self; 4] = [Self::Light, Self::Dark, Self::Amoled, Self::System];

    pub fn from_str_lossy(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "light" => Self::Light,
            "dark" => Self::Dark,
            "amoled" | "black" | "oled" => Self::Amoled,
            _ => Self::System,
        }
    }

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Light => "light",
            Self::Dark => "dark",
            Self::Amoled => "amoled",
            Self::System => "system",
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Light => ThemeLabels::THEME_LIGHT,
            Self::Dark => ThemeLabels::THEME_DARK,
            Self::Amoled => ThemeLabels::THEME_AMOLED,
            Self::System => ThemeLabels::THEME_SYSTEM,
        }
    }

    /// Preview swatch colors `(bg, accent, secondary_surface)` derived from the chosen `ColorPalette`.
    pub fn preview_swatch(self, palette: ColorPalette, active_primary: Color32) -> (Color32, Color32, Color32) {
        match self {
            Self::Light => {
                let s = ColorScheme::for_palette_and_theme(palette, Self::Light, false);
                (s.surface, s.primary, s.secondary)
            }
            Self::Dark => {
                let s = ColorScheme::for_palette_and_theme(palette, Self::Dark, true);
                (s.surface, s.primary, s.secondary)
            }
            Self::Amoled => {
                let s = ColorScheme::for_palette_and_theme(palette, Self::Amoled, true);
                (s.surface, s.primary, s.secondary)
            }
            Self::System => {
                let l = ColorScheme::for_palette_and_theme(palette, Self::Light, false);
                let d = ColorScheme::for_palette_and_theme(palette, Self::Dark, true);
                (l.surface, d.surface, active_primary)
            }
        }
    }
}

/// Official Material 3 interaction state layer opacities (`md.sys.state.*`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StateLayer {
    Hover,
    Focus,
    Pressed,
    Dragged,
}

impl StateLayer {
    pub const DISABLED_CONTAINER_ALPHA: f32 = 0.12;
    pub const DISABLED_CONTENT_ALPHA: f32 = 0.38;

    pub fn opacity(self) -> f32 {
        match self {
            Self::Hover => 0.08,
            Self::Focus => 0.10,
            Self::Pressed => 0.10,
            Self::Dragged => 0.16,
        }
    }
}

/// Complete Material 3 Expressive color role set (`ColorScheme`) supporting independent
/// `ColorPalette` × `AppTheme` (Light / Dark / AMOLED / System).
#[derive(Debug, Clone, Copy)]
pub struct ColorScheme {
    pub is_dark: bool,
    pub is_amoled: bool,

    // Primary
    pub primary: Color32,
    pub on_primary: Color32,
    pub primary_container: Color32,
    pub on_primary_container: Color32,

    // Secondary
    pub secondary: Color32,
    pub on_secondary: Color32,
    pub secondary_container: Color32,
    pub on_secondary_container: Color32,

    // Tertiary
    pub tertiary: Color32,
    pub on_tertiary: Color32,
    pub tertiary_container: Color32,
    pub on_tertiary_container: Color32,

    // Error
    pub error: Color32,
    pub on_error: Color32,
    pub error_container: Color32,
    pub on_error_container: Color32,

    // Success
    pub success: Color32,
    pub success_container: Color32,
    pub on_success_container: Color32,

    // Surface & Surface Containers
    pub background: Color32,
    pub on_background: Color32,
    pub surface: Color32,
    pub on_surface: Color32,
    pub surface_variant: Color32,
    pub on_surface_variant: Color32,
    pub surface_dim: Color32,
    pub surface_bright: Color32,
    pub surface_container_lowest: Color32,
    pub surface_container_low: Color32,
    pub surface_container: Color32,
    pub surface_container_high: Color32,
    pub surface_container_highest: Color32,

    // Outline
    pub outline: Color32,
    pub outline_variant: Color32,

    // Inverse
    pub inverse_surface: Color32,
    pub inverse_on_surface: Color32,
    pub inverse_primary: Color32,

    // Scrim & Shadow
    pub scrim: Color32,
    pub shadow: Color32,
}

const fn hex(rgb: u32) -> Color32 {
    Color32::from_rgb(
        ((rgb >> 16) & 0xFF) as u8,
        ((rgb >> 8) & 0xFF) as u8,
        (rgb & 0xFF) as u8,
    )
}

#[derive(Clone, Copy)]
struct PaletteSpec {
    primary: u32,
    on_primary: u32,
    primary_container: u32,
    on_primary_container: u32,
    secondary: u32,
    on_secondary: u32,
    secondary_container: u32,
    on_secondary_container: u32,
    tertiary: u32,
    on_tertiary: u32,
    tertiary_container: u32,
    on_tertiary_container: u32,
    error: u32,
    on_error: u32,
    error_container: u32,
    on_error_container: u32,
    success: u32,
    success_container: u32,
    on_success_container: u32,
    surface: u32,
    on_surface: u32,
    on_surface_variant: u32,
    surface_dim: u32,
    surface_bright: u32,
    surface_lowest: u32,
    surface_low: u32,
    surface_mid: u32,
    surface_high: u32,
    surface_highest: u32,
    outline: u32,
    outline_variant: u32,
    inverse_surface: u32,
    inverse_on_surface: u32,
    inverse_primary: u32,
}

impl ColorScheme {
    fn from_spec(spec: PaletteSpec, is_dark: bool, is_amoled: bool) -> Self {
        let (scrim_a, shadow_a) = if is_amoled {
            (180, 190)
        } else if is_dark {
            (152, 158)
        } else {
            (96, 46)
        };
        Self {
            is_dark,
            is_amoled,
            primary: hex(spec.primary),
            on_primary: hex(spec.on_primary),
            primary_container: hex(spec.primary_container),
            on_primary_container: hex(spec.on_primary_container),
            secondary: hex(spec.secondary),
            on_secondary: hex(spec.on_secondary),
            secondary_container: hex(spec.secondary_container),
            on_secondary_container: hex(spec.on_secondary_container),
            tertiary: hex(spec.tertiary),
            on_tertiary: hex(spec.on_tertiary),
            tertiary_container: hex(spec.tertiary_container),
            on_tertiary_container: hex(spec.on_tertiary_container),
            error: hex(spec.error),
            on_error: hex(spec.on_error),
            error_container: hex(spec.error_container),
            on_error_container: hex(spec.on_error_container),
            success: hex(spec.success),
            success_container: hex(spec.success_container),
            on_success_container: hex(spec.on_success_container),
            background: hex(spec.surface),
            on_background: hex(spec.on_surface),
            surface: hex(spec.surface),
            on_surface: hex(spec.on_surface),
            surface_variant: hex(spec.surface_high),
            on_surface_variant: hex(spec.on_surface_variant),
            surface_dim: hex(spec.surface_dim),
            surface_bright: hex(spec.surface_bright),
            surface_container_lowest: hex(spec.surface_lowest),
            surface_container_low: hex(spec.surface_low),
            surface_container: hex(spec.surface_mid),
            surface_container_high: hex(spec.surface_high),
            surface_container_highest: hex(spec.surface_highest),
            outline: hex(spec.outline),
            outline_variant: hex(spec.outline_variant),
            inverse_surface: hex(spec.inverse_surface),
            inverse_on_surface: hex(spec.inverse_on_surface),
            inverse_primary: hex(spec.inverse_primary),
            scrim: Color32::from_black_alpha(scrim_a),
            shadow: Color32::from_black_alpha(shadow_a),
        }
    }

    pub fn perry_light() -> Self {
        Self::for_palette_and_theme(ColorPalette::Perry, AppTheme::Light, false)
    }

    pub fn perry_dark() -> Self {
        Self::for_palette_and_theme(ColorPalette::Perry, AppTheme::Dark, true)
    }

    pub fn perry_amoled() -> Self {
        Self::for_palette_and_theme(ColorPalette::Perry, AppTheme::Amoled, true)
    }

    pub fn for_theme(theme: AppTheme, system_is_dark: bool) -> Self {
        Self::for_palette_and_theme(ColorPalette::Perry, theme, system_is_dark)
    }

    pub fn for_palette_and_theme(palette: ColorPalette, theme: AppTheme, system_is_dark: bool) -> Self {
        let resolved = match theme {
            AppTheme::System => {
                if system_is_dark {
                    AppTheme::Dark
                } else {
                    AppTheme::Light
                }
            }
            other => other,
        };
        let is_amoled = resolved == AppTheme::Amoled;
        let is_dark = matches!(resolved, AppTheme::Dark | AppTheme::Amoled);

        if palette == ColorPalette::GtkSync {
            if let Some(sys) = crate::system_theme::read_gtk_colors() {
                return crate::system_theme::derive_scheme_from_system(sys, theme, system_is_dark);
            }
            return Self::for_palette_and_theme(ColorPalette::Perry, theme, system_is_dark);
        }
        if palette == ColorPalette::QtSync {
            if let Some(sys) = crate::system_theme::read_qt_colors() {
                return crate::system_theme::derive_scheme_from_system(sys, theme, system_is_dark);
            }
            return Self::for_palette_and_theme(ColorPalette::Perry, theme, system_is_dark);
        }

        let spec = match (palette, resolved) {
            // ── PERRY (Teal + Orange + Fedora Brown) ────────────────────────────
            (ColorPalette::Perry, AppTheme::Light) => PaletteSpec {
                primary: 0x00837A, on_primary: 0xFFFFFF, primary_container: 0xB2F0EA, on_primary_container: 0x02302D,
                secondary: 0xBF5200, on_secondary: 0xFFFFFF, secondary_container: 0xFFDCC0, on_secondary_container: 0x431A00,
                tertiary: 0x7A4D2B, on_tertiary: 0xFFFFFF, tertiary_container: 0xF3E0CE, on_tertiary_container: 0x2E1909,
                error: 0xC53030, on_error: 0xFFFFFF, error_container: 0xFFD9D9, on_error_container: 0x4A0B0B,
                success: 0x137D46, success_container: 0xBEF2D4, on_success_container: 0x05351B,
                surface: 0xE6F2F0, on_surface: 0x0B1C1E, on_surface_variant: 0x345054,
                surface_dim: 0xCCE0DE, surface_bright: 0xFFFFFF,
                surface_lowest: 0xFFFFFF, surface_low: 0xF7FCFB, surface_mid: 0xEBF5F3, surface_high: 0xD7E8E6, surface_highest: 0xC1D8D5,
                outline: 0x557175, outline_variant: 0xADC5C3,
                inverse_surface: 0x142428, inverse_on_surface: 0xEDF6F5, inverse_primary: 0x2EE3D5,
            },
            (ColorPalette::Perry, AppTheme::Dark) => PaletteSpec {
                primary: 0x2EE3D5, on_primary: 0x032623, primary_container: 0x0F4F4A, on_primary_container: 0xB4FAF4,
                secondary: 0xFF9B3D, on_secondary: 0x331400, secondary_container: 0x5C2D08, on_secondary_container: 0xFFE3C7,
                tertiary: 0xE0AE80, on_tertiary: 0x2B1709, tertiary_container: 0x4A311D, on_tertiary_container: 0xF9E6D4,
                error: 0xFF7B72, on_error: 0x3D090A, error_container: 0x571D20, on_error_container: 0xFFDAD8,
                success: 0x5BE08E, success_container: 0x124227, on_success_container: 0xC6F9D9,
                surface: 0x0E171C, on_surface: 0xEDF6F5, on_surface_variant: 0x9DBAC0,
                surface_dim: 0x091014, surface_bright: 0x334A57,
                surface_lowest: 0x081014, surface_low: 0x16232A, surface_mid: 0x1E2E37, surface_high: 0x273A45, surface_highest: 0x334A57,
                outline: 0x63808B, outline_variant: 0x314550,
                inverse_surface: 0xE8F3F2, inverse_on_surface: 0x101B20, inverse_primary: 0x00837A,
            },
            (ColorPalette::Perry, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0x38EBDC, on_primary: 0x022320, primary_container: 0x0B4A45, on_primary_container: 0xB8FCF6,
                secondary: 0xFFA54F, on_secondary: 0x2E1200, secondary_container: 0x542906, on_secondary_container: 0xFFE5CB,
                tertiary: 0xE5B58A, on_tertiary: 0x281508, tertiary_container: 0x422B19, on_tertiary_container: 0xFBEAD9,
                error: 0xFF827A, on_error: 0x3C0709, error_container: 0x4E171A, on_error_container: 0xFFDAD7,
                success: 0x67E696, success_container: 0x0E3B21, on_success_container: 0xC9FBDC,
                surface: 0x000000, on_surface: 0xF0F7F6, on_surface_variant: 0xA4BEC4,
                surface_dim: 0x000000, surface_bright: 0x263B45,
                surface_lowest: 0x000000, surface_low: 0x0C1418, surface_mid: 0x132026, surface_high: 0x1B2C34, surface_highest: 0x263B45,
                outline: 0x5D7984, outline_variant: 0x273A43,
                inverse_surface: 0xEEF5F4, inverse_on_surface: 0x091014, inverse_primary: 0x00837A,
            },

            // ── GRUVBOX (Warm Cream / Classic Earthy Gold + Orange + Olive) ─────
            (ColorPalette::Gruvbox, AppTheme::Light) => PaletteSpec {
                primary: 0x9C6500, on_primary: 0xFFFFFF, primary_container: 0xF7DF9E, on_primary_container: 0x332000,
                secondary: 0xB84600, on_secondary: 0xFFFFFF, secondary_container: 0xFBD4B8, on_secondary_container: 0x3D1500,
                tertiary: 0x4F6314, on_tertiary: 0xFFFFFF, tertiary_container: 0xDCE5B2, on_tertiary_container: 0x1B2400,
                error: 0x9D0006, on_error: 0xFFFFFF, error_container: 0xF9CFCB, on_error_container: 0x410002,
                success: 0x427B58, success_container: 0xCBE6D4, on_success_container: 0x0B2B18,
                surface: 0xF2E5BC, on_surface: 0x282828, on_surface_variant: 0x504945,
                surface_dim: 0xE2D3A4, surface_bright: 0xFBF1C7,
                surface_lowest: 0xFBF1C7, surface_low: 0xF9EECC, surface_mid: 0xEFE1B7, surface_high: 0xE4D3A3, surface_highest: 0xD5C491,
                outline: 0x7C6F64, outline_variant: 0xC5B58A,
                inverse_surface: 0x32302F, inverse_on_surface: 0xFBF1C7, inverse_primary: 0xFABD2F,
            },
            (ColorPalette::Gruvbox, AppTheme::Dark) => PaletteSpec {
                primary: 0xFABD2F, on_primary: 0x282000, primary_container: 0x574010, on_primary_container: 0xFDE8AE,
                secondary: 0xFE8019, on_secondary: 0x301400, secondary_container: 0x5C2C0A, on_secondary_container: 0xFFE0C4,
                tertiary: 0xB8BB26, on_tertiary: 0x1F2400, tertiary_container: 0x3E4212, on_tertiary_container: 0xE8EBAA,
                error: 0xFB4934, on_error: 0x3B0802, error_container: 0x5C1B14, on_error_container: 0xFFDAD4,
                success: 0x8EC07C, success_container: 0x243F22, on_success_container: 0xD3F0C7,
                surface: 0x282828, on_surface: 0xEBDBB2, on_surface_variant: 0xBDAE93,
                surface_dim: 0x1D2021, surface_bright: 0x665C54,
                surface_lowest: 0x1D2021, surface_low: 0x32302F, surface_mid: 0x3C3836, surface_high: 0x504945, surface_highest: 0x665C54,
                outline: 0x928374, outline_variant: 0x504945,
                inverse_surface: 0xEBDBB2, inverse_on_surface: 0x282828, inverse_primary: 0x9C6500,
            },
            (ColorPalette::Gruvbox, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0xFAC441, on_primary: 0x261E00, primary_container: 0x4E390B, on_primary_container: 0xFFEBBA,
                secondary: 0xFF8C2A, on_secondary: 0x2E1200, secondary_container: 0x542708, on_secondary_container: 0xFFE3C8,
                tertiary: 0xC1C536, on_tertiary: 0x1C2000, tertiary_container: 0x383B0E, on_tertiary_container: 0xECEFB4,
                error: 0xFF5A45, on_error: 0x380600, error_container: 0x521710, on_error_container: 0xFFDDD8,
                success: 0x96C984, success_container: 0x1E381B, on_success_container: 0xD8F4CE,
                surface: 0x000000, on_surface: 0xF2E5C4, on_surface_variant: 0xB8A98E,
                surface_dim: 0x000000, surface_bright: 0x3D3733,
                surface_lowest: 0x000000, surface_low: 0x141210, surface_mid: 0x1E1B19, surface_high: 0x2A2623, surface_highest: 0x3A342F,
                outline: 0x7C7062, outline_variant: 0x38322D,
                inverse_surface: 0xF2E5C4, inverse_on_surface: 0x141210, inverse_primary: 0x9C6500,
            },

            // ── TOKYO NIGHT (Day / Night / AMOLED Indigo + Violet + Cyan) ───────
            (ColorPalette::TokyoNight, AppTheme::Light) => PaletteSpec {
                primary: 0x2E6FD8, on_primary: 0xFFFFFF, primary_container: 0xD2E4FF, on_primary_container: 0x001D4A,
                secondary: 0x7C43D8, on_secondary: 0xFFFFFF, secondary_container: 0xE8DCFF, on_secondary_container: 0x26005C,
                tertiary: 0x007197, on_tertiary: 0xFFFFFF, tertiary_container: 0xC6ECFA, on_tertiary_container: 0x002636,
                error: 0xC64343, on_error: 0xFFFFFF, error_container: 0xFCD6D6, on_error_container: 0x450B0B,
                success: 0x3D7A1E, success_container: 0xD4EFC2, on_success_container: 0x112B04,
                surface: 0xE1E4EE, on_surface: 0x1D2540, on_surface_variant: 0x495478,
                surface_dim: 0xCDD2E2, surface_bright: 0xFFFFFF,
                surface_lowest: 0xFFFFFF, surface_low: 0xF2F4FA, surface_mid: 0xE7EAF3, surface_high: 0xD6DBE9, surface_highest: 0xC4CADB,
                outline: 0x6A7599, outline_variant: 0xB4BCCF,
                inverse_surface: 0x1F2335, inverse_on_surface: 0xE1E4EE, inverse_primary: 0x7AA2F7,
            },
            (ColorPalette::TokyoNight, AppTheme::Dark) => PaletteSpec {
                primary: 0x7AA2F7, on_primary: 0x0C1C40, primary_container: 0x22386E, on_primary_container: 0xD4E2FF,
                secondary: 0xBB9AF7, on_secondary: 0x24104A, secondary_container: 0x3F2A6B, on_secondary_container: 0xEBDFFF,
                tertiary: 0x7DCFFF, on_tertiary: 0x00293D, tertiary_container: 0x14455E, on_tertiary_container: 0xC9EFFF,
                error: 0xF7768E, on_error: 0x400516, error_container: 0x5B1829, on_error_container: 0xFFD9E1,
                success: 0x9ECE6A, success_container: 0x284014, on_success_container: 0xDBF5BE,
                surface: 0x1A1B26, on_surface: 0xC8D3F5, on_surface_variant: 0x8F9BC4,
                surface_dim: 0x16161E, surface_bright: 0x414868,
                surface_lowest: 0x16161E, surface_low: 0x222638, surface_mid: 0x292E44, surface_high: 0x333952, surface_highest: 0x414868,
                outline: 0x697499, outline_variant: 0x343B54,
                inverse_surface: 0xD5DCF7, inverse_on_surface: 0x1A1B26, inverse_primary: 0x2E6FD8,
            },
            (ColorPalette::TokyoNight, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0x85ACFF, on_primary: 0x0A183B, primary_container: 0x1E3263, on_primary_container: 0xDAE7FF,
                secondary: 0xC4A5FF, on_secondary: 0x210D46, secondary_container: 0x382461, on_secondary_container: 0xF0E6FF,
                tertiary: 0x87D5FF, on_tertiary: 0x00263A, tertiary_container: 0x113D54, on_tertiary_container: 0xD0F2FF,
                error: 0xFF8097, on_error: 0x3D0414, error_container: 0x541425, on_error_container: 0xFFDCE3,
                success: 0xA6D673, success_container: 0x223810, on_success_container: 0xE1F8C8,
                surface: 0x000000, on_surface: 0xD2DCFA, on_surface_variant: 0x95A2CC,
                surface_dim: 0x000000, surface_bright: 0x2F354C,
                surface_lowest: 0x000000, surface_low: 0x0E1019, surface_mid: 0x161926, surface_high: 0x202536, surface_highest: 0x2D334A,
                outline: 0x616B8F, outline_variant: 0x272C40,
                inverse_surface: 0xD2DCFA, inverse_on_surface: 0x0E1019, inverse_primary: 0x2E6FD8,
            },

            // ── DRACULA (Purple + Pink + Frost Cyan) ────────────────────────────
            (ColorPalette::Dracula, AppTheme::Light) => PaletteSpec {
                primary: 0x644AC9, on_primary: 0xFFFFFF, primary_container: 0xE5DFFF, on_primary_container: 0x1F0D61,
                secondary: 0xC22D7B, on_secondary: 0xFFFFFF, secondary_container: 0xFFD6E9, on_secondary_container: 0x450025,
                tertiary: 0x147182, on_tertiary: 0xFFFFFF, tertiary_container: 0xC8F0F7, on_tertiary_container: 0x002B33,
                error: 0xC92A2A, on_error: 0xFFFFFF, error_container: 0xFFD8D8, on_error_container: 0x420000,
                success: 0x1C7C46, success_container: 0xC9F2DA, on_success_container: 0x042B16,
                surface: 0xF0EDF8, on_surface: 0x232433, on_surface_variant: 0x52516B,
                surface_dim: 0xDDD8EB, surface_bright: 0xFFFFFF,
                surface_lowest: 0xFFFFFF, surface_low: 0xFAF9FD, surface_mid: 0xEAE6F5, surface_high: 0xDDD6EE, surface_highest: 0xCBC2E3,
                outline: 0x736F8C, outline_variant: 0xBCB3D4,
                inverse_surface: 0x282A36, inverse_on_surface: 0xF8F8F2, inverse_primary: 0xBD93F9,
            },
            (ColorPalette::Dracula, AppTheme::Dark) => PaletteSpec {
                primary: 0xBD93F9, on_primary: 0x240F4A, primary_container: 0x45306B, on_primary_container: 0xEEDFFF,
                secondary: 0xFF79C6, on_secondary: 0x450029, secondary_container: 0x63214A, on_secondary_container: 0xFFD8EE,
                tertiary: 0x8BE9FD, on_tertiary: 0x002F38, tertiary_container: 0x184954, on_tertiary_container: 0xCCF6FF,
                error: 0xFF5555, on_error: 0x3F0000, error_container: 0x5E1919, on_error_container: 0xFFD6D6,
                success: 0x50FA7B, success_container: 0x134525, on_success_container: 0xC8FBD5,
                surface: 0x21222C, on_surface: 0xF8F8F2, on_surface_variant: 0xB6B4CC,
                surface_dim: 0x191A21, surface_bright: 0x4C5066,
                surface_lowest: 0x191A21, surface_low: 0x282A36, surface_mid: 0x313444, surface_high: 0x3B3E52, surface_highest: 0x4A4E66,
                outline: 0x7A7E99, outline_variant: 0x404459,
                inverse_surface: 0xF4F2FA, inverse_on_surface: 0x21222C, inverse_primary: 0x644AC9,
            },
            (ColorPalette::Dracula, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0xC7A1FF, on_primary: 0x200C45, primary_container: 0x3E2963, on_primary_container: 0xF2E5FF,
                secondary: 0xFF87CC, on_secondary: 0x3F0025, secondary_container: 0x591C42, on_secondary_container: 0xFFDDF1,
                tertiary: 0x94ECFF, on_tertiary: 0x002B33, tertiary_container: 0x14414B, on_tertiary_container: 0xD2F8FF,
                error: 0xFF6666, on_error: 0x3B0000, error_container: 0x541414, on_error_container: 0xFFDADA,
                success: 0x5EFF87, success_container: 0x103B1F, on_success_container: 0xCEFCDA,
                surface: 0x000000, on_surface: 0xF8F8F2, on_surface_variant: 0xB2AFC9,
                surface_dim: 0x000000, surface_bright: 0x343046,
                surface_lowest: 0x000000, surface_low: 0x12101A, surface_mid: 0x1B1926, surface_high: 0x262335, surface_highest: 0x343047,
                outline: 0x6D6A85, outline_variant: 0x2D2A3D,
                inverse_surface: 0xF8F8F2, inverse_on_surface: 0x12101A, inverse_primary: 0x644AC9,
            },

            // ── CATPPUCCIN (Latte / Mocha / AMOLED Mauve + Peach + Teal) ────────
            (ColorPalette::Catppuccin, AppTheme::Light) => PaletteSpec {
                primary: 0x8839EF, on_primary: 0xFFFFFF, primary_container: 0xE8D9FC, on_primary_container: 0x2A0061,
                secondary: 0xFE640B, on_secondary: 0x210D00, secondary_container: 0xFFDFCC, on_secondary_container: 0x3D1700,
                tertiary: 0x179299, on_tertiary: 0xFFFFFF, tertiary_container: 0xC6EDF0, on_tertiary_container: 0x002E30,
                error: 0xD20F39, on_error: 0xFFFFFF, error_container: 0xFBD2DB, on_error_container: 0x450010,
                success: 0x368A25, success_container: 0xCEF0C4, on_success_container: 0x0D3006,
                surface: 0xEFF1F5, on_surface: 0x37394F, on_surface_variant: 0x5C5F77,
                surface_dim: 0xDCE0E8, surface_bright: 0xFFFFFF,
                surface_lowest: 0xFFFFFF, surface_low: 0xFAFBFE, surface_mid: 0xE6E9EF, surface_high: 0xDCE0E8, surface_highest: 0xCCD0DA,
                outline: 0x7C7F93, outline_variant: 0xBCC0CC,
                inverse_surface: 0x1E1E2E, inverse_on_surface: 0xEFF1F5, inverse_primary: 0xCBA6F7,
            },
            (ColorPalette::Catppuccin, AppTheme::Dark) => PaletteSpec {
                primary: 0xCBA6F7, on_primary: 0x250F45, primary_container: 0x433063, on_primary_container: 0xF1E4FF,
                secondary: 0xFAB387, on_secondary: 0x381A00, secondary_container: 0x5E381F, on_secondary_container: 0xFFE5D4,
                tertiary: 0x89DCEB, on_tertiary: 0x002D36, tertiary_container: 0x1A4852, on_tertiary_container: 0xCEF4FA,
                error: 0xF38BA8, on_error: 0x450819, error_container: 0x5E2031, on_error_container: 0xFFDCE5,
                success: 0xA6E3A1, success_container: 0x214223, on_success_container: 0xD7F7D4,
                surface: 0x1E1E2E, on_surface: 0xCDD6F4, on_surface_variant: 0xA6ADC8,
                surface_dim: 0x11111B, surface_bright: 0x4A4B63,
                surface_lowest: 0x11111B, surface_low: 0x252538, surface_mid: 0x313244, surface_high: 0x3D3E54, surface_highest: 0x4D4F69,
                outline: 0x7F849C, outline_variant: 0x45475A,
                inverse_surface: 0xDCE3F8, inverse_on_surface: 0x1E1E2E, inverse_primary: 0x8839EF,
            },
            (ColorPalette::Catppuccin, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0xD2B0FC, on_primary: 0x220C40, primary_container: 0x3B2959, on_primary_container: 0xF4E8FF,
                secondary: 0xFFBC91, on_secondary: 0x331700, secondary_container: 0x54311B, on_secondary_container: 0xFFE8DA,
                tertiary: 0x94E2F0, on_tertiary: 0x002930, tertiary_container: 0x16404A, on_tertiary_container: 0xD3F6FC,
                error: 0xF595B0, on_error: 0x400616, error_container: 0x541B2B, on_error_container: 0xFFDFE8,
                success: 0xAFE8AA, success_container: 0x1C3A1E, on_success_container: 0xDCFAD9,
                surface: 0x000000, on_surface: 0xD8DFF7, on_surface_variant: 0xA6ADC8,
                surface_dim: 0x000000, surface_bright: 0x313247,
                surface_lowest: 0x000000, surface_low: 0x11111A, surface_mid: 0x1A1A28, surface_high: 0x252536, surface_highest: 0x33344A,
                outline: 0x6E738D, outline_variant: 0x2B2C3E,
                inverse_surface: 0xDCE3F8, inverse_on_surface: 0x11111A, inverse_primary: 0x8839EF,
            },

            // ── NORD (Arctic Frost Blue + Aurora Gold/Terracotta + Sage) ────────
            (ColorPalette::Nord, AppTheme::Light) => PaletteSpec {
                primary: 0x2F6396, on_primary: 0xFFFFFF, primary_container: 0xD2E4F5, on_primary_container: 0x082642,
                secondary: 0xB5543B, on_secondary: 0xFFFFFF, secondary_container: 0xFAD7CE, on_secondary_container: 0x3D1206,
                tertiary: 0x347582, on_tertiary: 0xFFFFFF, tertiary_container: 0xCCE9EE, on_tertiary_container: 0x042830,
                error: 0xAD3D47, on_error: 0xFFFFFF, error_container: 0xF7D4D7, on_error_container: 0x3D0A0F,
                success: 0x4E7538, success_container: 0xD6EBC8, on_success_container: 0x152B0A,
                surface: 0xECEFF4, on_surface: 0x2E3440, on_surface_variant: 0x4C566A,
                surface_dim: 0xD8DEE9, surface_bright: 0xFFFFFF,
                surface_lowest: 0xFFFFFF, surface_low: 0xF8FAFC, surface_mid: 0xE5E9F0, surface_high: 0xD8DEE9, surface_highest: 0xC6D0E0,
                outline: 0x6C778C, outline_variant: 0xB8C2D4,
                inverse_surface: 0x2E3440, inverse_on_surface: 0xECEFF4, inverse_primary: 0x88C0D0,
            },
            (ColorPalette::Nord, AppTheme::Dark) => PaletteSpec {
                primary: 0x88C0D0, on_primary: 0x0C2A33, primary_container: 0x264B57, on_primary_container: 0xD4F1F8,
                secondary: 0xEBCB8B, on_secondary: 0x332500, secondary_container: 0x54421A, on_secondary_container: 0xFBF0D1,
                tertiary: 0xA3BE8C, on_tertiary: 0x1C2B10, tertiary_container: 0x334525, on_tertiary_container: 0xDCEBC9,
                error: 0xBF616A, on_error: 0xFFFFFF, error_container: 0x52252A, on_error_container: 0xF5D5D8,
                success: 0xA3BE8C, success_container: 0x2E4221, on_success_container: 0xDDF0CE,
                surface: 0x242933, on_surface: 0xECEFF4, on_surface_variant: 0xAEB8C9,
                surface_dim: 0x1D212A, surface_bright: 0x4C566A,
                surface_lowest: 0x1D212A, surface_low: 0x2E3440, surface_mid: 0x363D4B, surface_high: 0x3E4656, surface_highest: 0x4C566A,
                outline: 0x727F96, outline_variant: 0x434C5E,
                inverse_surface: 0xECEFF4, inverse_on_surface: 0x242933, inverse_primary: 0x2F6396,
            },
            (ColorPalette::Nord, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0x91C9D9, on_primary: 0x0A252E, primary_container: 0x21444F, on_primary_container: 0xD9F4FC,
                secondary: 0xF0D296, on_secondary: 0x2E2100, secondary_container: 0x4C3B16, on_secondary_container: 0xFCF3D9,
                tertiary: 0xACC795, on_tertiary: 0x18260E, tertiary_container: 0x2D3E20, on_tertiary_container: 0xE1EFD0,
                error: 0xCC6C75, on_error: 0x2E060A, error_container: 0x4A2024, on_error_container: 0xF7D9DC,
                success: 0xACC795, success_container: 0x283B1D, on_success_container: 0xE2F3D4,
                surface: 0x000000, on_surface: 0xEEF1F6, on_surface_variant: 0xAAB4C5,
                surface_dim: 0x000000, surface_bright: 0x2B3442,
                surface_lowest: 0x000000, surface_low: 0x0F1218, surface_mid: 0x171C24, surface_high: 0x202732, surface_highest: 0x2B3442,
                outline: 0x647187, outline_variant: 0x2B3340,
                inverse_surface: 0xEEF1F6, inverse_on_surface: 0x0F1218, inverse_primary: 0x2F6396,
            },
            // ── ROSÉ PINE (Dawn / Main / AMOLED Love + Iris + Foam) ─────────────
            (ColorPalette::RosePine, AppTheme::Light) => PaletteSpec {
                primary: 0xB4637A, on_primary: 0xFFFFFF, primary_container: 0xF7DCE3, on_primary_container: 0x4A1525,
                secondary: 0x7A62AD, on_secondary: 0xFFFFFF, secondary_container: 0xE7E0F6, on_secondary_container: 0x291A4A,
                tertiary: 0x286983, on_tertiary: 0xFFFFFF, tertiary_container: 0xCAE5EF, on_tertiary_container: 0x072B3B,
                error: 0xB4435A, on_error: 0xFFFFFF, error_container: 0xF8D6DC, on_error_container: 0x420A17,
                success: 0x3A7868, success_container: 0xCBEAE1, on_success_container: 0x0B2E25,
                surface: 0xFAF4ED, on_surface: 0x3E3A55, on_surface_variant: 0x6E6A86,
                surface_dim: 0xEBE3DA, surface_bright: 0xFFFDF9,
                surface_lowest: 0xFFFDF9, surface_low: 0xF5EEE6, surface_mid: 0xEEE6DC, surface_high: 0xE4DBD0, surface_highest: 0xD6CBBF,
                outline: 0x8C869E, outline_variant: 0xC8BEB3,
                inverse_surface: 0x191724, inverse_on_surface: 0xFAF4ED, inverse_primary: 0xEBBCBA,
            },
            (ColorPalette::RosePine, AppTheme::Dark) => PaletteSpec {
                primary: 0xEBBCBA, on_primary: 0x38191B, primary_container: 0x56323A, on_primary_container: 0xFDE3E2,
                secondary: 0xC4A7E7, on_secondary: 0x26153D, secondary_container: 0x42305E, on_secondary_container: 0xEFE5FC,
                tertiary: 0x9CCFD8, on_tertiary: 0x0B2E36, tertiary_container: 0x1E4852, on_tertiary_container: 0xD6F1F6,
                error: 0xEB6F92, on_error: 0x3E0819, error_container: 0x5E1F34, on_error_container: 0xFFD9E4,
                success: 0x9CCFD8, success_container: 0x1E444D, on_success_container: 0xD4F0F5,
                surface: 0x191724, on_surface: 0xE0DEF4, on_surface_variant: 0xA8A4C4,
                surface_dim: 0x12101B, surface_bright: 0x403D52,
                surface_lowest: 0x12101B, surface_low: 0x1F1D2E, surface_mid: 0x26233A, surface_high: 0x312E47, surface_highest: 0x403D52,
                outline: 0x76728F, outline_variant: 0x37344A,
                inverse_surface: 0xFAF4ED, inverse_on_surface: 0x191724, inverse_primary: 0xB4637A,
            },
            (ColorPalette::RosePine, AppTheme::Amoled | AppTheme::System) => PaletteSpec {
                primary: 0xF2C6C4, on_primary: 0x331517, primary_container: 0x4F2B33, on_primary_container: 0xFFE9E8,
                secondary: 0xCEB5F0, on_secondary: 0x221238, secondary_container: 0x3B2A54, on_secondary_container: 0xF3ECFF,
                tertiary: 0xA8D9E2, on_tertiary: 0x082A31, tertiary_container: 0x1A3E47, on_tertiary_container: 0xDCF4F8,
                error: 0xF27C9E, on_error: 0x380616, error_container: 0x541A2D, on_error_container: 0xFFE0E9,
                success: 0xA8D9E2, success_container: 0x183A42, on_success_container: 0xDCF4F8,
                surface: 0x000000, on_surface: 0xE8E6F7, on_surface_variant: 0xABA7C7,
                surface_dim: 0x000000, surface_bright: 0x333045,
                surface_lowest: 0x000000, surface_low: 0x110F1A, surface_mid: 0x191726, surface_high: 0x242136, surface_highest: 0x312D47,
                outline: 0x6E6A88, outline_variant: 0x2B283D,
                inverse_surface: 0xFAF4ED, inverse_on_surface: 0x110F1A, inverse_primary: 0xB4637A,
            },
            (ColorPalette::GtkSync | ColorPalette::QtSync, _) => unreachable!("handled above"),
        };

        Self::from_spec(spec, is_dark, is_amoled)
    }

    /// Semantic active tab capsule fill.
    pub fn nav_active_bg(&self) -> Color32 {
        self.primary
    }

    /// Semantic active tab icon & label color.
    pub fn nav_active_fg(&self) -> Color32 {
        self.on_primary
    }

    /// Standard 6-color RGB lighting palette reset order.
    pub const DEFAULT_LIGHTING_HEXES: [&'static str; 6] = [
        "#FF0000", "#FFFF00", "#00FF00", "#00FFFF", "#0000FF", "#FF00FF",
    ];

    /// Default lighting palette swatch array (`FF0000 FFFF00 00FF00 00FFFF 0000FF FF00FF`).
    pub fn default_rgb_swatches(&self) -> [Color32; 6] {
        [
            Color32::from_rgb(0xFF, 0x00, 0x00),
            Color32::from_rgb(0xFF, 0xFF, 0x00),
            Color32::from_rgb(0x00, 0xFF, 0x00),
            Color32::from_rgb(0x00, 0xFF, 0xFF),
            Color32::from_rgb(0x00, 0x00, 0xFF),
            Color32::from_rgb(0xFF, 0x00, 0xFF),
        ]
    }

    pub fn apply_state_layer(base: Color32, on_color: Color32, layer: StateLayer) -> Color32 {
        blend_over(base, on_color, layer.opacity())
    }

    pub fn with_alpha(color: Color32, alpha: f32) -> Color32 {
        let a = (alpha.clamp(0.0, 1.0) * 255.0).round() as u8;
        Color32::from_rgba_unmultiplied(color.r(), color.g(), color.b(), a)
    }

    pub fn disabled_container(&self) -> Color32 {
        Self::with_alpha(self.on_surface, StateLayer::DISABLED_CONTAINER_ALPHA)
    }

    pub fn disabled_content(&self) -> Color32 {
        Self::with_alpha(self.on_surface, StateLayer::DISABLED_CONTENT_ALPHA)
    }
}

pub fn lerp_color(a: Color32, b: Color32, t: f32) -> Color32 {
    let t = t.clamp(0.0, 1.0);
    let inv = 1.0 - t;
    Color32::from_rgba_unmultiplied(
        (a.r() as f32 * inv + b.r() as f32 * t).round() as u8,
        (a.g() as f32 * inv + b.g() as f32 * t).round() as u8,
        (a.b() as f32 * inv + b.b() as f32 * t).round() as u8,
        (a.a() as f32 * inv + b.a() as f32 * t).round() as u8,
    )
}

pub fn blend_over(base: Color32, overlay: Color32, alpha: f32) -> Color32 {
    lerp_color(base, overlay, alpha.clamp(0.0, 1.0))
}
