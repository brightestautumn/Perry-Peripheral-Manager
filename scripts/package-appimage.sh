#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
do_build=1
fetch_tool=0
version="$(awk -F'"' '/^version = /{print $2; exit}' "$project_dir/Cargo.toml" || true)"
version="${version:-1.0.0}"

for arg in "$@"; do
  case "$arg" in
    --no-build) do_build=0 ;;
    --fetch-tool) fetch_tool=1 ;;
    --version=*) version="${arg#*=}" ;;
    -h|--help)
      echo "Usage: $0 [--no-build] [--fetch-tool] [--version=vX.Y.Z]"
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

tool="$(command -v appimagetool || true)"
if [ -z "$tool" ] && [ -x "$HOME/.local/bin/appimagetool" ]; then
  tool="$HOME/.local/bin/appimagetool"
fi
if [ -z "$tool" ] && [ -x "/tmp/appimagetool-x86_64.AppImage" ]; then
  tool="/tmp/appimagetool-x86_64.AppImage"
fi
if [ -z "$tool" ] && [ "$fetch_tool" -eq 1 ]; then
  tool="/tmp/appimagetool-x86_64.AppImage"
  curl -fL "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage" -o "$tool"
  chmod +x "$tool"
fi
if [ -z "$tool" ]; then
  echo "ERROR: appimagetool not found. Install it or rerun with --fetch-tool." >&2
  exit 1
fi

dist_dir="$project_dir/dist"
appdir="$dist_dir/Perry.AppDir"
out="$dist_dir/Perry-${tag}-linux-x86_64.AppImage"

rm -rf "$appdir" "$out"
mkdir -p "$appdir/usr/bin" "$appdir/usr/share/applications" "$appdir/usr/share/metainfo"

install -Dm755 "$project_dir/target/release/perry" "$appdir/usr/bin/perry"
install -Dm755 "$project_dir/target/release/perry-module-host" "$appdir/usr/bin/perry-module-host"
install -Dm755 "$project_dir/target/release/perry-modctl" "$appdir/usr/bin/perry-modctl"
install -Dm755 "$project_dir/target/release/perry-inputd" "$appdir/usr/bin/perry-inputd"

install -Dm644 "$project_dir/data/io.github.perry.Manager.desktop" "$appdir/io.github.perry.Manager.desktop"
install -Dm644 "$project_dir/data/io.github.perry.Manager.desktop" "$appdir/usr/share/applications/io.github.perry.Manager.desktop"
install -Dm644 "$project_dir/data/io.github.perry.Manager.png" "$appdir/io.github.perry.Manager.png"
install -Dm644 "$project_dir/data/io.github.perry.Manager.metainfo.xml" "$appdir/usr/share/metainfo/io.github.perry.Manager.metainfo.xml"
for sz in 16 24 32 48 64 128 256 512; do
  src="$project_dir/data/icons/${sz}x${sz}/io.github.perry.Manager.png"
  if [ -f "$src" ]; then
    install -Dm644 "$src" "$appdir/usr/share/icons/hicolor/${sz}x${sz}/apps/io.github.perry.Manager.png"
  fi
done

cat > "$appdir/AppRun" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
export PATH="$HERE/usr/bin:$PATH"
exec "$HERE/usr/bin/perry" "$@"
EOF
chmod +x "$appdir/AppRun"

ARCH=x86_64 "$tool" --appimage-extract-and-run "$appdir" "$out" 2>/dev/null || ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$tool" "$appdir" "$out"
rm -rf "$appdir"
(cd "$dist_dir" && sha256sum *.tar.gz *.AppImage perry-module-host-*-linux-x86_64 2>/dev/null > SHA256SUMS || true)
echo "Created $out"
