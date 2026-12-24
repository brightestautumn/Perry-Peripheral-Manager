#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cargo build --manifest-path "$project_dir/Cargo.toml" --workspace

if [ "${PERRY_BUILD_ONLY:-0}" = "1" ]; then
  exit 0
fi

exec "$project_dir/target/debug/perry" "$@"
