#!/usr/bin/env bash
set -euo pipefail

prefix="${PREFIX:-$HOME/.local}"
bin_dir="$prefix/bin"
apps_dir="$prefix/share/applications"
icons_dir="$prefix/share/icons/hicolor"
metainfo_dir="$prefix/share/metainfo"
config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/perry"
data_dir="${XDG_DATA_HOME:-$HOME/.local/share}/perry"

remove_udev=0
purge=0

for arg in "$@"; do
  case "$arg" in
    --remove-udev) remove_udev=1 ;;
    --purge) purge=1 ;;
    -h|--help)
      echo "Usage: $0 [--remove-udev] [--purge]"
      echo "  --remove-udev  Also remove /usr/lib/udev/rules.d/60-perry-uinput.rules (uses sudo)"
      echo "  --purge        Also delete saved profiles, preferences, and installed modules"
      exit 0
      ;;
    *)
      echo "Unknown option: $arg" >&2
      echo "Usage: $0 [--remove-udev] [--purge]" >&2
      exit 1
      ;;
  esac
done

if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user disable --now perry-input.service >/dev/null 2>&1 || true
fi
rm -f "$HOME/.config/systemd/user/perry-input.service"
if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user daemon-reload >/dev/null 2>&1 || true
fi

rm -f \
  "$bin_dir/perry" \
  "$bin_dir/perry-module-host" \
  "$bin_dir/perry-plugin-host" \
  "$bin_dir/perry-modctl" \
  "$bin_dir/perry-inputd"

rm -f \
  "$apps_dir/io.github.perry.Manager.desktop" \
  "$metainfo_dir/io.github.perry.Manager.metainfo.xml" \
  "$icons_dir/scalable/apps/io.github.perry.Manager.svg"

for sz in 16 24 32 48 64 128 256 512; do
  rm -f "$icons_dir/${sz}x${sz}/apps/io.github.perry.Manager.png"
done

if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d "$icons_dir" ]; then
  gtk-update-icon-cache -f -t "$icons_dir" >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1 && [ -d "$apps_dir" ]; then
  update-desktop-database "$apps_dir" >/dev/null 2>&1 || true
fi

if [ "$remove_udev" -eq 1 ]; then
  for d in /usr/lib/udev/rules.d /lib/udev/rules.d /etc/udev/rules.d; do
    if [ -f "$d/60-perry-uinput.rules" ]; then
      sudo rm -f "$d/60-perry-uinput.rules"
    fi
  done
  if command -v udevadm >/dev/null 2>&1; then
    sudo udevadm control --reload-rules >/dev/null 2>&1 || true
  fi
fi

if [ "$purge" -eq 1 ]; then
  rm -rf "$config_dir" "$data_dir"
  echo "Removed Perry config ($config_dir) and data ($data_dir)."
else
  echo "Kept saved profiles and modules in $config_dir and $data_dir (pass --purge to remove)."
fi

echo "Uninstalled Perry from $prefix."
