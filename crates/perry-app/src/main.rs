mod app;
mod controller;
mod controls_lighting;
mod module_worker;
mod perf_macros_device;
mod shell_pages;
mod sw_render;
mod unified_backend;

use app::{AppLaunchOptions, PerryApp};
use std::num::NonZeroU32;
use std::path::PathBuf;
use std::sync::Arc;
use std::time::{Duration, Instant};
use sw_render::SwRenderer;
use winit::application::ApplicationHandler;
use winit::dpi::LogicalSize;
use winit::event::WindowEvent;
use winit::event_loop::{ActiveEventLoop, ControlFlow, EventLoop, EventLoopProxy};
use winit::window::{Icon, Window, WindowId};

fn parse_args() -> AppLaunchOptions {
    let mut opts = AppLaunchOptions::default();
    let args: Vec<String> = std::env::args().skip(1).collect();
    let mut i = 0;
    while i < args.len() {
        let a = args[i].as_str();
        let next = |idx: &mut usize| -> Option<String> {
            if *idx + 1 < args.len() {
                *idx += 1;
                Some(args[*idx].clone())
            } else {
                None
            }
        };
        match a {
            "--simulate" => opts.simulate = true,
            "--pick-anchors" => opts.pick_anchors = true,
            "--modules-dir" => {
                if let Some(v) = next(&mut i) {
                    opts.extra_modules_dirs.push(PathBuf::from(v));
                }
            }
            "--open" => opts.open_module = next(&mut i),
            "--shell-tab" => opts.shell_tab = next(&mut i),
            "--tab" => opts.device_tab = next(&mut i),
            "--theme" => opts.theme_override = next(&mut i),
            "--palette" => opts.palette_override = next(&mut i),
            "--width" => {
                if let Some(v) = next(&mut i).and_then(|s| s.parse::<f32>().ok()) {
                    opts.width = v.clamp(800.0, 3840.0);
                }
            }
            "--height" => {
                if let Some(v) = next(&mut i).and_then(|s| s.parse::<f32>().ok()) {
                    opts.height = v.clamp(560.0, 2160.0);
                }
            }
            "--snapshot" => {
                opts.snapshot_path = next(&mut i).map(PathBuf::from);
            }
            "--help" | "-h" => {
                println!(
                    "Perry Peripheral Manager (Rust / egui / CPU softbuffer / Luau)\n\
                     Options:\n\
                     \x20 --simulate            Run without physical hardware\n\
                     \x20 --modules-dir <dir>   Add module search directory\n\
                     \x20 --open <id|slug>      Open module workspace on launch\n\
                     \x20 --pick-anchors        Start in tap-to-place anchor calibration mode\n\
                     \x20 --shell-tab <name>    home | modules | settings\n\
                     \x20 --tab <name>          controls | lighting | performance | macros | device\n\
                     \x20 --theme <id>          light | dark | amoled | system\n\
                     \x20 --palette <id>        perry | gruvbox | tokyonight | dracula | catppuccin | nord | rosepine | gtk | qt\n\
                     \x20 --install-desktop     Install desktop launcher entry, icons, and metainfo\n\
                     \x20 --width <px>          Window width (default 1280)\n\
                     \x20 --height <px>         Window height (default 860)\n\
                     \x20 --snapshot <file.png> Render UI, save PNG screenshot, and exit"
                );
                std::process::exit(0);
            }
            _ => {}
        }
        i += 1;
    }
    opts
}

const LOGO_PNG: &[u8] = include_bytes!("../../../data/io.github.perry.Manager.png");
const DESKTOP_TEMPLATE: &str = include_str!("../../../data/io.github.perry.Manager.desktop");
const METAINFO_XML: &str = include_str!("../../../data/io.github.perry.Manager.metainfo.xml");

fn desktop_exec_escape(path: &str) -> String {
    let needs_quote = path.chars().any(|c| {
        c.is_whitespace()
            || matches!(
                c,
                '"' | '\'' | '\\' | '`' | '$' | ';' | '|' | '&' | '<' | '>' | '(' | ')' | '*' | '#' | '?' | '[' | ']' | '~'
            )
    });
    if needs_quote {
        let escaped = path
            .replace('\\', "\\\\")
            .replace('"', "\\\"")
            .replace('$', "\\$")
            .replace('`', "\\`");
        format!("\"{escaped}\"")
    } else {
        path.to_string()
    }
}

fn install_desktop_entry() -> Result<PathBuf, String> {
    let data_home = std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .filter(|p| !p.as_os_str().is_empty())
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".local/share")))
        .ok_or_else(|| "Neither XDG_DATA_HOME nor HOME is set".to_string())?;

    let apps_dir = data_home.join("applications");
    let icons_root = data_home.join("icons/hicolor");
    let metainfo_dir = data_home.join("metainfo");
    std::fs::create_dir_all(&apps_dir)
        .map_err(|e| format!("Failed creating {}: {e}", apps_dir.display()))?;
    std::fs::create_dir_all(&metainfo_dir)
        .map_err(|e| format!("Failed creating {}: {e}", metainfo_dir.display()))?;

    let old_svg = icons_root.join("scalable/apps/io.github.perry.Manager.svg");
    let _ = std::fs::remove_file(old_svg);

    let img = image::load_from_memory(LOGO_PNG)
        .map_err(|e| format!("Failed decoding embedded logo: {e}"))?
        .to_rgba8();
    let dyn_img = image::DynamicImage::ImageRgba8(img);
    for sz in [16u32, 24, 32, 48, 64, 128, 256, 512] {
        let out_dir = icons_root.join(format!("{sz}x{sz}/apps"));
        std::fs::create_dir_all(&out_dir)
            .map_err(|e| format!("Failed creating {}: {e}", out_dir.display()))?;
        let out_path = out_dir.join("io.github.perry.Manager.png");
        let resized = if sz == 512 && dyn_img.width() == 512 && dyn_img.height() == 512 {
            LOGO_PNG.to_vec()
        } else {
            let mut buf = std::io::Cursor::new(Vec::new());
            dyn_img
                .resize_exact(sz, sz, image::imageops::FilterType::Lanczos3)
                .write_to(&mut buf, image::ImageFormat::Png)
                .map_err(|e| format!("Failed encoding {sz}x{sz} icon: {e}"))?;
            buf.into_inner()
        };
        std::fs::write(&out_path, resized)
            .map_err(|e| format!("Failed writing {}: {e}", out_path.display()))?;
    }

    let exe_path = std::env::current_exe()
        .map_err(|e| format!("Failed resolving executable path: {e}"))?
        .to_string_lossy()
        .to_string();
    let exec_val = desktop_exec_escape(&exe_path);
    let mut desktop_out = String::new();
    for line in DESKTOP_TEMPLATE.lines() {
        if line.starts_with("Exec=") {
            desktop_out.push_str(&format!("Exec={exec_val}\n"));
            if !exe_path.chars().any(char::is_whitespace) {
                desktop_out.push_str(&format!("TryExec={exe_path}\n"));
            }
        } else if !line.starts_with("TryExec=") {
            desktop_out.push_str(line);
            desktop_out.push('\n');
        }
    }
    let desktop_path = apps_dir.join("io.github.perry.Manager.desktop");
    std::fs::write(&desktop_path, desktop_out)
        .map_err(|e| format!("Failed writing {}: {e}", desktop_path.display()))?;
    let _ = std::fs::write(
        metainfo_dir.join("io.github.perry.Manager.metainfo.xml"),
        METAINFO_XML,
    );

    let _ = std::process::Command::new("gtk-update-icon-cache")
        .args(["-f", "-t"])
        .arg(&icons_root)
        .status();
    let _ = std::process::Command::new("update-desktop-database")
        .arg(&apps_dir)
        .status();

    Ok(desktop_path)
}

fn load_window_icon() -> Option<Icon> {
    let img = image::load_from_memory(LOGO_PNG).ok()?.to_rgba8();
    let (width, height) = img.dimensions();
    Icon::from_rgba(img.into_raw(), width, height).ok()
}

#[derive(Debug, Clone, Copy)]
enum UserEvent {
    Repaint(Duration),
}

struct HostApp {
    opts: AppLaunchOptions,
    proxy: EventLoopProxy<UserEvent>,
    // Drop order matters on Wayland: surface & context MUST drop before `window`.
    sb_surface: Option<softbuffer::Surface<Arc<Window>, Arc<Window>>>,
    sb_ctx: Option<softbuffer::Context<Arc<Window>>>,
    egui_state: Option<egui_winit::State>,
    egui_ctx: Option<egui::Context>,
    window: Option<Arc<Window>>,
    sw: SwRenderer,
    app: Option<PerryApp>,
    next_repaint: Option<Instant>,
    last_fb_size: (usize, usize),
    bench: bool,
}

impl HostApp {
    fn new(opts: AppLaunchOptions, proxy: EventLoopProxy<UserEvent>) -> Self {
        Self {
            opts,
            proxy,
            window: None,
            sb_ctx: None,
            sb_surface: None,
            egui_ctx: None,
            egui_state: None,
            sw: SwRenderer::default(),
            app: None,
            next_repaint: None,
            last_fb_size: (0, 0),
            bench: std::env::var_os("PERRY_BENCH").is_some(),
        }
    }

    fn render_frame(&mut self, event_loop: &ActiveEventLoop) {
        let (Some(window), Some(surface), Some(egui_ctx), Some(egui_state), Some(app)) = (
            self.window.as_ref(),
            self.sb_surface.as_mut(),
            self.egui_ctx.as_ref(),
            self.egui_state.as_mut(),
            self.app.as_mut(),
        ) else {
            return;
        };

        let mut raw_input = egui_state.take_egui_input(window);
        app.raw_input_hook(egui_ctx, &mut raw_input);

        let full_output = egui_ctx.run_ui(raw_input, |ui| {
            app.ui(ui);
        });

        let repaint_delay = full_output
            .viewport_output
            .get(&egui::ViewportId::ROOT)
            .map(|vo| vo.repaint_delay)
            .unwrap_or(Duration::MAX);

        self.sw.apply_textures_delta(&full_output.textures_delta);
        egui_state.handle_platform_output(window, full_output.platform_output);

        let size = window.inner_size();
        let fb_w = size.width as usize;
        let fb_h = size.height as usize;
        if let (Some(nw), Some(nh)) = (NonZeroU32::new(size.width), NonZeroU32::new(size.height)) {
            let resized_ok = if self.last_fb_size != (fb_w, fb_h) {
                if surface.resize(nw, nh).is_ok() {
                    self.last_fb_size = (fb_w, fb_h);
                    true
                } else {
                    false
                }
            } else {
                true
            };
            if resized_ok {
                if let Ok(mut buf) = surface.buffer_mut() {
                    let bench = self.bench;
                    let t0 = Instant::now();
                    let primitives = egui_ctx.tessellate(full_output.shapes, full_output.pixels_per_point);
                    let t1 = Instant::now();
                    self.sw.render_frame(
                        &primitives,
                        full_output.pixels_per_point,
                        app.clear_color,
                        fb_w,
                        fb_h,
                        &mut buf,
                    );
                    let t2 = Instant::now();

                    if let Some(target) = app.take_snapshot_target() {
                        save_buffer_png(&target, fb_w, fb_h, &buf);
                        app.mark_snapshot_done();
                    }

                    let _ = buf.present();
                    if bench {
                        let t3 = Instant::now();
                        eprintln!(
                            "[bench {}x{}] tess={:.2}ms render={:.2}ms present={:.2}ms total={:.2}ms",
                            fb_w, fb_h,
                            (t1 - t0).as_secs_f64() * 1000.0,
                            (t2 - t1).as_secs_f64() * 1000.0,
                            (t3 - t2).as_secs_f64() * 1000.0,
                            (t3 - t0).as_secs_f64() * 1000.0,
                        );
                    }
                }
            }
        }

        if app.should_close() {
            self.sb_surface.take();
            self.sb_ctx.take();
            self.egui_state.take();
            self.window.take();
            event_loop.exit();
            return;
        }

        if repaint_delay.is_zero() {
            self.next_repaint = None;
            window.request_redraw();
        } else if repaint_delay < Duration::from_secs(3600) {
            self.next_repaint = Some(Instant::now() + repaint_delay);
        } else {
            self.next_repaint = None;
        }
    }
}

fn save_buffer_png(path: &PathBuf, w: usize, h: usize, buf: &[u32]) {
    let mut raw = Vec::with_capacity(w * h * 4);
    for &px in buf.iter().take(w * h) {
        raw.push(((px >> 16) & 0xFF) as u8);
        raw.push(((px >> 8) & 0xFF) as u8);
        raw.push((px & 0xFF) as u8);
        raw.push(255);
    }
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    if let Some(img) = image::RgbaImage::from_raw(w as u32, h as u32, raw) {
        if let Err(e) = img.save(path) {
            eprintln!("Failed saving snapshot: {e}");
        }
    }
}

impl ApplicationHandler<UserEvent> for HostApp {
    fn resumed(&mut self, event_loop: &ActiveEventLoop) {
        if self.window.is_some() {
            return;
        }
        #[allow(unused_mut)]
        let mut attrs = Window::default_attributes()
            .with_title("Perry")
            .with_inner_size(LogicalSize::new(self.opts.width as f64, self.opts.height as f64))
            .with_min_inner_size(LogicalSize::new(920.0, 620.0))
            .with_window_icon(load_window_icon());

        #[cfg(target_os = "linux")]
        {
            use winit::platform::wayland::WindowAttributesExtWayland;
            use winit::platform::x11::WindowAttributesExtX11;
            attrs = WindowAttributesExtWayland::with_name(
                attrs,
                "io.github.perry.Manager",
                "io.github.perry.Manager",
            );
            attrs = WindowAttributesExtX11::with_name(
                attrs,
                "io.github.perry.Manager",
                "io.github.perry.Manager",
            );
        }

        let window = match event_loop.create_window(attrs) {
            Ok(w) => Arc::new(w),
            Err(e) => {
                eprintln!("Failed creating window: {e}");
                event_loop.exit();
                return;
            }
        };

        let sb_ctx = match softbuffer::Context::new(window.clone()) {
            Ok(c) => c,
            Err(e) => {
                eprintln!("Failed creating softbuffer context: {e}");
                event_loop.exit();
                return;
            }
        };
        let sb_surface = match softbuffer::Surface::new(&sb_ctx, window.clone()) {
            Ok(s) => s,
            Err(e) => {
                eprintln!("Failed creating softbuffer surface: {e}");
                event_loop.exit();
                return;
            }
        };

        let egui_ctx = egui::Context::default();
        let proxy = self.proxy.clone();
        egui_ctx.set_request_repaint_callback(move |info| {
            let _ = proxy.send_event(UserEvent::Repaint(info.delay));
        });

        let scale = window.scale_factor() as f32;
        let egui_state = egui_winit::State::new(
            egui_ctx.clone(),
            egui::ViewportId::ROOT,
            window.as_ref(),
            Some(scale),
            window.theme(),
            Some(4096),
        );

        let app = PerryApp::new(&egui_ctx, self.opts.clone());

        window.request_redraw();
        self.window = Some(window);
        self.sb_ctx = Some(sb_ctx);
        self.sb_surface = Some(sb_surface);
        self.egui_ctx = Some(egui_ctx);
        self.egui_state = Some(egui_state);
        self.app = Some(app);
    }

    fn user_event(&mut self, _event_loop: &ActiveEventLoop, UserEvent::Repaint(delay): UserEvent) {
        if delay.is_zero() {
            self.next_repaint = None;
            if let Some(w) = &self.window {
                w.request_redraw();
            }
        } else if delay < Duration::from_secs(3600) {
            let target = Instant::now() + delay;
            self.next_repaint = Some(match self.next_repaint {
                Some(prev) => prev.min(target),
                None => target,
            });
        }
    }

    fn window_event(&mut self, event_loop: &ActiveEventLoop, _id: WindowId, event: WindowEvent) {
        let mut need_redraw = false;
        if let (Some(egui_state), Some(window)) = (self.egui_state.as_mut(), self.window.as_ref()) {
            let resp = egui_state.on_window_event(window, &event);
            need_redraw = resp.repaint;
        }
        match event {
            WindowEvent::CloseRequested => {
                self.sb_surface.take();
                self.sb_ctx.take();
                self.egui_state.take();
                self.window.take();
                event_loop.exit();
            }
            WindowEvent::RedrawRequested => {
                self.render_frame(event_loop);
            }
            _ => {
                if need_redraw {
                    if let Some(w) = &self.window {
                        w.request_redraw();
                    }
                }
            }
        }
    }

    fn exiting(&mut self, _event_loop: &ActiveEventLoop) {
        self.sb_surface.take();
        self.sb_ctx.take();
        self.egui_state.take();
        self.window.take();
    }

    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        if let Some(deadline) = self.next_repaint {
            let now = Instant::now();
            if now >= deadline {
                self.next_repaint = None;
                if let Some(w) = &self.window {
                    w.request_redraw();
                }
            } else {
                event_loop.set_control_flow(ControlFlow::WaitUntil(deadline));
            }
        } else {
            event_loop.set_control_flow(ControlFlow::Wait);
        }
    }
}

fn main() {
    if std::env::args().skip(1).any(|a| a == "--install-desktop") {
        match install_desktop_entry() {
            Ok(p) => {
                println!("Installed Perry desktop entry and icons at {}", p.display());
                return;
            }
            Err(e) => {
                eprintln!("Error: {e}");
                std::process::exit(1);
            }
        }
    }

    let opts = parse_args();
    let event_loop = match EventLoop::<UserEvent>::with_user_event().build() {
        Ok(el) => el,
        Err(e) => {
            eprintln!("Failed starting event loop: {e}");
            std::process::exit(1);
        }
    };
    let proxy = event_loop.create_proxy();
    let mut host = HostApp::new(opts, proxy);
    if let Err(e) = event_loop.run_app(&mut host) {
        eprintln!("Event loop error: {e}");
        std::process::exit(1);
    }
}
