# APEX TransLayer — PS4 Linux + APKLayer plan

## Decision: Belize-first

The first hardware target for this work is **PS4 Belize**, not Baikal. Keep the work on the separate `apklayer-ps4-linux` branch. Do not merge it into the foundation branch until a Belize console boots the selected Linux kernel and passes graphics, audio, input and APK launch tests.

This is a hardware-specific target. Do not substitute a Baikal kernel, initramfs or module tree and assume it will work on Belize.

## Source survey and evidence

### Linux psX — primary kernel research source

Repository: https://github.com/meerzulee/linux-psx

Its current README has a southbridge qualification matrix. The published status is:

- Baikal B1: Linux 7.2.11 has a local booted/tested result.
- Belize: Linux 7.2 is explicitly marked untested/unqualified.
- Aeolia: likewise untested/unqualified.

Therefore Linux psX is a useful source of kernel engineering, GPU/Mesa, diagnostics and build infrastructure, but its Baikal target is **not** our Belize kernel. Reuse common code only after checking platform assumptions and licenses; Belize needs its own kernel configuration, patches and hardware qualification.

### Omarchy psX — distribution and userspace reference

Repository: https://github.com/meerzulee/omarchy-psx

This project supplies useful PS4 distribution work: root filesystem, initramfs tooling, desktop integration, launcher and recovery documentation. Its published PS4 beta is explicitly for **Baikal B1 on one PS4 Slim**. It is not a ready-made Belize image. Reuse distribution-independent parts where their assumptions fit; keep its Baikal boot profile and kernel artifacts out of the Belize build.

### Existing PS4 Linux projects

Use other PS4 Linux projects as sources for model-specific boot, initramfs, drivers and userspace only after recording the exact southbridge, firmware, source revision, license and test evidence. A project that boots on Baikal or Aeolia does not prove Belize compatibility.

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

1. [ ] Confirm the target console's exact CUH model and Belize southbridge using reliable console information/diagnostics.
2. [ ] Audit candidate Belize kernel sources, configs, patches, boot payloads and initramfs; record immutable revisions and licenses.
3. [ ] Create a Belize-only kernel profile. Reject Baikal-only binaries/modules and mark any unverified patches clearly.
4. [ ] Build a minimal Linux boot candidate and verify it on the target Belize console.
5. [ ] Validate GPU DRM/GBM, Mesa EGL/GLES, Wayland, audio, DualShock 4 input, network, storage and thermal behaviour independently.
6. [ ] Build APKLayer for x86_64 and validate JDK 25, dependencies and ARM64 translation.
7. [ ] Launch a small APK, then a 2D game, then Red Ball 4.
8. [ ] Integrate APEX APK/XAPK selection, game profiles and the consistent PS4 controller mapping.
9. [ ] Produce a reproducible Belize image/package with recovery instructions and full source provenance.

## Packaging

The first deliverable is a **Belize-qualified Linux image or package**, not a PS4 `.pkg` pretending to contain a working Android PRX. A later Orbis-side helper may start Linux, but it is separate from the Android runtime.

## Current status

- [x] APKLayer source pinned as a Git submodule under `translayer/vendor/apklayer`.
- [x] Separate Linux-first branch exists.
- [x] Belize-first target and source qualification rules documented.
- [ ] Exact CUH model confirmed.
- [ ] Belize kernel source/configuration selected and audited.
- [ ] Belize Linux boot verified on hardware.
- [ ] GPU/audio/input/network/thermal validation passed.
- [ ] APKLayer x86_64 runtime built and launched on Belize.
- [ ] Red Ball 4 tested.
- [ ] APEX launcher integrated.

**No Belize Linux boot, APK launch, performance or game compatibility is claimed yet.** The current public Linux psX and Omarchy psX evidence is Baikal-focused; Belize remains unqualified and must be treated as a separate port.
