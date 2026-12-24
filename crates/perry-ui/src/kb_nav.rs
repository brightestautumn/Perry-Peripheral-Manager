//! Unified keyboard navigation, focus-visible ring, and auto-scroll state shared
//! across `perry-ui` widgets and `perry-app`.

use egui::{Context, CornerRadius, Id, Rect, Response, Stroke, StrokeKind, Ui, vec2};

fn in_page_key() -> Id {
    Id::unique("perry_kb_in_page")
}

fn first_item_key() -> Id {
    Id::unique("perry_kb_first_page_item")
}

fn preferred_first_item_key() -> Id {
    Id::unique("perry_kb_preferred_first_item")
}

fn slider_edit_key() -> Id {
    Id::unique("perry_kb_slider_edit_id")
}

fn kb_visible_key() -> Id {
    Id::unique("perry_kb_focus_visible")
}

/// Marks whether focus indicators should be shown (true after Arrow/Tab/Enter, false after mouse click).
pub fn set_kb_focus_visible(ctx: &Context, visible: bool) {
    ctx.data_mut(|d| d.insert_temp(kb_visible_key(), visible));
}

pub fn is_kb_focus_visible(ctx: &Context) -> bool {
    ctx.data(|d| d.get_temp::<bool>(kb_visible_key()).unwrap_or(false))
}

/// Marks entry into the active page content scope (`CentralPanel`).
pub fn begin_page_focus_scope(ctx: &Context) {
    ctx.data_mut(|d| {
        d.insert_temp(in_page_key(), true);
        d.remove::<Id>(first_item_key());
        d.remove::<Id>(preferred_first_item_key());
    });
}

/// Closes the active page content scope and returns the preferred first focusable item
/// (falling back to the first registered interactive widget inside the page).
pub fn end_page_focus_scope(ctx: &Context) -> Option<Id> {
    ctx.data_mut(|d| {
        d.insert_temp(in_page_key(), false);
        d.get_temp::<Id>(preferred_first_item_key())
            .or_else(|| d.get_temp::<Id>(first_item_key()))
    })
}

/// Registers a fallback candidate for "first item on page" inside `CentralPanel`.
pub fn record_page_focus_candidate(ctx: &Context, id: Id) {
    ctx.data_mut(|d| {
        if d.get_temp::<bool>(in_page_key()).unwrap_or(false)
            && d.get_temp::<Id>(first_item_key()).is_none()
        {
            d.insert_temp(first_item_key(), id);
        }
    });
}

/// Explicitly sets the preferred first keyboard focus target for the current page
/// (for example: Profiles[0] on Perf, Browse on Modules, key callout[0] on Controls).
pub fn set_preferred_page_first_focus(ctx: &Context, id: Id) {
    ctx.data_mut(|d| {
        if d.get_temp::<bool>(in_page_key()).unwrap_or(false)
            && d.get_temp::<Id>(preferred_first_item_key()).is_none()
        {
            d.insert_temp(preferred_first_item_key(), id);
        }
    });
}

/// Draws the single canonical Perry keyboard focus ring (`cs.secondary`) strictly when
/// keyboard navigation is active and scrolls the focused widget into view on focus gain.
pub fn paint_kb_focus_and_scroll(
    ui: &Ui,
    resp: &Response,
    rect: Rect,
    cr: CornerRadius,
    editing: bool,
    cs: &crate::color::ColorScheme,
) {
    let focused = resp.has_focus();
    if !focused && !editing {
        return;
    }
    if !editing && !is_kb_focus_visible(ui.ctx()) {
        return;
    }
    if resp.gained_focus() {
        ui.scroll_to_rect(rect.expand2(vec2(10.0, 28.0)), None);
    }
    let width = if editing { 3.0 } else { 2.2 };
    ui.painter()
        .rect_stroke(rect, cr, Stroke::new(width, cs.secondary), StrokeKind::Inside);
}

/// Circular variant of `paint_kb_focus_and_scroll` (used by color wheel).
pub fn paint_kb_focus_circle_and_scroll(
    ui: &Ui,
    resp: &Response,
    rect: Rect,
    cs: &crate::color::ColorScheme,
) {
    if !resp.has_focus() || !is_kb_focus_visible(ui.ctx()) {
        return;
    }
    if resp.gained_focus() {
        ui.scroll_to_rect(rect.expand2(vec2(10.0, 28.0)), None);
    }
    ui.painter()
        .circle_stroke(rect.center(), rect.width().min(rect.height()) * 0.5 + 2.0, Stroke::new(2.2, cs.secondary));
}

pub fn active_slider_edit(ctx: &Context) -> Option<Id> {
    ctx.data(|d| d.get_temp::<Id>(slider_edit_key()))
}

pub fn has_active_slider_edit(ctx: &Context) -> bool {
    active_slider_edit(ctx).is_some()
}

pub fn is_slider_editing(ctx: &Context, id: Id) -> bool {
    active_slider_edit(ctx) == Some(id)
}

pub fn set_active_slider_edit(ctx: &Context, id: Option<Id>) {
    ctx.data_mut(|d| {
        if let Some(target) = id {
            d.insert_temp(slider_edit_key(), target);
        } else {
            d.remove::<Id>(slider_edit_key());
        }
    });
}

pub fn take_active_slider_edit(ctx: &Context) -> Option<Id> {
    ctx.data_mut(|d| {
        let val = d.get_temp::<Id>(slider_edit_key());
        if val.is_some() {
            d.remove::<Id>(slider_edit_key());
        }
        val
    })
}
