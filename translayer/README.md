# APEX TransLayer

**A modular Android game compatibility project for jailbroken PlayStation 4.**

> Current status: CPU milestone 0.2.0. This release contains a native PS4 dashboard, APK/XAPK inventory, and a tested AArch64 decoder-to-IR execution prototype. It does **not** run Android games yet.

## Architecture

An APK is not a PS4 executable. Android games may contain ARM64 machine code, expect Android's Bionic/ART/JNI services, and render through Android graphics APIs. A PS4 homebrew app runs as an x86-64 Orbis process and uses the console's own system and graphics interfaces. A useful compatibility system therefore needs independent layers:

1. **Package and metadata** — inspect APK/XAPK archives, manifests, split packages, assets and native ABIs.
2. **CPU compatibility** — decode AArch64 instructions into an explicit intermediate representation (IR), then execute that IR against an isolated guest CPU and bounded memory model. A later milestone adds a native x86-64 JIT backend.
3. **Android API** — progressively implement Android NativeActivity, JNI, assets, threading, file, input and lifecycle contracts.
4. **Graphics** — translate a constrained GLES/Vulkan feature set to a PS4-supported rendering path.
5. **Audio and input** — map Android audio/input behavior to PS4 audio output and DualShock 4 input.
6. **Runtime and launcher** — load, isolate, configure and report compatibility per game.

A game should only be marked compatible after a reproducible test on real hardware.

## Included in milestone 0.2.0

- Native 1080p PS4 interface using SceVideoOut framebuffer presentation.
- DualShock 4 input using SceUserService and ScePad.
- Five pages: Overview, Library, Analyzer, Settings and CPU Lab.
- APK/XAPK scanning from /data/TransLayer/imports, /mnt/usb0 and /mnt/usb1.
- ZIP central-directory inspection and native ABI inventory.
- AArch64 decoder that emits a bounded, explicit IR block.
- IR execution with 31 guest general-purpose registers, SP, PC and width-aware W/X register behavior.
- Bounded little-endian guest memory reads/writes; invalid accesses return an error rather than accessing arbitrary host memory.
- Translation diagnostics containing the unsupported guest PC and raw instruction word.
- Host-side unit tests for arithmetic, W-register zero extension, MOVZ/MOVK, logical operations, memory bounds, branches and error handling.
- GitHub Actions runs the host test suite before producing the PS4 PKG.

## AArch64 IR instruction coverage

The tested subset contains 13 IR operations:

| AArch64 instruction family | Behavior |
|---|---|
| NOP | No operation |
| MOVZ / MOVK | Move wide immediate |
| ADD / SUB immediate | S=0 forms; 32-bit and 64-bit |
| AND / ORR / EOR | Shifted-register forms with LSL or LSR; no flags or inverted operand |
| LDR / STR unsigned immediate | Integer byte, halfword, word and doubleword accesses |
| B / BL | Direct PC-relative branch and link |
| RET | Register-indirect return |

Unsupported instructions, flag-setting arithmetic, conditional branches, atomics, SIMD/FP, exceptions and system instructions are not silently approximated. Translation stops and reports the guest PC plus the raw opcode.

## Running host tests

From the translayer directory on Linux or macOS with a C11 compiler:

~~~sh
make test
~~~

The test target uses the system C compiler and does not require the OpenOrbis SDK. The normal make pkg target remains the PS4 package build.

## Controller map

| DualShock 4 | Action |
|---|---|
| D-pad Left / Right | Previous / next page |
| L1 / R1 | Previous / next page |
| D-pad Up / Down | Select package in Library |
| Cross (X) | Open Library or selected package |
| Circle (O) | Return to Overview |
| Triangle / Options | Rescan APK/XAPK storage |

## Package import

Copy .apk or .xapk files to /data/TransLayer/imports, or put them in the root of a USB drive mounted as /mnt/usb0 or /mnt/usb1. Open TransLayer and press Triangle.

The package indexer currently reads ZIP central-directory metadata. It does not yet decode Android's binary XML manifest, inspect every nested XAPK split APK, or support Zip64 archives.

## Build

The GitHub Actions workflow is .github/workflows/translayer-build.yml.

Pushes to translayer-foundation run the host CPU tests, compile the OpenOrbis homebrew, create the PKG and validate package entries. The PKG is uploaded as the APEX-TransLayer-PS4-PKG workflow artifact.

Package version: **0.2.0**

Content ID: **IV0000-APTL00001_00-APEXTRANS0000000.pkg**

## Compatibility roadmap

| Milestone | Work | Status |
|---|---|---|
| 0.1 | PS4 UI, DS4 navigation, APK/XAPK inventory | In this branch |
| 0.2 | AArch64 decoder, bounded IR and host-tested IR execution | Added |
| 0.3 | Native x86-64 JIT backend and executable-code cache | Next |
| 0.4 | Android/Bionic, dynamic linking and NativeActivity interfaces | Planned |
| 0.5 | Graphics capability probe and constrained GLES/Vulkan path | Planned |
| 0.6 | Audio, storage, lifecycle and per-game profiles | Planned |
| 0.7 | Game-by-game compatibility tests and performance profiling | Planned |

## Important technical constraints

- The PS4 CPU is x86-64; an ARM64 Android native library cannot be executed as-is.
- **This release is an AArch64 decoder plus IR interpreter, not yet a native x86-64 JIT.** It proves a small instruction subset and its state semantics; it is not sufficient to launch an Android ELF or APK.
- Instruction translation alone is insufficient: Android dynamic linking, Bionic/JNI, threading, memory behavior, graphics, audio and lifecycle must also be handled.
- OpenOrbis is a homebrew toolchain, not a ready-made Android/Vulkan compatibility runtime.
- The project targets user-provided APK/XAPK files. It does not ship Android games, firmware, proprietary Sony SDK files or copyrighted game data.
- Compatibility and performance vary by title. No compatibility claim should be made until the title reaches a reproducible test on real PS4 hardware.

## Project structure

- translayer/src/main.c — PS4 UI, DS4 control loop and ZIP inventory.
- translayer/src/a64_translate.c — AArch64 decoder and IR execution engine.
- translayer/include/a64_translate.h — public state, IR and memory interface.
- translayer/tests/test_a64_translate.c — host-side instruction and safety tests.
- translayer/tools/make_icon.py — deterministic PKG icon generator.
- translayer/Makefile — OpenOrbis package rules and host test target.
