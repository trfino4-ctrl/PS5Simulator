# APEX TransLayer

**A modular Android game compatibility project for jailbroken PlayStation 4.**

> Current status: CPU milestone 0.3.0. This release adds an x86-64 native-code backend for the supported AArch64 IR subset. It still does **not** run complete Android games.

## Architecture

An APK is not a PS4 executable. Android games may contain ARM64 machine code, expect Android's Bionic/ART/JNI services, and render through Android graphics APIs. A PS4 homebrew app runs as an x86-64 Orbis process and uses the console's own system and graphics interfaces. A useful compatibility system therefore needs independent layers:

1. **Package and metadata** — inspect APK/XAPK archives, manifests, split packages, assets and native ABIs.
2. **CPU compatibility** — decode AArch64 instructions into an explicit intermediate representation (IR), then compile supported IR blocks into native x86-64 code.
3. **Android API** — progressively implement Android NativeActivity, JNI, assets, threading, file, input and lifecycle contracts.
4. **Graphics** — translate a constrained GLES/Vulkan feature set to a PS4-supported rendering path.
5. **Audio and input** — map Android audio/input behavior to PS4 audio output and DualShock 4 input.
6. **Runtime and launcher** — load, isolate, configure and report compatibility per game.

A game should only be marked compatible after a reproducible test on real hardware.

## Included in milestone 0.3.0

- Native 1080p PS4 interface using SceVideoOut framebuffer presentation.
- DualShock 4 input using SceUserService and ScePad.
- Five pages: Overview, Library, Analyzer, Settings and CPU Lab.
- APK/XAPK scanning from /data/TransLayer/imports, /mnt/usb0 and /mnt/usb1.
- ZIP central-directory inspection and native ABI inventory.
- AArch64 decoder that emits a bounded, explicit IR block.
- IR execution with 31 guest general-purpose registers, SP, PC and width-aware W/X register behavior.
- Native x86-64 code emitter for the currently supported IR operations: NOP, MOVZ/MOVK, ADD/SUB immediate, AND/ORR/EOR, LDR/STR, B/BL and RET.
- Guest-memory address-range checks emitted into native load/store code.
- A per-block JIT object with explicit allocation, sealing and release callbacks.
- W^X memory lifecycle: allocate writable memory, then seal it read/execute before calling generated code. The implementation never requests a writable-and-executable mapping.
- CPU Lab controller self-test: press X on the CPU Lab page to compile and execute a small native block on the console.
- Host-side unit tests that compare selected JIT results, cover memory bounds and check control-flow exits.
- GitHub Actions runs both the AArch64/IR tests and the x86-64 JIT execution tests before the PS4 PKG build.

## AArch64 instruction coverage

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

Unsupported instructions, flag-setting arithmetic, conditional branches, atomics, SIMD/FP, exceptions and system instructions are not silently approximated. Translation stops and reports the guest PC plus the raw opcode. The JIT similarly rejects IR operations or encodings outside its declared subset.

## Running host tests

From the translayer directory on an x86-64 Linux system with a C11 compiler:

~~~sh
make test
~~~

This runs:
- AArch64 decoder and IR interpreter tests.
- Native x86-64 JIT tests that allocate RW code memory, seal it RX, execute generated code and test memory-range failures.

The normal make pkg target remains the PS4 package build.

## PS4 runtime check

Install the PKG and open **CPU Lab**. Press X to run the native JIT self-test. A passing result means the console accepted the memory-protection transition and the generated arithmetic block returned the expected values. A failure is displayed with its result code.

The host CI proves the generated code on the GitHub Linux runner and builds the PS4 package. It cannot run the PKG on physical PS4 hardware; the CPU Lab check is the on-console validation step.

## Controller map

| DualShock 4 | Action |
|---|---|
| D-pad Left / Right | Previous / next page |
| L1 / R1 | Previous / next page |
| D-pad Up / Down | Select package in Library |
| Cross (X) | Open Library or selected package; run the CPU Lab self-test |
| Circle (O) | Return to Overview |
| Triangle / Options | Rescan APK/XAPK storage |

## Package import

Copy .apk or .xapk files to /data/TransLayer/imports, or put them in the root of a USB drive mounted as /mnt/usb0 or /mnt/usb1. Open TransLayer and press Triangle.

The package indexer currently reads ZIP central-directory metadata. It does not yet decode Android's binary XML manifest, inspect every nested XAPK split APK, or support Zip64 archives.

## Build

The GitHub Actions workflow is .github/workflows/translayer-build.yml.

Pushes to translayer-foundation run the host decoder/interpreter/JIT tests, compile the OpenOrbis homebrew, create the PKG and validate package entries. The PKG is uploaded as the APEX-TransLayer-PS4-PKG workflow artifact.

Package version: **0.3.0**

Content ID: **IV0000-APTL00001_00-APEXTRANS0000000.pkg**

## Compatibility roadmap

| Milestone | Work | Status |
|---|---|---|
| 0.1 | PS4 UI, DS4 navigation, APK/XAPK inventory | Added |
| 0.2 | AArch64 decoder, bounded IR and IR interpreter | Added |
| 0.3 | Native x86-64 block emitter and W^X memory lifecycle | Added; physical-console self-test available in CPU Lab |
| 0.4 | Android/Bionic, dynamic linking and NativeActivity interfaces | Planned |
| 0.5 | Graphics capability probe and constrained GLES/Vulkan path | Planned |
| 0.6 | Audio, storage, lifecycle and per-game profiles | Planned |
| 0.7 | Game-by-game compatibility tests and performance profiling | Planned |

## Important technical constraints

- The PS4 CPU is x86-64; an ARM64 Android native library cannot be executed as-is.
- **This release JIT-compiles the documented AArch64 IR subset only.** It is not a complete ARM64 translator, Android emulator, Android ELF loader or Android runtime.
- The current JIT is a per-block compiler. A persistent block cache, invalidation, guest ELF loader and full dynamic linker are future work.
- Instruction translation alone is insufficient: Android dynamic linking, Bionic/JNI, threading, memory behavior, graphics, audio and lifecycle must also be handled.
- OpenOrbis is a homebrew toolchain, not a ready-made Android/Vulkan compatibility runtime.
- The project targets user-provided APK/XAPK files. It does not ship Android games, firmware, proprietary Sony SDK files or copyrighted game data.
- Compatibility and performance vary by title. No compatibility claim should be made until the title reaches a reproducible test on real PS4 hardware.

## Project structure

- translayer/src/main.c — PS4 UI, DS4 control loop, CPU Lab and ZIP inventory.
- translayer/src/a64_translate.c — AArch64 decoder and IR execution engine.
- translayer/src/a64_jit.c — x86-64 code emitter and JIT block lifecycle.
- translayer/src/a64_jit_memory.c — native RW-to-RX executable-memory provider.
- translayer/include/a64_translate.h — guest state, IR and memory interface.
- translayer/include/a64_jit.h — JIT interface and memory-provider contract.
- translayer/tests/test_a64_translate.c — decoder/interpreter tests.
- translayer/tests/test_a64_jit.c — native code-generation and execution tests.
- translayer/tools/make_icon.py — deterministic PKG icon generator.
- translayer/Makefile — OpenOrbis package rules and host test targets.
