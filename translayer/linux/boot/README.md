# APEX PS4 Multiboot integration

APEX now pins the upstream PS4 Multiboot release v1.5.0-beta.10 and has a
GitHub Actions workflow that downloads the release assets, verifies each
SHA-256, preserves the upstream GPL-2.0 notice, and creates a transfer bundle.

Upstream project: https://github.com/blue0x1/PS4-Multiboot
Pinned release: https://github.com/blue0x1/PS4-Multiboot/releases/tag/v1.5.0-beta.10

## Verified release bundle

The workflow creates an artifact named
APEX-PS4-Multiboot-v1.5.0-beta.10. It contains the PS4 filesystem-relative
layout:

- data/linux/boot/bzImage
- data/linux/boot/initramfs.cpio.gz
- data/linux/boot/bootargs.txt
- data/payloads/linux-2048mb.bin
- data/payloads/linux-2048mb-14.02.bin
- user/home/ps4-mesa.tar.xz

The standard payload is the candidate for firmware 11.50. The 14.02-specific
payload must never be selected on 11.50. The payload itself detects firmware
and Southbridge according to upstream documentation.

## What is connected now

- Pinned upstream release and immutable SHA-256 values for six assets.
- Automated downloader/stager that rejects any checksum mismatch.
- Firmware-aware payload metadata for standard firmware and 14.02.
- CI workflow that builds a ZIP transfer bundle and a separate archive hash.
- GPL-2.0 license and upstream notices included in the bundle.
- Explicit boot handoff and acceptance contract in BOOT-FLOW.md.

## What still prevents a true one-click PKG boot

Upstream's documented launch path is GoldHEN's payload menu. Copying the
payload into /data/payloads does not execute it. A normal PS4 application
cannot be assumed to have permission to launch a kernel payload by itself.
The APEX PKG therefore still needs a verified, documented GoldHEN-supported
handoff interface before the app can automatically start Linux. Until then,
it must display a truthful "payload ready — launch from GoldHEN" state.

The Multiboot initramfs presents its own install/menu screen. The user must
install or select a Linux root filesystem there. After Linux reaches its
desktop, APEX's existing Linux service/UI can be enabled to start at login.
The first boot cannot show the APEX Linux desktop before a Linux root
filesystem exists.

## Hardware support

Upstream declares GoldHEN and firmware 5.05–14.02 support. Its README reports
Belize PS4 Pro testing, Aeolia original PS4 support, and experimental Baikal
Slim/Pro support. That does not prove every CUH revision works. The exact
console must be tested. A CUH label alone is not sufficient to choose a
Southbridge or certify kernel compatibility.

## Safety and data preservation

- No PS4 system software replacement.
- No automatic repartitioning of the internal drive by APEX.
- No overwrite of existing boot assets without a backup.
- No automatic kernel selection for unknown or conflicting hardware.
- No "Linux running" status until the PS4 has actually booted Linux.

See BOOT-FLOW.md for the intended user flow and physical-console acceptance
checklist. The CI artifact is checksum-verified; it is not itself proof of a
successful boot on the user's CUH-2016B.
