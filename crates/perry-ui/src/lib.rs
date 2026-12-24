pub mod color;
pub mod components;
pub mod icons;
pub mod kb_nav;
mod lucide_data;
pub mod motion;
pub mod system_theme;
pub mod theme;
pub mod tokens;

pub use color::{AppTheme, ColorPalette, ColorScheme, StateLayer, blend_over, lerp_color};
pub use components::*;
pub use icons::{IconKind, paint_brand_mark, paint_icon};
pub use kb_nav::{
    active_slider_edit, begin_page_focus_scope, clear_last_scrolled_focus, end_page_focus_scope,
    has_active_slider_edit, is_kb_focus_visible, is_slider_editing, paint_kb_focus_and_scroll,
    paint_kb_focus_circle_and_scroll, record_page_focus_candidate, set_active_slider_edit,
    set_kb_focus_visible, set_preferred_page_first_focus, take_active_slider_edit,
};
pub use motion::{
    SpringSpec, emphasized_decelerate, motion_enabled, set_motion_enabled, spring_animate,
    spring_bool,
};
pub use theme::{PerryTheme, ThemeLabels};
pub use tokens::{
    FONT_BLACK, FONT_BOLD, FONT_MEDIUM, FONT_REGULAR, M3Density, M3Elevation, M3Shape, M3Type,
    apply_m3_theme, install_fonts,
};
