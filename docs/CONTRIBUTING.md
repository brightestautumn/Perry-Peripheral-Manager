# Contributing to Perry

Thank you for contributing! Core and device modules live in separate repositories:

- **Core Manager (Rust / `egui` / `perry-sdk`):** `brightestautumn/Perry-Peripheral-Manager`
- **Device Modules (Luau):** `brightestautumn/Perry-Modules` (also see [Perry-Modules/docs/CONTRIBUTING.md](https://github.com/brightestautumn/Perry-Modules/blob/main/docs/CONTRIBUTING.md))

---

## 1. Anti-Bloat & Core Rules

1. **Zero vendor-specific code in core:** Device protocols, VID/PID lists, and hardware artwork belong in `Perry-Modules`, never in `perry-sdk`, `perry-ui`, or `perry-app`.
2. **Keep dependencies minimal:** Do not add heavy crates, embedded webviews, async runtimes, or duplicate icon sets. Reuse `egui`, `perry-ui`, and bundled Lucide SVGs.
3. **One vocabulary everywhere:** Use **module** (not *plugin* or *extension*) across UI copy, code, CLI help, and documentation.
4. **Standardized tabs per category:** Use `DeviceCategory::standard_tabs()` instead of adding per-device tabs.
5. **Offline-first & no hidden networking:** Core must never phone home, collect telemetry, or fetch URLs without an explicit user action. User-provided URLs must go through `validate_catalog_url()`.
6. **Module rules enforced across repos:** Modules must be Luau-only, declare a mandatory `status` (`tested` | `untested` | `unverified`), make zero network calls (`requires_internet: false`), stay lightweight, and ship clean transparent artwork.
7. **Respect clip rects & keyboard navigation:** Custom painters inside `ScrollArea` must intersect with `ui.clip_rect()`. Interactive controls must register through `perry_ui::kb_nav`.
8. **Protect the `keyd` boundary:** Keep `BUS_I8042` and `BUS_VIRTUAL` untouched in `perry-inputd`.
9. **No junk or personal artifacts:** Never commit local paths, screenshots, editor/agent scratch folders, build outputs, stale CMake files, or personal names/emails.
10. **Docs stay under `docs/`:** Keep only `README.md` at repository root. Put all other Markdown files in `docs/`.

---

## 2. Development Checks

```bash
# Run all unit & sandbox integration tests
cargo test --workspace

# Lint & formatting
cargo fmt --check
cargo clippy --workspace --all-targets

# Release build (opt-level="s", fat LTO, stripped)
cargo build --release --workspace

# Visual check when modifying UI
cargo run -p perry-app -- --simulate --snapshot /tmp/perry-check.png
```

Note: `crates/perry-module-host/tests/luau_sandbox.rs` and `crates/perry-sdk/tests/luau_sandbox_tests.rs` look for the sibling `../Modules/Perry-Modules/evofox-phantom-air` directory via `CARGO_MANIFEST_DIR` and skip cleanly when absent.

---

## 3. Keeping `SUPPORTED_DEVICES.md` Accurate

Whenever a module is added, promoted from `"untested"` → `"tested"`, or a new experimental widget becomes stable, update [SUPPORTED_DEVICES.md](SUPPORTED_DEVICES.md) in the same PR series. Never label untested hardware as **Tested**.

---

## 4. Commit & Privacy Hygiene

Consider using your GitHub noreply email before pushing:

```bash
git config user.email "<id>+<username>@users.noreply.github.com"
```

---

## 5. Pull Request Checklist

- [ ] No vendor-specific drivers or assets added to core
- [ ] Uses **module** terminology (no *plugin* / *extension* regressions)
- [ ] No unneeded dependencies, dead files, or personal paths
- [ ] `cargo test --workspace` passes
- [ ] UI changes checked with `--snapshot` and keyboard navigation (`Tab`, arrows, `Enter`, `Esc`)
- [ ] Docs under `docs/` updated if behavior, CLI flags, or APIs changed
