use crate::lucide_data::lucide_body;
use egui::{Color32, ColorImage, Painter, Pos2, Rect, TextureHandle, TextureOptions, pos2, vec2};
use resvg::tiny_skia::{Pixmap, Transform};
use resvg::usvg;
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

/// Single-source official **Lucide** icon set (`https://github.com/lucide-icons/lucide`, ISC License).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum IconKind {
    Devices,
    Module,
    Settings,
    ArrowBack,
    Add,
    Close,
    Check,
    Search,
    Sync,
    Shield,
    Tune,
    Palette,
    Speed,
    Macro,
    Info,
    Delete,
    Edit,
    Upload,
    Download,
    Play,
    Stop,
    Record,
    ChevronRight,
    ChevronDown,
    Copy,
    Folder,
    Link,
    Terminal,
    Warning,
    CheckCircle,
    Restart,
    Crosshair,
    Layers,
    Brightness,
    Keyboard,
    Mouse,
    Controller,
    Headset,
    Memory,
    Bolt,
    Sparkle,
    MoreHoriz,
    ExternalLink,
    GitHub,
}

const ICON_TEX_PX: u32 = 48;

fn icon_cache() -> &'static Mutex<HashMap<IconKind, Option<TextureHandle>>> {
    static CACHE: OnceLock<Mutex<HashMap<IconKind, Option<TextureHandle>>>> = OnceLock::new();
    CACHE.get_or_init(|| Mutex::new(HashMap::new()))
}

fn rasterize_lucide(ctx: &egui::Context, kind: IconKind) -> Option<TextureHandle> {
    let body = lucide_body(kind);
    let fill = match kind {
        IconKind::Record | IconKind::Play | IconKind::Stop => "white",
        _ => "none",
    };
    let stroke = match kind {
        IconKind::Record | IconKind::Play | IconKind::Stop => "none",
        _ => "white",
    };
    let svg = format!(
        r#"<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="{fill}" stroke="{stroke}" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">{body}</svg>"#
    );
    let opts = usvg::Options::default();
    let resolvers = usvg::Resolvers::default();
    let tree = usvg::Tree::from_str(&svg, &opts, &resolvers).ok()?;
    let mut pixmap = Pixmap::new(ICON_TEX_PX, ICON_TEX_PX)?;
    let scale = ICON_TEX_PX as f32 / 24.0;
    resvg::render(&tree, Transform::from_scale(scale, scale), &mut pixmap.as_mut());
    let pixels: Vec<Color32> = pixmap
        .pixels()
        .iter()
        .map(|px| Color32::from_rgba_premultiplied(px.red(), px.green(), px.blue(), px.alpha()))
        .collect();
    let img = ColorImage::new([ICON_TEX_PX as usize, ICON_TEX_PX as usize], pixels);
    Some(ctx.load_texture(format!("lucide:{kind:?}"), img, TextureOptions::LINEAR))
}

pub fn paint_icon(painter: &Painter, center: Pos2, size: f32, kind: IconKind, color: Color32) {
    let ctx = painter.ctx();
    let tex_opt = {
        let mut cache = icon_cache().lock().unwrap_or_else(|e| e.into_inner());
        cache
            .entry(kind)
            .or_insert_with(|| rasterize_lucide(ctx, kind))
            .clone()
    };
    if let Some(tex) = tex_opt {
        let rect = Rect::from_center_size(center, vec2(size, size));
        painter.image(
            tex.id(),
            rect,
            Rect::from_min_max(pos2(0.0, 0.0), pos2(1.0, 1.0)),
            color,
        );
    }
}

/// Compatibility helper rendering the brand mark from the same Lucide icon set.
pub fn paint_brand_mark(painter: &Painter, center: Pos2, size: f32, fg: Color32) {
    paint_icon(painter, center, size, IconKind::Controller, fg);
}
