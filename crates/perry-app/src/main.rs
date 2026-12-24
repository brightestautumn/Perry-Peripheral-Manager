mod app;
mod controller;
mod controls_lighting;
mod perf_macros_device;
mod module_worker;
mod shell_pages;

use app::{AppLaunchOptions, PerryApp};
use std::path::PathBuf;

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
                    "Perry Peripheral Manager (Rust / egui / Luau)\n\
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
        c.is_whitespace() || matches!(c, '"' | '\'' | '\\' | '`' | '$' | ';' | '|' | '&' | '<' | '>' | '(' | ')' | '*' | '#' | '?' | '[' | ']' | '~')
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
    std::fs::create_dir_all(&apps_dir).map_err(|e| format!("Failed creating {}: {e}", apps_dir.display()))?;
    std::fs::create_dir_all(&metainfo_dir).map_err(|e| format!("Failed creating {}: {e}", metainfo_dir.display()))?;

    let old_svg = icons_root.join("scalable/apps/io.github.perry.Manager.svg");
    let _ = std::fs::remove_file(old_svg);

    let img = image::load_from_memory(LOGO_PNG)
        .map_err(|e| format!("Failed decoding embedded logo: {e}"))?
        .to_rgba8();
    let dyn_img = image::DynamicImage::ImageRgba8(img);
    for sz in [16u32, 24, 32, 48, 64, 128, 256, 512] {
        let out_dir = icons_root.join(format!("{sz}x{sz}/apps"));
        std::fs::create_dir_all(&out_dir).map_err(|e| format!("Failed creating {}: {e}", out_dir.display()))?;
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
        std::fs::write(&out_path, resized).map_err(|e| format!("Failed writing {}: {e}", out_path.display()))?;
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
    let _ = std::fs::write(metainfo_dir.join("io.github.perry.Manager.metainfo.xml"), METAINFO_XML);

    let _ = std::process::Command::new("gtk-update-icon-cache")
        .args(["-f", "-t"])
        .arg(&icons_root)
        .status();
    let _ = std::process::Command::new("update-desktop-database")
        .arg(&apps_dir)
        .status();

    Ok(desktop_path)
}

fn load_window_icon() -> Option<egui::IconData> {
    let img = image::load_from_memory(LOGO_PNG).ok()?.to_rgba8();
    let (width, height) = img.dimensions();
    Some(egui::IconData {
        rgba: img.into_raw(),
        width,
        height,
    })
}

fn main() -> eframe::Result<()> {
    if std::env::args().skip(1).any(|a| a == "--install-desktop") {
        match install_desktop_entry() {
            Ok(p) => {
                println!("Installed Perry desktop entry and icons at {}", p.display());
                return Ok(());
            }
            Err(e) => {
                eprintln!("Error: {e}");
                std::process::exit(1);
            }
        }
    }
    let opts = parse_args();
    let mut viewport = egui::ViewportBuilder::default()
        .with_title("Perry")
        .with_app_id("io.github.perry.Manager")
        .with_inner_size([opts.width, opts.height])
        .with_min_inner_size([920.0, 620.0]);
    if let Some(icon) = load_window_icon() {
        viewport = viewport.with_icon(std::sync::Arc::new(icon));
    }

    let native_opts = eframe::NativeOptions {
        viewport,
        ..Default::default()
    };

    eframe::run_native(
        "Perry",
        native_opts,
        Box::new(move |cc| Ok(Box::new(PerryApp::new(cc, opts)))),
    )
}
