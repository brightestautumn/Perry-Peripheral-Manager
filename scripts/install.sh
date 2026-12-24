#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
prefix="${PREFIX:-$HOME/.local}"
bin_dir="$prefix/bin"
apps_dir="$prefix/share/applications"
icons_dir="$prefix/share/icons/hicolor"
metainfo_dir="$prefix/share/metainfo"
desktop_only=0

for arg in "$@"; do
  case "$arg" in
    --desktop-only) desktop_only=1 ;;
    *)
      echo "Unknown option: $arg" >&2
      echo "Usage: $0 [--desktop-only]" >&2
      exit 1
      ;;
  esac
done

escape_desktop_exec() {
  local p="$1"
  case "$p" in
    *[[:space:]\"\'\`\$\\\;\&\|\<\>\(\)\*\#\?\[\]\~]*)
      local escaped="${p//\\/\\\\}"
      escaped="${escaped//\"/\\\"}"
      escaped="${escaped//\$/\\\$}"
      escaped="${escaped//\`/\\\`}"
      printf '"%s"' "$escaped"
      ;;
    *)
      printf '%s' "$p"
      ;;
  esac
}

install_desktop_integration() {
  local desktop_src="$project_dir/data/io.github.perry.Manager.desktop"
  local desktop_dst="$apps_dir/io.github.perry.Manager.desktop"
  local exec_path="$bin_dir/perry"
  local exec_line
  exec_line="$(escape_desktop_exec "$exec_path")"

  mkdir -p "$apps_dir" "$metainfo_dir"

  # Remove stale scalable placeholder SVG so launchers always pick up the real logo.
  rm -f "$icons_dir/scalable/apps/io.github.perry.Manager.svg"

  local sz icon_src
  for sz in 16 24 32 48 64 128 256 512; do
    icon_src="$project_dir/data/icons/${sz}x${sz}/io.github.perry.Manager.png"
    if [ -f "$icon_src" ]; then
      install -Dm644 "$icon_src" "$icons_dir/${sz}x${sz}/apps/io.github.perry.Manager.png"
    fi
  done
  # Ensure 512x512 always exists even if data/icons was omitted.
  if [ ! -f "$icons_dir/512x512/apps/io.github.perry.Manager.png" ] && [ -f "$project_dir/data/io.github.perry.Manager.png" ]; then
    install -Dm644 "$project_dir/data/io.github.perry.Manager.png" "$icons_dir/512x512/apps/io.github.perry.Manager.png"
  fi

  # Render desktop entry pointing at the exact installed binary path.
  awk -v exec_val="$exec_line" -v raw_path="$exec_path" '
    /^Exec=/ {
      print "Exec=" exec_val
      if (raw_path !~ /[[:space:]]/) {
        print "TryExec=" raw_path
      }
      next
    }
    /^TryExec=/ { next }
    { print }
  ' "$desktop_src" > "${desktop_dst}.tmp"
  install -Dm644 "${desktop_dst}.tmp" "$desktop_dst"
  rm -f "${desktop_dst}.tmp"

  if [ -f "$project_dir/data/io.github.perry.Manager.metainfo.xml" ]; then
    install -Dm644 "$project_dir/data/io.github.perry.Manager.metainfo.xml" "$metainfo_dir/io.github.perry.Manager.metainfo.xml"
  fi

  if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate "$desktop_dst"
  fi
  if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$icons_dir" >/dev/null 2>&1 || true
  fi
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$apps_dir" >/dev/null 2>&1 || true
  fi
}

if [ "$desktop_only" -eq 1 ]; then
  install_desktop_integration
  echo "Installed desktop entry, icons (16x16-512x512), and metainfo under $prefix/share."
  exit 0
fi

cargo build --manifest-path "$project_dir/Cargo.toml" --release --workspace

mkdir -p "$bin_dir" "$HOME/.config/systemd/user"
install -Dm755 "$project_dir/target/release/perry" "$bin_dir/perry"
rm -f "$bin_dir/perry-plugin-host"
install -Dm755 "$project_dir/target/release/perry-module-host" "$bin_dir/perry-module-host"
install -Dm755 "$project_dir/target/release/perry-modctl" "$bin_dir/perry-modctl"
install -Dm755 "$project_dir/target/release/perry-inputd" "$bin_dir/perry-inputd"
install_desktop_integration

sed "s|@PERRY_INPUTD_PATH@|$bin_dir/perry-inputd|g" \
  "$project_dir/data/perry-input.service.in" > "$HOME/.config/systemd/user/perry-input.service"

if [ -d /usr/lib/udev/rules.d ]; then
  udev_dir="/usr/lib/udev/rules.d"
elif [ -d /lib/udev/rules.d ]; then
  udev_dir="/lib/udev/rules.d"
else
  udev_dir="/etc/udev/rules.d"
fi

echo
echo "Installing base uinput rule to $udev_dir/60-perry-uinput.rules (module HID rules can be synced via perry-modctl sync-udev --apply)."
sudo install -Dm644 "$project_dir/data/60-perry-uinput.rules" "$udev_dir/60-perry-uinput.rules"
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=misc || true

if [ ! -e /dev/uinput ] && command -v modprobe >/dev/null 2>&1; then
  sudo modprobe uinput || true
fi

if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user daemon-reload
  systemctl --user enable --now perry-input.service >/dev/null 2>&1 || true
fi

echo
echo "Installed Perry (Rust / egui / Luau) to $bin_dir."
echo "Desktop entry installed at $apps_dir/io.github.perry.Manager.desktop (icon: io.github.perry.Manager)."
echo "Make sure $bin_dir is in your PATH, then launch 'perry' from your app launcher or terminal."
