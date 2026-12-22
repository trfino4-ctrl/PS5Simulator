#!/usr/bin/env bash
set -euo pipefail

# Optional LAN-only FTP receiver for phone -> PS4 Linux APK transfers.
# FTP is plaintext: use only on a trusted private LAN.
[[ "$EUID" -eq 0 ]] || { echo "Run with sudo." >&2; exit 2; }

if command -v apt-get >/dev/null; then
  apt-get update
  DEBIAN_FRONTEND=noninteractive apt-get install -y vsftpd
elif command -v pacman >/dev/null; then
  pacman -Sy --noconfirm vsftpd
else
  echo "Unsupported package manager; install vsftpd manually." >&2
  exit 2
fi

groupadd -f apexgames
install -d -o root -g apexgames -m 2775 /APEX/Games

if ! id apexftp >/dev/null 2>&1; then
  useradd --no-create-home --home-dir /APEX/Games --shell /bin/bash --gid apexgames apexftp
fi
usermod -aG apexgames apexftp
usermod -d /APEX/Games apexftp
chown root:apexgames /APEX/Games
chmod 2775 /APEX/Games

echo "Set a strong FTP password for the dedicated 'apexftp' account:"
passwd apexftp

cat > /etc/vsftpd.conf <<'EOF'
listen=YES
listen_ipv6=NO
listen_port=2121
anonymous_enable=NO
local_enable=YES
write_enable=YES
local_umask=002
dirmessage_enable=YES
use_localtime=YES
xferlog_enable=YES
connect_from_port_20=YES
chroot_local_user=YES
allow_writeable_chroot=YES
userlist_enable=YES
userlist_deny=NO
userlist_file=/etc/vsftpd.apex-users
pasv_enable=YES
pasv_min_port=30000
pasv_max_port=30010
seccomp_sandbox=YES
EOF
printf '%s\n' apexftp > /etc/vsftpd.apex-users

systemctl enable --now vsftpd
echo
echo "FTP receiver ready on port 2121."
echo "Account: apexftp | Upload folder: /APEX/Games"
echo "Allow TCP 2121 and passive TCP 30000-30010 on your private LAN firewall."
echo "Add your desktop login to the apexgames group and log out/in to read uploads."
