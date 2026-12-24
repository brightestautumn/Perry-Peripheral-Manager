<p align="center">
  <img src="data/io.github.perry.Manager.png" alt="Perry icon" width="128" />
</p>

<h1 align="center">Perry — Peripheral Manager for Linux</h1>

<p align="center">
  <a href="https://github.com/brightestautumn/Perry-Peripheral-Manager/releases/latest/download/Perry-linux-x86_64.AppImage"><strong>Download AppImage (x86_64)</strong></a> ·
  <a href="https://github.com/brightestautumn/Perry-Peripheral-Manager/releases/latest">All Releases (Tarball &amp; SHA256SUMS)</a> ·
  <a href="#installation">Install Guide</a> ·
  <a href="docs/SUPPORTED_DEVICES.md">Supported Devices</a>
</p>

**Perry** is a lightweight, modular, offline-first peripheral manager for Linux written from scratch in **Rust** (`egui 0.38` / `eframe 0.38`) with sandboxed **Luau** (`mlua 0.12`) device modules.

Instead of bundling vendor bloat or hardcoding hardware drivers into the app, Perry keeps the core completely device-agnostic. You install only the external modules you need, and every device shares one consistent, accessible Material 3 Expressive interface.

> **The physical device is the interface.**  
> Pick controls directly on your device's artwork, tune lighting and performance in category-standardized workspaces, and keep every hardware driver locked inside an isolated Luau sandbox.

---

## Screenshots

| Devices | Modules |
| :---: | :---: |
| ![Devices](screenshots/home.png) | ![Modules](screenshots/modules.png) |
| **Browse Modules** | **Settings** |
| ![Browse Modules](screenshots/browse.png) | ![Settings](screenshots/settings.png) |
| **Controls** | **Lighting** |
| ![Controls](screenshots/controls.png) | ![Lighting](screenshots/lighting.png) |
| **Performance** | **Device** |
| ![Performance](screenshots/performance.png) | ![Device](screenshots/device.png) |

---

## How It Works

1. **Discovery (`libudev` + `manifest.json`):** Perry monitors USB/HID hotplug events using `libudev` and matches attached devices strictly against installed module manifests in `$XDG_DATA_HOME/perry/modules` or `/usr/lib/perry/modules`. Nothing is hardcoded into core.
2. **Sandboxed Driver (`perry-module-host`):** When you open a device, Perry spawns an isolated `perry-module-host` child process running the module's `module.luau` script inside vendored Luau (`16 MiB` heap cap, `2M`-op watchdog, zero filesystem/network access, `PR_SET_NO_NEW_PRIVS`, `RLIMIT_FSIZE=0`). If a module crashes or hangs, Perry stays responsive and opens a **Module Crashed** modal with mini-logs, **Restart Module**, and **Copy Logs**. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
3. **Brokered Hardware I/O (`perry-sdk`):** Only the core process opens `/dev/hidraw*`. Every module HID packet passes through safety checks (`"hid"` permission, packet size bounds, `allowed_report_ids` allowlist, and write-size limits). See [docs/API_REFERENCE.md](docs/API_REFERENCE.md).
4. **Declarative Host-Rendered UI (`perry-ui` + `perry-app`):** Modules never write UI code or touch the GPU. They return JSON descriptors and an optional illustration from `M.describe(ctx)`. Perry renders the entire workspace off the worker thread so sliders, DPI switches, and RGB previews never freeze. See [docs/UI_GUIDE.md](docs/UI_GUIDE.md).
5. **Host Input Daemon (`perry-inputd`):** Executes host-side shortcuts, chords, and macros through Linux `evdev` / `uinput`. Internal laptop keyboards (`BUS_I8042`) and virtual devices (`BUS_VIRTUAL`) are ignored so `keyd` remains authoritative unless a module explicitly opts into `VID:PID`-scoped remapping.
6. **Offline-First Design:** Installed modules, profiles, DPI/lighting, macros, logs, and backups work 100% offline. Network requests happen only when you explicitly fetch `catalogue.json` in **Modules** or click **Check** under **Settings → Updates**.

---

## Current Support Status

- **Hardware-verified today:** `Mouse` (**EvoFox Phantom Air** — `Tested`).
- **Experimental / unverified:** `Keyboard`, `Gamepad`, `Headset`, `Speaker`, `Mic`, `Monitor`, and `Other` categories, plus `onboard_macros`, `keyboard_remap`, `firmware_update`, and specialized `PerfControlType` widgets (currently rendered with a slider fallback). See [docs/SUPPORTED_DEVICES.md](docs/SUPPORTED_DEVICES.md) for the full matrix.

---

## Workspace Crates

| Crate | Output | Role |
| --- | --- | --- |
| `perry-sdk` | Library | Platform SDK, capability facets, `libudev`/`hidraw` transport, module broker, XDG storage, backups, logging |
| `perry-module-host` | `perry-module-host` | Isolated Linux sandbox executing vendored **Luau** device modules |
| `perry-inputd` | `perry-inputd` | Background `evdev`/`uinput` daemon for host-side macros and shortcuts |
| `perry-modctl` | `perry-modctl` | Offline CLI (`list`, `validate`, `install`, `remove`, `sync-udev`, `init`, `simulate`, `pick-anchors`, `backup`, `restore`) |
| `perry-ui` | Library | Material 3 Expressive `egui` widgets, 9 palettes × 4 modes, Lucide v0.469.0 icons, keyboard nav, `resvg`/image canvas |
| `perry-app` | `perry` | Desktop shell (`Devices`, `Modules`, `Settings`) and device workspaces |

---

## Installation

> **Platform Support:** Linux (Wayland & X11) is the only supported platform right now. Windows and macOS are **not** supported natively because device discovery, HID access, and virtual input rely on Linux kernel interfaces (`libudev`, `/dev/hidraw*`, `/dev/input/event*`, `/dev/uinput`).

### AppImage (Direct Download)

**[Download `Perry-linux-x86_64.AppImage` (Latest)](https://github.com/brightestautumn/Perry-Peripheral-Manager/releases/latest/download/Perry-linux-x86_64.AppImage)**

```bash
chmod +x Perry-linux-x86_64.AppImage
./Perry-linux-x86_64.AppImage
```

> Bundles `perry`, `perry-module-host`, `perry-modctl`, and `perry-inputd`. On distros without FUSE 2, run with `--appimage-extract-and-run`. To enable host-side macros via `uinput`, install the base rule from a release tarball or this repository.

### Tarball (`.tar.gz`)

Download `perry-<version>-linux-x86_64.tar.gz` from [Releases](https://github.com/brightestautumn/Perry-Peripheral-Manager/releases/latest) (no Rust toolchain needed), optionally verify `SHA256SUMS`, then extract and install:

```bash
sha256sum -c SHA256SUMS --ignore-missing
tar -xzf perry-*-linux-x86_64.tar.gz
cd perry-*-linux-x86_64
./install.sh
```

### Build from Source

Common requirements: Rust toolchain (`rustup` / `cargo`, edition 2024 — Rust 1.85+), `pkg-config`, `libudev`, Wayland + `libxkbcommon`, X11 libs, OpenGL / Mesa EGL headers, and optional `python3` (for `init_module.py`).

#### Arch Linux / CachyOS / EndeavourOS / Manjaro

```bash
sudo pacman -S --needed base-devel rust pkgconf systemd-libs wayland libxkbcommon libx11 libxcursor libxi mesa
```

#### Debian / Ubuntu / Pop!_OS / Linux Mint

```bash
sudo apt-get update
sudo apt-get install -y build-essential pkg-config libudev-dev libwayland-dev libxkbcommon-dev libx11-dev libxcursor-dev libxi-dev libgl1-mesa-dev
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh   # if distro rustc is older than 1.85
```

#### Fedora / Nobara / RHEL-family

```bash
sudo dnf install -y gcc gcc-c++ make pkgconf-pkg-config systemd-devel wayland-devel libxkbcommon-devel libX11-devel libXcursor-devel libXi-devel mesa-libGL-devel
```

#### openSUSE Tumbleweed / Leap

```bash
sudo zypper install -y gcc gcc-c++ make pkg-config systemd-devel wayland-devel libxkbcommon-devel libX11-devel libXcursor-devel libXi-devel Mesa-libGL-devel
```

#### Void Linux

```bash
sudo xbps-install -S base-devel pkg-config eudev-libudev-devel wayland-devel libxkbcommon-devel libX11-devel libXcursor-devel libXi-devel MesaLib-devel
```

#### Gentoo

Ensure `media-libs/mesa`, `dev-libs/wayland`, `x11-libs/libxkbcommon`, `virtual/libudev`, `virtual/pkgconfig`, and Rust edition 2024 (`dev-lang/rust-bin` or `dev-lang/rust`) are installed.

#### Alpine Linux (musl)

```bash
sudo apk add build-base pkgconf eudev-dev wayland-dev libxkbcommon-dev libx11-dev libxcursor-dev libxi-dev mesa-dev rust cargo
```

#### NixOS (`shell.nix`)

```nix
{ pkgs ? import <nixpkgs> {} }:
pkgs.mkShell {
  nativeBuildInputs = [ pkgs.pkg-config pkgs.rustc pkgs.cargo ];
  buildInputs = with pkgs; [
    udev wayland libxkbcommon xorg.libX11 xorg.libXcursor xorg.libXi libGL mesa
  ];
  LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath (with pkgs; [
    wayland libxkbcommon xorg.libX11 xorg.libXcursor xorg.libXi libGL mesa
  ]);
}
```

#### Compile & Install

```bash
git clone https://github.com/brightestautumn/Perry-Peripheral-Manager.git
cd Perry-Peripheral-Manager
cargo test --workspace
./scripts/install.sh
```

`./scripts/install.sh` (override `$PREFIX`, default `$HOME/.local`) installs `perry`, `perry-module-host`, `perry-modctl`, `perry-inputd`, the desktop entry, hicolor icons (`16`–`512`), AppStream metainfo, `$HOME/.config/systemd/user/perry-input.service`, and `/usr/lib/udev/rules.d/60-perry-uinput.rules` (via `sudo`). Ensure `$HOME/.local/bin` is on your `PATH`.

- Desktop entry only: `./scripts/install.sh --desktop-only` or `perry --install-desktop`
- Run without installing: `./scripts/run-source.sh --simulate`

### Permissions (`udev` / `uinput`) & Device Modules

Never run the GUI as `root`. After installing a module from [Perry-Modules](https://github.com/brightestautumn/Perry-Modules) (or via **Modules → Add Module**), sync scoped HID rules and optionally enable the user daemon:

```bash
git clone https://github.com/brightestautumn/Perry-Modules.git
perry-modctl install ./Perry-Modules/evofox-phantom-air
perry-modctl sync-udev --apply
systemctl --user enable --now perry-input.service
```

Unplug and replug your device if permissions do not refresh immediately. On dual-GPU laptops, you can optionally pin Mesa EGL for a smaller RSS footprint (e.g. `__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json perry`).

### Uninstall

Available both in this repository and inside release tarballs:

```bash
./scripts/uninstall.sh                    # Keeps saved profiles & installed modules
./scripts/uninstall.sh --remove-udev      # Also removes 60-perry-uinput.rules (sudo)
./scripts/uninstall.sh --remove-udev --purge   # Also wipes ~/.config/perry & ~/.local/share/perry
```

---

## CLI Reference

### `perry`

```bash
perry
perry --simulate --open evofox-phantom-air
```

| Flag | Description |
| --- | --- |
| `--simulate` | Run without physical hardware |
| `--modules-dir <dir>` | Add an extra module search directory |
| `--open <id\|slug>` | Open directly into a module workspace |
| `--pick-anchors` | Start Controls in tap-to-place anchor calibration mode |
| `--shell-tab <name>` | `home` \| `modules` \| `settings` |
| `--tab <name>` | `controls` \| `lighting` \| `performance` \| `macros` \| `device` |
| `--theme <id>` | `light` \| `dark` \| `amoled` \| `system` |
| `--palette <id>` | `perry` \| `gruvbox` \| `tokyonight` \| `dracula` \| `catppuccin` \| `nord` \| `rosepine` \| `gtk` \| `qt` |
| `--width <px>` / `--height <px>` | Initial window size (default `1280` × `860`) |
| `--install-desktop` | Install desktop entry, hicolor icons (`16`–`512`), and AppStream metainfo |
| `--snapshot <file.png>` | Render UI, save a PNG screenshot, and exit |

### `perry-modctl`

```bash
perry-modctl list
perry-modctl validate <module-dir>
perry-modctl install <module-dir>
perry-modctl remove <id-or-slug>
perry-modctl sync-udev [--apply]
perry-modctl init <dir> --category mouse --vid 0x30fa --pid 0x1440
perry-modctl simulate <module-dir>
perry-modctl pick-anchors <module-dir>
perry-modctl backup backup.json
perry-modctl restore backup.json
```

---

## Key Features

- **Unified Visual System:** 9 palettes (`perry`, `gruvbox`, `tokyonight`, `dracula`, `catppuccin`, `nord`, `rosepine`, `gtk`, `qt`) × 4 modes (`light`, `dark`, `amoled`, `system`), Comfy/Compact density, optional spring animations, and 44 bundled Lucide icons.
- **Full Keyboard Navigation:** `Tab` switches pages/tabs, arrow keys move inside page content (starting at the primary grid/list/profile/callout), `Enter` toggles/edits (double-`Enter` on DPI tiles opens the color picker with auto-focused hex input), and `Esc` backs out.
- **Per-Mode RGB Palettes & DPI Stage Colors:** Separate 6-color palettes per lighting mode, single-color pickers for static/mono effects, DPI stage color circles, hex validation with red error border, and instant live lighting previews.
- **Session & Updates:** Displays the active session (`Wayland` or `X11`), links to the GitHub repository, and checks GitHub Releases only on demand.

External modules live in **[Perry-Modules](https://github.com/brightestautumn/Perry-Modules)** (see its [Module Contributor Rules](https://github.com/brightestautumn/Perry-Modules/blob/main/docs/CONTRIBUTING.md)).

---

## Documentation

| Document | Contents |
| --- | --- |
| [Supported Devices & Status](docs/SUPPORTED_DEVICES.md) | Verified hardware table, VID/PIDs, capabilities, experimental category matrix |
| [Architecture & Security Model](docs/ARCHITECTURE.md) | 6-crate design, data flow diagram, Luau sandbox, HID broker, XDG paths |
| [UI Architecture & Module UI Guide](docs/UI_GUIDE.md) | How Perry renders UI and how module authors declare UI & artwork |
| [Module Developer Guide](docs/MODULE_GUIDE.md) | Package layout, `manifest.json`, `init_module.py`, `module.luau`, HID capture primer, anchor picker, CI |
| [API Reference](docs/API_REFERENCE.md) | Exact `manifest.json`, `perry.*`, `M.*` hooks, state schemas, stdlibs, timeouts, JSON-RPC wire format |
| [Releasing & Packaging](docs/RELEASING.md) | GitHub Releases workflow, local tarball & AppImage scripts |
| [Contributing Guide](docs/CONTRIBUTING.md) | Anti-bloat rules, artwork & no-network policies, testing, PR checklist |
| [Perry-Modules Repository](https://github.com/brightestautumn/Perry-Modules) | External Luau module repository, `catalogue.json` CI, `perry.d.luau`, and `init_module.py` |
| [Perry-Modules Contributing](https://github.com/brightestautumn/Perry-Modules/blob/main/docs/CONTRIBUTING.md) | Strict module submission rules (Luau-only, no network, status, image limits) |
