use crate::color::{AppTheme, ColorScheme, lerp_color};
use egui::Color32;
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Copy)]
pub struct SystemPaletteColors {
    pub primary: Color32,
    pub secondary: Option<Color32>,
    pub tertiary: Option<Color32>,
    pub error: Option<Color32>,
    pub success: Option<Color32>,
    pub surface: Option<Color32>,
    pub surface_card: Option<Color32>,
    pub on_surface: Option<Color32>,
}

struct CachedEntry {
    checked_at: Instant,
    colors: Option<SystemPaletteColors>,
}

static GTK_CACHE: OnceLock<Mutex<Option<CachedEntry>>> = OnceLock::new();
static QT_CACHE: OnceLock<Mutex<Option<CachedEntry>>> = OnceLock::new();

fn config_home() -> Option<PathBuf> {
    std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .filter(|p| !p.as_os_str().is_empty())
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
}

fn parse_hex(s: &str) -> Option<Color32> {
    let raw = s.trim().trim_end_matches(';').trim();
    if let Some(h) = raw.strip_prefix('#') {
        if h.len() == 6 || h.len() == 8 {
            let r = u8::from_str_radix(&h[0..2], 16).ok()?;
            let g = u8::from_str_radix(&h[2..4], 16).ok()?;
            let b = u8::from_str_radix(&h[4..6], 16).ok()?;
            return Some(Color32::from_rgb(r, g, b));
        }
    }
    None
}

fn parse_rgb_csv(s: &str) -> Option<Color32> {
    let parts: Vec<&str> = s.trim().split(',').collect();
    if parts.len() < 3 {
        return None;
    }
    let r = parts[0].trim().parse::<u8>().ok()?;
    let g = parts[1].trim().parse::<u8>().ok()?;
    let b = parts[2].trim().parse::<u8>().ok()?;
    Some(Color32::from_rgb(r, g, b))
}

fn collect_gtk_css_colors(path: &Path, depth: u8, out: &mut HashMap<String, Color32>) {
    if depth == 0 {
        return;
    }
    let Ok(text) = std::fs::read_to_string(path) else {
        return;
    };
    let parent = path.parent();
    for raw_line in text.lines() {
        let line = raw_line.trim();
        if line.is_empty() || line.starts_with("/*") || line.starts_with('*') {
            continue;
        }
        if let Some(rest) = line.strip_prefix("@import") {
            let target = rest
                .trim()
                .strip_prefix("url(")
                .and_then(|s| s.split(')').next())
                .unwrap_or(rest)
                .trim()
                .trim_end_matches(';')
                .trim()
                .trim_matches('"')
                .trim_matches('\'');
            if !target.is_empty() {
                let next_path = if Path::new(target).is_absolute() {
                    PathBuf::from(target)
                } else if let Some(dir) = parent {
                    dir.join(target)
                } else {
                    continue;
                };
                collect_gtk_css_colors(&next_path, depth - 1, out);
            }
        } else if let Some(rest) = line.strip_prefix("@define-color") {
            let mut it = rest.split_whitespace();
            if let (Some(name), Some(val)) = (it.next(), it.next()) {
                if let Some(c) = parse_hex(val) {
                    out.insert(name.to_ascii_lowercase(), c);
                }
            }
        } else if let Some(rest) = line.strip_prefix("--") {
            if let Some((name, val)) = rest.split_once(':') {
                if let Some(c) = parse_hex(val) {
                    out.entry(name.trim().replace('-', "_").to_ascii_lowercase())
                        .or_insert(c);
                }
            }
        }
    }
}

fn load_gtk_uncached() -> Option<SystemPaletteColors> {
    let cfg = config_home()?;
    let mut map = HashMap::new();
    for rel in [
        "gtk-4.0/gtk.css",
        "gtk-4.0/noctalia.css",
        "gtk-3.0/gtk.css",
        "gtk-3.0/noctalia.css",
    ] {
        let p = cfg.join(rel);
        if p.exists() {
            collect_gtk_css_colors(&p, 3, &mut map);
            if map.contains_key("accent_bg_color") || map.contains_key("accent_color") {
                break;
            }
        }
    }
    let primary = map
        .get("accent_bg_color")
        .or_else(|| map.get("accent_color"))
        .or_else(|| map.get("theme_selected_bg_color"))
        .copied()?;

    Some(SystemPaletteColors {
        primary,
        secondary: map.get("warning_color").or_else(|| map.get("warning_fg_color")).copied(),
        tertiary: map.get("success_color").copied(),
        error: map.get("destructive_bg_color").or_else(|| map.get("error_bg_color")).or_else(|| map.get("error_color")).copied(),
        success: map.get("success_color").copied(),
        surface: map.get("window_bg_color").or_else(|| map.get("view_bg_color")).copied(),
        surface_card: map.get("card_bg_color").or_else(|| map.get("popover_bg_color")).copied(),
        on_surface: map.get("window_fg_color").or_else(|| map.get("view_fg_color")).copied(),
    })
}

fn parse_qt_color_scheme_file(path: &Path) -> Option<SystemPaletteColors> {
    let text = std::fs::read_to_string(path).ok()?;
    for line in text.lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix("active_colors=") {
            let cols: Vec<Option<Color32>> = rest.split(',').map(parse_hex).collect();
            // QPalette roles: 0 windowText, 1 button, 9 base, 10 window, 12 highlight, 14 link, 21 accent.
            let primary = cols.get(21).and_then(|c| *c)
                .or_else(|| cols.get(14).and_then(|c| *c))
                .or_else(|| cols.get(12).and_then(|c| *c))?;
            let link = cols.get(14).and_then(|c| *c);
            let hl = cols.get(12).and_then(|c| *c);
            let base = cols.get(9).and_then(|c| *c);
            let window = cols.get(10).and_then(|c| *c);
            let on_surface = cols.get(0).and_then(|c| *c);
            let (surface, surface_card) = match (base, window) {
                (Some(b), Some(w)) => {
                    if rel_luma(b) < rel_luma(w) { (Some(b), Some(w)) } else { (Some(w), Some(b)) }
                }
                (b, w) => (w.or(b), b.or(w)),
            };
            return Some(SystemPaletteColors {
                primary,
                secondary: cols.get(20).and_then(|c| *c).or(hl),
                tertiary: link,
                error: None,
                success: None,
                surface,
                surface_card,
                on_surface,
            });
        }
    }
    None
}

fn parse_qtct_conf(path: &Path) -> Option<PathBuf> {
    let text = std::fs::read_to_string(path).ok()?;
    for line in text.lines() {
        let trimmed = line.trim();
        if let Some(val) = trimmed.strip_prefix("color_scheme_path=") {
            let p = PathBuf::from(val.trim());
            if p.exists() {
                return Some(p);
            }
        }
    }
    None
}

fn parse_kdeglobals(path: &Path) -> Option<SystemPaletteColors> {
    let text = std::fs::read_to_string(path).ok()?;
    let mut section = String::new();
    let mut map: HashMap<(String, String), Color32> = HashMap::new();
    for line in text.lines() {
        let t = line.trim();
        if t.starts_with('[') && t.ends_with(']') {
            section = t[1..t.len() - 1].to_ascii_lowercase();
            continue;
        }
        if let Some((k, v)) = t.split_once('=') {
            if let Some(c) = parse_rgb_csv(v) {
                map.insert((section.clone(), k.trim().to_ascii_lowercase()), c);
            }
        }
    }
    let get = |sec: &str, key: &str| map.get(&(sec.into(), key.into())).copied();
    let primary = get("colors:button", "decorationfocus")
        .or_else(|| get("colors:selection", "backgroundnormal"))
        .or_else(|| get("colors:button", "foregroundlink"))?;
    Some(SystemPaletteColors {
        primary,
        secondary: get("colors:button", "foregroundneutral")
            .or_else(|| get("colors:selection", "backgroundnormal")),
        tertiary: get("colors:button", "foregroundpositive")
            .or_else(|| get("colors:button", "foregroundlink")),
        error: get("colors:button", "foregroundnegative"),
        success: get("colors:button", "foregroundpositive"),
        surface: get("colors:view", "backgroundnormal")
            .or_else(|| get("colors:window", "backgroundnormal")),
        surface_card: get("colors:button", "backgroundnormal")
            .or_else(|| get("colors:header", "backgroundnormal")),
        on_surface: get("colors:window", "foregroundnormal")
            .or_else(|| get("colors:button", "foregroundnormal")),
    })
}

fn load_qt_uncached() -> Option<SystemPaletteColors> {
    let cfg = config_home()?;
    for conf_rel in ["qt6ct/qt6ct.conf", "qt5ct/qt5ct.conf"] {
        let conf = cfg.join(conf_rel);
        if let Some(scheme_path) = parse_qtct_conf(&conf) {
            if let Some(parsed) = parse_qt_color_scheme_file(&scheme_path) {
                return Some(parsed);
            }
        }
    }
    let kde = cfg.join("kdeglobals");
    if kde.exists() {
        return parse_kdeglobals(&kde);
    }
    None
}

fn read_cached(cache: &'static OnceLock<Mutex<Option<CachedEntry>>>, loader: fn() -> Option<SystemPaletteColors>) -> Option<SystemPaletteColors> {
    let m = cache.get_or_init(|| Mutex::new(None));
    let mut guard = m.lock().ok()?;
    if let Some(entry) = guard.as_ref() {
        if entry.checked_at.elapsed() < Duration::from_secs(3) {
            return entry.colors;
        }
    }
    let colors = loader();
    *guard = Some(CachedEntry {
        checked_at: Instant::now(),
        colors,
    });
    colors
}

pub fn read_gtk_colors() -> Option<SystemPaletteColors> {
    read_cached(&GTK_CACHE, load_gtk_uncached)
}

pub fn read_qt_colors() -> Option<SystemPaletteColors> {
    read_cached(&QT_CACHE, load_qt_uncached)
}

fn srgb_lin(c: u8) -> f32 {
    let x = c as f32 / 255.0;
    if x <= 0.04045 { x / 12.92 } else { ((x + 0.055) / 1.055).powf(2.4) }
}

fn rel_luma(c: Color32) -> f32 {
    0.2126 * srgb_lin(c.r()) + 0.7152 * srgb_lin(c.g()) + 0.0722 * srgb_lin(c.b())
}

fn best_on_color(bg: Color32) -> Color32 {
    if rel_luma(bg) > 0.36 {
        Color32::from_rgb(0x10, 0x16, 0x14)
    } else {
        Color32::WHITE
    }
}

fn shift_accent_for_mode(accent: Color32, is_dark: bool) -> Color32 {
    let l = rel_luma(accent);
    if is_dark && l < 0.22 {
        lerp_color(accent, Color32::WHITE, 0.36)
    } else if !is_dark && l > 0.42 {
        lerp_color(accent, Color32::from_rgb(0x0D, 0x14, 0x12), 0.38)
    } else {
        accent
    }
}

fn rotate_warm(c: Color32) -> Color32 {
    let (h, s, v) = crate::components::color_wheel::rgb_to_hsv(c.r(), c.g(), c.b());
    let [r, g, b] = crate::components::color_wheel::hsv_to_rgb((h + 0.09).rem_euclid(1.0), s.max(0.32), v.max(0.55));
    Color32::from_rgb(r, g, b)
}

fn rotate_cool(c: Color32) -> Color32 {
    let (h, s, v) = crate::components::color_wheel::rgb_to_hsv(c.r(), c.g(), c.b());
    let [r, g, b] = crate::components::color_wheel::hsv_to_rgb((h - 0.11).rem_euclid(1.0), s.max(0.28), v.max(0.55));
    Color32::from_rgb(r, g, b)
}

/// Builds a full M3E `ColorScheme` anchored on extracted GTK/Qt colors for Light, Dark, or AMOLED.
pub fn derive_scheme_from_system(sys: SystemPaletteColors, mode: AppTheme, system_is_dark: bool) -> ColorScheme {
    let resolved = match mode {
        AppTheme::System => if system_is_dark { AppTheme::Dark } else { AppTheme::Light },
        other => other,
    };
    let is_amoled = resolved == AppTheme::Amoled;
    let is_dark = matches!(resolved, AppTheme::Dark | AppTheme::Amoled);

    let primary = shift_accent_for_mode(sys.primary, is_dark);
    let secondary = shift_accent_for_mode(sys.secondary.unwrap_or_else(|| rotate_warm(sys.primary)), is_dark);
    let tertiary = shift_accent_for_mode(sys.tertiary.unwrap_or_else(|| rotate_cool(sys.primary)), is_dark);
    let error = shift_accent_for_mode(sys.error.unwrap_or(Color32::from_rgb(0xD9, 0x4E, 0x52)), is_dark);
    let success = shift_accent_for_mode(sys.success.unwrap_or(Color32::from_rgb(0x3B, 0xA5, 0x6B)), is_dark);

    let sys_surface = sys.surface.unwrap_or(if is_dark {
        Color32::from_rgb(0x14, 0x18, 0x16)
    } else {
        Color32::from_rgb(0xEE, 0xF2, 0xEF)
    });
    let sys_is_dark = rel_luma(sys_surface) < 0.3;

    let (surface, s_lowest, s_low, s_mid, s_high, s_highest, on_surface, on_variant, outline, outline_var) =
        if is_amoled {
            let tint = sys.surface_card.unwrap_or(lerp_color(Color32::BLACK, primary, 0.14));
            let base_low = lerp_color(Color32::BLACK, tint, 0.65);
            (
                Color32::BLACK,
                Color32::BLACK,
                base_low,
                lerp_color(base_low, Color32::WHITE, 0.06),
                lerp_color(base_low, Color32::WHITE, 0.12),
                lerp_color(base_low, Color32::WHITE, 0.19),
                if sys_is_dark { sys.on_surface.unwrap_or(Color32::from_rgb(0xF0, 0xF4, 0xF2)) } else { Color32::from_rgb(0xF0, 0xF4, 0xF2) },
                lerp_color(Color32::from_rgb(0xF0, 0xF4, 0xF2), primary, 0.22),
                Color32::from_rgb(0x66, 0x76, 0x70),
                Color32::from_rgb(0x28, 0x33, 0x2F),
            )
        } else if is_dark {
            let surf = if sys_is_dark { sys_surface } else { lerp_color(Color32::from_rgb(0x12, 0x15, 0x14), primary, 0.06) };
            let card = if sys_is_dark {
                sys.surface_card.unwrap_or_else(|| lerp_color(surf, Color32::WHITE, 0.06))
            } else {
                lerp_color(surf, Color32::WHITE, 0.06)
            };
            let fg = if sys_is_dark { sys.on_surface.unwrap_or(Color32::from_rgb(0xEB, 0xF0, 0xED)) } else { Color32::from_rgb(0xEB, 0xF0, 0xED) };
            (
                surf,
                lerp_color(surf, Color32::BLACK, 0.35),
                card,
                lerp_color(card, Color32::WHITE, 0.06),
                lerp_color(card, Color32::WHITE, 0.12),
                lerp_color(card, Color32::WHITE, 0.19),
                fg,
                lerp_color(fg, surf, 0.32),
                lerp_color(surf, fg, 0.42),
                lerp_color(surf, fg, 0.18),
            )
        } else {
            let surf = if !sys_is_dark { sys_surface } else { lerp_color(Color32::from_rgb(0xEF, 0xF2, 0xF0), primary, 0.08) };
            let fg = if !sys_is_dark { sys.on_surface.unwrap_or(Color32::from_rgb(0x12, 0x19, 0x16)) } else { Color32::from_rgb(0x12, 0x19, 0x16) };
            (
                surf,
                Color32::WHITE,
                lerp_color(surf, Color32::WHITE, 0.65),
                lerp_color(surf, Color32::WHITE, 0.25),
                lerp_color(surf, fg, 0.08),
                lerp_color(surf, fg, 0.16),
                fg,
                lerp_color(fg, surf, 0.32),
                lerp_color(surf, fg, 0.44),
                lerp_color(surf, fg, 0.18),
            )
        };

    let mk_container = |accent: Color32| -> (Color32, Color32) {
        let bg = if is_dark {
            lerp_color(s_low, accent, 0.28)
        } else {
            lerp_color(Color32::WHITE, accent, 0.24)
        };
        let fg = if is_dark {
            lerp_color(accent, Color32::WHITE, 0.68)
        } else {
            lerp_color(accent, Color32::BLACK, 0.66)
        };
        (bg, fg)
    };

    let (primary_container, on_primary_container) = mk_container(primary);
    let (secondary_container, on_secondary_container) = mk_container(secondary);
    let (tertiary_container, on_tertiary_container) = mk_container(tertiary);
    let (error_container, on_error_container) = mk_container(error);
    let (success_container, on_success_container) = mk_container(success);

    ColorScheme {
        is_dark,
        is_amoled,
        primary,
        on_primary: best_on_color(primary),
        primary_container,
        on_primary_container,
        secondary,
        on_secondary: best_on_color(secondary),
        secondary_container,
        on_secondary_container,
        tertiary,
        on_tertiary: best_on_color(tertiary),
        tertiary_container,
        on_tertiary_container,
        error,
        on_error: best_on_color(error),
        error_container,
        on_error_container,
        success,
        success_container,
        on_success_container,
        background: surface,
        on_background: on_surface,
        surface,
        on_surface,
        surface_variant: s_high,
        on_surface_variant: on_variant,
        surface_dim: if is_dark { s_lowest } else { s_high },
        surface_bright: if is_dark { s_highest } else { Color32::WHITE },
        surface_container_lowest: s_lowest,
        surface_container_low: s_low,
        surface_container: s_mid,
        surface_container_high: s_high,
        surface_container_highest: s_highest,
        outline,
        outline_variant: outline_var,
        inverse_surface: if is_dark { on_surface } else { Color32::from_rgb(0x18, 0x20, 0x1D) },
        inverse_on_surface: if is_dark { surface } else { Color32::from_rgb(0xF0, 0xF4, 0xF2) },
        inverse_primary: shift_accent_for_mode(sys.primary, !is_dark),
        scrim: Color32::from_black_alpha(if is_amoled { 180 } else if is_dark { 152 } else { 96 }),
        shadow: Color32::from_black_alpha(if is_amoled { 190 } else if is_dark { 158 } else { 46 }),
    }
}
