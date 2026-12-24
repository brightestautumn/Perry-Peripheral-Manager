//! Fast pure-CPU rasterizer for `egui::ClippedPrimitive` into a `softbuffer`
//! `0x00RRGGBB` framebuffer. Eliminates OpenGL, EGL, GLVND, Mesa/LLVM, and vendor
//! GPU shader compilers (~95 MB RSS savings on hybrid laptops) while keeping smooth
//! 60+ FPS animations via scanline-span rasterization, solid-rect fast paths,
//! fixed-point gradient/UV stepping, and cached white-texel checks.

use egui::epaint::{ImageData, Mesh, Primitive, Vertex};
use egui::{ClippedPrimitive, Color32, TextureFilter, TextureId, TextureWrapMode, TexturesDelta};
use std::collections::HashMap;

struct SwTexture {
    w: usize,
    h: usize,
    px: Vec<u32>, // packed 0xAARRGGBB (premultiplied sRGBA)
    linear: bool,
    clamp: bool,
    top_left_white: bool,
}

#[inline]
fn pack_argb(c: Color32) -> u32 {
    ((c.a() as u32) << 24) | ((c.r() as u32) << 16) | ((c.g() as u32) << 8) | (c.b() as u32)
}

impl SwTexture {
    #[inline]
    fn wrap_clamp(c: isize, max_idx: isize) -> usize {
        c.clamp(0, max_idx) as usize
    }

    #[inline]
    fn wrap_repeat(mut c: isize, len: isize) -> usize {
        c %= len;
        if c < 0 {
            c += len;
        }
        c as usize
    }

    #[inline]
    fn sample_argb(&self, u: f32, v: f32) -> u32 {
        let w = self.w;
        let h = self.h;
        if w == 0 || h == 0 {
            return 0xFFFF_FFFF;
        }
        if !self.linear {
            let xi = (u * w as f32).floor() as isize;
            let yi = (v * h as f32).floor() as isize;
            let (x, y) = if self.clamp {
                (
                    Self::wrap_clamp(xi, w as isize - 1),
                    Self::wrap_clamp(yi, h as isize - 1),
                )
            } else {
                (Self::wrap_repeat(xi, w as isize), Self::wrap_repeat(yi, h as isize))
            };
            return self.px[y * w + x];
        }

        let fx = u * w as f32 - 0.5;
        let fy = v * h as f32 - 0.5;
        let x0f = fx.floor();
        let y0f = fy.floor();
        let tx = ((fx - x0f) * 256.0) as u32;
        let ty = ((fy - y0f) * 256.0) as u32;
        let itx = 256 - tx;
        let ity = 256 - ty;
        let x0i = x0f as isize;
        let y0i = y0f as isize;

        let (x0, x1, y0, y1) = if self.clamp {
            let mw = w as isize - 1;
            let mh = h as isize - 1;
            (
                Self::wrap_clamp(x0i, mw),
                Self::wrap_clamp(x0i + 1, mw),
                Self::wrap_clamp(y0i, mh),
                Self::wrap_clamp(y0i + 1, mh),
            )
        } else {
            let wi = w as isize;
            let hi = h as isize;
            (
                Self::wrap_repeat(x0i, wi),
                Self::wrap_repeat(x0i + 1, wi),
                Self::wrap_repeat(y0i, hi),
                Self::wrap_repeat(y0i + 1, hi),
            )
        };

        let r0 = y0 * w;
        let r1 = y1 * w;
        let c00 = self.px[r0 + x0];
        let c10 = self.px[r0 + x1];
        let c01 = self.px[r1 + x0];
        let c11 = self.px[r1 + x1];

        let w00 = itx * ity;
        let w10 = tx * ity;
        let w01 = itx * ty;
        let w11 = tx * ty;

        let a = (((c00 >> 24) * w00 + (c10 >> 24) * w10 + (c01 >> 24) * w01 + (c11 >> 24) * w11 + 32768) >> 16) & 0xFF;
        let r = ((((c00 >> 16) & 0xFF) * w00 + ((c10 >> 16) & 0xFF) * w10 + ((c01 >> 16) & 0xFF) * w01 + ((c11 >> 16) & 0xFF) * w11 + 32768) >> 16) & 0xFF;
        let g = ((((c00 >> 8) & 0xFF) * w00 + ((c10 >> 8) & 0xFF) * w10 + ((c01 >> 8) & 0xFF) * w01 + ((c11 >> 8) & 0xFF) * w11 + 32768) >> 16) & 0xFF;
        let b = (((c00 & 0xFF) * w00 + (c10 & 0xFF) * w10 + (c01 & 0xFF) * w01 + (c11 & 0xFF) * w11 + 32768) >> 16) & 0xFF;
        (a << 24) | (r << 16) | (g << 8) | b
    }
}

#[derive(Default)]
pub struct SwRenderer {
    textures: HashMap<TextureId, SwTexture>,
    backdrop_key: u64,
    backdrop_size: (usize, usize),
    backdrop_px: Vec<u32>,
}

fn hash_mesh_bg(prim: &ClippedPrimitive, tex: Option<&SwTexture>) -> Option<u64> {
    let Primitive::Mesh(mesh) = &prim.primitive else {
        return None;
    };
    if mesh.vertices.is_empty() || mesh.indices.is_empty() {
        return None;
    }
    // Only cache large untextured ambient-backdrop meshes (e.g. radial glow fans).
    if mesh.indices.len() < 120 {
        return None;
    }
    let v0 = mesh.vertices[0];
    if !is_white_uv(tex, v0.uv) {
        return None;
    }
    // Quick FNV-1a signature covering geometry + colors + clip rect.
    let mut h: u64 = 0xcbf2_9ce4_8422_2325;
    let mut mix = |b: u32| {
        h ^= b as u64;
        h = h.wrapping_mul(0x0000_0100_0000_01b3);
    };
    mix(mesh.vertices.len() as u32);
    mix(mesh.indices.len() as u32);
    mix(prim.clip_rect.min.x.to_bits());
    mix(prim.clip_rect.min.y.to_bits());
    mix(prim.clip_rect.max.x.to_bits());
    mix(prim.clip_rect.max.y.to_bits());
    let step = (mesh.vertices.len() / 16).max(1);
    for v in mesh.vertices.iter().step_by(step) {
        if !is_white_uv(tex, v.uv) {
            return None;
        }
        mix(v.pos.x.to_bits());
        mix(v.pos.y.to_bits());
        mix(pack_argb(v.color));
    }
    Some(h)
}

impl SwRenderer {
    pub fn apply_textures_delta(&mut self, delta: &TexturesDelta) {
        for (id, deltas) in &delta.set {
            for img_delta in deltas {
                let ImageData::Color(color_img) = &img_delta.image;
                let [iw, ih] = color_img.resolution();
                let linear = img_delta.options.magnification == TextureFilter::Linear
                    || img_delta.options.minification == TextureFilter::Linear;
                let clamp = img_delta.options.wrap_mode == TextureWrapMode::ClampToEdge;
                let src = color_img.pixels();
                if let Some([px, py]) = img_delta.pos {
                    if let Some(tex) = self.textures.get_mut(id) {
                        tex.linear = linear;
                        tex.clamp = clamp;
                        for row in 0..ih {
                            let dy = py + row;
                            if dy >= tex.h {
                                break;
                            }
                            let src_off = row * iw;
                            let dst_off = dy * tex.w + px;
                            let copy_w = iw.min(tex.w.saturating_sub(px));
                            for k in 0..copy_w {
                                tex.px[dst_off + k] = pack_argb(src[src_off + k]);
                            }
                        }
                        tex.top_left_white = tex.px.first().copied() == Some(0xFFFF_FFFF);
                    }
                } else {
                    let px: Vec<u32> = src.iter().map(|&c| pack_argb(c)).collect();
                    let top_left_white = px.first().copied() == Some(0xFFFF_FFFF);
                    self.textures.insert(
                        *id,
                        SwTexture {
                            w: iw,
                            h: ih,
                            px,
                            linear,
                            clamp,
                            top_left_white,
                        },
                    );
                }
            }
        }
        for id in &delta.free {
            self.textures.remove(id);
        }
    }

    pub fn render_frame(
        &mut self,
        primitives: &[ClippedPrimitive],
        ppp: f32,
        clear: Color32,
        fb_w: usize,
        fb_h: usize,
        out: &mut [u32],
    ) {
        let len = fb_w * fb_h;
        if out.len() < len || fb_w == 0 || fb_h == 0 {
            return;
        }
        let clear_packed = pack_rgb(clear.r() as u32, clear.g() as u32, clear.b() as u32);

        // Skip redundant leading full-screen opaque background rect + cache static radial-glow backdrop.
        let mut start_idx = 0usize;
        if let Some(first) = primitives.first() {
            if let Primitive::Mesh(m) = &first.primitive {
                if m.indices.len() == 6
                    && m.vertices.len() == 4
                    && m.vertices.iter().all(|v| v.color == clear && is_white_uv(self.textures.get(&m.texture_id), v.uv))
                {
                    start_idx = 1;
                }
            }
        }

        let mut bg_end = start_idx;
        let mut bg_key = clear_packed as u64 ^ (ppp.to_bits() as u64).rotate_left(17);
        while bg_end < primitives.len() && bg_end < start_idx + 3 {
            let p = &primitives[bg_end];
            let tex = match &p.primitive {
                Primitive::Mesh(m) => self.textures.get(&m.texture_id),
                _ => None,
            };
            if let Some(mh) = hash_mesh_bg(p, tex) {
                bg_key = bg_key.wrapping_mul(0x0000_0100_0000_01b3) ^ mh;
                bg_end += 1;
            } else {
                break;
            }
        }

        if bg_end > start_idx {
            if self.backdrop_size == (fb_w, fb_h) && self.backdrop_key == bg_key && self.backdrop_px.len() == len {
                out[..len].copy_from_slice(&self.backdrop_px);
            } else {
                out[..len].fill(clear_packed);
                for prim in &primitives[start_idx..bg_end] {
                    let Primitive::Mesh(mesh) = &prim.primitive else { continue };
                    let clip = prim.clip_rect;
                    let cx0 = (clip.min.x * ppp).floor().clamp(0.0, fb_w as f32) as usize;
                    let cy0 = (clip.min.y * ppp).floor().clamp(0.0, fb_h as f32) as usize;
                    let cx1 = (clip.max.x * ppp).ceil().clamp(0.0, fb_w as f32) as usize;
                    let cy1 = (clip.max.y * ppp).ceil().clamp(0.0, fb_h as f32) as usize;
                    if cx0 < cx1 && cy0 < cy1 {
                        rasterize_mesh(mesh, self.textures.get(&mesh.texture_id), ppp, cx0, cy0, cx1, cy1, fb_w, out);
                    }
                }
                self.backdrop_px.resize(len, 0);
                self.backdrop_px.copy_from_slice(&out[..len]);
                self.backdrop_size = (fb_w, fb_h);
                self.backdrop_key = bg_key;
            }
            start_idx = bg_end;
        } else {
            out[..len].fill(clear_packed);
        }

        for prim in &primitives[start_idx..] {
            let Primitive::Mesh(mesh) = &prim.primitive else {
                continue;
            };
            let clip = prim.clip_rect;
            let cx0 = (clip.min.x * ppp).floor().clamp(0.0, fb_w as f32) as usize;
            let cy0 = (clip.min.y * ppp).floor().clamp(0.0, fb_h as f32) as usize;
            let cx1 = (clip.max.x * ppp).ceil().clamp(0.0, fb_w as f32) as usize;
            let cy1 = (clip.max.y * ppp).ceil().clamp(0.0, fb_h as f32) as usize;
            if cx0 >= cx1 || cy0 >= cy1 {
                continue;
            }
            let tex = self.textures.get(&mesh.texture_id);
            rasterize_mesh(mesh, tex, ppp, cx0, cy0, cx1, cy1, fb_w, out);
        }
    }
}

#[inline]
fn pack_rgb(r: u32, g: u32, b: u32) -> u32 {
    (r << 16) | (g << 8) | b
}

#[inline]
fn div255(x: u32) -> u32 {
    (x + 1 + (x >> 8)) >> 8
}

#[inline]
fn blend_premul(dst: u32, sr: u32, sg: u32, sb: u32, sa: u32) -> u32 {
    let inv = 255 - sa;
    let dr = (dst >> 16) & 0xFF;
    let dg = (dst >> 8) & 0xFF;
    let db = dst & 0xFF;
    let r = sr + div255(dr * inv);
    let g = sg + div255(dg * inv);
    let b = sb + div255(db * inv);
    pack_rgb(r.min(255), g.min(255), b.min(255))
}

#[inline]
fn is_white_uv(tex: Option<&SwTexture>, uv: egui::Pos2) -> bool {
    match tex {
        None => true,
        Some(t) => t.top_left_white && uv.x == 0.0 && uv.y == 0.0,
    }
}

/// Fast path for axis-aligned solid-color quad pairs (most cards, pills, backgrounds, bars).
#[inline]
fn try_fill_solid_rect_pair(
    verts: &[Vertex],
    i0: usize, i1: usize, i2: usize,
    j0: usize, j1: usize, j2: usize,
    tex: Option<&SwTexture>,
    ppp: f32,
    cx0: usize, cy0: usize, cx1: usize, cy1: usize,
    fb_w: usize,
    out: &mut [u32],
) -> bool {
    let v = [verts[i0], verts[i1], verts[i2], verts[j0], verts[j1], verts[j2]];
    let col = v[0].color;
    let uv0 = v[0].uv;
    if !is_white_uv(tex, uv0) {
        return false;
    }
    for k in 1..6 {
        if v[k].color != col || v[k].uv != uv0 {
            return false;
        }
    }
    let mut min_x = v[0].pos.x;
    let mut max_x = min_x;
    let mut min_y = v[0].pos.y;
    let mut max_y = min_y;
    for k in 1..6 {
        min_x = min_x.min(v[k].pos.x);
        max_x = max_x.max(v[k].pos.x);
        min_y = min_y.min(v[k].pos.y);
        max_y = max_y.max(v[k].pos.y);
    }
    // Every vertex must sit on one of the 4 corners (axis-aligned rectangle).
    for k in 0..6 {
        let on_x = (v[k].pos.x - min_x).abs() < 1e-3 || (v[k].pos.x - max_x).abs() < 1e-3;
        let on_y = (v[k].pos.y - min_y).abs() < 1e-3 || (v[k].pos.y - max_y).abs() < 1e-3;
        if !on_x || !on_y {
            return false;
        }
    }
    let x0 = (min_x * ppp).round().max(cx0 as f32) as usize;
    let x1 = (max_x * ppp).round().min(cx1 as f32) as usize;
    let y0 = (min_y * ppp).round().max(cy0 as f32) as usize;
    let y1 = (max_y * ppp).round().min(cy1 as f32) as usize;
    if x0 >= x1 || y0 >= y1 {
        return true;
    }
    let sa = col.a() as u32;
    if sa == 0 {
        return true;
    }
    let sr = col.r() as u32;
    let sg = col.g() as u32;
    let sb = col.b() as u32;
    if sa >= 255 {
        let packed = pack_rgb(sr, sg, sb);
        for y in y0..y1 {
            let off = y * fb_w;
            out[off + x0..off + x1].fill(packed);
        }
    } else {
        let inv = 255 - sa;
        for y in y0..y1 {
            let off = y * fb_w;
            for p in &mut out[off + x0..off + x1] {
                let d = *p;
                let dr = (d >> 16) & 0xFF;
                let dg = (d >> 8) & 0xFF;
                let db = d & 0xFF;
                let r = (sr + div255(dr * inv)).min(255);
                let g = (sg + div255(dg * inv)).min(255);
                let b = (sb + div255(db * inv)).min(255);
                *p = (r << 16) | (g << 8) | b;
            }
        }
    }
    true
}

fn rasterize_mesh(
    mesh: &Mesh,
    tex: Option<&SwTexture>,
    ppp: f32,
    cx0: usize,
    cy0: usize,
    cx1: usize,
    cy1: usize,
    fb_w: usize,
    out: &mut [u32],
) {
    let verts = &mesh.vertices;
    let indices = &mesh.indices;
    if verts.is_empty() || indices.len() < 3 {
        return;
    }

    let n = indices.len() / 3;
    let mut t = 0usize;
    while t < n {
        let base = t * 3;
        let i0 = indices[base] as usize;
        let i1 = indices[base + 1] as usize;
        let i2 = indices[base + 2] as usize;
        if i0 >= verts.len() || i1 >= verts.len() || i2 >= verts.len() {
            t += 1;
            continue;
        }
        // Pair-detect solid axis-aligned rectangles for memset-speed fills.
        if t + 1 < n {
            let nb = base + 3;
            let j0 = indices[nb] as usize;
            let j1 = indices[nb + 1] as usize;
            let j2 = indices[nb + 2] as usize;
            if j0 < verts.len()
                && j1 < verts.len()
                && j2 < verts.len()
                && try_fill_solid_rect_pair(
                    verts, i0, i1, i2, j0, j1, j2, tex, ppp, cx0, cy0, cx1, cy1, fb_w, out,
                )
            {
                t += 2;
                continue;
            }
        }

        let v0 = verts[i0];
        let v1 = verts[i1];
        let v2 = verts[i2];
        rasterize_triangle(v0, v1, v2, tex, ppp, cx0, cy0, cx1, cy1, fb_w, out);
        t += 1;
    }
}

#[derive(Clone, Copy)]
struct TriV {
    x: f32,
    y: f32,
    u: f32,
    v: f32,
    r: f32,
    g: f32,
    b: f32,
    a: f32,
}

#[inline]
fn to_triv(vt: Vertex, ppp: f32) -> TriV {
    TriV {
        x: vt.pos.x * ppp,
        y: vt.pos.y * ppp,
        u: vt.uv.x,
        v: vt.uv.y,
        r: vt.color.r() as f32,
        g: vt.color.g() as f32,
        b: vt.color.b() as f32,
        a: vt.color.a() as f32,
    }
}

/// Computes exact horizontal span `[x0, x1)` for a sorted-by-Y triangle half using
/// top-left edge semantics (pixel centers at `y + 0.5`, `x + 0.5`).
#[inline]
fn scan_edge_x(ax: f32, ay: f32, bx: f32, by: f32, sy: f32) -> f32 {
    ax + (bx - ax) * ((sy - ay) / (by - ay))
}

#[allow(clippy::too_many_arguments)]
fn rasterize_triangle(
    va: Vertex, vb: Vertex, vc: Vertex,
    tex: Option<&SwTexture>,
    ppp: f32,
    cx0: usize, cy0: usize, cx1: usize, cy1: usize,
    fb_w: usize,
    out: &mut [u32],
) {
    let mut p0 = to_triv(va, ppp);
    let mut p1 = to_triv(vb, ppp);
    let mut p2 = to_triv(vc, ppp);

    // Sort vertices by Y ascending: p0.y <= p1.y <= p2.y.
    if p1.y < p0.y {
        std::mem::swap(&mut p0, &mut p1);
    }
    if p2.y < p1.y {
        std::mem::swap(&mut p1, &mut p2);
        if p1.y < p0.y {
            std::mem::swap(&mut p0, &mut p1);
        }
    }
    let total_h = p2.y - p0.y;
    if total_h < 1e-4 {
        return;
    }

    let y_start = (p0.y - 0.5).ceil().max(cy0 as f32) as isize;
    let y_end = (p2.y - 0.5).ceil().min(cy1 as f32) as isize;
    if y_start >= y_end {
        return;
    }

    let same_col = va.color == vb.color && vb.color == vc.color;
    let same_uv = va.uv == vb.uv && vb.uv == vc.uv;
    let untextured = same_uv && is_white_uv(tex, va.uv);

    // Solid color triangle (untextured OR constant UV).
    if same_col && same_uv {
        let (tr, tg, tb, ta) = if untextured {
            (255u32, 255, 255, 255)
        } else {
            let argb = tex.map(|t| t.sample_argb(va.uv.x, va.uv.y)).unwrap_or(0xFFFF_FFFF);
            ((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, argb >> 24)
        };
        let sr = (tr * va.color.r() as u32 + 127) / 255;
        let sg = (tg * va.color.g() as u32 + 127) / 255;
        let sb = (tb * va.color.b() as u32 + 127) / 255;
        let sa = (ta * va.color.a() as u32 + 127) / 255;
        if sa == 0 {
            return;
        }
        let packed = pack_rgb(sr.min(255), sg.min(255), sb.min(255));
        let inv = 255 - sa;
        let cx0_f = cx0 as f32;
        let cx1_f = cx1 as f32;
        for yi in y_start..y_end {
            let sy = yi as f32 + 0.5;
            let xa = scan_edge_x(p0.x, p0.y, p2.x, p2.y, sy);
            let xb = if sy < p1.y {
                let h = p1.y - p0.y;
                if h < 1e-4 { continue; }
                scan_edge_x(p0.x, p0.y, p1.x, p1.y, sy)
            } else {
                let h = p2.y - p1.y;
                if h < 1e-4 { continue; }
                scan_edge_x(p1.x, p1.y, p2.x, p2.y, sy)
            };
            let (xl, xr) = if xa < xb { (xa, xb) } else { (xb, xa) };
            let x0 = (xl - 0.5).ceil().max(cx0_f) as usize;
            let x1 = (xr - 0.5).ceil().min(cx1_f) as usize;
            if x0 >= x1 {
                continue;
            }
            let off = yi as usize * fb_w;
            if sa >= 255 {
                out[off + x0..off + x1].fill(packed);
            } else {
                for p in &mut out[off + x0..off + x1] {
                    let d = *p;
                    let dr = (d >> 16) & 0xFF;
                    let dg = (d >> 8) & 0xFF;
                    let db = d & 0xFF;
                    let r = (sr + div255(dr * inv)).min(255);
                    let g = (sg + div255(dg * inv)).min(255);
                    let b = (sb + div255(db * inv)).min(255);
                    *p = (r << 16) | (g << 8) | b;
                }
            }
        }
        return;
    }

    // Fast path: pure vertex-color gradient (ambient backdrop radial glows, blurred shadows).
    // Zero texture lookups, zero barycentric edge tests inside the horizontal span!
    if untextured {
        let cx0_f = cx0 as f32;
        let cx1_f = cx1 as f32;
        for yi in y_start..y_end {
            let sy = yi as f32 + 0.5;
            let ta = (sy - p0.y) / total_h;
            let ax = p0.x + (p2.x - p0.x) * ta;
            let ar = p0.r + (p2.r - p0.r) * ta;
            let ag = p0.g + (p2.g - p0.g) * ta;
            let ab = p0.b + (p2.b - p0.b) * ta;
            let aa = p0.a + (p2.a - p0.a) * ta;

            let (bx, br, bg, bb, ba) = if sy < p1.y {
                let h = p1.y - p0.y;
                if h < 1e-4 { continue; }
                let tb = (sy - p0.y) / h;
                (
                    p0.x + (p1.x - p0.x) * tb,
                    p0.r + (p1.r - p0.r) * tb,
                    p0.g + (p1.g - p0.g) * tb,
                    p0.b + (p1.b - p0.b) * tb,
                    p0.a + (p1.a - p0.a) * tb,
                )
            } else {
                let h = p2.y - p1.y;
                if h < 1e-4 { continue; }
                let tb = (sy - p1.y) / h;
                (
                    p1.x + (p2.x - p1.x) * tb,
                    p1.r + (p2.r - p1.r) * tb,
                    p1.g + (p2.g - p1.g) * tb,
                    p1.b + (p2.b - p1.b) * tb,
                    p1.a + (p2.a - p1.a) * tb,
                )
            };

            let (xl, rl, gl, bl, al, xr, rr, gr, br_, ar_) = if ax < bx {
                (ax, ar, ag, ab, aa, bx, br, bg, bb, ba)
            } else {
                (bx, br, bg, bb, ba, ax, ar, ag, ab, aa)
            };
            let span = xr - xl;
            if span < 1e-4 {
                continue;
            }
            let x0 = (xl - 0.5).ceil().max(cx0_f) as usize;
            let x1 = (xr - 0.5).ceil().min(cx1_f) as usize;
            if x0 >= x1 {
                continue;
            }
            let inv_s = 1.0 / span;
            let dr_dx = (rr - rl) * inv_s;
            let dg_dx = (gr - gl) * inv_s;
            let db_dx = (br_ - bl) * inv_s;
            let da_dx = (ar_ - al) * inv_s;
            let pre = x0 as f32 + 0.5 - xl;
            let mut r = rl + dr_dx * pre;
            let mut g = gl + dg_dx * pre;
            let mut b = bl + db_dx * pre;
            let mut a = al + da_dx * pre;

            let off = yi as usize * fb_w;
            for p in &mut out[off + x0..off + x1] {
                let sa = a.clamp(0.0, 255.0) as u32;
                if sa > 0 {
                    let sr = r.clamp(0.0, 255.0) as u32;
                    let sg = g.clamp(0.0, 255.0) as u32;
                    let sb = b.clamp(0.0, 255.0) as u32;
                    *p = if sa >= 255 {
                        pack_rgb(sr, sg, sb)
                    } else {
                        blend_premul(*p, sr, sg, sb, sa)
                    };
                }
                r += dr_dx;
                g += dg_dx;
                b += db_dx;
                a += da_dx;
            }
        }
        return;
    }

    // General textured scanline path (text glyphs, icons, color wheel, device artwork).
    let cx0_f = cx0 as f32;
    let cx1_f = cx1 as f32;
    for yi in y_start..y_end {
        let sy = yi as f32 + 0.5;
        let ta = (sy - p0.y) / total_h;
        let ax = p0.x + (p2.x - p0.x) * ta;
        let au = p0.u + (p2.u - p0.u) * ta;
        let av = p0.v + (p2.v - p0.v) * ta;
        let ar = p0.r + (p2.r - p0.r) * ta;
        let ag = p0.g + (p2.g - p0.g) * ta;
        let ab = p0.b + (p2.b - p0.b) * ta;
        let aa = p0.a + (p2.a - p0.a) * ta;

        let (bx, bu, bv, br, bg, bb, ba) = if sy < p1.y {
            let h = p1.y - p0.y;
            if h < 1e-4 { continue; }
            let tb = (sy - p0.y) / h;
            (
                p0.x + (p1.x - p0.x) * tb,
                p0.u + (p1.u - p0.u) * tb,
                p0.v + (p1.v - p0.v) * tb,
                p0.r + (p1.r - p0.r) * tb,
                p0.g + (p1.g - p0.g) * tb,
                p0.b + (p1.b - p0.b) * tb,
                p0.a + (p1.a - p0.a) * tb,
            )
        } else {
            let h = p2.y - p1.y;
            if h < 1e-4 { continue; }
            let tb = (sy - p1.y) / h;
            (
                p1.x + (p2.x - p1.x) * tb,
                p1.u + (p2.u - p1.u) * tb,
                p1.v + (p2.v - p1.v) * tb,
                p1.r + (p2.r - p1.r) * tb,
                p1.g + (p2.g - p1.g) * tb,
                p1.b + (p2.b - p1.b) * tb,
                p1.a + (p2.a - p1.a) * tb,
            )
        };

        let (xl, ul, vl, rl, gl, bl, al, xr, ur, vr, rr, gr, br_, ar_) = if ax < bx {
            (ax, au, av, ar, ag, ab, aa, bx, bu, bv, br, bg, bb, ba)
        } else {
            (bx, bu, bv, br, bg, bb, ba, ax, au, av, ar, ag, ab, aa)
        };
        let span = xr - xl;
        if span < 1e-4 {
            continue;
        }
        let x0 = (xl - 0.5).ceil().max(cx0_f) as usize;
        let x1 = (xr - 0.5).ceil().min(cx1_f) as usize;
        if x0 >= x1 {
            continue;
        }
        let inv_s = 1.0 / span;
        let du_dx = (ur - ul) * inv_s;
        let dv_dx = (vr - vl) * inv_s;
        let dr_dx = (rr - rl) * inv_s;
        let dg_dx = (gr - gl) * inv_s;
        let db_dx = (br_ - bl) * inv_s;
        let da_dx = (ar_ - al) * inv_s;
        let pre = x0 as f32 + 0.5 - xl;
        let mut u = ul + du_dx * pre;
        let mut v = vl + dv_dx * pre;
        let mut r = rl + dr_dx * pre;
        let mut g = gl + dg_dx * pre;
        let mut b = bl + db_dx * pre;
        let mut a = al + da_dx * pre;

        let off = yi as usize * fb_w;
        if same_col {
            let vr_i = va.color.r() as u32;
            let vg_i = va.color.g() as u32;
            let vb_i = va.color.b() as u32;
            let va_i = va.color.a() as u32;
            let col_white = vr_i == 255 && vg_i == 255 && vb_i == 255 && va_i == 255;
            if let Some(t) = tex {
                for p in &mut out[off + x0..off + x1] {
                    let argb = t.sample_argb(u, v);
                    let ta = argb >> 24;
                    if ta > 0 {
                        if col_white {
                            let tr = (argb >> 16) & 0xFF;
                            let tg = (argb >> 8) & 0xFF;
                            let tb = argb & 0xFF;
                            *p = if ta >= 255 {
                                pack_rgb(tr, tg, tb)
                            } else {
                                blend_premul(*p, tr, tg, tb, ta)
                            };
                        } else {
                            let sa = (ta * va_i + 127) / 255;
                            if sa > 0 {
                                let sr = (((argb >> 16) & 0xFF) * vr_i + 127) / 255;
                                let sg = (((argb >> 8) & 0xFF) * vg_i + 127) / 255;
                                let sb = ((argb & 0xFF) * vb_i + 127) / 255;
                                *p = if sa >= 255 {
                                    pack_rgb(sr, sg, sb)
                                } else {
                                    blend_premul(*p, sr, sg, sb, sa)
                                };
                            }
                        }
                    }
                    u += du_dx;
                    v += dv_dx;
                }
            }
        } else if let Some(t) = tex {
            for p in &mut out[off + x0..off + x1] {
                let argb = t.sample_argb(u, v);
                let ta = argb >> 24;
                if ta > 0 {
                    let sa = (ta * a.clamp(0.0, 255.0) as u32 + 127) / 255;
                    if sa > 0 {
                        let sr = (((argb >> 16) & 0xFF) * r.clamp(0.0, 255.0) as u32 + 127) / 255;
                        let sg = (((argb >> 8) & 0xFF) * g.clamp(0.0, 255.0) as u32 + 127) / 255;
                        let sb = ((argb & 0xFF) * b.clamp(0.0, 255.0) as u32 + 127) / 255;
                        *p = if sa >= 255 {
                            pack_rgb(sr, sg, sb)
                        } else {
                            blend_premul(*p, sr, sg, sb, sa)
                        };
                    }
                }
                u += du_dx;
                v += dv_dx;
                r += dr_dx;
                g += dg_dx;
                b += db_dx;
                a += da_dx;
            }
        }
    }
}
