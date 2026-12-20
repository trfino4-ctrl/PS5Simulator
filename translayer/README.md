# APEX TransLayer

**A general-purpose Android game compatibility project for jailbroken PlayStation 4.**

> Current status: foundation milestone (0.1.1). This build is a native PS4 dashboard and APK/XAPK inventory tool. It does **not** run Android games yet.

## What this project is trying to do

An APK is not a PS4 executable. Android games may contain ARM64 machine code, expect Android's Bionic/ART/JNI services, and render through Android graphics APIs. A PS4 homebrew app runs as an x86-64 Orbis process and uses the console's own system and graphics interfaces. A useful compatibility system therefore needs multiple independent layers:

1. **Package and metadata layer** — inspect APK/XAPK archives, manifests, split packages, assets and native ABIs.
2. **CPU compatibility layer** — translate supported AArch64 instructions to x86-64, with a guest process model and Android/Bionic syscall boundary.
3. **Android API layer** — progressively implement the Android NativeActivity, JNI, assets, threading, file, input and lifecycle contracts that games actually use.
4. **Graphics layer** — translate a constrained GLES/Vulkan feature set to a PS4-supported rendering path.
5. **Audio and input layer** — map Android audio/input behavior to PS4 audio output and DualShock 4 input.
6. **Runtime and launcher** — load, isolate, configure and report compatibility per game.

The project is intentionally modular. A game should only be marked compatible after a real test, not because its APK was successfully parsed.

## Included in milestone 0.1.1

- Native 1080p PS4 interface using SceVideoOut framebuffer presentation.
- DualShock 4 input using SceUserService and ScePad.
- Four pages: Overview, Library, Analyzer and Settings.
- D-pad left/right and L1/R1 change pages; holding the D-pad repeats navigation at a controlled rate.
- D-pad up/down moves through the package list with repeat support while held.
- Text labels use larger 1080p-friendly bitmap sizing; long package names are clipped to their panels.
- Cross opens/selects; Circle returns to Overview; Triangle or Options rescans.
- Scans the import directory and the root of up to two USB mount points:
  - /data/TransLayer/imports
  - /mnt/usb0
  - /mnt/usb1
- Reads ZIP central-directory records without extracting the archive.
- Detects APK/XAPK type, ZIP validity, Android manifest presence, classes.dex, nested APK files and .so counts for ARM64-v8a, armeabi-v7a and x86_64.
- Generates a simple branded icon0.png without third-party Python packages.
- GitHub Actions workflow builds and validates a PS4 PKG artifact.

## Controller map

| DualShock 4 | Action |
|---|---|
| D-pad Left / Right | Previous / next page |
| L1 / R1 | Previous / next page |
| D-pad Up / Down | Select package in Library |
| Cross (X) | Open Library or selected package |
| Circle (O) | Return to Overview |
| Triangle | Rescan APK/XAPK storage |
| Options | Rescan APK/XAPK storage |

## Package import

Copy .apk or .xapk files to /data/TransLayer/imports, or put them in the root of a USB drive mounted as /mnt/usb0 or /mnt/usb1. Open TransLayer and press Triangle.

The first version only reads archive metadata. It does not install, decrypt, patch, unpack, or run the game. It does not yet decode Android's binary XML manifest, inspect the contents of nested XAPK split APKs, or support Zip64 archives. The index is limited to 64 package files and currently scans only the listed directory roots.

## Build

The repository workflow is:

.github/workflows/translayer-build.yml

Run it from GitHub Actions with **Build APEX TransLayer PKG** → **Run workflow**, or push a change to the translayer-foundation branch. The workflow:

1. Generates the package icon.
2. Obtains the OpenOrbis-compatible PS4 toolchain container and packaging utilities.
3. Compiles the native x86-64 Orbis homebrew.
4. Creates and validates the PKG.
5. Uploads the PKG as a workflow artifact.

The current package is version 0.1.1 and is named:

**IV0000-APTL00001_00-APEXTRANS0000000.pkg**

## Compatibility roadmap

| Milestone | Work | Status |
|---|---|---|
| 0.1 | PS4 UI, DS4 navigation, APK/XAPK inventory | In this branch |
| 0.2 | Binary AndroidManifest decoder, split APK/XAPK inspection, deeper package reports | Planned |
| 0.3 | AArch64 instruction coverage study and isolated DBT prototype | Research / planned |
| 0.4 | Android/Bionic and NativeActivity compatibility interfaces | Planned |
| 0.5 | Graphics capability probe and first constrained rendering translation path | Planned |
| 0.6 | Audio, storage, lifecycle and per-game profiles | Planned |
| 0.7 | Game-by-game compatibility tests and performance profiling | Planned |

## Important technical constraints

- The PS4 CPU is x86-64; an ARM64 Android native library cannot be executed as-is.
- Instruction translation alone is insufficient: Android APIs, dynamic linking, threading, memory behavior, graphics, audio and lifecycle must also be handled.
- Graphics translation is a major independent project. OpenOrbis is a homebrew toolchain, not a ready-made Android/Vulkan compatibility runtime.
- The initial target is a legal homebrew runtime for user-provided APK/XAPK files. The project does not ship Android games, firmware, proprietary Sony SDK files or copyrighted game data.
- Compatibility and performance will vary by title. No compatibility claim should be made until the title reaches a reproducible test on real PS4 hardware.

## Project structure

- src/main.c — PS4 framebuffer UI, DS4 control loop and ZIP inventory.
- tools/make_icon.py — deterministic PKG icon generator.
- Makefile — OpenOrbis ELF/SELF/PKG build rules.
