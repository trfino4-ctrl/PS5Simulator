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
INFO=/apklayer-x86_64/BUILD-INFO.txt
[[ -s "$INFO" ]] || { echo "Runtime build metadata is missing." >&2; exit 1; }
STORE_PATH="$(sed -n 's/^store_path=//p' "$INFO")"
[[ "$STORE_PATH" == /nix/store/* ]] || { echo "Invalid Nix store path in build metadata." >&2; exit 1; }
BIN="$STORE_PATH/bin/apklayer"
[[ -x "$BIN" ]] || { echo "APKLayer binary is missing from the extracted Nix store closure." >&2; exit 1; }
install -d /usr/local/bin
ln -sfn "$BIN" /usr/local/bin/apklayer
/usr/local/bin/apklayer --version >/dev/null
echo "APKLayer installed: $BIN"
echo "Next: run 'apklayer setup' as the desktop user, inside a Wayland session."
