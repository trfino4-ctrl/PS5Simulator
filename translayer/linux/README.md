# APEX TransLayer — PS4 Linux runtime

This layer targets **x86_64 Linux** on the PS4. The selected Belize kernel is a
candidate kernel asset; verifying its download and checksum does not prove that
it boots a particular PS4 model or that its GPU driver works.

## APKLayer runtime

The upstream APKLayer source is pinned as the Git submodule
`translayer/vendor/apklayer`. Build the x86_64 package and its complete Nix
runtime closure on an x86_64 Linux builder:

```sh
nix --extra-experimental-features 'nix-command flakes' build ./translayer/vendor/apklayer#apklayer
```

For a portable closure archive suitable for a PS4 Linux installation:

```sh
bash translayer/linux/scripts/build-apklayer-runtime.sh
sudo bash translayer/linux/scripts/install-apklayer-runtime.sh dist/apklayer-x86_64-runtime.tar.gz
```

The build produces `dist/apklayer-x86_64-runtime.tar.gz` and a SHA-256 file.
The archive includes the Nix store closure, including APKLayer's Android
framework/runtime package. It does not contain PS4-specific GPU drivers.

After installation, log in to a Wayland desktop as the normal user and run:

```sh
apklayer setup
apklayer status
```

APKLayer requires x86_64 Linux, a Wayland session, Mesa GBM/EGL/GLES and a
working host GPU driver. Its upstream x86_64 path has been tested on a PC, but
not on every PS4 Linux kernel/GPU combination. The PS4's GCN GPU must be
exposed by the selected kernel and Mesa stack before hardware-accelerated
Android rendering can be considered integrated. Do not force software
rendering and call it a successful game test.

## APEX service

Start the local UI/API with:

```sh
python3 translayer/linux/service/server.py
```

The default UI/API is bound to 127.0.0.1:8765. The library directory is
`/APEX/Games`. Transfer APK files there using an FTP daemon configured on the
PS4 Linux installation; this repository does not silently expose an
unauthenticated FTP server.

- `GET /api/library`: lists top-level APK and XAPK files.
- `GET /api/system`: reads real RAM data; FPS is not fabricated.
- `GET /api/runtime`: reports CLI, Wayland and GPU-device readiness.
- `POST /api/launch`: launches a validated APK through APKLayer.

APKLayer documents APK install/run. XAPK is a container that may contain
multiple split APKs; the current APEX service lists XAPK files but deliberately
does not claim to install or launch them until split-package installation is
implemented and tested.

## PS4 controller and game compatibility

The UI's controller navigation is frontend input only. A complete per-game
DualShock 4 mapping layer must translate Linux evdev events into Android input
events and be verified against each title. It is not marked complete here.
First acceptance test remains Red Ball 4.

## Acceptance gates

1. Belize kernel boots on the exact PS4 CUH model.
2. Mesa reports the PS4 GPU and EGL/GLES hardware renderer.
3. APKLayer runtime setup and `apklayer status` succeed in Wayland.
4. A known x86_64 APK installs and opens.
5. ARM64-only APK translation is verified separately.
6. Red Ball 4 launches, renders, plays audio, and receives mapped DualShock 4 input.
7. FTP transfer from a phone places the APK in `/APEX/Games`, and the APEX UI sees it.

Until all gates pass on the target console, this is a buildable integration
candidate, not a PS4-tested Android compatibility system.
