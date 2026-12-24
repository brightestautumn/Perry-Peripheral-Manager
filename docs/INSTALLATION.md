# Installation Guide

Perry is a native **Linux** desktop application built with Rust, `eframe`/`egui` (`glow`, Wayland/X11), `libudev`, `hidraw`, `evdev`, and `uinput`.

> **Platform Support:** Linux (Wayland & X11) is the only supported platform right now. Windows and macOS are **not** supported natively because device discovery, HID access, and virtual input rely on Linux kernel interfaces (`libudev`, `/dev/hidraw*`, `/dev/input/event*`, `/dev/uinput`).

---

## Common Requirements

- Rust toolchain (`rustup` / `cargo`, edition 2024 — Rust 1.85+)
- `pkg-config`
- `libudev` development headers
- Wayland + `libxkbcommon` development headers (and X11 libraries if running X11)
- OpenGL / Mesa EGL runtime & dev headers
- `python3` (optional, for running `init_module.py` in `Perry-Modules`)

---

## 1. Prebuilt Downloads (No Rust Toolchain Needed)

### AppImage (Direct Download)

**[Download `Perry-linux-x86_64.AppImage` (Latest)](https://github.com/brightestautumn/Perry-Peripheral-Manager/releases/latest/download/Perry-linux-x86_64.AppImage)**

```bash
chmod +x Perry-linux-x86_64.AppImage
./Perry-linux-x86_64.AppImage
```

> AppImage bundles `perry`, `perry-module-host`, `perry-modctl`, and `perry-inputd`. You still need udev access for vendor HID devices (`./Perry-linux-x86_64.AppImage` or install the base `uinput` rule from a release tarball if using host macros). On distros without FUSE 2, run with `--appimage-extract-and-run`.

### Tarball (`.tar.gz`)

Download `perry-<version>-linux-x86_64.tar.gz` from the [Releases page](https://github.com/brightestautumn/Perry-Peripheral-Manager/releases/latest), then extract and run the bundled installer:

```bash
tar -xzf perry-*-linux-x86_64.tar.gz
cd perry-*-linux-x86_64
./install.sh
```

Verify integrity first if you also downloaded `SHA256SUMS`:

```bash
sha256sum -c SHA256SUMS --ignore-missing
```

---

## 2. Build from Source — Install Dependencies by Distro

### Arch Linux / CachyOS / EndeavourOS / Manjaro

```bash
sudo pacman -S --needed base-devel rust pkgconf systemd-libs wayland libxkbcommon libx11 libxcursor libxi mesa
```

### Debian / Ubuntu / Pop!_OS / Linux Mint

```bash
sudo apt-get update
sudo apt-get install -y build-essential pkg-config libudev-dev libwayland-dev libxkbcommon-dev libx11-dev libxcursor-dev libxi-dev libgl1-mesa-dev
```

Install Rust via `rustup` if your distro packages an older compiler:

```bash
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
```

### Fedora / Nobara / RHEL-family

```bash
sudo dnf install -y gcc gcc-c++ make pkgconf-pkg-config systemd-devel wayland-devel libxkbcommon-devel libX11-devel libXcursor-devel libXi-devel mesa-libGL-devel
```

### openSUSE Tumbleweed / Leap

```bash
sudo zypper install -y gcc gcc-c++ make pkg-config systemd-devel wayland-devel libxkbcommon-devel libX11-devel libXcursor-devel libXi-devel Mesa-libGL-devel
```

### Void Linux

```bash
sudo xbps-install -S base-devel pkg-config eudev-libudev-devel wayland-devel libxkbcommon-devel libX11-devel libXcursor-devel libXi-devel MesaLib-devel
```

### Gentoo

Ensure `media-libs/mesa`, `dev-libs/wayland`, `x11-libs/libxkbcommon`, `virtual/libudev`, and `virtual/pkgconfig` are installed (plus `dev-lang/rust-bin` or `dev-lang/rust` supporting Rust edition 2024).

### Alpine Linux (musl)

```bash
sudo apk add build-base pkgconf eudev-dev wayland-dev libxkbcommon-dev libx11-dev libxcursor-dev libxi-dev mesa-dev rust cargo
```

### NixOS (development shell)

```nix
# shell.nix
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

Then run `nix-shell`.

---

## 3. Build & Install from Source

```bash
git clone https://github.com/brightestautumn/Perry-Peripheral-Manager.git
cd Perry-Peripheral-Manager

# Recommended: builds release binaries and installs launcher, icons, udev rule, and systemd user unit
./scripts/install.sh
```

What `./scripts/install.sh` installs (override `$PREFIX`, defaults to `$HOME/.local`):

- `$PREFIX/bin/perry`
- `$PREFIX/bin/perry-module-host`
- `$PREFIX/bin/perry-modctl`
- `$PREFIX/bin/perry-inputd`
- `$PREFIX/share/applications/io.github.perry.Manager.desktop`
- `$PREFIX/share/icons/hicolor/{16..512}x{16..512}/apps/io.github.perry.Manager.png`
- `$PREFIX/share/metainfo/io.github.perry.Manager.metainfo.xml`
- `$HOME/.config/systemd/user/perry-input.service`
- `/usr/lib/udev/rules.d/60-perry-uinput.rules` (asks for `sudo`)

Make sure `$HOME/.local/bin` is on your `PATH`.

### Desktop Entry Only

If you built or copied binaries manually:

```bash
./scripts/install.sh --desktop-only
# or:
perry --install-desktop
```

### Running from Source Without Installing

```bash
./scripts/run-source.sh --simulate
```

---

## 4. Permissions & Hardware Access (`udev` / `uinput`)

Perry accesses vendor HID nodes as your normal user (never run the GUI as `root`).

1. **Base `uinput` rule** (installed by `install.sh` to `/usr/lib/udev/rules.d/60-perry-uinput.rules`) lets `perry-inputd` emit host-side macros and shortcuts.
2. **Per-module HID rules:** After installing a module, run:

   ```bash
   perry-modctl sync-udev --apply
   ```

   (or click **Sync udev** in **Modules** / **Settings**). Unplug and replug your device if permissions don't refresh immediately.
3. **Optional `perry-inputd` user service:**

   ```bash
   systemctl --user enable --now perry-input.service
   systemctl --user status perry-input.service
   ```

---

## 5. Installing Device Modules

Perry ships with **zero** built-in device modules. Install modules offline from a checkout of [Perry-Modules](https://github.com/brightestautumn/Perry-Modules) or via **Modules → Add Module** inside Perry:

```bash
git clone https://github.com/brightestautumn/Perry-Modules.git
perry-modctl install ./Perry-Modules/evofox-phantom-air
perry-modctl sync-udev --apply
```

---

## 6. Wayland / X11 & Memory Tips

- Perry runs natively on both **Wayland** and **X11** (check **Settings** to see the active session).
- On dual-GPU laptops, GLVND may map both Mesa and vendor ICDs into RAM. You can optionally pin Mesa EGL when launching if you want a smaller RSS footprint (e.g. `__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json perry`).

---

## 7. Uninstall

Use the bundled uninstall script (available both in the repo and inside release tarballs):

```bash
# Remove binaries, desktop entry, icons, metainfo, and systemd user unit (keeps profiles & modules)
./scripts/uninstall.sh

# Also remove /usr/lib/udev/rules.d/60-perry-uinput.rules
./scripts/uninstall.sh --remove-udev

# Also wipe saved profiles, preferences, and installed modules (~/.config/perry & ~/.local/share/perry)
./scripts/uninstall.sh --remove-udev --purge
```
