//! Pure CPU/software rasterizer for `egui::ClippedPrimitive` into a `softbuffer`
//! `0x00RRGGBB` framebuffer. Eliminates OpenGL, EGL, GLVND, Mesa/LLVM, and vendor
//! GPU shader compilers from the process (~75+ MB RSS savings on hybrid laptops).

use egui::epaint::{ImageData, Mesh, Primitive, Vertex};
use egui::{ClippedPrimitive, Color32, TextureFilter, TextureId, TextureWrapMode, TexturesDelta};
use std::collections::HashMap;

struct SwTexture {
    w: usize,
    h: usize,
    px: Vec<Color32>,
    linear: bool,
    clamp: bool,
}

impl SwTexture {
    #[inline]
    fn wrap_coord(mut c: isize, len: usize, clamp: bool) -> usize {
        let n = len as isize;
        if clamp {
            c.clamp(0, n - 1) as usize
        } else {
            c %= n;
            if c < 0 {
                c += n;
            }
            c as usize
        }
    }

    #[inline]
    fn sample(&self, u: f32, v: f32) -> (u32, u32, u32, u32) {
        if self.w == 0 || self.h == 0 {
            return (255, 255, 255, 255);
        }
        if !self.linear {
            let x = Self::wrap_coord((u * self.w as f32).floor() as isize, self.w, self.clamp);
            let y = Self::wrap_coord((v * self.h as f32).floor() as isize, self.h, self.clamp);
            let c = self.px[y * self.w + x];
            return (c.r() as u32, c.g() as u32, c.b() as u32, c.a() as u32);
        }

        let fx = u * self.w as f32 - 0.5;
        let fy = v * self.h as f32 - 0.5;
        let x0f = fx.floor();
        let y0f = fy.floor();
        let tx = ((fx - x0f) * 256.0) as u32;
        let ty = ((fy - y0f) * 256.0) as u32;
        let itx = 256 - tx;
        let ity = 256 - ty;

        let x0 = Self::wrap_coord(x0f as isize, self.w, self.clamp);
        let y0 = Self::wrap_coord(y0f as isize, self.h, self.clamp);
        let x1 = Self::wrap_coord(x0f as isize + 1, self.w, self.clamp);
        let y1 = Self::wrap_coord(y0f as isize + 1, self.h, self.clamp);

        let c00 = self.px[y0 * self.w + x0];
        let c10 = self.px[y0 * self.w + x1];
        let c01 = self.px[y1 * self.w + x0];
        let c11 = self.px[y1 * self.w + x1];

        let w00 = itx * ity;
        let w10 = tx * ity;
        let w01 = itx * ty;
        let w11 = tx * ty;

        let bilerp = |a: u8, b: u8, c: u8, d: u8| -> u32 {
            (a as u32 * w00 + b as u32 * w10 + c as u32 * w01 + d as u32 * w11 + 32768) >> 16
        };
        (
            bilerp(c00.r(), c10.r(), c01.r(), c11.r()),
            bilerp(c00.g(), c10.g(), c01.g(), c11.g()),
            bilerp(c00.b(), c10.b(), c01.b(), c11.b()),
            bilerp(c00.a(), c10.a(), c01.a(), c11.a()),
        )
    }
}

#[derive(Default)]
pub struct SwRenderer {
    textures: HashMap<TextureId, SwTexture>,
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
                            tex.px[dst_off..dst_off + copy_w]
                                .copy_from_slice(&color_img.pixels()[src_off..src_off + copy_w]);
                        }
                    }
                } else {
                    self.textures.insert(
                        *id,
                        SwTexture {
                            w: iw,
                            h: ih,
                            px: color_img.pixels().to_vec(),
                            linear,
                            clamp,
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
        &self,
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
        out[..len].fill(pack_rgb(clear.r() as u32, clear.g() as u32, clear.b() as u32));

        for prim in primitives {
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
fn blend_premul(dst: u32, sr: u32, sg: u32, sb: u32, sa: u32) -> u32 {
    if sa == 0 {
        return dst;
    }
    if sa >= 255 {
        return pack_rgb(sr.min(255), sg.min(255), sb.min(255));
    }
    let inv = 255 - sa;
    let dr = (dst >> 16) & 0xFF;
    let dg = (dst >> 8) & 0xFF;
    let db = dst & 0xFF;
    let r = (sr + ((dr * inv + 127) / 255)).min(255);
    let g = (sg + ((dg * inv + 127) / 255)).min(255);
    let b = (sb + ((db * inv + 127) / 255)).min(255);
    pack_rgb(r, g, b)
}

#[inline]
fn edge_fn(ax: f32, ay: f32, bx: f32, by: f32, px: f32, py: f32) -> f32 {
    (bx - ax) * (py - ay) - (by - ay) * (px - ax)
}

#[inline]
fn is_top_left(ax: f32, ay: f32, bx: f32, by: f32) -> bool {
    by < ay || (by == ay && bx > ax)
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

    for tri in indices.chunks_exact(3) {
        let i0 = tri[0] as usize;
        let i1 = tri[1] as usize;
        let i2 = tri[2] as usize;
        if i0 >= verts.len() || i1 >= verts.len() || i2 >= verts.len() {
            continue;
        }
        let v0 = verts[i0];
        let mut v1 = verts[i1];
        let mut v2 = verts[i2];

        let p0x = v0.pos.x * ppp;
        let p0y = v0.pos.y * ppp;
        let mut p1x = v1.pos.x * ppp;
        let mut p1y = v1.pos.y * ppp;
        let mut p2x = v2.pos.x * ppp;
        let mut p2y = v2.pos.y * ppp;

        let mut area = edge_fn(p0x, p0y, p1x, p1y, p2x, p2y);
        if area.abs() < 1e-4 {
            continue;
        }
        if area < 0.0 {
            area = -area;
            std::mem::swap(&mut v1, &mut v2);
            std::mem::swap(&mut p1x, &mut p2x);
            std::mem::swap(&mut p1y, &mut p2y);
        }

        let min_x = p0x.min(p1x).min(p2x).floor().max(cx0 as f32) as usize;
        let min_y = p0y.min(p1y).min(p2y).floor().max(cy0 as f32) as usize;
        let max_x = p0x.max(p1x).max(p2x).ceil().min(cx1 as f32) as usize;
        let max_y = p0y.max(p1y).max(p2y).ceil().min(cy1 as f32) as usize;
        if min_x >= max_x || min_y >= max_y {
            continue;
        }

        let same_col = v0.color == v1.color && v1.color == v2.color;
        let same_uv = v0.uv == v1.uv && v1.uv == v2.uv;
        if same_col && same_uv {
            let (tr, tg, tb, ta) = match tex {
                Some(t) => t.sample(v0.uv.x, v0.uv.y),
                None => (255, 255, 255, 255),
            };
            let sr = (tr * v0.color.r() as u32 + 127) / 255;
            let sg = (tg * v0.color.g() as u32 + 127) / 255;
            let sb = (tb * v0.color.b() as u32 + 127) / 255;
            let sa = (ta * v0.color.a() as u32 + 127) / 255;
            if sa == 0 {
                continue;
            }
            raster_tri_solid(
                p0x, p0y, p1x, p1y, p2x, p2y,
                min_x, min_y, max_x, max_y, fb_w, out, sr, sg, sb, sa,
            );
        } else {
            raster_tri_interp(
                &v0, &v1, &v2,
                p0x, p0y, p1x, p1y, p2x, p2y, area,
                tex, same_col,
                min_x, min_y, max_x, max_y, fb_w, out,
            );
        }
    }
}

#[allow(clippy::too_many_arguments)]
fn raster_tri_solid(
    p0x: f32, p0y: f32, p1x: f32, p1y: f32, p2x: f32, p2y: f32,
    min_x: usize, min_y: usize, max_x: usize, max_y: usize,
    fb_w: usize, out: &mut [u32],
    sr: u32, sg: u32, sb: u32, sa: u32,
) {
    let dx0 = -(p1y - p0y);
    let dx1 = -(p2y - p1y);
    let dx2 = -(p0y - p2y);
    let dy0 = p1x - p0x;
    let dy1 = p2x - p1x;
    let dy2 = p0x - p2x;
    let tl0 = is_top_left(p0x, p0y, p1x, p1y);
    let tl1 = is_top_left(p1x, p1y, p2x, p2y);
    let tl2 = is_top_left(p2x, p2y, p0x, p0y);

    let sx = min_x as f32 + 0.5;
    let sy = min_y as f32 + 0.5;
    let mut r0 = edge_fn(p0x, p0y, p1x, p1y, sx, sy);
    let mut r1 = edge_fn(p1x, p1y, p2x, p2y, sx, sy);
    let mut r2 = edge_fn(p2x, p2y, p0x, p0y, sx, sy);
    let packed = pack_rgb(sr.min(255), sg.min(255), sb.min(255));

    for y in min_y..max_y {
        let mut e0 = r0;
        let mut e1 = r1;
        let mut e2 = r2;
        let row_off = y * fb_w;
        for x in min_x..max_x {
            let in0 = if tl0 { e0 >= 0.0 } else { e0 > 0.0 };
            let in1 = if tl1 { e1 >= 0.0 } else { e1 > 0.0 };
            let in2 = if tl2 { e2 >= 0.0 } else { e2 > 0.0 };
            if in0 && in1 && in2 {
                let idx = row_off + x;
                out[idx] = if sa >= 255 {
                    packed
                } else {
                    blend_premul(out[idx], sr, sg, sb, sa)
                };
            }
            e0 += dx0;
            e1 += dx1;
            e2 += dx2;
        }
        r0 += dy0;
        r1 += dy1;
        r2 += dy2;
    }
}

#[allow(clippy::too_many_arguments)]
fn raster_tri_interp(
    v0: &Vertex, v1: &Vertex, v2: &Vertex,
    p0x: f32, p0y: f32, p1x: f32, p1y: f32, p2x: f32, p2y: f32, area: f32,
    tex: Option<&SwTexture>, same_col: bool,
    min_x: usize, min_y: usize, max_x: usize, max_y: usize,
    fb_w: usize, out: &mut [u32],
) {
    let inv_area = 1.0 / area;
    let dx0 = -(p1y - p0y);
    let dx1 = -(p2y - p1y);
    let dx2 = -(p0y - p2y);
    let dy0 = p1x - p0x;
    let dy1 = p2x - p1x;
    let dy2 = p0x - p2x;
    let tl0 = is_top_left(p0x, p0y, p1x, p1y);
    let tl1 = is_top_left(p1x, p1y, p2x, p2y);
    let tl2 = is_top_left(p2x, p2y, p0x, p0y);

    let sx = min_x as f32 + 0.5;
    let sy = min_y as f32 + 0.5;
    let mut r0 = edge_fn(p0x, p0y, p1x, p1y, sx, sy);
    let mut r1 = edge_fn(p1x, p1y, p2x, p2y, sx, sy);
    let mut r2 = edge_fn(p2x, p2y, p0x, p0y, sx, sy);

    let (u0, u1, u2) = (v0.uv.x, v1.uv.x, v2.uv.x);
    let (vv0, vv1, vv2) = (v0.uv.y, v1.uv.y, v2.uv.y);
    let c0r = v0.color.r() as f32;
    let c0g = v0.color.g() as f32;
    let c0b = v0.color.b() as f32;
    let c0a = v0.color.a() as f32;
    let c1r = v1.color.r() as f32;
    let c1g = v1.color.g() as f32;
    let c1b = v1.color.b() as f32;
    let c1a = v1.color.a() as f32;
    let c2r = v2.color.r() as f32;
    let c2g = v2.color.g() as f32;
    let c2b = v2.color.b() as f32;
    let c2a = v2.color.a() as f32;

    for y in min_y..max_y {
        let mut e0 = r0;
        let mut e1 = r1;
        let mut e2 = r2;
        let row_off = y * fb_w;
        for x in min_x..max_x {
            let in0 = if tl0 { e0 >= 0.0 } else { e0 > 0.0 };
            let in1 = if tl1 { e1 >= 0.0 } else { e1 > 0.0 };
            let in2 = if tl2 { e2 >= 0.0 } else { e2 > 0.0 };
            if in0 && in1 && in2 {
                let w0 = e1 * inv_area;
                let w1 = e2 * inv_area;
                let w2 = e0 * inv_area;

                let (vr, vg, vb, va) = if same_col {
                    (
                        v0.color.r() as u32,
                        v0.color.g() as u32,
                        v0.color.b() as u32,
                        v0.color.a() as u32,
                    )
                } else {
                    (
                        (w0 * c0r + w1 * c1r + w2 * c2r).round().clamp(0.0, 255.0) as u32,
                        (w0 * c0g + w1 * c1g + w2 * c2g).round().clamp(0.0, 255.0) as u32,
                        (w0 * c0b + w1 * c1b + w2 * c2b).round().clamp(0.0, 255.0) as u32,
                        (w0 * c0a + w1 * c1a + w2 * c2a).round().clamp(0.0, 255.0) as u32,
                    )
                };

                let (tr, tg, tb, ta) = match tex {
                    Some(t) => {
                        let u = w0 * u0 + w1 * u1 + w2 * u2;
                        let v = w0 * vv0 + w1 * vv1 + w2 * vv2;
                        t.sample(u, v)
                    }
                    None => (255, 255, 255, 255),
                };

                let sr = (tr * vr + 127) / 255;
                let sg = (tg * vg + 127) / 255;
                let sb = (tb * vb + 127) / 255;
                let sa = (ta * va + 127) / 255;
                if sa > 0 {
                    let idx = row_off + x;
                    out[idx] = blend_premul(out[idx], sr, sg, sb, sa);
                }
            }
            e0 += dx0;
            e1 += dx1;
            e2 += dx2;
        }
        r0 += dy0;
        r1 += dy1;
        r2 += dy2;
    }
}
