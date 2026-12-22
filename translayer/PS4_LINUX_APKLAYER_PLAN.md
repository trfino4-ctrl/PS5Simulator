# APEX TransLayer — PS4 Linux + APKLayer plan

## Decision: Belize-first

The first hardware target for this work is **PS4 Belize**, not Baikal. Keep the work on the separate `apklayer-ps4-linux` branch. Do not merge it into the foundation branch until a Belize console boots the selected Linux kernel and passes graphics, audio, input and APK launch tests.

This is a hardware-specific target. Do not substitute a Baikal kernel, initramfs or module tree and assume it will work on Belize.

## Source survey and evidence

### Belize baseline: Strawberry 7.1.7

A real Belize-specific kernel asset is available in the public **PS4-Linux v1.0** release:

- Release: https://github.com/X-F1REBALL-X/PS4-Linux/releases/tag/v1.0
- Kernel asset: `bzImage-belize-7.1.7`
- Asset size: 20,415,488 bytes
- SHA-256: `072113898347932c34888cfdc7556953ee27233c0727cc45f419a57119242480`
- Kernel lineage: Strawberry 7.1.7, with public GPL-2.0 kernel source/patch provenance documented by the upstream project.
- Published hardware result: **CUH-7116B PS4 Pro, Belize, firmware 13.52, GoldHEN — Works**.

This is our first repeatable Belize baseline candidate. It is not proof that it boots on every Belize revision or on our still-unidentified CUH model. The same release lists its loader as supporting firmware 5.05–13.52, which includes the project's stated 11.50 target; that loader range alone does not establish a successful boot on this particular console.

The release maintainer states that the kernel, payloads and initramfs are unmodified upstream components. Keep the kernel binary separate from APEX source, preserve the upstream attribution and checksum, and do not patch or redistribute modified kernel artifacts until the exact source revision and licensing obligations are recorded.

### Newer kernel candidate: Strawberry 7.3.4 General

The current PS4 Linux Tutorial lists **7.3.4 General** as its recommended kernel and lists Aeolia, Belize and Baikal as compatible southbridges. It is a newer candidate to compare after the 7.1.7 baseline, not a result validated by APEX. Pin its exact source revision and verify the actual Belize model before promoting it.

### Linux psX — diagnostics and kernel engineering reference

Repository: https://github.com/meerzulee/linux-psx

Its published hardware matrix reports Linux 7.2.11 tested on a Baikal B1 PS4 Slim, while Belize and Belize 2 are untested by that project. Use Linux psX for diagnostics, build practices and reusable code only after checking platform assumptions. Do not treat its Baikal-tested image as our Belize kernel.

### Omarchy psX — distribution and userspace reference

Repository: https://github.com/meerzulee/omarchy-psx

Its published PS4 beta remains Baikal-focused. Reuse distribution-independent rootfs, initramfs and desktop ideas only after checking assumptions; keep Baikal boot profiles and kernel artifacts out of the Belize profile.

### Hardware identity and Belize variants

The standard Belize chip is identified as CXD90036G; Belize 2 is a separate variant and must not silently be treated as the same target. If Linux is already running, the published PCI IDs for standard Belize are in the 104d:90c8–104d:90cf range. Otherwise, use a GoldHEN-compatible diagnostics app to record the southbridge, CUH model, console type and firmware.

The exact CUH model still matters: the PS4 Pro uses the Gladius GPU, while original/Slim models use Liverpool. A Belize southbridge result by itself does not identify the graphics hardware or qualify a kernel for the console.
## Integration strategy

Build one APEX Linux distribution with separate hardware profiles, beginning with Belize:

- **Belize kernel profile:** dedicated kernel source/config/patch set and matching modules. Do not inherit Baikal-only patches blindly.
- **Shared userspace:** common root filesystem, package manager, services, Wayland session and APEX launcher where hardware-independent.
- **Hardware adapters:** model-specific graphics, audio, network, storage, fan/thermal and boot configuration.
- **Provenance:** every imported component records upstream URL, immutable commit/tag, license, local changes and validation status.
- **Compatibility gates:** a feature is marked supported only after it passes on Belize hardware; otherwise mark it experimental or untested.

The aim is to combine the strongest compatible parts, not to merge unrelated kernel trees into one unmaintainable kernel.

## APKLayer runtime target

APKLayer should run as a Linux application, not be ported directly into an Orbis PRX.

```
PS4 Belize
  └─ Belize-qualified Linux kernel + matching modules
       ├─ x86_64 userspace
       ├─ Mesa / DRM / GBM / EGL / GLES (Vulkan only if verified)
       ├─ Wayland compositor
       ├─ PipeWire / media services
       ├─ JDK 25
       └─ APKLayer
            ├─ Android framework + services
            ├─ DEX → JVM conversion
            ├─ ARM64 → x86_64 native translation
            └─ Android app windows
                 └─ APEX launcher / game library / controller mapping
```

APKLayer's x86_64 route is experimental in its public documentation. Treat it as a build and compatibility task, not a guaranteed drop-in install. Confirm that its dependencies and graphics path work on the Belize Linux environment before integrating the launcher.

## Work plan

1. [x] Set the first target to standard PS4 Belize and keep this work on the separate Linux branch.
2. [x] Identify and pin the first Belize kernel asset candidate (Strawberry 7.1.7) with its published checksum and test evidence; add automated checksum verification.
3. [ ] Record the exact CUH model, console type (Phat/Slim/Pro), GPU family and confirm whether the board is standard Belize or Belize 2.
4. [ ] Compare Strawberry 7.3.4 General with the 7.1.7 baseline; pin its immutable source revision before use.
5. [ ] Build a minimal Belize boot candidate and verify it on the target console, keeping a known-good recovery path.
6. [ ] Validate GPU DRM/GBM, Mesa EGL/GLES, HDMI display/audio, DualShock 4 input, Ethernet/Wi-Fi, storage and thermal behaviour independently.
7. [ ] Build APKLayer for x86_64 and validate JDK 25, dependencies and ARM64 translation in the selected Linux userspace.
8. [ ] Launch a small APK, then a 2D game, then Red Ball 4.
9. [ ] Integrate APEX APK/XAPK selection, game profiles and the consistent PS4 controller mapping; produce a reproducible Belize image with source provenance and recovery instructions.

## Packaging

The first deliverable is a **Belize-qualified Linux image or package**, not a PS4 `.pkg` pretending to contain a working Android PRX. A later Orbis-side helper may start Linux, but it is separate from the Android runtime.

## Current status

- [x] Separate Linux-first branch exists.
- [x] Belize-first target and hardware qualification rules documented.
- [x] Public Belize kernel candidate identified: Strawberry 7.1.7 asset from PS4-Linux v1.0.
- [x] Candidate asset size and SHA-256 recorded; a GitHub Actions verification workflow is added.
- [x] Newer Strawberry 7.3.4 General candidate recorded for comparison.
- [ ] Exact CUH model, console type, GPU family and Belize variant confirmed.
- [ ] Candidate kernel booted on the target console.
- [ ] GPU/audio/input/network/thermal validation passed on the target console.
- [ ] APKLayer x86_64 runtime built and launched on Belize.
- [ ] Red Ball 4 tested.
- [x] APEX launcher frontend and local API service source integrated.
- [ ] APEX launcher included in a bootable Linux image and verified on Belize.

**No APEX Belize boot, APK launch, performance or game compatibility is claimed yet.** The 7.1.7 hardware evidence is from one CUH-7116B Pro; the candidate must still be validated on the user's own Belize console.
