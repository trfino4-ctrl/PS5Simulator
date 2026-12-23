#!/usr/bin/env bash
set -euo pipefail

# Run from the repository root on x86_64 Linux with Nix installed.
# Builds the pinned APKLayer submodule, including its Android runtime closure.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$ROOT/translayer/vendor/apklayer"

if [[ "$(uname -m)" != "x86_64" ]]; then
  echo "This bundle target is x86_64 Linux; got $(uname -m)." >&2
  exit 2
fi
command -v nix >/dev/null || { echo "Nix is required (see translayer/linux/README.md)." >&2; exit 2; }

nix --extra-experimental-features 'nix-command flakes' build .#apklayer --no-link --print-out-paths > "$ROOT/apklayer-store-path.txt"
STORE_PATH="$(tail -n 1 "$ROOT/apklayer-store-path.txt")"
test -x "$STORE_PATH/bin/apklayer"
# APKLayer's CLI supports --version; --help is not a valid command and exits 2.
"$STORE_PATH/bin/apklayer" --version >/dev/null

OUT="$ROOT/dist/apklayer-x86_64"
mkdir -p "$OUT/bin"
ln -s "$STORE_PATH/bin/apklayer" "$OUT/bin/apklayer"
{
  printf 'architecture=x86_64\n'
  printf 'upstream_commit='
  git rev-parse HEAD
  printf 'store_path=%s\n' "$STORE_PATH"
  printf 'android_runtime=included_in_nix_closure\n'
  printf 'gpu_backend=host_mesa_gbm_egl_required\n'
  printf 'display=wayland_required\n'
} > "$OUT/BUILD-INFO.txt"

# Preserve the complete Nix closure so the target does not need to rebuild.
mapfile -t CLOSURE < <(nix-store -qR "$STORE_PATH")
tar -czf "$ROOT/dist/apklayer-x86_64-runtime.tar.gz" "${CLOSURE[@]}" -C "$ROOT/dist" apklayer-x86_64
sha256sum "$ROOT/dist/apklayer-x86_64-runtime.tar.gz" > "$ROOT/dist/apklayer-x86_64-runtime.tar.gz.sha256"
echo "Created dist/apklayer-x86_64-runtime.tar.gz"
