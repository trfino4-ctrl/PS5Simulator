#!/usr/bin/env bash
set -euo pipefail

ARCH="$(uname -m)"
[[ "$ARCH" == "x86_64" ]] || { echo "APEX APKLayer runtime requires x86_64; found $ARCH." >&2; exit 2; }
[[ $# -eq 1 ]] || { echo "Usage: sudo $0 /path/to/apklayer-x86_64-runtime.tar.gz" >&2; exit 2; }
ARCHIVE="$(realpath "$1")"
[[ -f "$ARCHIVE" ]] || { echo "Runtime archive not found: $ARCHIVE" >&2; exit 2; }
[[ "$EUID" -eq 0 ]] || { echo "Run this installer with sudo." >&2; exit 2; }

tar -tzf "$ARCHIVE" >/dev/null
tar -xzf "$ARCHIVE" -C /
BIN="$(realpath /dist/apklayer-x86_64/bin/apklayer 2>/dev/null || true)"
if [[ -z "$BIN" || ! -x "$BIN" ]]; then
  # The archive's convenience directory may have been extracted under /.
  BIN="$(find /nix/store -path '*/bin/apklayer' -type f -executable -print -quit 2>/dev/null || true)"
fi
[[ -n "$BIN" && -x "$BIN" ]] || { echo "Could not locate the installed apklayer binary in the Nix store." >&2; exit 1; }
install -d /usr/local/bin
ln -sfn "$BIN" /usr/local/bin/apklayer
/usr/local/bin/apklayer --help >/dev/null
echo "APKLayer installed: $BIN"
echo "Next: run 'apklayer setup' as the desktop user, inside a Wayland session."
