# Releasing Perry (Tarball, AppImage & GitHub Releases)

Releases are automated via [.github/workflows/release.yml](../.github/workflows/release.yml) whenever you push a `v*` tag.

---

## 1. Automated GitHub Release (Recommended)

1. Update `version` in [Cargo.toml](../Cargo.toml) (`[workspace.package]`), `APP_VERSION` in `crates/perry-sdk/src/types.rs`, and `<releases>` in `data/io.github.perry.Manager.metainfo.xml`.
2. Commit the version bump and verify tests pass:
   ```bash
   cargo test --workspace
   ```
3. Tag and push:
   ```bash
   git tag -a v1.0.0 -m "Perry v1.0.0"
   git push origin main --tags
   ```
4. GitHub Actions builds and publishes a Release containing:
   - `Perry-linux-x86_64.AppImage` *(stable filename so `/releases/latest/download/Perry-linux-x86_64.AppImage` always works)*
   - `perry-v1.0.0-linux-x86_64.tar.gz` *(prebuilt binaries + standalone `install.sh` + `uninstall.sh` + udev/systemd files)*
   - `perry-module-host-linux-x86_64` *(standalone binary used by `Perry-Modules` PR checks)*
   - `SHA256SUMS`

---

## 2. Building a Tarball Locally

```bash
./scripts/package-tarball.sh
# Or reuse an existing release build and specify a version tag:
./scripts/package-tarball.sh --no-build --version=v1.0.0
```

Outputs `dist/perry-<tag>-linux-x86_64.tar.gz`, `dist/perry-module-host-linux-x86_64`, and updates `dist/SHA256SUMS`.

---

## 3. Building an AppImage Locally

Requires `appimagetool` (or pass `--fetch-tool` to download the official x86_64 AppImage tool to `/tmp/`):

```bash
./scripts/package-appimage.sh --fetch-tool
# Or reuse an existing release build:
./scripts/package-appimage.sh --no-build --fetch-tool
```

Outputs `dist/Perry-linux-x86_64.AppImage` and updates `dist/SHA256SUMS`.

> Inside an AppImage, `perry` finds `perry-module-host` automatically right next to `current_exe()` (`usr/bin/`), so sandboxed Luau modules work with zero extra setup.

---

## 4. Verifying Artifacts

```bash
cd dist && sha256sum -c SHA256SUMS
chmod +x Perry-linux-x86_64.AppImage
./Perry-linux-x86_64.AppImage --simulate
```
