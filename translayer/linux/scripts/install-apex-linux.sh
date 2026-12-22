#!/usr/bin/env bash
set -euo pipefail

[[ "$EUID" -eq 0 ]] || { echo "Run with sudo." >&2; exit 2; }
TARGET_USER="${SUDO_USER:-}"
[[ -n "$TARGET_USER" && "$TARGET_USER" != root ]] || {
  echo "Run from the target desktop account with sudo; do not run from a root login." >&2
  exit 2
}
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
USER_HOME="$(getent passwd "$TARGET_USER" | cut -d: -f6)"
USER_ID="$(id -u "$TARGET_USER")"
[[ -d "$USER_HOME" ]] || { echo "Could not resolve home directory for $TARGET_USER." >&2; exit 1; }

install -d -o root -g root -m 0755 /opt/apex/translayer/linux
cp -a "$ROOT/translayer/linux/." /opt/apex/translayer/linux/
install -d -o "$TARGET_USER" -g "$(id -gn "$TARGET_USER")" "$USER_HOME/.config/systemd/user"
install -o "$TARGET_USER" -g "$(id -gn "$TARGET_USER")" -m 0644 \
  "$ROOT/translayer/linux/service/apex-ui.service" \
  "$USER_HOME/.config/systemd/user/apex-ui.service"

if getent group apexgames >/dev/null; then
  usermod -aG apexgames "$TARGET_USER"
fi
install -d -m 0755 /APEX/Games

# User service inherits the desktop session environment (including Wayland).
if [[ -S "/run/user/$USER_ID/bus" ]]; then
  runuser -u "$TARGET_USER" -- env \
    XDG_RUNTIME_DIR="/run/user/$USER_ID" \
    DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$USER_ID/bus" \
    systemctl --user daemon-reload
  runuser -u "$TARGET_USER" -- env \
    XDG_RUNTIME_DIR="/run/user/$USER_ID" \
    DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$USER_ID/bus" \
    systemctl --user enable --now apex-ui.service
else
  echo "UI unit installed. Log in to the desktop, then run: systemctl --user enable --now apex-ui.service"
fi

echo "APEX UI files installed under /opt/apex/translayer/linux."
echo "Game folder: /APEX/Games"
echo "Local UI: http://127.0.0.1:8765/"
echo "Runtime readiness: http://127.0.0.1:8765/api/runtime"
