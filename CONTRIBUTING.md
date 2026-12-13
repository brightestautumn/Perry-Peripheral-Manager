# Contributing to Perry

Welcome! **Perry** is designed to keep its core manager clean, lightweight, and completely independent from individual hardware vendor protocols.

## Repository Scope

- **Core Manager (`Peripheral Manager/`)** — Desktop shell, capability-driven workspace views, Material UI widgets (`src/ui/`), core SDK (`src/sdk/`), CLI (`perry-modctl`), and virtual input service (`perry-inputd`).
- **Peripheral Modules (`Perry-Modules`)** — Kept separately (`Perry-Modules/<device-name>/`). Hardware-specific USB/HID packet framing and device illustrations belong in external modules, never hardcoded in core.

Read [docs/MODULES.md](docs/MODULES.md) and [ARCHITECTURE.md](ARCHITECTURE.md) before making changes.

## Local Build & Test

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure

# Run GUI locally
./build/perry --simulate
```

Before opening a pull request:
1. Build cleanly with zero `-Wall -Wextra -Wpedantic` warnings.
2. Add or update unit tests in `tests/` and verify `ctest` passes 100%.
3. Keep manufacturer/device logic out of `src/app/` and `src/ui/` — keep the core generic across mice, keyboards, gamepads, and headsets.
