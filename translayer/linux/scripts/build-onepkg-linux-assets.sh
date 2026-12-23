#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
WORK="$ROOT/.onepkg-work"
ASSETS="$ROOT/translayer/assets/linux"
RUNTIME="$ROOT/dist/apklayer-x86_64-runtime.tar.gz"
ROOTFS="$WORK/rootfs"
[[ "$(uname -m)" == x86_64 ]] || { echo "Build host must be x86_64." >&2; exit 2; }
[[ "$EUID" -eq 0 ]] || { echo "Run with sudo." >&2; exit 2; }
[[ -s "$RUNTIME" && -s "$RUNTIME.sha256" ]] || { echo "APKLayer runtime archive/checksum missing." >&2; exit 2; }
EXPECTED="$(awk 'NR==1 {print $1}' "$RUNTIME.sha256")"
ACTUAL="$(sha256sum "$RUNTIME" | awk '{print $1}')"
[[ "$ACTUAL" == "$EXPECTED" ]] || { echo "APKLayer runtime SHA-256 mismatch." >&2; exit 1; }
rm -rf "$WORK" "$ASSETS"
mkdir -p "$WORK/downloads" "$ROOTFS" "$ASSETS"

fetch_pinned() {
  local name="$1" url="$2" expected_size="$3" expected_sha="$4"
  local destination="$WORK/downloads/$name"
  curl --retry 4 --retry-all-errors --fail --location --silent --show-error "$url" -o "$destination"
  local actual_size actual_sha
  actual_size="$(stat -c '%s' "$destination")"
  actual_sha="$(sha256sum "$destination" | awk '{print $1}')"
  [[ "$actual_size" == "$expected_size" ]] || { echo "$name size mismatch." >&2; exit 1; }
  [[ "$actual_sha" == "$expected_sha" ]] || { echo "$name SHA-256 mismatch." >&2; exit 1; }
  printf 'Verified %-28s %12s bytes  %s\n' "$name" "$actual_size" "$actual_sha"
}
MB="https://github.com/blue0x1/PS4-Multiboot/releases/download/v1.5.0-beta.10"
KALI="https://github.com/blue0x1/kali-ps4/releases/download/v1.0.0"
fetch_pinned bzImage "$MB/bzImage" 17445888 c820e78ecf171c4a4c8740f2c5c0540b4b8024e183ffa3655560ecda922ee2e8
fetch_pinned initramfs.cpio.gz "$MB/initramfs.cpio.gz" 12664054 6c9cfe3cbccd60276547d5fcd0f94d97b1aee09146fc504a25881a344a866263
fetch_pinned bootargs.upstream.txt "$MB/bootargs.txt" 268 88fcdd2c160cf2f396371ffcb5f66722844b071129fd4f38ffc2b57e3fbc47d7
fetch_pinned linux-2048mb.bin "$MB/linux-2048mb.bin" 345472 e89480d660b43c2948607837d4fc9e53b00d0837306bbf5f120a3e61f1ddb176
fetch_pinned ps4-mesa.tar.xz "$MB/ps4-mesa.tar.xz" 46392672 8303213f51e8eb43c5f6f811e9f94beb4ad0ae3d7c4ef7d38d1a5286c5683076
fetch_pinned kali-ps4-rootfs.tar.xz "$KALI/kali-ps4-rootfs.tar.xz" 909384080 8339626af0f8ada0487781270bd31394229d02c408b1538712cdc4425118454d
fetch_pinned apklayer-runtime-x86_64-0.5.23.tar.zst \
  "https://github.com/erfanoabdi/apklayer/releases/download/v0.5.23/apklayer-runtime-x86_64-0.5.23.tar.zst" \
  619852027 c254be3b879b3b20f9f3e0ab1bfe7aebe9156e5f7b3b775c8c12739fd39bb9c3

# The upstream MultiBoot loader detects firmware and southbridge. It declares
# support for 5.05-14.02 (11.50 is in range), but Baikal Slim support is
# experimental and this CUH-2016B has not been physically tested.
tar -xJf "$WORK/downloads/kali-ps4-rootfs.tar.xz" -C "$ROOTFS"
test -x "$ROOTFS/usr/bin/apt-get"
tar -xzf "$RUNTIME" -C "$ROOTFS"
# APKLayer 0.5.24 pins Android runtime 0.5.23. Install that matching bundle
# directly into the default user data home so first boot setup works offline.
APKLAYER_DATA="$ROOTFS/home/kali/.local/share/apklayer"
APKLAYER_RUNTIME="$APKLAYER_DATA/runtime/0.5.23"
install -d "$APKLAYER_RUNTIME"
tar --zstd -xf "$WORK/downloads/apklayer-runtime-x86_64-0.5.23.tar.zst" -C "$APKLAYER_RUNTIME"
test -s "$APKLAYER_RUNTIME/runtime.json"
test -d "$APKLAYER_RUNTIME/android-root"
test -d "$APKLAYER_RUNTIME/android-libs"
ln -sfn 0.5.23 "$APKLAYER_DATA/runtime/current"
BUILD_INFO="$ROOTFS/apklayer-x86_64/BUILD-INFO.txt"
test -s "$BUILD_INFO"
STORE_PATH="$(sed -n 's/^store_path=//p' "$BUILD_INFO")"
[[ "$STORE_PATH" == /nix/store/* ]] || { echo "Invalid APKLayer store path." >&2; exit 1; }
test -x "$ROOTFS$STORE_PATH/bin/apklayer"
install -d "$ROOTFS/usr/local/bin"
ln -sfn "$STORE_PATH/bin/apklayer" "$ROOTFS/usr/local/bin/apklayer"
rm -rf "$ROOTFS/apklayer-x86_64"

tar -xJf "$WORK/downloads/ps4-mesa.tar.xz" -C "$ROOTFS"
test -x "$ROOTFS/opt/ps4-mesa/bin/ps4-mesa-enable"
mkdir -p "$ROOTFS/dev" "$ROOTFS/proc" "$ROOTFS/sys"
cp /etc/resolv.conf "$ROOTFS/etc/resolv.conf"
mount --bind /dev "$ROOTFS/dev"
mount --bind /proc "$ROOTFS/proc"
mount --bind /sys "$ROOTFS/sys"
cleanup_mounts() {
  umount "$ROOTFS/sys" 2>/dev/null || true
  umount "$ROOTFS/proc" 2>/dev/null || true
  umount "$ROOTFS/dev" 2>/dev/null || true
}
trap cleanup_mounts EXIT
chroot "$ROOTFS" /usr/bin/apt-get update
DEBIAN_FRONTEND=noninteractive chroot "$ROOTFS" /usr/bin/apt-get install -y --no-install-recommends weston xwayland wayland-utils firefox-esr libgbm1 libegl1 libgles2 libwayland-client0 libwayland-egl1 libxkbcommon0 libdrm2
chroot "$ROOTFS" /usr/bin/apt-get clean
rm -rf "$ROOTFS/var/lib/apt/lists/"*
chroot "$ROOTFS" /opt/ps4-mesa/bin/ps4-mesa-enable
chroot "$ROOTFS" /usr/sbin/groupadd -f render
chroot "$ROOTFS" /usr/sbin/usermod -aG video,render kali
chroot "$ROOTFS" /usr/bin/systemctl disable ssh.service || true
rm -f "$ROOTFS/etc/systemd/system/multi-user.target.wants/ssh.service" "$ROOTFS/etc/systemd/system/ssh.service"
cleanup_mounts
trap - EXIT

install -d "$ROOTFS/opt/apex/translayer/linux"
cp -a "$ROOT/translayer/linux/service" "$ROOTFS/opt/apex/translayer/linux/"
cp -a "$ROOT/translayer/linux/ui" "$ROOTFS/opt/apex/translayer/linux/"
install -d "$ROOTFS/APEX/Games" "$ROOTFS/home/kali/.config/autostart" "$ROOTFS/home/kali/.cache" "$ROOTFS/etc/lightdm/lightdm.conf.d"
cat > "$ROOTFS/etc/lightdm/lightdm.conf.d/50-apex-autologin.conf" <<'LIGHTDM'
[Seat:*]
autologin-user=kali
autologin-user-timeout=0
LIGHTDM
cat > "$ROOTFS/usr/local/bin/apex-session" <<'SESSION'
#!/usr/bin/env bash
set -euo pipefail
export XDG_RUNTIME_DIR="/run/user/$(id -u)"
mkdir -p "$XDG_RUNTIME_DIR" "$HOME/.cache"
export WAYLAND_DISPLAY="wayland-apex"
if [[ ! -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]]; then
  weston --backend=x11-backend.so --socket="$WAYLAND_DISPLAY" --idle-time=0 >"$HOME/.cache/apex-weston.log" 2>&1 &
  for _ in $(seq 1 60); do
    [[ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]] && break
    sleep 1
  done
fi
if [[ ! -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]]; then
  echo "APEX: Weston did not create its Wayland socket; see ~/.cache/apex-weston.log" >&2
  exit 1
fi
apklayer setup || true
export APEX_GAMES_DIR=/APEX/Games
export APEX_UI_HOST=127.0.0.1
export APEX_UI_PORT=8765
python3 /opt/apex/translayer/linux/service/server.py &
sleep 2
firefox-esr --kiosk http://127.0.0.1:8765/ >/dev/null 2>&1 &
wait
SESSION
chmod 0755 "$ROOTFS/usr/local/bin/apex-session"
cat > "$ROOTFS/home/kali/.config/autostart/apex-session.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=APEX Android Runtime
Comment=Start APKLayer and the APEX game library
Exec=/usr/local/bin/apex-session
Terminal=false
X-GNOME-Autostart-enabled=true
DESKTOP
chroot "$ROOTFS" /usr/bin/chown -R kali:kali /home/kali/.config/autostart /home/kali/.cache /home/kali/.local/share/apklayer
chroot "$ROOTFS" /usr/bin/chown -R kali:kali /APEX/Games

cp "$WORK/downloads/bootargs.upstream.txt" "$ASSETS/bootargs.upstream.txt"
cp "$WORK/downloads/bootargs.upstream.txt" "$ASSETS/bootargs.txt"
printf '\nps4_default=apex\nps4_disk_size=16G\n' >> "$ASSETS/bootargs.txt"
cp "$WORK/downloads/bzImage" "$ASSETS/bzImage"
cp "$WORK/downloads/initramfs.cpio.gz" "$ASSETS/initramfs.cpio.gz"
cp "$WORK/downloads/linux-2048mb.bin" "$ASSETS/linux-2048mb.bin"
cp "$WORK/downloads/ps4-mesa.tar.xz" "$ASSETS/ps4-mesa.tar.xz"
tar --numeric-owner --xattrs --acls -cJf "$ASSETS/apex-ps4-rootfs.tar.xz" -C "$ROOTFS" .

cat > "$ASSETS/BUILD-INFO.txt" <<INFO
APEX TransLayer integrated Linux bundle
Loader: blue0x1/PS4-Multiboot v1.5.0-beta.10; declared firmware range 5.05-14.02 (11.50 in range)
PS4 target: CUH-2016B Slim; exact southbridge not read from this console
Rootfs: Kali PS4 x86_64 v1.0.0 plus APKLayer Nix closure and offline Android runtime 0.5.23
Graphics: PS4 Mesa from MultiBoot v1.5.0-beta.10
Install: separate internal image file; no partition table modification
Hardware validation: not tested on CUH-2016B; upstream Baikal Slim support is experimental
PS4 boot, GPU rendering, APK launch, audio and controller input are not certified.
INFO
cat > "$ASSETS/THIRD_PARTY_NOTICES.txt" <<'NOTICES'
PS4 kernel, bootloader, initramfs, payload and PS4 Mesa:
  https://github.com/blue0x1/PS4-Multiboot — v1.5.0-beta.10 — GPL-2.0.
  Binary assets are unmodified.
Kali PS4 x86_64 root filesystem:
  https://github.com/blue0x1/kali-ps4 — v1.0.0.
  Packages within retain their respective upstream licences and trademarks.
APKLayer:
  https://github.com/erfanoabdi/apklayer — AGPL-3.0.
  The pinned submodule revision and its Nix runtime closure are included.
  Android runtime bundle 0.5.23 is from the same upstream release series
  and retains its upstream Apache-2.0 component licences (see its NOTICE).
APEX-added service/UI/integration scripts retain the PS5Simulator repository licence.
This experimental integration has not been boot-tested on CUH-2016B.
NOTICES
(cd "$ASSETS" && sha256sum bzImage initramfs.cpio.gz bootargs.txt linux-2048mb.bin ps4-mesa.tar.xz apex-ps4-rootfs.tar.xz BUILD-INFO.txt THIRD_PARTY_NOTICES.txt > SHA256SUMS)
echo "Integrated Linux assets prepared:"
du -h "$ASSETS"/*
rm -rf "$WORK" "$RUNTIME" "$RUNTIME.sha256"
