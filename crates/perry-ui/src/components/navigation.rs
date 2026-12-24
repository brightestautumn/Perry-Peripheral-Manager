use crate::color::{ColorScheme, StateLayer, lerp_color};
use crate::icons::{IconKind, paint_icon};
use crate::motion::{SpringSpec, motion_enabled, spring_animate, spring_bool};
use crate::tokens::{M3Density, M3Elevation, M3Shape};
use egui::{CursorIcon, Id, Rect, Sense, Ui, pos2, vec2};

/// Destination descriptor for Metrolist-style **Floating Pill Navigation Toolbar**.
#[derive(Clone, Copy)]
pub struct NavDestination<'a> {
    pub label: &'a str,
    pub icon: IconKind,
}

/// Official Material 3 Expressive **Floating Navigation Toolbar** (inspired directly by Metrolist!).
///
/// Features:
/// - `64dp` (Comfy) / `52dp` (Compact) elevated pill container (`surfaceContainerHigh`, `Level3` shadow).
/// - Spring-animated sliding **active pill indicator** (`primaryContainer` / `secondaryContainer`) with `DEFAULT_SPATIAL` physics.
/// - Clean icon + label per item, zero clutter, pointer cursor, state layers.
pub fn m3_floating_nav_bar(
    ui: &mut Ui,
    id: Id,
    items: &[NavDestination<'_>],
    selected_idx: usize,
    center_x: f32,
    bottom_y: f32,
    cs: &ColorScheme,
    dm: &M3Density,
) -> Option<usize> {
    if items.is_empty() {
        return None;
    }
    let count = items.len();
    let h = dm.float_nav_h;
    let pad_x = if dm.compact { 6.0 } else { 8.0 };
    let pad_y = if dm.compact { 6.0 } else { 8.0 };
    let pill_h = h - pad_y * 2.0;

    // Measure item widths cleanly (generous pill width for desktop clarity).
    let font = dm.ty.label_medium();
    let item_w: f32 = items
        .iter()
        .map(|it| {
            let gw = ui
                .painter()
                .layout_no_wrap(it.label.to_owned(), font.clone(), cs.on_surface)
                .size()
                .x;
            gw + if dm.compact { 42.0 } else { 52.0 }
        })
        .fold(88.0f32, f32::max)
        .clamp(88.0, if dm.compact { 126.0 } else { 142.0 });

    let gap = 4.0;
    let total_w = pad_x * 2.0 + item_w * count as f32 + gap * count.saturating_sub(1) as f32;
    let bar_rect = Rect::from_min_size(
        pos2(center_x - total_w * 0.5, bottom_y - h),
        vec2(total_w, h),
    );

    let bar_cr = M3Shape::pill(h);
    M3Elevation::Level3.paint(ui.painter(), bar_rect, bar_cr, cs);
    ui.painter()
        .rect_filled(bar_rect, bar_cr, cs.surface_container_high);

    let enabled_motion = motion_enabled(ui.ctx());
    let slide_idx = spring_animate(
        ui.ctx(),
        id.with("nav_slide"),
        selected_idx as f32,
        SpringSpec::DEFAULT_SPATIAL,
        enabled_motion,
    );

    // High-contrast sliding active capsule (crisp tonal fill, zero neon glow).
    let ind_x = bar_rect.left() + pad_x + slide_idx * (item_w + gap);
    let ind_rect = Rect::from_min_size(pos2(ind_x, bar_rect.top() + pad_y), vec2(item_w, pill_h));
    ui.painter()
        .rect_filled(ind_rect, M3Shape::pill(pill_h), cs.nav_active_bg());

    let mut clicked = None;
    for (i, item) in items.iter().enumerate() {
        let ir = Rect::from_min_size(
            pos2(bar_rect.left() + pad_x + i as f32 * (item_w + gap), bar_rect.top() + pad_y),
            vec2(item_w, pill_h),
        );
        let resp = ui.interact(ir, id.with(("nav_item", i)), Sense::click() - Sense::FOCUSABLE);
        let is_sel = i == selected_idx;
        let hov = spring_bool(
            ui.ctx(),
            id.with(("nav_hov", i)),
            resp.hovered() && !is_sel,
            SpringSpec::FAST_EFFECTS,
            enabled_motion,
        );
        if hov > 0.01 {
            ui.painter().rect_filled(
                ir,
                M3Shape::pill(pill_h),
                ColorScheme::with_alpha(cs.on_surface, hov * StateLayer::Hover.opacity()),
            );
        }

        let sel_t = spring_bool(
            ui.ctx(),
            id.with(("nav_sel", i)),
            is_sel,
            SpringSpec::FAST_EFFECTS,
            enabled_motion,
        );
        let fg = lerp_color(cs.on_surface_variant, cs.nav_active_fg(), sel_t);
        let item_font = if is_sel { dm.ty.title_small() } else { font.clone() };
        let icon_sz = if dm.compact { 17.0 } else { 19.0 };
        let g = ui.painter().layout_no_wrap(item.label.to_owned(), item_font, fg);
        let content_w = icon_sz + 7.0 + g.size().x;
        let sx = ir.center().x - content_w * 0.5;
        paint_icon(ui.painter(), pos2(sx + icon_sz * 0.5, ir.center().y), icon_sz, item.icon, fg);
        ui.painter().galley(pos2(sx + icon_sz + 7.0, ir.center().y - g.size().y * 0.5), g, fg);

        if resp.hovered() {
            ui.ctx().set_cursor_icon(CursorIcon::PointingHand);
        }
        // Navbar stays outside arrow-key focus; Tab / Shift+Tab switch pages/tabs directly.
        resp.widget_info(|| {
            egui::WidgetInfo::selected(egui::Role::Tab, ui.is_enabled(), is_sel, item.label)
        });
        if resp.clicked() && !is_sel {
            clicked = Some(i);
        }
    }

    clicked
}

/// Returns the rendered pixel width of `m3_floating_nav_bar` so a paired FAB can position right beside it.
pub fn floating_nav_bar_width(
    painter: &egui::Painter,
    items: &[NavDestination<'_>],
    cs: &ColorScheme,
    dm: &M3Density,
) -> f32 {
    if items.is_empty() {
        return 0.0;
    }
    let pad_x = if dm.compact { 6.0 } else { 8.0 };
    let font = dm.ty.label_medium();
    let item_w: f32 = items
        .iter()
        .map(|it| {
            let gw = painter
                .layout_no_wrap(it.label.to_owned(), font.clone(), cs.on_surface)
                .size()
                .x;
            gw + if dm.compact { 42.0 } else { 52.0 }
        })
        .fold(88.0f32, f32::max)
        .clamp(88.0, if dm.compact { 126.0 } else { 142.0 });
    pad_x * 2.0 + item_w * items.len() as f32 + 4.0 * items.len().saturating_sub(1) as f32
}

/// Clean Metrolist-style **Top App Bar** (transparent over surface; left brand/back+title, right context chip).
pub fn m3_top_app_bar(
    ui: &mut Ui,
    width: f32,
    _cs: &ColorScheme,
    dm: &M3Density,
    left: impl FnOnce(&mut Ui),
    right: impl FnOnce(&mut Ui),
) {
    let (rect, _) = ui.allocate_exact_size(vec2(width, dm.top_bar_h), Sense::hover());
    let l_rect = Rect::from_min_max(rect.min, pos2(rect.left() + width * 0.68, rect.bottom()));
    let r_rect = Rect::from_min_max(pos2(rect.left() + width * 0.68, rect.top()), rect.max);

    let mut l_ui = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(l_rect)
            .layout(egui::Layout::left_to_right(egui::Align::Center)),
    );
    left(&mut l_ui);

    let mut r_ui = ui.new_child(
        egui::UiBuilder::new()
            .max_rect(r_rect)
            .layout(egui::Layout::right_to_left(egui::Align::Center)),
    );
    right(&mut r_ui);
}
