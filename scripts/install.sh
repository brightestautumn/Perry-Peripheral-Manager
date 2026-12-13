#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="$project_dir/build"
prefix="${PREFIX:-$HOME/.local}"

cmake -S "$project_dir" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build "$build_dir"
cmake --install "$build_dir" --prefix "$prefix"

mkdir -p "$HOME/.config/systemd/user"
install -Dm644 "$build_dir/perry-input.service" "$HOME/.config/systemd/user/perry-input.service"

if [ -d /usr/lib/udev/rules.d ]; then
  udev_dir="/usr/lib/udev/rules.d"
elif [ -d /lib/udev/rules.d ]; then
  udev_dir="/lib/udev/rules.d"
else
  udev_dir="/etc/udev/rules.d"
fi

echo
echo "Installing base uinput rule to $udev_dir/60-perry-uinput.rules (module HID rules can be synced via perry-modctl sync-udev)."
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
echo "Installed Perry to $prefix/bin."
echo "Make sure $prefix/bin is in your PATH, then launch 'perry' or install modules via Extensions / 'perry-modctl install <dir>'."
