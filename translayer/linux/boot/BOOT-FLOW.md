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
5. APEX requests the Linux payload hand-off.
6. The PS4 boots the Multiboot initramfs/menu. After the user chooses or has
   configured a Linux installation, the Linux desktop starts APEX automatically.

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

Upstream documents that the payload is run from GoldHEN's payload menu. A
normal PS4 application cannot be assumed to have permission to execute a
kernel payload merely because it can copy files. Therefore the PKG-to-payload
handoff must be implemented against a documented GoldHEN-supported launch
interface and tested on the target firmware. Until that is present, APEX must
show a clear one-time "payload ready — launch from GoldHEN" handoff rather
than claiming that Linux has started.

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
- [ ] GoldHEN payload hand-off is supported on firmware 11.50.
- [ ] Multiboot menu reaches Linux on the user's CUH-2016B.
- [ ] Linux desktop and PS4 GPU acceleration work.
- [ ] APEX UI starts automatically after Linux desktop login.
- [ ] Reboot and recovery paths are tested.

The CI bundle is a verified upstream asset package, not proof of a successful
PS4 boot. The checkbox list must be completed on physical hardware.
