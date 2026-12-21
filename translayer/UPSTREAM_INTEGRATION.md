# Upstream Runtime and Graphics Integration

This document records the compatibility assessment for bringing mature open-source components into APEX TransLayer. An upstream project is not considered integrated until it builds in the OpenOrbis target, passes host tests, and is connected to the guest ABI. A successful upstream build on Linux or OHOS is not evidence that it works on PS4.

### Pinned upstream sources now included in this branch

The following upstream repositories are attached as Git submodules at immutable commits. The CI checkout verifies every pin and checks that the expected source/license files are present. **This is source integration, not a claim that these projects are already linked into the APEX executable or usable by Android games.**

| Component | APEX path | Pinned commit | License / provenance | Current role |
|---|---|---|---|---|
| ART Universal | `translayer/upstream/art-universal` | `bf98d476e02d3aa0b3cae6df713fd04943e4ccac` | Apache-2.0 | ART/Dex interpreter, JIT/AOT research base; requires AOSP 11 source and Orbis port |
| AOSP Bionic | `translayer/upstream/bionic` | `731631f300090436d7f5df80d50b6275c8c60a93` | AOSP per-file Apache-2.0 headers/notices | Reference implementation for libc, libm, libdl, linker; not directly built for Orbis |
| ANGLE | `translayer/graphics/angle` | `1f0aaaa31663b9dd0f1854832bfe519f5dc76f2f` | BSD-3-Clause | GLES frontend candidate; needs dependency sync and a new GNM/Vulkan backend |
| Vulkan-PS4 | `translayer/graphics/vulkan-ps4` | `f4d940b723771b3fe637e8ac0704bb5d6ab19622` | MIT | Vulkan 1.0 ICD candidate; currently separate from the APEX guest Vulkan ABI |
| Vulkan-Headers | `translayer/graphics/Vulkan-Headers` | `b32b336a4e540ca06c830c48deee337b6f5bca20` | Apache-2.0 OR MIT, per file | Header dependency for Vulkan-PS4 |

The existing `opengnm` and `opengnm-psbc` submodules remain the PS4 graphics foundation. Vulkan-PS4 is placed beside them so its documented relative dependency paths resolve. ANGLE is kept separate because its Chromium/DEPS dependency graph is not fetched by a plain Git submodule checkout. ART Universal is kept separate because it needs a matching AOSP source tree. Bionic source files retain their upstream license headers; do not strip or replace them.

### Build policy

- CI checks that all five submodules are at the exact commits above.
- The normal APEX build does **not** compile ANGLE, ART Universal, or Bionic yet.
- CI now attempts to cross-compile the Orbis `libpsbc.orbis.a` and the Vulkan-PS4 static/shared libraries as an experimental backend. These libraries are not yet linked into the APEX executable or PKG; a guest Vulkan ABI bridge and smoke test are still required.
- Do not silently substitute a floating upstream branch. Update pins deliberately and review the upstream diff/license changes.
- Keep the existing renderer as a fallback until the new backend passes host and PS4 hardware acceptance.

# Current APEX boundary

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


## Candidate 4: ps4-kit — shared PS4 runtime and RADV platform stack (MIT)

- Upstream: https://github.com/iHaiDeeZ/ps4-kit
- Pinned source commit: 9c4db0d987978a6f8220df19c1b2b7f4ca25ffb1 (2026-12-09)
- License: MIT; upstream README also records separate notices for Mesa patches and bundled dlmalloc.
- APEX path: `translayer/upstream/ps4-kit`.
- Source is attached as a Git submodule at the immutable commit above. The repository has no `.gitmodules` file at that revision, so no nested submodules are required for the initial source attachment.

### Why it is a strong candidate

The project provides a PS4-specific OpenOrbis toolchain/CMake setup, runtime and allocator, thread-safe stdio and file/network wrappers, crash diagnostics, Mesa 26.0.8 RADV patch series, a VideoOut Vulkan presenter, and PKG/FTP scripts. It documents use on PS4 hardware and is a closer platform match than Android-hosted runtimes.

### Integration boundary

The APEX project keeps its existing Makefile, allocator, guest memory model, linker flags, GNM renderer, and package pipeline. ps4-kit's CMake toolchain, CRT replacement, malloc/pthread/mmap wraps and heap are deliberately not enabled wholesale because they can conflict with APEX's runtime and guest-memory assumptions. Only the RADV archives and VideoOut WSI are selected for the optional graphics link path.

A reproducible bootstrap entry point is now provided at `translayer/tools/build_ps4kit_backend.sh`. It uses the pinned submodule, builds libc++ 21 and the required libc overlay into `PSB/sysroot`, then builds the patched Mesa/RADV static archives. It requires an OpenOrbis SDK plus clang/LLVM 21, CMake, Ninja, glslangValidator and Python 3. Once built, APEX can opt into the backend with `make -C translayer PS4_KIT_MESA=1`; the default build remains on the existing GNM renderer until the optional path is validated.

This is a build/link integration path, not yet a runtime graphics integration. The app does not yet initialize the guest Vulkan bridge with `ps4kit_vk_get_instance_proc_addr()`, and the bridge still lacks device/queue/memory/command/draw calls. Do not treat the optional link path as Android Vulkan support until the bridge is wired into the guest runtime and a PS4 hardware smoke test passes.


## Candidate 5: APEX guest Vulkan bootstrap bridge

- APEX-owned source: `translayer/include/android_vulkan_bridge.h` and `translayer/src/android_vulkan_bridge.c`.
- Host test: `translayer/tests/test_android_vulkan_bridge.c`.
- The bridge registers synthetic AArch64 callout addresses with the existing guest CPU runner and publishes matching `libvulkan.so` linker callouts. Guest function pointers are synthetic addresses, never raw PS4 host pointers.
- Implemented guest calls: `vkGetInstanceProcAddr`, `vkEnumerateInstanceVersion`, `vkEnumerateInstanceExtensionProperties`, `vkCreateInstance`, `vkDestroyInstance`, `vkEnumeratePhysicalDevices`, `vkGetPhysicalDeviceProperties`, `vkGetPhysicalDeviceFeatures`, `vkGetPhysicalDeviceQueueFamilyProperties`, `vkGetPhysicalDeviceMemoryProperties`, `vkEnumerateDeviceExtensionProperties`, `vkCreateDevice`, `vkDestroyDevice`, `vkGetDeviceQueue`, `vkDeviceWaitIdle`, `vkQueueWaitIdle`, and `vkGetDeviceProcAddr`, plus `vkAllocateMemory`, `vkFreeMemory`, `vkMapMemory`, `vkUnmapMemory`, `vkFlushMappedMemoryRanges`, and `vkInvalidateMappedMemoryRanges`, plus `vkCreateBuffer`, `vkDestroyBuffer`, `vkGetBufferMemoryRequirements`, `vkBindBufferMemory`, `vkCreateImage`, `vkDestroyImage`, `vkGetImageMemoryRequirements`, and `vkBindImageMemory`, plus `vkCreateCommandPool`, `vkDestroyCommandPool`, `vkAllocateCommandBuffers`, `vkFreeCommandBuffers`, `vkBeginCommandBuffer`, `vkEndCommandBuffer`, and `vkResetCommandBuffer`, plus `vkCreateShaderModule`, `vkDestroyShaderModule`, `vkCreateDescriptorSetLayout`, `vkDestroyDescriptorSetLayout`, `vkCreatePipelineLayout`, `vkDestroyPipelineLayout`, `vkCreateRenderPass`, and `vkDestroyRenderPass`.
- Guest strings and structures are copied through the bounded guest-memory API. Non-null allocation callbacks and unsupported non-null `pNext` chains are rejected until their ABI marshalling is implemented.
- Dispatchable Vulkan handles are translated to opaque APEX guest tokens. Raw host dispatchable handles are kept in a bridge-owned map and are not written into guest memory.

### Current boundary

The guest bridge additionally marshals shader-module creation/destruction, descriptor-set-layout creation/destruction, pipeline-layout creation/destruction, graphics-pipeline creation/destruction, and render-pass creation/destruction. Render-pass attachments, subpasses, attachment references, preserve indices, and dependencies are copied from bounded guest memory with per-array limits; render-pass handles are tracked as opaque, device-owned guest handles. Graphics-pipeline creation copies shader specialization maps/data and the supported fixed-function nested arrays (vertex bindings/attributes, viewports/scissors, multisample masks, color-blend attachments, and dynamic states) from bounded guest memory. It still rejects unsupported pNext chains, custom allocators, pipeline caches, base pipelines, multiple pipelines per call, and any array exceeding the bridge limits.

This is still an early guest-to-host Vulkan ABI layer, not a complete Vulkan implementation. It now exposes physical-device discovery, properties/features/queue and memory-property queries, logical-device creation, queue retrieval, device/queue idle calls, and opaque dispatchable-handle mapping. Buffer/image resources can be created, destroyed, queried for memory requirements, and bound to device memory. Primary command-pool/command-buffer create, allocate, begin, end, reset, free, and destroy calls are exposed. Secondary command buffers, synchronization objects, descriptor-pool/set allocation and updates, and compute-pipeline creation remain unsupported. Graphics pipelines are partially supported: guest shader stages, specialization constants, fixed-function state structures, and their pointer-backed arrays are marshalled with bounds checks; pipeline cache/base-pipeline chaining, pNext extensions, custom allocators, and multiple pipelines in one call are not supported. It is not yet initialized by the Android boot flow or connected to a linked RADV/VideoOut backend. The host test exercises guest-memory marshalling, opaque handles, mapped device memory, and the instance → physical-device → device → queue → buffer/image → primary command-buffer lifecycle using a fake host Vulkan dispatcher.

The next integration gate is to provide the bridge with the real `ps4kit::vk_get_instance_proc_addr()` entry point from the pinned ps4-kit backend, then extend the guest ABI in small, testable API groups. Do not mark Android Vulkan as supported until the RADV libraries and VideoOut WSI are linked into the APEX executable and a PS4 hardware smoke test passes.
