# APEX TransLayer — integrated PS4 Linux package

This is the single-PKG integration path for the PS4 Linux boot assets and
APKLayer runtime. The PKG contains both the native PS4 launcher and a Linux
rootfs/boot kit; the Android runtime remains a Linux process, not an Orbis PRX.

## Included in the integrated PKG

- PS4 MultiBoot kernel, initramfs, boot arguments and GoldHEN payload, pinned
  to blue0x1/PS4-Multiboot release v1.5.0-beta.10.
- The matching PS4 Mesa graphics archive.
- An x86_64 Kali PS4 rootfs based on blue0x1/kali-ps4 v1.0.0.
- The complete APKLayer Nix closure, built with its Android framework/native runtime
  included; the first launch does not need a separate runtime bundle download.
- APEX's Linux API/UI service, Weston startup and browser kiosk configuration.
- A native PS4-side staging screen that copies assets to the expected internal
  paths and sends the Linux payload to GoldHEN BinLoader.

## First use

1. Install the integrated APEX PKG while GoldHEN is active.
2. Open APEX TransLayer and navigate to LINUX BOOT.
3. Choose COPY LINUX KIT. The app copies boot files to /data/linux/boot/,
   the payload to /data/payloads/, and the APEX rootfs and Mesa archive to
   /user/home/. It writes temporary files first and renames only after a
   complete copy.
4. Choose START LINUX. APEX sends the payload to local GoldHEN BinLoader
   on TCP 9090, then tries 9020 if the first port is unavailable.
5. The MultiBoot menu selects the APEX root filesystem by default. Choose the
   on-screen install option and select a disk size yourself. The upstream
   welcome screen can default to installing on the PS4 drive after 60 seconds
   without input, so stay at the console and do not leave this screen unattended.
6. The Kali desktop logs in locally as the kali user automatically. The APEX
   session starts Weston, initializes APKLayer from its embedded complete runtime
   and opens the game-library screen.
   SSH is disabled by default so the stock kali/kali password is not exposed
   over the network. Change the local account password before enabling SSH.
7. On later boots, use START LINUX again.

Completing the payload send is not proof that Linux booted. If BinLoader does
not accept the payload, APEX reports a connection failure.

## Device compatibility and safety

Firmware 11.50 is inside the upstream MultiBoot loader's declared firmware
range of 5.05–14.02. The upstream project reports testing on a Pro Belize
console; Baikal Slim/Pro support is marked experimental. CUH-2016B alone
does not identify the southbridge, and this exact console has not been tested.

The Linux installer creates a separate image file on the PS4 user-storage
partition; it does not repartition or format the PS4 system disk. You choose
the image size during the first install. Leave enough free space for the
selected image and the staged rootfs/Mesa files. Android TV and the existing APEX PKG are not deleted by the
staging process.

CI verifies source asset checksums, runtime contents and PKG filesystem
entries. It cannot certify PS4 boot, GPU rendering, audio, controller input
or Android game compatibility. Red Ball 4 remains the first game acceptance
test after the physical console boots Linux and APKLayer.
