# APEX one-click Linux boot — integration contract

## Intended user experience

1. Install the APEX PKG while GoldHEN is active.
2. Open APEX. Its bootstrap checks GoldHEN availability, firmware, free space,
   and the exact Southbridge identifier. Unknown or conflicting hardware stops
   before any files are changed.
3. APEX downloads or reads the pinned Multiboot bundle and verifies every
   SHA-256 value.
4. APEX stages the files into the PS4 Multiboot layout, preserving existing
   files and keeping timestamped backups before replacement.
5. APEX connects to GoldHEN's documented BinLoader TCP endpoint on localhost
   port 9090 and streams the firmware-matched payload.
6. The PS4 boots the Multiboot initramfs/menu. The first run still requires the
   user to install or select a Linux root filesystem. APEX's Linux UI service
   can start after it has been installed/enabled in that Linux desktop.

## Verified upstream file layout

- /data/linux/boot/bzImage
- /data/linux/boot/initramfs.cpio.gz
- /data/linux/boot/bootargs.txt
- /data/payloads/linux-2048mb.bin
- /data/payloads/linux-2048mb-14.02.bin (only for firmware 14.02)
- /user/home/ps4-mesa.tar.xz (optional GPU userspace bundle)

The CI bundle stores these as relative paths under its root. The standard
payload is the appropriate candidate for firmware 11.50. The 14.02-specific
payload must not be selected on 11.50.

## Launch boundary

GoldHEN advertises a BinLoader server on TCP port 9090. APEX now attempts a
local connection to 127.0.0.1:9090 and streams the selected payload after
staging. This avoids pretending that copying a .bin file executes it. GoldHEN
describes BinLoader as experimental, so this path must be tested on the exact
GoldHEN build and firmware before it can be called reliable. If the endpoint is
unavailable, APEX reports the failure and leaves the staged files/backups in
place. The app uses a short auto-start countdown on its Linux Boot page; Circle
cancels it and Cross starts/retries immediately.

Do not attempt to replace the PS4 system software, repartition the internal
drive, or silently overwrite boot assets. The upstream installer owns Linux
disk-image installation; APEX must not reimplement that destructive operation.

## Hardware coverage

The upstream release says its payload detects firmware and Southbridge itself.
Its README reports testing on Belize PS4 Pro, Aeolia original PS4, and
experimental Baikal Slim/Pro. This does not certify every CUH revision.
The APEX hardware detector remains fail-closed, and unknown hardware must not
be assigned a kernel based on CUH marketing model alone.

## APEX desktop handoff

The PS4 Multiboot initramfs boots its own installer/menu. The user installs or
selects a Linux root filesystem there. Once the Linux desktop is up, APEX's
Linux service/UI can be enabled in that distro and opened automatically at
login. A first boot cannot display the APEX Linux desktop before a Linux root
filesystem has been installed.

## Acceptance checklist

- [ ] PKG bootstrap detects GoldHEN and firmware without changing system state.
- [ ] Exact Southbridge ID is read and unknown IDs fail closed.
- [ ] Every release asset matches its pinned SHA-256.
- [ ] Staging preserves and backs up pre-existing files.
- [ ] Local GoldHEN BinLoader hand-off succeeds on the user's GoldHEN/11.50.
- [ ] Multiboot menu reaches Linux on the user's CUH-2016B.
- [ ] Linux desktop and PS4 GPU acceleration work.
- [ ] APEX UI starts automatically after Linux desktop login.
- [ ] Reboot and recovery paths are tested.

The CI bundle is a verified upstream asset package, not proof of a successful
PS4 boot. The checkbox list must be completed on physical hardware.
