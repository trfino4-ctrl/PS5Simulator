# Upstream Runtime and Graphics Integration

This document records the compatibility assessment for bringing mature open-source components into APEX TransLayer. An upstream project is not considered integrated until it builds in the OpenOrbis target, passes host tests, and is connected to the guest ABI. A successful upstream build on Linux or OHOS is not evidence that it works on PS4.

## Current APEX boundary

APEX currently runs as an x86-64 Orbis homebrew process. Android application code is a separate ARM64 guest. The current repository has bounded APK/XAPK inspection, DEX structural/checksum validation, AArch64 decode/IR/JIT subsets, ELF inspection/loading primitives, a guest memory/CPU dispatcher, JNI registry/runtime metadata, and a fixed GNM triangle renderer.

It does not yet have a complete Android ART runtime, complete Bionic/JNI/Android framework ABI, full ARM64 ISA coverage, or Android GLES/Vulkan/audio API compatibility. The existing renderer is not a guest graphics driver.

## Candidate 1: ART Universal (Apache-2.0)

- Upstream: https://github.com/A2OH/art-universal
- Pinned source commit: bf98d476e02d3aa0b3cae6df713fd04943e4ccac
- License: Apache-2.0 (confirmed by upstream repository metadata and LICENSE).
- Upstream describes an Android 11 AOSP ART port/build system, an interpreter, JIT/AOT paths, and JNI/system stubs. It targets Linux x86-64 and OHOS ARM64, not Orbis/FreeBSD.
- It requires an Android 11 AOSP source tree; its repository contains build scripts, compatibility stubs and patches, not a self-contained drop-in ART runtime source tree.

### Decision

Use this as the primary technical reference and a potential source of Apache-2.0-compatible patches. Do not copy the repository wholesale or claim it can be linked into the PS4 executable. First create an isolated compatibility build that:
1. pins the matching AOSP 11 source revision and all transitive dependencies;
2. audits the Android/ART platform abstraction and POSIX assumptions against the OpenOrbis FreeBSD sysroot;
3. builds the smallest interpreter-only runtime subset for the x86-64 Orbis host;
4. adds APEX-owned adapters for memory, threads, signals, file access, JNI transitions and guest ARM64 calls;
5. runs DEX verifier/interpreter fixtures on host before attempting PS4 packaging.

ART's own AOT/JIT output must not be confused with the guest's ARM64 native shared-library execution. ART interpreter execution belongs in the Orbis host process; guest native methods still cross into the APEX ARM64 guest dispatcher and registered Android/Bionic callouts.

## Candidate 2: OpenGNM Stack / Vulkan-PS4 (MIT)

- Stack: https://github.com/PS4-OpenGNM/opengnm-stack
- Vulkan ICD: https://github.com/PS4-OpenGNM/vulkan-ps4
- Pinned Vulkan ICD source commit: f4d940b723771b3fe637e8ac0704bb5d6ab19622
- License: MIT (confirmed in the upstream LICENSE).
- Upstream Vulkan ICD targets Vulkan 1.0 and translates Vulkan calls to GNM/PM4 using OpenGNM and the SPIR-V-to-GCN compiler.
- Upstream build requires sibling OpenGNM, OpenGNM-PSBC, Vulkan-Headers, SPIRV-Headers and OpenOrbis toolchain.

### Decision

This is the strongest candidate for replacing the current fixed triangle-only graphics path with a real Vulkan backend. Integrate it as a separate optional build target first; do not replace the current renderer until:
1. pinned submodules/dependencies build reproducibly in CI;
2. the ICD static library links into the existing Orbis executable;
3. a Vulkan conformance/smoke test exercises instance/device/queue, buffers, images, shader modules, pipelines, command buffers and swapchain;
4. the APEX guest Vulkan ABI is mapped to this backend without leaking host pointers into guest address space.

Android OpenGL ES still needs an EGL/GLES frontend or a separate translation layer. A Vulkan ICD alone does not provide GLES.

## Candidate 3: Dalvik Universal (license gate)

- Upstream: https://github.com/A2OH/dalvik-universal
- Repository metadata currently reports no recognized SPDX license (NOASSERTION).

### Decision

Do not copy or vendor code from this repository until its actual license and provenance are verified. It may be useful for architecture comparison only.

## Integration order

1. Reproducible dependency lock: pin AOSP/ART, OpenGNM, OpenGNM-PSBC, Vulkan-Headers and SPIRV-Headers to immutable commits; preserve each license and third-party notice.
2. ART interpreter bring-up: host-only interpreter build and DEX fixture suite; no Android framework claims yet.
3. Orbis platform adapter: map ART's platform dependencies to Orbis APIs and APEX-owned services; keep guest ARM64 calls behind the existing dispatcher/callout boundary.
4. Vulkan backend: optional static Vulkan-PS4 link, then guest Vulkan ABI bridge; retain the triangle renderer as fallback and smoke test.
5. GLES/EGL, Bionic/JNI, TLS/threads and Android framework: implement in independently testable adapters.
6. XAPK install/runtime namespace, audio and input: merge split resources/assets and route Android audio/input calls to Orbis backends.
7. Hardware acceptance: test on the user's actual PS4 firmware. Upstream OpenGNM reports hardware validation on FW 9.00; that does not establish compatibility with FW 11.50.

## Acceptance gates

- No unlicensed or license-ambiguous source is copied.
- All external dependencies are pinned; CI never follows a floating branch for release builds.
- Host unit tests pass with warnings-as-errors.
- OpenOrbis build and PKG validation pass.
- Each adapter has negative tests for unsupported APIs and malformed guest inputs.
- A feature is marked supported only after a reproducible PS4 hardware test; otherwise the UI reports it as experimental or unsupported.

## Important non-goal

This plan does not promise that every Android game will run. Games may require Google Play Services, DRM, anti-cheat, proprietary codecs, device-specific drivers, unsupported ARM64 instructions, or APIs that cannot be reproduced on PS4. Compatibility must be reported per game and per tested firmware.
