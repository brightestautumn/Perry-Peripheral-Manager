#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
do_build=1
version="$(awk -F'"' '/^version = /{print $2; exit}' "$project_dir/Cargo.toml" || true)"
version="${version:-1.0.0}"

for arg in "$@"; do
  case "$arg" in
    --no-build) do_build=0 ;;
    --version=*) version="${arg#*=}" ;;
    -h|--help)
      echo "Usage: $0 [--no-build] [--version=vX.Y.Z]"
      exit 0
      ;;
    *)
      echo "Unknown option: $arg" >&2
      exit 1
      ;;
  esac
done

case "$version" in
  v*) tag="$version" ;;
  *) tag="v$version" ;;
esac

if [ "$do_build" -eq 1 ]; then
  cargo build --manifest-path "$project_dir/Cargo.toml" --release --workspace
fi

dist_dir="$project_dir/dist"
pkg_name="perry-${tag}-linux-x86_64"
stage="$dist_dir/$pkg_name"

rm -rf "$stage" "$dist_dir/${pkg_name}.tar.gz"
mkdir -p "$stage/bin" "$stage/share/applications" "$stage/share/metainfo" "$stage/data"

install -Dm755 "$project_dir/target/release/perry" "$stage/bin/perry"
install -Dm755 "$project_dir/target/release/perry-module-host" "$stage/bin/perry-module-host"
install -Dm755 "$project_dir/target/release/perry-modctl" "$stage/bin/perry-modctl"
install -Dm755 "$project_dir/target/release/perry-inputd" "$stage/bin/perry-inputd"
install -Dm755 "$project_dir/target/release/perry-module-host" "$dist_dir/perry-module-host-${tag}-linux-x86_64"

install -Dm644 "$project_dir/data/io.github.perry.Manager.desktop" "$stage/share/applications/io.github.perry.Manager.desktop"
install -Dm644 "$project_dir/data/io.github.perry.Manager.metainfo.xml" "$stage/share/metainfo/io.github.perry.Manager.metainfo.xml"
for sz in 16 24 32 48 64 128 256 512; do
  src="$project_dir/data/icons/${sz}x${sz}/io.github.perry.Manager.png"
  if [ -f "$src" ]; then
    install -Dm644 "$src" "$stage/share/icons/hicolor/${sz}x${sz}/apps/io.github.perry.Manager.png"
  fi
done
install -Dm644 "$project_dir/data/60-perry-uinput.rules" "$stage/data/60-perry-uinput.rules"
install -Dm644 "$project_dir/data/perry-input.service.in" "$stage/data/perry-input.service.in"
install -Dm644 "$project_dir/README.md" "$stage/README.md"
install -Dm755 "$project_dir/scripts/uninstall.sh" "$stage/uninstall.sh"

cat > "$stage/install.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail

pkg_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
prefix="${PREFIX:-$HOME/.local}"
bin_dir="$prefix/bin"
apps_dir="$prefix/share/applications"
icons_dir="$prefix/share/icons/hicolor"
metainfo_dir="$prefix/share/metainfo"

mkdir -p "$bin_dir" "$apps_dir" "$metainfo_dir" "$HOME/.config/systemd/user"
rm -f "$bin_dir/perry-plugin-host"
install -Dm755 "$pkg_dir/bin/perry" "$bin_dir/perry"
install -Dm755 "$pkg_dir/bin/perry-module-host" "$bin_dir/perry-module-host"
install -Dm755 "$pkg_dir/bin/perry-modctl" "$bin_dir/perry-modctl"
install -Dm755 "$pkg_dir/bin/perry-inputd" "$bin_dir/perry-inputd"

awk -v exec_val="$bin_dir/perry" '
  /^Exec=/ { print "Exec=" exec_val; next }
  { print }
' "$pkg_dir/share/applications/io.github.perry.Manager.desktop" > "$apps_dir/io.github.perry.Manager.desktop"
install -Dm644 "$pkg_dir/share/metainfo/io.github.perry.Manager.metainfo.xml" "$metainfo_dir/io.github.perry.Manager.metainfo.xml"
cp -r "$pkg_dir/share/icons/hicolor/"* "$icons_dir/" 2>/dev/null || true

sed "s|@PERRY_INPUTD_PATH@|$bin_dir/perry-inputd|g" \
  "$pkg_dir/data/perry-input.service.in" > "$HOME/.config/systemd/user/perry-input.service"

if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -f -t "$icons_dir" >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$apps_dir" >/dev/null 2>&1 || true
fi

if [ -d /usr/lib/udev/rules.d ]; then
  udev_dir="/usr/lib/udev/rules.d"
elif [ -d /lib/udev/rules.d ]; then
  udev_dir="/lib/udev/rules.d"
else
  udev_dir="/etc/udev/rules.d"
fi
echo "Installing base uinput rule to $udev_dir/60-perry-uinput.rules (sudo)..."
sudo install -Dm644 "$pkg_dir/data/60-perry-uinput.rules" "$udev_dir/60-perry-uinput.rules"
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=misc || true

if command -v systemctl >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
  systemctl --user daemon-reload
  systemctl --user enable --now perry-input.service >/dev/null 2>&1 || true
fi

echo "Installed Perry into $prefix. Ensure $bin_dir is in your PATH."
EOF
chmod +x "$stage/install.sh"

tar -czf "$dist_dir/${pkg_name}.tar.gz" -C "$dist_dir" "$pkg_name"
rm -rf "$stage"
(cd "$dist_dir" && sha256sum *.tar.gz *.AppImage perry-module-host-*-linux-x86_64 2>/dev/null > SHA256SUMS || true)
echo "Created $dist_dir/${pkg_name}.tar.gz"
