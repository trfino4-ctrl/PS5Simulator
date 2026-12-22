#!/usr/bin/env bash
set -u

# Hardware preflight for PS4 Linux. This does not claim that every CUH boots.
# It gathers non-invasive identifiers and checks the Linux graphics stack.

fail=0
pass() { printf '[OK]   %s\n' "$*"; }
warn() { printf '[WARN] %s\n' "$*"; }
bad()  { printf '[FAIL] %s\n' "$*"; fail=1; }

echo "APEX TransLayer — PS4 compatibility report"
echo "Date: $(date -u +%FT%TZ 2>/dev/null || echo unknown)"
echo "Kernel: $(uname -r)"
echo "Architecture: $(uname -m)"
echo

[[ "$(uname -m)" == x86_64 ]] && pass "x86_64 userspace" || bad "Expected x86_64 userspace"
if grep -qiE 'PlayStation 4|Orbis|PS4' /sys/firmware/devicetree/base/model /sys/class/dmi/id/product_name 2>/dev/null; then
  pass "PS4 platform string detected"
else
  warn "No standard PS4 model string exposed by firmware; CUH may need manual identification"
fi

echo
echo "CPU:"
grep -m1 -E 'model name|Hardware|Processor' /proc/cpuinfo 2>/dev/null || true

echo
echo "PCI / GPU:"
if command -v lspci >/dev/null 2>&1; then
  lspci -nn | grep -Ei 'VGA|3D|Display|AMD|ATI' || warn "No display controller reported by lspci"
else
  warn "lspci unavailable; install pciutils for detailed GPU identification"
fi

if compgen -G '/dev/dri/renderD*' >/dev/null; then
  pass "DRM render node present: $(printf '%s ' /dev/dri/renderD*)"
else
  bad "No DRM render node; GPU acceleration cannot be verified"
fi
if compgen -G '/dev/dri/card*' >/dev/null; then
  pass "DRM card node present"
else
  warn "No DRM card node"
fi

echo
echo "Mesa / EGL:"
if command -v eglinfo >/dev/null 2>&1; then
  eglinfo -B 2>&1 | sed -n '1,35p'
elif command -v glxinfo >/dev/null 2>&1; then
  glxinfo -B 2>&1 | sed -n '1,35p'
else
  warn "Neither eglinfo nor glxinfo is installed; renderer cannot be verified"
fi

echo
echo "Wayland:"
if [[ -n "${WAYLAND_DISPLAY:-}" && -n "${XDG_RUNTIME_DIR:-}" && -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" ]]; then
  pass "Wayland socket available"
else
  warn "No active Wayland session (run this check from the desktop session)"
fi

echo
echo "APKLayer:"
if command -v apklayer >/dev/null 2>&1; then
  pass "APKLayer CLI found: $(command -v apklayer)"
  apklayer status 2>&1 || warn "APKLayer status did not report ready"
else
  warn "APKLayer CLI not installed"
fi

echo
echo "Result:"
if [[ "$fail" -eq 0 ]]; then
  echo "Basic platform checks passed. This is not a per-CUH boot or game compatibility certification."
else
  echo "One or more mandatory platform checks failed. Resolve these before testing APKLayer."
fi
echo "A complete all-CUH claim requires boot/GPU/input test evidence for each hardware family."
exit "$fail"
