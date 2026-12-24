use crate::color::ColorScheme;
use egui::{
    Color32, CornerRadius, FontData, FontDefinitions, FontFamily, FontId, Margin, Rect, Shadow,
    Stroke, Visuals,
};
use std::path::Path;
use std::sync::Arc;

/// Official Material 3 Expressive corner shape tokens (`md.sys.shape.corner.*`).
pub struct M3Shape;

impl M3Shape {
    pub const NONE: f32 = 0.0;
    pub const EXTRA_SMALL: f32 = 4.0;
    pub const SMALL: f32 = 8.0;
    pub const MEDIUM: f32 = 12.0;
    pub const LARGE: f32 = 16.0;
    pub const LARGE_INCREASED: f32 = 20.0;
    pub const EXTRA_LARGE: f32 = 28.0;
    pub const EXTRA_LARGE_INCREASED: f32 = 32.0;
    pub const EXTRA_EXTRA_LARGE: f32 = 48.0;

    pub fn uniform(r: f32) -> CornerRadius {
        CornerRadius::same(r.round().clamp(0.0, 255.0) as u8)
    }

    pub fn pill(height: f32) -> CornerRadius {
        Self::uniform((height * 0.5).max(0.0))
    }

    pub fn corners(nw: f32, ne: f32, sw: f32, se: f32) -> CornerRadius {
        CornerRadius {
            nw: nw.round().clamp(0.0, 255.0) as u8,
            ne: ne.round().clamp(0.0, 255.0) as u8,
            sw: sw.round().clamp(0.0, 255.0) as u8,
            se: se.round().clamp(0.0, 255.0) as u8,
        }
    }
}

/// Official Material 3 elevation levels (`md.sys.elevation.*`) using GPU-blurred SDF shadows.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum M3Elevation {
    Level0,
    Level1,
    Level2,
    Level3,
    Level4,
    Level5,
}

impl M3Elevation {
    pub fn shadow(self, cs: &ColorScheme) -> Shadow {
        let dark = cs.is_dark;
        let alpha = |light_a: u8, dark_a: u8| {
            Color32::from_black_alpha(if dark { dark_a } else { light_a })
        };
        match self {
            Self::Level0 => Shadow::NONE,
            Self::Level1 => Shadow {
                offset: [0, 1],
                blur: 4,
                spread: 0,
                color: alpha(22, 85),
            },
            Self::Level2 => Shadow {
                offset: [0, 3],
                blur: 10,
                spread: 0,
                color: alpha(28, 108),
            },
            Self::Level3 => Shadow {
                offset: [0, 6],
                blur: 18,
                spread: 0,
                color: alpha(34, 128),
            },
            Self::Level4 => Shadow {
                offset: [0, 8],
                blur: 24,
                spread: 1,
                color: alpha(40, 145),
            },
            Self::Level5 => Shadow {
                offset: [0, 12],
                blur: 32,
                spread: 1,
                color: alpha(48, 165),
            },
        }
    }

    pub fn paint(self, painter: &egui::Painter, rect: Rect, radius: CornerRadius, cs: &ColorScheme) {
        let sh = self.shadow(cs);
        if sh != Shadow::NONE {
            painter.add(sh.as_shape(rect, radius));
        }
    }
}

/// Named font families wired to real Noto Sans weights + JetBrains Mono on disk.
pub const FONT_REGULAR: &str = "m3_regular";
pub const FONT_MEDIUM: &str = "m3_medium";
pub const FONT_BOLD: &str = "m3_bold";
pub const FONT_BLACK: &str = "m3_black";

/// Material 3 Expressive Typography Scale (real font weights, not synthetic faux bold).
#[derive(Debug, Clone, Copy)]
pub struct M3Type {
    pub scale: f32,
}

impl M3Type {
    pub fn for_compact(compact: bool) -> Self {
        Self {
            scale: if compact { 0.92 } else { 1.0 },
        }
    }

    fn sz(&self, base: f32) -> f32 {
        (base * self.scale).max(10.5)
    }

    fn family(name: &'static str) -> FontFamily {
        FontFamily::Name(name.into())
    }

    pub fn display_small(&self) -> FontId {
        FontId::new(self.sz(30.0), Self::family(FONT_BLACK))
    }

    pub fn headline_large(&self) -> FontId {
        FontId::new(self.sz(26.0), Self::family(FONT_BOLD))
    }

    pub fn headline_medium(&self) -> FontId {
        FontId::new(self.sz(22.0), Self::family(FONT_BOLD))
    }

    pub fn headline_small(&self) -> FontId {
        FontId::new(self.sz(19.0), Self::family(FONT_BOLD))
    }

    pub fn title_large(&self) -> FontId {
        FontId::new(self.sz(18.0), Self::family(FONT_BOLD))
    }

    pub fn title_medium(&self) -> FontId {
        FontId::new(self.sz(15.0), Self::family(FONT_MEDIUM))
    }

    pub fn title_small(&self) -> FontId {
        FontId::new(self.sz(13.5), Self::family(FONT_BOLD))
    }

    pub fn body_large(&self) -> FontId {
        FontId::new(self.sz(14.5), Self::family(FONT_REGULAR))
    }

    pub fn body_medium(&self) -> FontId {
        FontId::new(self.sz(13.5), Self::family(FONT_REGULAR))
    }

    pub fn body_small(&self) -> FontId {
        FontId::new(self.sz(12.0), Self::family(FONT_REGULAR))
    }

    pub fn label_large(&self) -> FontId {
        FontId::new(self.sz(13.5), Self::family(FONT_MEDIUM))
    }

    pub fn label_medium(&self) -> FontId {
        FontId::new(self.sz(12.0), Self::family(FONT_MEDIUM))
    }

    pub fn label_small(&self) -> FontId {
        FontId::new(self.sz(11.0), Self::family(FONT_BOLD))
    }

    pub fn mono_large(&self) -> FontId {
        FontId::monospace(self.sz(16.0))
    }

    pub fn mono_medium(&self) -> FontId {
        FontId::monospace(self.sz(12.5))
    }

    pub fn mono_small(&self) -> FontId {
        FontId::monospace(self.sz(11.0))
    }
}

/// Real Comfortable vs Compact metrics (affects padding, radii, controls, type, icons, nav height).
#[derive(Debug, Clone, Copy)]
pub struct M3Density {
    pub compact: bool,
    pub page_pad: f32,
    pub section_gap: f32,
    pub card_pad: f32,
    pub card_radius: f32,
    pub group_outer_radius: f32,
    pub group_inner_radius: f32,
    pub group_item_gap: f32,
    pub top_bar_h: f32,
    pub float_nav_h: f32,
    pub float_nav_bottom_margin: f32,
    pub bottom_clear: f32,
    pub icon_size: f32,
    pub control_h: f32,
    pub ty: M3Type,
}

impl M3Density {
    pub fn for_compact(compact: bool) -> Self {
        if compact {
            Self {
                compact: true,
                page_pad: 16.0,
                section_gap: 12.0,
                card_pad: 14.0,
                card_radius: 20.0,
                group_outer_radius: 18.0,
                group_inner_radius: 4.0,
                group_item_gap: 2.0,
                top_bar_h: 52.0,
                float_nav_h: 52.0,
                float_nav_bottom_margin: 12.0,
                bottom_clear: 78.0,
                icon_size: 18.0,
                control_h: 34.0,
                ty: M3Type::for_compact(true),
            }
        } else {
            Self {
                compact: false,
                page_pad: 26.0,
                section_gap: 18.0,
                card_pad: 20.0,
                card_radius: 28.0,
                group_outer_radius: 24.0,
                group_inner_radius: 5.0,
                group_item_gap: 3.0,
                top_bar_h: 60.0,
                float_nav_h: 64.0,
                float_nav_bottom_margin: 18.0,
                bottom_clear: 100.0,
                icon_size: 21.0,
                control_h: 40.0,
                ty: M3Type::for_compact(false),
            }
        }
    }

    pub fn card_margin(&self) -> Margin {
        Margin::same(self.card_pad.round() as i8)
    }
}

/// Loads real Noto Sans weight files (400/500/700/900) and JetBrains Mono from disk.
pub fn install_fonts(ctx: &egui::Context) {
    let mut fonts = FontDefinitions::default();
    let prop_weights = [
        (FONT_REGULAR, "/usr/share/fonts/noto/NotoSans-Regular.ttf"),
        (FONT_MEDIUM, "/usr/share/fonts/noto/NotoSans-Medium.ttf"),
        (FONT_BOLD, "/usr/share/fonts/noto/NotoSans-Bold.ttf"),
        (FONT_BLACK, "/usr/share/fonts/noto/NotoSans-Black.ttf"),
    ];
    let fallback_prop = [
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    ];
    let mut fallback_loaded = None;
    for path in fallback_prop {
        if Path::new(path).exists() {
            if let Ok(bytes) = std::fs::read(path) {
                fallback_loaded = Some(bytes);
                break;
            }
        }
    }

    for (family_name, path) in prop_weights {
        let bytes_opt = if Path::new(path).exists() {
            std::fs::read(path).ok()
        } else {
            fallback_loaded.clone()
        };
        if let Some(bytes) = bytes_opt {
            let key = format!("data_{family_name}");
            fonts
                .font_data
                .insert(key.clone(), Arc::new(FontData::from_owned(bytes)));
            let mut chain = vec![key.clone()];
            if let Some(default_prop) = fonts.families.get(&FontFamily::Proportional) {
                chain.extend(default_prop.iter().cloned());
            }
            fonts
                .families
                .insert(FontFamily::Name(family_name.into()), chain);
            if family_name == FONT_REGULAR {
                fonts
                    .families
                    .entry(FontFamily::Proportional)
                    .or_default()
                    .insert(0, key);
            }
        }
    }

    let mono_candidates = [
        ("m3_mono_noto", "/usr/share/fonts/noto/NotoSansMono-Regular.ttf"),
        ("m3_mono_jb", "/usr/share/fonts/TTF/JetBrainsMonoNLNerdFont-Regular.ttf"),
    ];
    for (name, path) in mono_candidates {
        if Path::new(path).exists() {
            if let Ok(bytes) = std::fs::read(path) {
                fonts
                    .font_data
                    .insert(name.to_owned(), Arc::new(FontData::from_owned(bytes)));
                fonts
                    .families
                    .entry(FontFamily::Monospace)
                    .or_default()
                    .insert(0, name.to_owned());
                break;
            }
        }
    }

    ctx.set_fonts(fonts);
}

/// Applies the Material 3 Expressive theme, spacing, scrollbars, and motion settings to `egui::Context`.
pub fn apply_m3_theme(ctx: &egui::Context, cs: &ColorScheme, compact: bool, animations: bool) {
    let mut visuals = if cs.is_dark {
        Visuals::dark()
    } else {
        Visuals::light()
    };
    let dm = M3Density::for_compact(compact);

    visuals.panel_fill = cs.surface;
    visuals.window_fill = cs.surface_container_high;
    visuals.extreme_bg_color = cs.surface_container_lowest;
    visuals.faint_bg_color = cs.surface_container_low;
    visuals.hyperlink_color = cs.primary;
    visuals.warn_fg_color = cs.tertiary;
    visuals.error_fg_color = cs.error;
    visuals.override_text_color = Some(cs.on_surface);

    visuals.selection.bg_fill = cs.primary_container;
    visuals.selection.stroke = Stroke::new(1.0, cs.on_primary_container);

    visuals.window_corner_radius = M3Shape::uniform(M3Shape::EXTRA_LARGE);
    visuals.window_stroke = Stroke::NONE;
    visuals.window_shadow = M3Elevation::Level3.shadow(cs);
    visuals.popup_shadow = M3Elevation::Level2.shadow(cs);
    visuals.menu_corner_radius = M3Shape::uniform(M3Shape::LARGE);

    visuals.widgets.noninteractive.bg_fill = cs.surface_container_low;
    visuals.widgets.noninteractive.bg_stroke = Stroke::NONE;
    visuals.widgets.noninteractive.fg_stroke = Stroke::new(1.0, cs.on_surface);
    visuals.widgets.noninteractive.corner_radius = M3Shape::uniform(M3Shape::MEDIUM);

    visuals.widgets.inactive.bg_fill = cs.surface_container_high;
    visuals.widgets.inactive.bg_stroke = Stroke::NONE;
    visuals.widgets.inactive.fg_stroke = Stroke::new(1.0, cs.on_surface);
    visuals.widgets.inactive.corner_radius = M3Shape::uniform(M3Shape::LARGE);

    visuals.widgets.hovered.bg_fill = cs.surface_container_highest;
    visuals.widgets.hovered.bg_stroke = Stroke::NONE;
    visuals.widgets.hovered.fg_stroke = Stroke::new(1.0, cs.on_surface);
    visuals.widgets.hovered.corner_radius = M3Shape::uniform(M3Shape::LARGE);

    visuals.widgets.active.bg_fill = cs.secondary_container;
    visuals.widgets.active.bg_stroke = Stroke::NONE;
    visuals.widgets.active.fg_stroke = Stroke::new(1.0, cs.on_secondary_container);
    visuals.widgets.active.corner_radius = M3Shape::uniform(M3Shape::MEDIUM);

    visuals.widgets.open.bg_fill = cs.surface_container_highest;
    visuals.widgets.open.bg_stroke = Stroke::NONE;
    visuals.widgets.open.fg_stroke = Stroke::new(1.0, cs.on_surface);
    visuals.widgets.open.corner_radius = M3Shape::uniform(M3Shape::LARGE);

    ctx.set_visuals(visuals);
    for th in [egui::Theme::Dark, egui::Theme::Light] {
        ctx.style_mut_of(th, |style| {
            style.animation_time = if animations { 0.22 } else { 0.0 };
            style.spacing.item_spacing = egui::vec2(8.0, 8.0);
            style.spacing.button_padding = egui::vec2(16.0, 10.0);
            style.spacing.interact_size = egui::vec2(dm.control_h, dm.control_h);
            style.spacing.scroll = egui::style::ScrollStyle::floating();
            style.spacing.scroll.bar_width = 6.0;
            style.spacing.scroll.handle_min_length = 36.0;
            style.spacing.scroll.bar_inner_margin = 4.0;
            style.spacing.scroll.bar_outer_margin = 3.0;
            style.interaction.selectable_labels = false;
            style.text_styles.insert(egui::TextStyle::Body, dm.ty.body_medium());
            style.text_styles.insert(egui::TextStyle::Button, dm.ty.label_large());
            style.text_styles.insert(egui::TextStyle::Heading, dm.ty.headline_small());
            style.text_styles.insert(egui::TextStyle::Small, dm.ty.label_small());
            style.text_styles.insert(egui::TextStyle::Monospace, dm.ty.mono_medium());
        });
    }
}
